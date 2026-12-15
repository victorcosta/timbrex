#pragma once

#include <juce_dsp/juce_dsp.h>

/** Delay digital estéreo simples, com feedback e mix. */
class Delay
{
public:
    void prepare (const juce::dsp::ProcessSpec& spec);
    void reset();

    void setParameters (float timeMs, float feedback, float mix) noexcept;
    void process (const juce::dsp::AudioBlock<float>& block) noexcept;

private:
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> line { 1 };
    juce::SmoothedValue<float> delaySamples, feedbackSmoothed, mixSmoothed;
    double sampleRate = 48000.0;

    static constexpr float maxDelaySeconds = 2.0f;
};
