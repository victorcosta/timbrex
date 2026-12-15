#include "Delay.h"

void Delay::prepare (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
    line.setMaximumDelayInSamples ((int) (maxDelaySeconds * sampleRate) + 1);
    line.prepare (spec);

    delaySamples.reset (sampleRate, 0.05);
    feedbackSmoothed.reset (sampleRate, 0.02);
    mixSmoothed.reset (sampleRate, 0.02);
    reset();
}

void Delay::reset()
{
    line.reset();
}

void Delay::setParameters (float timeMs, float feedback, float mix) noexcept
{
    const auto maxSamples = (float) (maxDelaySeconds * sampleRate) - 1.0f;
    delaySamples.setTargetValue (juce::jlimit (1.0f, maxSamples, timeMs * 0.001f * (float) sampleRate));
    feedbackSmoothed.setTargetValue (juce::jlimit (0.0f, 0.95f, feedback));
    mixSmoothed.setTargetValue (juce::jlimit (0.0f, 1.0f, mix));
}

void Delay::process (const juce::dsp::AudioBlock<float>& buffer) noexcept
{
    const int numChannels = (int) buffer.getNumChannels();
    const int numSamples  = (int) buffer.getNumSamples();

    // Sem mix e sem rabo de delay tocando: economiza CPU.
    if (! mixSmoothed.isSmoothing() && mixSmoothed.getTargetValue() <= 0.0f)
    {
        // Continua alimentando a linha para não "estalar" ao ligar.
        for (int i = 0; i < numSamples; ++i)
            for (int ch = 0; ch < numChannels; ++ch)
                line.pushSample (ch, buffer.getSample (ch, i));
        return;
    }

    for (int i = 0; i < numSamples; ++i)
    {
        const float d   = delaySamples.getNextValue();
        const float fb  = feedbackSmoothed.getNextValue();
        const float mix = mixSmoothed.getNextValue();

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float dry = buffer.getSample (ch, i);
            const float wet = line.popSample (ch, d);
            line.pushSample (ch, dry + wet * fb);
            buffer.setSample (ch, i, dry + wet * mix);
        }
    }
}
