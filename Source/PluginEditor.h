#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"

/** Botão giratório com nome embaixo, ligado a um parâmetro. */
class Knob final : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState& state, const juce::String& paramId, const juce::String& labelText);
    void resized() override;

private:
    juce::Slider slider;
    juce::Label label;
    juce::AudioProcessorValueTreeState::SliderAttachment attachment;
};

/** Medidor de pico simples. */
class PeakMeter final : public juce::Component
{
public:
    void setLevel (float newPeak);
    void paint (juce::Graphics&) override;

private:
    float level = 0.0f;
};

class TimbrexEditor final : public juce::AudioProcessorEditor,
                              private juce::Timer
{
public:
    explicit TimbrexEditor (TimbrexProcessor&);
    ~TimbrexEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void chooseNam();
    void chooseIr();
    void refreshFileLabels();
    void showStatus (const juce::String& text, bool isError);

    TimbrexProcessor& processor;

    juce::TextButton loadNamButton { "Carregar captura .nam" };
    juce::TextButton loadIrButton  { "Carregar IR de gabinete" };
    juce::TextButton clearNamButton { "x" }, clearIrButton { "x" };
    juce::Label namLabel, irLabel, statusLabel;

    juce::ToggleButton ampBypass { "Desligar amp" }, cabBypass { "Desligar gabinete" };
    juce::AudioProcessorValueTreeState::ButtonAttachment ampBypassAtt, cabBypassAtt;

    Knob inputGain, gate, delayTime, delayFeedback, delayMix, reverbSize, reverbDamping, reverbMix, outputGain;
    PeakMeter inMeter, outMeter;

    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TimbrexEditor)
};
