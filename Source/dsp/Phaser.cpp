#include "Phaser.h"

void Phaser::prepare (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
    preparedChannels = juce::jmin ((int) spec.numChannels, 2);   // estado só para 2 canais
    stageFadeSm.reset (sampleRate, 0.015);
    for (auto* s : { &rateSm, &depthSm, &feedbackSm, &mixSm })
        s->reset (sampleRate, 0.03);
    centreSm.reset (sampleRate, 0.03);

    setRate (rateHz);
    setDepth (depth);
    setCentre (centreHz);
    setFeedback (feedback);
    setMix (mix);
    for (auto* s : { &rateSm, &depthSm, &feedbackSm, &mixSm })
        s->setCurrentAndTargetValue (s->getTargetValue());
    centreSm.setCurrentAndTargetValue (centreSm.getTargetValue());
    reset();
}

void Phaser::reset() noexcept
{
    for (auto& s : state)
        s.fill (0.0f);
    lastWet.fill (0.0f);
    phase = 0.0;
    beat.reset();
    fromStages = stages;
    stageFadeSm.setCurrentAndTargetValue (1.0f);
}

void Phaser::setRate (float hz) noexcept        { rateHz = hz;      rateSm.setTargetValue (syncedHz > 0.0f ? syncedHz : juce::jlimit (0.05f, 10.0f, hz)); }
void Phaser::setDepth (float amount) noexcept   { depth = amount;   depthSm.setTargetValue (juce::jlimit (0.0f, 1.0f, amount)); }
void Phaser::setCentre (float hz) noexcept      { centreHz = hz;    centreSm.setTargetValue (juce::jlimit (100.0f, 4000.0f, hz)); }
void Phaser::setFeedback (float amount) noexcept { feedback = amount; feedbackSm.setTargetValue (juce::jlimit (-0.9f, 0.9f, amount)); }
void Phaser::setMix (float newMix) noexcept     { mix = newMix;     mixSm.setTargetValue (juce::jlimit (0.0f, 1.0f, newMix)); }

void Phaser::setStages (int n) noexcept
{
    n = juce::jlimit (2, maxStages, n & ~1);
    if (n == stages)
        return;

    // Estágios que entram partem do zero, para não soltar estado velho; durante o
    // crossfade rodam os dois números de estágios e a saída passa de um para o outro.
    const int running = stageFadeSm.isSmoothing() ? juce::jmax (stages, fromStages) : stages;
    if (n > running)
        for (auto& s : state)
            std::fill (s.begin() + running, s.begin() + n, 0.0f);
    fromStages = stages;
    stages = n;
    stageFadeSm.setCurrentAndTargetValue (0.0f);
    stageFadeSm.setTargetValue (1.0f);
}

void Phaser::process (juce::dsp::ProcessContextReplacing<float>& context) noexcept
{
    auto& block = context.getOutputBlock();
    if (context.isBypassed)
        return;

    // A cadeia sempre prepara 2 canais (ADR-004); canais além do preparado ficam intocados.
    jassert ((int) block.getNumChannels() <= preparedChannels);
    const int numChannels = juce::jmin ((int) block.getNumChannels(), preparedChannels);
    const int numSamples  = (int) block.getNumSamples();
    const float nyquistLimit = (float) (0.45 * sampleRate);
    std::array<float, 2> coef { 0.0f, 0.0f };

    beat.begin (phase, (double) rateSm.getCurrentValue() / sampleRate, sampleRate);
    for (int i = 0; i < numSamples; ++i)
    {
        const float rate = rateSm.getNextValue();
        const float dep = depthSm.getNextValue();
        const float centre = centreSm.getNextValue();
        const float fb = feedbackSm.getNextValue();
        const float mx = mixSm.getNextValue();
        const bool fading = stageFadeSm.isSmoothing();
        const float xf = stageFadeSm.getNextValue();
        const int n = stages, top = fading ? juce::jmax (stages, fromStages) : stages;

        phase += (double) rate / sampleRate + beat.next();
        phase -= std::floor (phase);

        if (i % updateInterval == 0)
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const float lfo = std::sin (juce::MathConstants<float>::twoPi * (float) (phase + 0.25 * ch));
                const float f = juce::jlimit (20.0f, nyquistLimit, centre * std::exp2 (2.0f * dep * lfo));
                const float t = std::tan (juce::MathConstants<float>::pi * f / (float) sampleRate);
                coef[(size_t) ch] = (t - 1.0f) / (t + 1.0f);
            }

        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto* data = block.getChannelPointer ((size_t) ch);
            auto& st = state[(size_t) ch];
            const float a = coef[(size_t) ch];
            const float dry = data[i];

            float v = dry + fb * lastWet[(size_t) ch];
            float tapTo = v, tapFrom = v;
            for (int s = 0; s < top; ++s)
            {
                const float y = a * v + st[(size_t) s];
                st[(size_t) s] = v - a * y;
                v = y;
                if (s + 1 == n) tapTo = v;
                if (s + 1 == fromStages) tapFrom = v;
            }
            const float wet = fading ? tapFrom + (tapTo - tapFrom) * xf : tapTo;
            lastWet[(size_t) ch] = wet;
            data[i] = dry + (wet - dry) * mx;
        }
    }
}
