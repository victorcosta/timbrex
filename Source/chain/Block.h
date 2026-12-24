#pragma once

#include <juce_dsp/juce_dsp.h>

#include <atomic>
#include <functional>

/** Dados da sessão que um bloco pode usar no process(). Cresce só quando um bloco precisar (ADR-004 §2). */
struct BlockContext
{
    double hostBpm = 0.0;      // último BPM válido informado pelo host; 0 = nunca informou (standalone)
    bool monoOutput = false;   // a saída do plugin é mono: só o canal 0 é ouvido
    float volume = 1.0f;       // volume de saída em vigor, em ganho linear (as caudas de preset ficam nele)
};

/** Um parâmetro do bloco: lê o do APVTS até freeze(), que fixa o valor daquele instante (caudas, ADR-009 §6). */
class BlockParam
{
public:
    BlockParam (std::atomic<float>* p) noexcept : source (p) {}   // implícito: os blocos recebem o ponteiro do APVTS

    float load() const noexcept { return source.load()->load(); }
    /** Thread da interface; o áudio pode estar lendo. */
    void freeze() noexcept
    {
        if (auto* p = source.load(); p != nullptr && p != &frozen)
            freeze (p->load());
    }
    void freeze (float value) noexcept
    {
        frozen.store (value);
        source.store (&frozen);
    }

private:
    std::atomic<std::atomic<float>*> source;   // nullptr: o tipo não tem esse parâmetro
    std::atomic<float> frozen { 0.0f };

    JUCE_DECLARE_NON_COPYABLE (BlockParam)
};

/**
    Um bloco da cadeia (ADR-004 §2). O processor cria a instância quando ela entra na cadeia pela primeira vez e a guarda
    no pool; a cadeia só aponta para ela. Só um delay ou reverb que saiu e virou cauda é apagado antes do fim da sessão.

    - Parâmetros: o bloco lê os seus por `std::atomic<float>*` pegos do APVTS na criação
      (ids "<instância>.<parâmetro>", ex.: "delay1.time").
    - Ligar/desligar: o ChainRunner cuida do parâmetro "<instância>.bypass" com a rampa `wet`
      (10 ms); o bloco não precisa tratar bypass.
    - Mono (isMono): o runner entrega só o canal 0, com a média de L e R, e copia o resultado para o canal 1.
*/
class Block
{
public:
    Block (juce::String instanceId, std::atomic<float>* bypassParam)
        : id (std::move (instanceId)), bypass (bypassParam) {}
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

    /** Guarda o som que entra e o devolve depois (delays, reverbs, Pitch, Harmonizer e Octaver): no fade de troca a entrada também sobe e desce, senão o degrau da
        troca, escondido na saída, voltaria no eco (TBX-729). */
    virtual bool keepsSound() const noexcept { return false; }

    // Cauda (ADR-009 §6): delays e reverbs seguem soando depois de sair da cadeia.
    /** Maior silêncio possível no meio da cauda, em segundos; 0 = o bloco não tem cauda (ou o Mix está em 0). */
    virtual double getTailGap() const noexcept { return 0.0; }
    bool isOn() const noexcept { return bypass.load() < 0.5f; }
    /** Fixa os parâmetros: o id fica livre para outro bloco. Thread da interface, antes de publicar a cadeia em que ele é cauda. */
    virtual void freeze() noexcept { bypass.freeze(); }
    /** Desligado daqui em diante, seja qual for o parâmetro. Thread da interface: o bloco vai sair e o id fica livre. */
    void retire() noexcept { bypass.freeze (1.0f); }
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

    BlockParam bypass;
    juce::SmoothedValue<float> wet;   // 0 = desligado, 1 = ligado; rampa de 10 ms

    bool easeIn = false;              // entrou num fade de troca: a entrada sobe em rampa durante o silêncio (só a thread de áudio)

    /** A cauda, só na thread de áudio: `feed` é quanto da entrada ainda chega ao bloco, `gain` o fade do fim. */
    struct TailState
    {
        juce::SmoothedValue<float> feed, gain;
        float fade = 0.0f;                  // duração do fade em andamento, em segundos; 0 = nenhum
        juce::int64 age = 0, quiet = 0;     // amostras desde o começo e em silêncio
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
