#include "Tremolo.h"

void Tremolo::prepare (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
    rateSm.reset (sampleRate, 0.05);
    depthSm.reset (sampleRate, 0.03);
    setRate (rateHz);
    setDepth (depth);
    rateSm.setCurrentAndTargetValue (rateSm.getTargetValue());
    depthSm.setCurrentAndTargetValue (depthSm.getTargetValue());
    gainCoef = std::exp (-1.0f / (0.0015f * (float) sampleRate));   // 1,5 ms: arredonda cantos e troca de onda
    reset();
}

void Tremolo::reset() noexcept
{
    phase = 0.0;
    beat.reset();
    gainState = 1.0f;
}

void Tremolo::setRate (float hz) noexcept      { rateHz = hz;    rateSm.setTargetValue (syncedHz > 0.0f ? syncedHz : juce::jlimit (0.1f, 20.0f, hz)); }
void Tremolo::setDepth (float amount) noexcept { depth = amount; depthSm.setTargetValue (juce::jlimit (0.0f, 1.0f, amount)); }

float Tremolo::beatsPerCycle (Division d) noexcept
{
    switch (d)
    {
        case Division::whole:         return 4.0f;
        case Division::half:          return 2.0f;
        case Division::quarter:       return 1.0f;
        case Division::dottedEighth:  return 0.75f;
        case Division::eighth:        return 0.5f;
        case Division::tripletEighth: return 1.0f / 3.0f;
        case Division::sixteenth:     return 0.25f;
    }
    return 1.0f;
}

void Tremolo::process (juce::dsp::ProcessContextReplacing<float>& context, double bpm) noexcept
{
    auto& block = context.getOutputBlock();
    if (context.isBypassed)
        return;

    if (sync)
    {
        const double safeBpm = std::isfinite (bpm) ? juce::jlimit (20.0, 400.0, bpm) : 120.0;
        rateSm.setTargetValue ((float) (safeBpm / 60.0 / beatsPerCycle (division)));
    }
    else
    {
        rateSm.setTargetValue (syncedHz > 0.0f ? syncedHz : juce::jlimit (0.1f, 20.0f, rateHz));
    }

    const int numChannels = (int) block.getNumChannels();
    const int numSamples  = (int) block.getNumSamples();

    beat.begin (phase, (double) rateSm.getCurrentValue() / sampleRate, sampleRate);
    for (int i = 0; i < numSamples; ++i)
    {
        phase += (double) rateSm.getNextValue() / sampleRate + beat.next();
        phase -= std::floor (phase);

        const float p = (float) phase;
        const float u = wave == Wave::sine ? 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * p)
                                           : (p < 0.5f ? 2.0f * p : 2.0f - 2.0f * p);
        const float target = 1.0f - depthSm.getNextValue() * u;
        gainState = target + gainCoef * (gainState - target);

        for (int ch = 0; ch < numChannels; ++ch)
            block.getChannelPointer ((size_t) ch)[i] *= gainState;
    }
}
