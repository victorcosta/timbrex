#pragma once

#include <juce_dsp/juce_dsp.h>

#include <atomic>
#include <functional>

/** Dados da sessão que um bloco pode usar no process(). Cresce só quando um bloco precisar (ADR-004 §2). */
struct BlockContext
{
    double hostBpm = 0.0;      // último BPM válido informado pelo host; 0 = nunca informou (standalone)
    bool monoOutput = false;   // a saída do plugin é mono: só o canal 0 é ouvido
};

/**
    Um bloco da cadeia (ADR-004 §2). O processor cria a instância quando ela entra na cadeia pela primeira vez, guarda
    no pool e nunca a apaga durante a sessão; a cadeia só aponta para ela.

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

    std::atomic<float>* bypass;
    juce::SmoothedValue<float> wet;   // 0 = desligado, 1 = ligado; rampa de 10 ms
    LoadWindow window;
    std::atomic<float> meanLoad { -1.0f }, excessLoad { 0.0f };
    std::atomic<bool> loadRestart { false };

    JUCE_DECLARE_NON_COPYABLE (Block)
};
