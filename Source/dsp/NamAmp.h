#pragma once

#include <juce_core/juce_core.h>

#include <atomic>
#include <memory>
#include <vector>

namespace nam { class DSP; }

/**
    Bloco de amplificador que roda uma captura .nam (Neural Amp Modeler).

    - loadModel() roda na thread da interface: lê o arquivo, prepara a rede e
      entrega para a thread de áudio sem bloquear.
    - process() roda na thread de áudio e nunca aloca memória.
    - Sem modelo carregado, o sinal passa direto.
*/
class NamAmp
{
public:
    NamAmp();
    ~NamAmp();

    void prepare (double sampleRate, int maxBlockSize);
    void process (float* mono, int numSamples) noexcept;

    /** Retorna string vazia em caso de sucesso, ou a mensagem de erro. */
    juce::String loadModel (const juce::File& file);
    void clearModel();

    bool hasModel() const noexcept { return modelLoaded.load(); }

    /** Taxa de amostragem em que a captura foi treinada (0 se desconhecida). */
    double getModelSampleRate() const noexcept { return modelSampleRate.load(); }

    /** Chamar periodicamente na thread da interface para liberar modelos antigos. */
    void releaseRetiredModels();

private:
    void swapIn (std::unique_ptr<nam::DSP> newModel);

    juce::SpinLock swapLock;
    std::unique_ptr<nam::DSP> active;    // usado pela thread de áudio
    std::unique_ptr<nam::DSP> pending;   // pronto para entrar
    std::unique_ptr<nam::DSP> retired;   // saiu, será liberado fora da thread de áudio
    std::atomic<bool> clearRequested { false };

    std::vector<float> outBuffer;
    double sampleRate = 48000.0;
    int maxBlock = 512;

    std::atomic<bool> modelLoaded { false };
    std::atomic<double> modelSampleRate { 0.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NamAmp)
};
