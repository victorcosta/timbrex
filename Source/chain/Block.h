#pragma once

#include <juce_dsp/juce_dsp.h>

#include <atomic>

/** Dados da sessão que um bloco pode usar no process(). Cresce só quando um bloco precisar (ADR-004 §2). */
struct BlockContext
{
    double bpm = 120.0;   // andamento do host; nenhum bloco lê hoje, o tempo global (TBX-506) volta a usar
};

/**
    Um bloco da cadeia (ADR-004 §2). Todas as instâncias vivem num pool criado pelo processor e
    nunca são apagadas durante a sessão; a cadeia só aponta para elas.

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
    virtual juce::String loadFile (const juce::File&) { return {}; }   // vazio = ok, senão mensagem de erro
    virtual void clearFile() {}
    virtual void releaseRetired() {}                                    // chamado pelo timer (NamAmp)

    const juce::String id;   // "delay1"; não usar na thread de áudio

private:
    friend class ChainRunner;
    std::atomic<float>* bypass;
    juce::SmoothedValue<float> wet;   // 0 = desligado, 1 = ligado; rampa de 10 ms

    JUCE_DECLARE_NON_COPYABLE (Block)
};
