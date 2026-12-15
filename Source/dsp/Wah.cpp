#include "Wah.h"

void Wah::prepare (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
    preparedChannels = (int) spec.numChannels;
    filter.prepare (spec);
    filter.setType (juce::dsp::StateVariableTPTFilterType::bandpass);

    pedalSm.reset (sampleRate, 0.02);
    sensitivitySm.reset (sampleRate, 0.03);
    resonanceSm.reset (sampleRate, 0.03);
    setPedalPosition (pedal);
    setSensitivity (sensitivity);
    setResonance (resonance);
    for (auto* s : { &pedalSm, &sensitivitySm, &resonanceSm })
        s->setCurrentAndTargetValue (s->getTargetValue());

    attackCoef = std::exp (-1.0f / (0.003f * (float) sampleRate));
    positionCoef = std::exp (-1.0f / (0.005f * (float) sampleRate));   // alisa a troca de modo e o envelope
    setDecay (decayMs);
    reset();
}

void Wah::reset() noexcept
{
    filter.reset();
    envelope = 0.0f;
    position = mode == Mode::pedal ? pedalSm.getCurrentValue() : 0.0f;
}

void Wah::setPedalPosition (float p) noexcept  { pedal = p;         pedalSm.setTargetValue (juce::jlimit (0.0f, 1.0f, p)); }
void Wah::setSensitivity (float a) noexcept    { sensitivity = a;   sensitivitySm.setTargetValue (juce::jlimit (0.0f, 1.0f, a)); }
void Wah::setResonance (float q) noexcept      { resonance = q;     resonanceSm.setTargetValue (juce::jlimit (1.0f, 12.0f, q)); }

void Wah::setDecay (float ms) noexcept
{
    decayMs = juce::jlimit (20.0f, 1000.0f, ms);
    decayCoef = std::exp (-1.0f / (0.001f * decayMs * (float) sampleRate));
}

float Wah::positionToHz (float p) noexcept
{
    return minHz * std::pow (maxHz / minHz, juce::jlimit (0.0f, 1.0f, p));
}

void Wah::process (juce::dsp::ProcessContextReplacing<float>& context) noexcept
{
    auto& block = context.getOutputBlock();
    if (context.isBypassed)
        return;

    // A cadeia sempre prepara 2 canais (ADR-004); canais além do preparado ficam intocados.
    jassert ((int) block.getNumChannels() <= preparedChannels);
    const int numChannels = juce::jmin ((int) block.getNumChannels(), preparedChannels);
    const int numSamples  = (int) block.getNumSamples();
    const float nyquistLimit = (float) (0.45 * sampleRate);

    for (int i = 0; i < numSamples; ++i)
    {
        const float ped = pedalSm.getNextValue();
        const float sens = sensitivitySm.getNextValue();
        const float q = resonanceSm.getNextValue();

        float target = ped;
        if (mode == Mode::automatic)
        {
            float level = 0.0f;
            for (int ch = 0; ch < numChannels; ++ch)
                level += std::abs (block.getChannelPointer ((size_t) ch)[i]);
            level /= (float) numChannels;

            const float coef = level > envelope ? attackCoef : decayCoef;
            envelope = level + coef * (envelope - level);
            target = juce::jlimit (0.0f, 1.0f, envelope * (1.0f + 7.0f * sens));
        }
        position = target + positionCoef * (position - target);

        if (i % updateInterval == 0)
        {
            filter.setCutoffFrequency (juce::jmin (positionToHz (position), nyquistLimit));
            filter.setResonance (q);
        }

        // O passa-banda do JUCE tem pico de ganho Q; multiplicar por 1/Q dá 0 dB, e 2x dá +6 dB.
        const float gain = 2.0f / q;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto* data = block.getChannelPointer ((size_t) ch);
            data[i] = filter.processSample (ch, data[i]) * gain;
        }
    }
}
