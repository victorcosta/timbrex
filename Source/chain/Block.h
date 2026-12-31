#pragma once

#include <juce_dsp/juce_dsp.h>

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

/** Dados da sessão que um bloco pode usar no process(). Cresce só quando um bloco precisar (ADR-004 §2). */
struct BlockContext
{
    double hostBpm = 0.0;      // o BPM da DAW, quando é ela que manda; 0 = vale o do Timbrex (ADR-012 §2)
    bool monoOutput = false;   // a saída do plugin é mono: só o canal 0 é ouvido
    float volume = 1.0f;       // volume de saída em vigor, em ganho linear (as caudas de preset ficam nele)
    // Posição na música, em semínimas, na primeira amostra (TBX-743): da DAW tocando ou contada do último Tap. Sem ela, os ciclos rodam livres.
    double beat = 0.0, beatsPerSample = 0.0;
    bool hasBeat = false;
};

class Block;
struct ParamSource { Block& owner; std::atomic<float>* value; };   // value nullptr: o tipo não tem esse parâmetro

/** Um parâmetro do bloco. O bloco lê uma cópia: a thread de áudio a atualiza do APVTS no começo do callback, com os parâmetros da cadeia
    inteira juntos (ChainRunner), para uma cena nunca soar pela metade (ADR-010 §7). freeze() para de acompanhar (caudas, ADR-009 §6). */
class BlockParam
{
public:
    BlockParam() = default;
    BlockParam (const ParamSource& s) { attach (s); }   // implícito, para as listas de inicialização dos blocos
    void attach (const ParamSource&);                   // só no construtor do bloco

    float load() const noexcept { return value.load(); }

    /** Fica o valor que está soando. Thread da interface; o áudio pode estar lendo. */
    void freeze() noexcept { source.store (nullptr); }

private:
    friend class Block;
    friend struct TimbrexProcessorTestAccess;   // Tests/
    void fetch() noexcept  { auto* p = source.load(); incoming = p != nullptr ? p->load() : value.load(); }
    void commit() noexcept { value.store (incoming); }

    std::atomic<std::atomic<float>*> source { nullptr };
    std::atomic<float> value { 0.0f };
    float incoming = 0.0f;   // entre fetch e commit

    JUCE_DECLARE_NON_COPYABLE (BlockParam)
};

/** Os últimos segundos do que entrou num delay ou reverb (ADR-010 §7, ecos prontos). Só a thread de áudio escreve; a da interface lê o que já está pronto. */
class InputHistory
{
public:
    explicit InputHistory (int minSamples) : mask ((size_t) juce::nextPowerOfTwo (juce::jmax (2, minSamples)) - 1), data (2 * (mask + 1)) {}

    void write (const juce::dsp::AudioBlock<float>& x) noexcept
    {
        const auto at = count.load (std::memory_order_relaxed);
        const auto last = x.getNumChannels() - 1;
        for (size_t i = 0; i < x.getNumSamples(); ++i)
            for (size_t ch = 0; ch < 2; ++ch)
                data[2 * ((at + i) & mask) + ch].store (x.getChannelPointer (juce::jmin (ch, last))[i], std::memory_order_relaxed);
        count.store (at + x.getNumSamples(), std::memory_order_release);
    }

    void read (juce::uint64 from, juce::dsp::AudioBlock<float> out) const noexcept
    {
        for (size_t i = 0; i < out.getNumSamples(); ++i)
            for (size_t ch = 0; ch < 2; ++ch)
                out.getChannelPointer (ch)[i] = data[2 * ((from + i) & mask) + ch].load (std::memory_order_relaxed);
    }

    juce::uint64 end() const noexcept   { return count.load (std::memory_order_acquire); }   // amostras escritas até agora
    juce::uint64 begin() const noexcept { return start.load(); }
    void restart() noexcept             { start.store (count.load()); }   // o bloco entrou na cadeia: o que veio antes era de outro lugar

private:
    const size_t mask;
    std::vector<std::atomic<float>> data;
    std::atomic<juce::uint64> count { 0 }, start { 0 };
};

/**
    Um bloco da cadeia (ADR-004 §2). O processor cria a instância quando ela entra na cadeia pela primeira vez e a guarda
    no pool; a cadeia só aponta para ela. Só um delay ou reverb que saiu e virou cauda é apagado antes do fim da sessão.

    - Parâmetros: o bloco lê os seus por `BlockParam`, ligados ao APVTS na criação (ids "<instância>.<parâmetro>", ex.: "delay1.time").
      Fora da cadeia ninguém atualiza a cópia: pullParams() antes do prepare().
    - Ligar/desligar: o ChainRunner cuida do parâmetro "<instância>.bypass" com a rampa `wet`
      (10 ms); o bloco não precisa tratar bypass.
    - Mono (isMono): o runner entrega só o canal 0, com a média de L e R, e copia o resultado para o canal 1.
*/
class Block
{
public:
    Block (juce::String instanceId, std::atomic<float>* bypassParam)
        : id (std::move (instanceId)), bypass ({ *this, bypassParam }) {}
    virtual ~Block() = default;

    // Thread da interface ou prepareToPlay. Pode alocar. Spec sempre com 2 canais.
    virtual void prepare (const juce::dsp::ProcessSpec&) = 0;

    // Thread de áudio: noexcept, sem alocação, sem trava bloqueante.
    virtual void process (juce::dsp::ProcessContextReplacing<float>&, const BlockContext&) noexcept = 0;

    /** Só blocos com latência: atrasa o sinal seco na mesma quantidade (convenção do processBlockBypassed do JUCE).
        Se getLatencySamples() > 0, o runner chama em todo buffer (com o bloco ligado, numa cópia descartada),
        para a linha de atraso estar em dia quando o bloco desligar. */
    virtual void processBypassed (juce::dsp::ProcessContextReplacing<float>&) noexcept {}

    virtual void reset() noexcept = 0;                       // zera caudas; roda na thread de áudio
    virtual bool isMono() const noexcept { return false; }
    virtual int getLatencySamples() const noexcept { return 0; }

    /** Guarda o som que entra e o devolve depois (delays, reverbs, Pitch e Octaver): no fade de troca a entrada também sobe e desce, senão o degrau da
        troca, escondido na saída, voltaria no eco (TBX-729). */
    virtual bool keepsSound() const noexcept { return false; }

    /** Os valores de agora do APVTS: fetch lê, commit passa a valer. A thread de áudio só confirma se a interface não mudou nada no meio. */
    void fetchParams() noexcept  { for (auto* p : params) p->fetch(); }
    void commitParams() noexcept { for (auto* p : params) p->commit(); }
    void pullParams() noexcept   { fetchParams(); commitParams(); }   // só com o bloco fora do áudio

    // Troca de cena (ADR-010 §7)
    /** > 0: ao mudar numa cena, o bloco é trocado por um novo e vira cauda. O valor é quanto do passado o novo ouve para já ter ecos. */
    virtual double getFillSeconds() const noexcept { return 0.0; }
    /** Ganho do som direto: o Mix acima de 50 % o abaixa. */
    virtual float getDryGain() const noexcept { return 1.0f; }
    /** Thread da interface, com o bloco fora do áudio. */
    void createHistory (double sampleRate)
    {
        if (getFillSeconds() > 0.0)
            history = std::make_shared<InputHistory> ((int) ((getFillSeconds() + 0.15) * sampleRate));   // folga: o áudio segue escrevendo enquanto se lê
    }
    /** A configuração de áudio mudou: o que ele ouviu do passado não vale mais. */
    void forgetPast() noexcept { prefilled = false; heardFrom = nullptr; }
    /** Põe este bloco, novo e já preparado, no lugar de `old`: mesmo histórico e mesmo custo medido. Thread da interface. */
    void takeOver (const Block& old) noexcept
    {
        history = old.history;
        meanLoad.store (old.getMeanLoad());
        excessLoad.store (old.getExcessLoad());
    }
    /** Continua de onde `other`, do mesmo tipo e preparado igual, está: a cópia de um caminho novo soa como o original (ADR-011 §4). Para os efeitos com
        movimento, que de outro modo começariam noutro ponto da oscilação. Thread de áudio: só atribuição entre buffers de mesmo tamanho. false = não sabe. */
    virtual bool copyStateFrom (const Block& /*other*/) noexcept { return false; }
    /** Processa o passado, para entrar com os ecos prontos; chamado de novo, só o que tocou desde então. Thread da interface ou auxiliar, antes de o bloco ser publicado. */
    void hearHistory (double sampleRate, int maxBlock, const BlockContext&);

    // Cauda (ADR-009 §6): delays e reverbs seguem soando depois de sair da cadeia.
    /** Maior silêncio possível no meio da cauda, em segundos; 0 = o bloco não tem cauda (ou o Mix está em 0). */
    virtual double getTailGap() const noexcept { return 0.0; }
    bool isOn() const noexcept { return bypass.load() < 0.5f && ! retired.load(); }
    /** Fixa os parâmetros: o id fica livre para outro bloco. Thread da interface, antes de publicar a cadeia em que ele é cauda. */
    virtual void freeze() noexcept { bypass.freeze(); }
    /** Desligado daqui em diante, seja qual for o parâmetro. Thread da interface: o bloco vai sair e o id fica livre. */
    void retire() noexcept { retired.store (true); }
    bool wasHeard() const noexcept { return heard.load(); }   // já tocou na cadeia
    /** Termina a cauda num fade. Qualquer thread. */
    void endTail (float seconds) noexcept { tailFade.store (seconds); }
    bool isTailEnding() const noexcept    { return tailFade.load() > 0.0f; }
    bool isTailDone() const noexcept      { return tailDone.load(); }

    // Arquivo do bloco (amp: .nam; gabinete e reverb IR: .wav/.aiff). Thread da interface.
    virtual bool acceptsFile() const { return false; }
    /** Recebe a carga estimada do arquivo (como getFileLoad) antes de ele entrar; false = não carregar. */
    using AcceptLoad = std::function<bool (float fileLoad)>;
    virtual juce::String loadFile (const juce::File&, const AcceptLoad& = {}) { return {}; }   // vazio = ok, senão mensagem de erro
    virtual void clearFile() {}
    /** Carga estimada do arquivo carregado, em fração do prazo do callback (ADR-008 §1); 0 sem arquivo. */
    virtual float getFileLoad() const { return 0.0f; }
    virtual void releaseRetired() {}                                    // chamado pelo timer (NamAmp)

    // Custo medido no callback pelo ChainRunner (ADR-008 §1), em fração do prazo. Qualquer thread.
    float getMeanLoad() const noexcept   { return meanLoad.load (std::memory_order_relaxed); }    // < 0 = ainda não medido
    float getExcessLoad() const noexcept { return excessLoad.load (std::memory_order_relaxed); }  // pico - média
    /** Esquece o medido (arquivo ou configuração de áudio novos). Só atomics: pode ser chamado da thread de áudio. */
    void restartLoad() noexcept
    {
        meanLoad.store (-1.0f);
        excessLoad.store (0.0f);
        loadRestart.store (true);
    }

    const juce::String id;   // "delay1"; não usar na thread de áudio

private:
    friend class ChainRunner;
    friend struct TimbrexProcessorTestAccess;   // Tests/: custos controlados

    /** Janela de medição; só a thread de áudio mexe. */
    struct LoadWindow
    {
        juce::int64 busy = 0, longest = 0, second = 0;   // ticks do relógio
        int samples = 0, callback = 0;                   // amostras da janela e do maior callback
    };

    friend class BlockParam;
    std::atomic<bool> retired { false };
    std::atomic<bool> heard { false };   // já tocou na cadeia (o áudio escreve)
    std::vector<BlockParam*> params;   // só os construtores escrevem; antes de `bypass`
    BlockParam bypass;
    juce::SmoothedValue<float> wet;   // 0 = desligado, 1 = ligado; rampa de 10 ms

    bool easeIn = false;              // entrou num fade de troca: a entrada sobe em rampa durante o silêncio (só a thread de áudio)

    std::shared_ptr<InputHistory> history;   // o mesmo no bloco de antes e no que entrou no lugar dele
    std::shared_ptr<InputHistory> heardFrom; // de onde ele ouve o passado: o próprio, ou o do original (caminho novo). A interface escreve antes de publicar
    bool prefilled = false;                  // ouviu o passado até `heardUpTo`: recebe o som inteiro e entra pela saída
    juce::uint64 heardUpTo = 0;
    Block* replaces = nullptr;               // nos 10 ms da troca, o bloco de antes, que está logo depois como cauda (só a thread de áudio)
    void hear (juce::dsp::AudioBlock<float> scratch, juce::uint64 end, const BlockContext&, juce::SmoothedValue<float>* ease = nullptr) noexcept;

    /** A cauda, só na thread de áudio: `feed` é quanto da entrada ainda chega ao bloco, `gain` o fade do fim. */
    struct TailState
    {
        juce::SmoothedValue<float> feed, gain;
        float fade = 0.0f;                  // duração do fade em andamento, em segundos; 0 = nenhum
        juce::int64 age = 0, quiet = 0;     // amostras desde o começo e em silêncio
        bool played = false;                // cena: já tocou neste pedaço, junto com quem entrou
        float level = 1.0f;                 // cauda de preset: compensa a mudança do volume de saída
    };
    TailState tail;
    std::atomic<float> tailFade { 0.0f };
    std::atomic<bool> tailDone { false };
    LoadWindow window;
    std::atomic<float> meanLoad { -1.0f }, excessLoad { 0.0f };
    std::atomic<bool> loadRestart { false };

    JUCE_DECLARE_NON_COPYABLE (Block)
};

inline void BlockParam::attach (const ParamSource& s)
{
    source.store (s.value);
    if (s.value != nullptr)
        value.store (s.value->load());
    s.owner.params.push_back (this);
}
