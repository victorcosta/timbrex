#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include "dsp/Delay.h"
#include "dsp/NamAmp.h"

namespace ParamIDs
{
    inline constexpr auto inputGain     = "inputGain";
    inline constexpr auto gateThreshold = "gateThreshold";
    inline constexpr auto ampBypass     = "ampBypass";
    inline constexpr auto cabBypass     = "cabBypass";
    inline constexpr auto delayTime     = "delayTime";
    inline constexpr auto delayFeedback = "delayFeedback";
    inline constexpr auto delayMix      = "delayMix";
    inline constexpr auto reverbSize    = "reverbSize";
    inline constexpr auto reverbDamping = "reverbDamping";
    inline constexpr auto reverbMix     = "reverbMix";
    inline constexpr auto outputGain    = "outputGain";
}

/**
    Cadeia de sinal (versão MVP, ordem fixa):

    entrada -> ganho -> noise gate -> amp (.nam) -> gabinete (IR)
            -> [mono para estéreo] -> delay -> reverb -> volume de saída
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

    // --- Arquivos (chamar na thread da interface) ---------------------------
    juce::String loadNamFile (const juce::File& file);
    juce::String loadIrFile (const juce::File& file);
    void clearNam();
    void clearIr();

    juce::File getNamFile() const { return namFile; }
    juce::File getIrFile() const  { return irFile; }
    double getNamModelSampleRate() const { return amp.getModelSampleRate(); }
    double getCurrentSampleRate() const { return currentSampleRate.load(); }

    // --- Medidores (lidos pela interface) ----------------------------------
    float getInputPeak() noexcept  { return inputPeak.exchange (0.0f); }
    float getOutputPeak() noexcept { return outputPeak.exchange (0.0f); }

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void timerCallback() override;

    NamAmp amp;
    juce::dsp::NoiseGate<float> gate;
    juce::dsp::Convolution cab;
    Delay delay;
    juce::dsp::Reverb reverb;
    juce::dsp::Gain<float> inGain, outGain;

    std::atomic<bool> irLoaded { false };
    juce::File namFile, irFile;

    std::atomic<double> currentSampleRate { 0.0 };
    std::atomic<float> inputPeak { 0.0f }, outputPeak { 0.0f };

    // Ponteiros para os parâmetros (leitura rápida na thread de áudio)
    std::atomic<float>* pInputGain = nullptr;
    std::atomic<float>* pGateThreshold = nullptr;
    std::atomic<float>* pAmpBypass = nullptr;
    std::atomic<float>* pCabBypass = nullptr;
    std::atomic<float>* pDelayTime = nullptr;
    std::atomic<float>* pDelayFeedback = nullptr;
    std::atomic<float>* pDelayMix = nullptr;
    std::atomic<float>* pReverbSize = nullptr;
    std::atomic<float>* pReverbDamping = nullptr;
    std::atomic<float>* pReverbMix = nullptr;
    std::atomic<float>* pOutputGain = nullptr;

    JUCE_DECLARE_WEAK_REFERENCEABLE (TimbrexProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TimbrexProcessor)
};
