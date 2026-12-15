#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include <array>

#include "chain/Chain.h"
#include "chain/ChainModel.h"
#include "dsp/Tuner.h"

#include <mutex>
#include <vector>

/** Parâmetros globais, fora da cadeia. Os dos blocos são "<instância>.<parâmetro>" (ADR-004 §1), ex.: "delay1.time". */
namespace ParamIDs
{
    inline constexpr auto inputGain  = "inputGain";
    inline constexpr auto outputGain = "outputGain";
    inline constexpr auto tunerMute  = "tunerMute";   // silenciar a saída com o afinador aberto
}

/**
    entrada -> ganho -> [mono para estéreo] -> cadeia de blocos (ChainRunner) -> volume de saída

    Os blocos vêm de um pool fixo (todas as instâncias de blockTypes(), criadas no construtor);
    a cadeia padrão é gate1, amp1, cab1, delay1, reverb1 (ADR-004).
*/
class TimbrexProcessor final : public juce::AudioProcessor,
                                 private juce::Timer
{
public:
    TimbrexProcessor();
    ~TimbrexProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // --- Cadeia (thread da interface; o host pode chamar o estado de outra thread) ---------
    juce::StringArray getChain() const;
    /** Acrescenta a instância livre de menor número do tipo ("delay") em `index` (-1 = no fim),
        com os parâmetros no padrão. Devolve o id ("delay2"), ou vazio se o tipo não existe ou não há vaga. */
    juce::String addBlock (const juce::String& typeId, int index = -1);
    /** Tira da cadeia e limpa o arquivo do bloco. */
    bool removeBlock (const juce::String& instanceId);
    bool moveBlock (const juce::String& instanceId, int newIndex);
    /** Liga/desliga pelo parâmetro "<id>.bypass" (rampa de 10 ms, automatizável). */
    void setBlockEnabled (const juce::String& instanceId, bool enabled);

    // --- Arquivos dos blocos (amp: .nam; gabinete: IR) -------------------------------------
    juce::String loadBlockFile (const juce::String& instanceId, const juce::File& file);   // vazio = ok
    void clearBlockFile (const juce::String& instanceId);
    juce::File getBlockFile (const juce::String& instanceId) const;

    double getCurrentSampleRate() const { return currentSampleRate.load(); }

    // --- Medidores (lidos pela interface) ----------------------------------
    float getInputPeak() noexcept  { return inputPeak.exchange (0.0f); }
    float getOutputPeak() noexcept { return outputPeak.exchange (0.0f); }

    // --- Afinador (a tela vem depois do M3; hoje o editor provisório só mostra a leitura) ---
    Tuner& getTuner() noexcept { return tuner; }

    // --- Estado para a barra de status -------------------------------------
    int getBlockSize() const noexcept { return blockSize.load(); }
    /** Carga de CPU do processBlock (0..1), média móvel de ~1 s. */
    float getCpuLoad() const noexcept { return cpuLoad.load(); }

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void timerCallback() override;

    Block* findBlock (const juce::String& instanceId) const;
    void publishChain();   // com chainMutex
    void applyFilesFromState (const juce::XmlElement& state);
    /** Tira o arquivo do estado já e do bloco só depois que a cadeia publicada agora foi adotada (sem estalo). */
    void clearBlockFileAfterSwap (const juce::String& instanceId);
    /** Limpa o arquivo dos blocos pendentes: só os de `onlyId` (vazio = todos); `onlyAdopted`: só os cuja cadeia já foi adotada. */
    void flushPendingClears (const juce::String& onlyId, bool onlyAdopted);
    int chainLatency() const;

    std::vector<std::unique_ptr<Block>> pool;   // todas as instâncias; vivem até o fim
    ChainModel model;
    ChainRunner runner;
    mutable std::recursive_mutex chainMutex;    // model, runner (lado da interface) e apvts.state; nunca no áudio. Recursiva: o host pode reentrar ao ser avisado de parâmetro
    juce::AudioBuffer<float> scratch;           // seco para as rampas da cadeia

    struct PendingClear { juce::String id; uint64_t generation; };
    std::vector<PendingClear> pendingClears;    // com chainMutex

    Tuner tuner;
    juce::AudioProcessLoadMeasurer loadMeasurer;
    juce::dsp::Gain<float> inGain, outGain;

    std::atomic<double> currentSampleRate { 0.0 };
    std::atomic<int> blockSize { 0 };
    std::atomic<float> cpuLoad { 0.0f };
    std::atomic<bool> resetCpu { false };  // prepareToPlay pede, o timer zera o histórico (só ele mexe nele)
    std::array<float, 10> cpuHistory {};   // uma leitura a cada 100 ms (timer): 10 = 1 s
    size_t cpuHistoryPos = 0;
    std::atomic<float> inputPeak { 0.0f }, outputPeak { 0.0f };

    // Ponteiros para os parâmetros globais (leitura rápida na thread de áudio)
    std::atomic<float>* pInputGain = nullptr;
    std::atomic<float>* pOutputGain = nullptr;
    std::atomic<float>* pTunerMute = nullptr;

    friend struct TimbrexProcessorTestAccess;   // Tests/TestMain.cpp

    JUCE_DECLARE_WEAK_REFERENCEABLE (TimbrexProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TimbrexProcessor)
};
