#pragma once

#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace nam { class DSP; }

/**
    Bloco de amplificador que roda uma captura .nam (Neural Amp Modeler).

    - loadModel() roda na thread da interface: lê o arquivo, prepara a rede e
      entrega para a thread de áudio por um ponteiro atômico (`pending`).
    - process() roda na thread de áudio: nunca aloca, nunca trava. Pega o `pending` com
      exchange e devolve o modelo antigo em `retired`, que releaseRetiredModels() libera.
      O std::mutex só serializa loadModel/clearModel com prepare (nenhum dos dois é a thread
      de áudio), então o prewarm não deixa mais o áudio passar sem amp.
    - Sem modelo carregado, o sinal passa direto.
    - Se a captura foi treinada numa taxa diferente da do host, o sinal é reamostrado
      (host -> captura -> NAM -> host); getLatencySamples() informa o atraso extra.
    - Com a normalização ligada e metadado de loudness na captura, o volume é levado a
      -18 dB (alvo do plugin oficial do NAM); sem metadado, não ajusta.
*/
class NamAmp
{
public:
    NamAmp();
    ~NamAmp();

    /** Fora da thread de áudio e nunca junto com process() (contrato do host). Adota o pendente. */
    void prepare (double sampleRate, int maxBlockSize);
    void process (float* mono, int numSamples) noexcept;

    /** Thread de áudio: só adota o modelo pendente (ou o clear), sem processar. Para o amp desligado, que não chama
        process(): sem isso a latência e o alinhamento do seco só mudariam ao ligar. */
    void adoptPending() noexcept;

    /** Thread de áudio: zera a FIFO e os reamostradores (sem amostras velhas ao religar). A rede segue. */
    void reset() noexcept;

    /** Liga/desliga a normalização de volume (seguro de qualquer thread). */
    void setNormalizeLoudness (bool shouldNormalize) noexcept { normalize.store (shouldNormalize); }

    /** Atraso (em amostras do host) que a captura ativa introduz; 0 sem reamostragem. */
    int getLatencySamples() const noexcept { return latency.load(); }

    /** Retorna string vazia em caso de sucesso, ou a mensagem de erro. `accept` recebe a carga estimada (getModelLoad)
        antes de a captura entrar; se devolver false, a captura anterior fica. */
    juce::String loadModel (const juce::File& file, const std::function<bool (float)>& accept = {});
    void clearModel();

    bool hasModel() const noexcept { return modelLoaded.load(); }

    /** Carga da captura, com a reamostragem, cronometrada ao carregar (e no prepare), em fração do prazo do callback; 0 sem captura (ADR-008 §1). */
    float getModelLoad() const noexcept { return modelLoaded.load() ? modelLoad.load() : 0.0f; }

    /** Taxa de amostragem em que a captura foi treinada (0 se desconhecida). */
    double getModelSampleRate() const noexcept { return modelSampleRate.load(); }

    /** Chamar periodicamente na thread da interface para liberar modelos antigos. */
    void releaseRetiredModels();

private:
    struct Model;   // rede + reamostradores + buffers, tudo montado fora da thread de áudio
    void adopt (Model* next) noexcept;

    std::mutex configLock;                    // loadModel/clearModel x prepare; a thread de áudio nunca usa
    std::unique_ptr<Model> active;            // só a thread de áudio (e prepare, que não roda junto)
    std::atomic<Model*> pending { nullptr };  // pronto para entrar (dono: quem fizer exchange)
    std::atomic<Model*> retired { nullptr };  // saiu; a interface libera
    std::atomic<bool> clearRequested { false };

    juce::SmoothedValue<float> loudnessGain { 1.0f };   // só a thread de áudio mexe
    std::atomic<bool> normalize { true };
    std::atomic<int> latency { 0 };

    double sampleRate = 48000.0;
    int maxBlock = 512;

    std::atomic<bool> modelLoaded { false };
    std::atomic<double> modelSampleRate { 0.0 };
    std::atomic<float> modelLoad { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NamAmp)
};
