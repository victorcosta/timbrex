#include "Chorus.h"

namespace
{
    constexpr float twoPi = juce::MathConstants<float>::twoPi;
}

void Chorus::prepare (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
    preparedChannels = (int) spec.numChannels;
    line.setMaximumDelayInSamples ((int) std::ceil ((maxDelayMs + maxDepthMs) * 0.001 * sampleRate) + 4);
    line.prepare (spec);

    for (auto* s : { &rateSm, &depthSm, &delaySm, &feedbackSm, &mixSm })
        s->reset (sampleRate, 0.03);

    applyTargets();
    for (auto* s : { &rateSm, &depthSm, &delaySm, &feedbackSm, &mixSm })
        s->setCurrentAndTargetValue (s->getTargetValue());
    reset();
}

void Chorus::reset() noexcept
{
    line.reset();
    phase = 0.0;
    beat.reset();
}

void Chorus::setMode (Mode newMode) noexcept   { mode = newMode; applyTargets(); }
void Chorus::setRate (float hz) noexcept       { rateHz = hz;      applyTargets(); }
void Chorus::setDepth (float ms) noexcept      { depthMs = ms;     applyTargets(); }
void Chorus::setDelay (float ms) noexcept      { delayMs = ms;     applyTargets(); }
void Chorus::setFeedback (float amount) noexcept { feedback = amount; applyTargets(); }
void Chorus::setMix (float newMix) noexcept    { mix = newMix;     applyTargets(); }

void Chorus::applyTargets() noexcept
{
    const bool flanger = mode == Mode::flanger;
    rateSm.setTargetValue (syncedHz > 0.0f ? syncedHz : juce::jlimit (0.05f, 10.0f, rateHz));
    depthSm.setTargetValue (juce::jlimit (0.0f, maxDepthMs, depthMs));
    delaySm.setTargetValue (flanger ? juce::jlimit (0.2f, 10.0f, delayMs) : juce::jlimit (5.0f, maxDelayMs, delayMs));
    feedbackSm.setTargetValue (flanger ? juce::jlimit (-0.9f, 0.9f, feedback) : 0.0f);
    mixSm.setTargetValue (juce::jlimit (0.0f, 1.0f, mix));
}

void Chorus::process (juce::dsp::ProcessContextReplacing<float>& context) noexcept
{
    auto& block = context.getOutputBlock();
    if (context.isBypassed)
        return;

    // A cadeia sempre prepara 2 canais (ADR-004); canais além do preparado ficam intocados.
    jassert ((int) block.getNumChannels() <= preparedChannels);
    const int numChannels = juce::jmin ((int) block.getNumChannels(), preparedChannels);
    const int numSamples  = (int) block.getNumSamples();
    const float msToSamples = (float) (0.001 * sampleRate);
    const float maxSamples = (maxDelayMs + maxDepthMs) * msToSamples;

    beat.begin (phase, (double) rateSm.getCurrentValue() / sampleRate, sampleRate);
    for (int i = 0; i < numSamples; ++i)
    {
        const float rate = rateSm.getNextValue();
        const float depth = depthSm.getNextValue() * msToSamples;
        const float centre = delaySm.getNextValue() * msToSamples;
        const float fb = feedbackSm.getNextValue();
        const float mx = mixSm.getNextValue();

        phase += (double) rate / sampleRate + beat.next();
        phase -= std::floor (phase);

        // Nunca deixa o atraso instantâneo sair de [2, max] amostras.
        const float dep = juce::jmin (depth, centre - 2.0f);

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float lfo = std::sin (twoPi * (float) (phase + 0.25 * ch));
            const float d = juce::jlimit (2.0f, maxSamples, centre + dep * lfo);

            auto* data = block.getChannelPointer ((size_t) ch);
            const float dry = data[i];
            const float wet = line.popSample (ch, d);
            line.pushSample (ch, dry + wet * fb);
            data[i] = dry + (wet - dry) * mx;
        }
    }
}
