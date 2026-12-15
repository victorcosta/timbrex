#include "Drive.h"

namespace
{
    // Fuzz: shaper assimétrico (bias fixo) com ganho extra; o DC que sobra sai no DC blocker.
    constexpr float fuzzBias = 0.3f;
    constexpr float fuzzGain = 4.0f;
}

void Drive::prepare (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
    maxBlock = (int) spec.maximumBlockSize;
    numChannels = juce::jmin ((int) spec.numChannels, maxChannels);

    // IIR half-band: pouca latência, adequada para guitarra. Latência inteira para o host.
    oversampling = std::make_unique<juce::dsp::Oversampling<float>> (
        (size_t) numChannels, (size_t) 2,
        juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
    oversampling->initProcessing ((size_t) maxBlock);
    latency.store ((int) std::lround (oversampling->getLatencyInSamples()));

    preGain.reset (sampleRate, 0.02);
    outGain.reset (sampleRate, 0.02);
    toneHz.reset (sampleRate, 0.02);
    modeBlend.reset (sampleRate, 0.01);
    dcCoeff = 1.0f - juce::MathConstants<float>::twoPi * 20.0f / (float) sampleRate;
    lastToneHz = -1.0f;
    reset();
}

void Drive::reset() noexcept
{
    if (oversampling != nullptr)
        oversampling->reset();
    toneState.fill (0.0f);
    dcX.fill (0.0f);
    dcY.fill (0.0f);
    previousMode = currentMode;
    modeBlend.setCurrentAndTargetValue (1.0f);
}

void Drive::setMode (Mode newMode) noexcept
{
    if (newMode == currentMode)
        return;
    previousMode = currentMode;
    currentMode = newMode;
    modeBlend.setCurrentAndTargetValue (0.0f);
    modeBlend.setTargetValue (1.0f);
}

void Drive::setDriveDb (float db) noexcept
{
    preGain.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (0.0f, 40.0f, db)));
}

void Drive::setToneHz (float hz) noexcept
{
    toneHz.setTargetValue (juce::jlimit (500.0f, 12000.0f, hz));
}

void Drive::setLevelDb (float db) noexcept
{
    outGain.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (-24.0f, 12.0f, db)));
}

float Drive::shape (Mode m, float x) noexcept
{
    switch (m)
    {
        case Mode::boost:     return x / std::sqrt (1.0f + x * x);   // saturação suave e gradual
        case Mode::overdrive: return std::tanh (x);
        case Mode::fuzz:      return std::tanh (fuzzGain * (x + fuzzBias)) - std::tanh (fuzzGain * fuzzBias);
    }
    return x;
}

void Drive::updateToneCoefficient (float hz) noexcept
{
    // TPT one-pole: G = g / (1 + g), g = tan (pi fc / fs)
    // Limite em 0,45 fs: tan() estoura perto de Nyquist (taxas baixas com tone em 12 kHz).
    const float g = std::tan (juce::MathConstants<float>::pi * juce::jmin (hz, 0.45f * (float) sampleRate) / (float) sampleRate);
    toneG = g / (1.0f + g);
    lastToneHz = hz;
}

void Drive::process (juce::dsp::ProcessContextReplacing<float>& context) noexcept
{
    auto& block = context.getOutputBlock();
    // A cadeia sempre prepara 2 canais (ADR-004); canal além dos preparados não é processado.
    jassert ((int) block.getNumChannels() <= numChannels);
    const int channels = juce::jmin ((int) block.getNumChannels(), numChannels);
    const int total = (int) block.getNumSamples();

    for (int pos = 0; pos < total; pos += maxBlock)
    {
        const int n = juce::jmin (maxBlock, total - pos);
        auto sub = block.getSubBlock ((size_t) pos, (size_t) n).getSubsetChannelBlock (0, (size_t) channels);

        for (int i = 0; i < n; ++i)
        {
            const float g = preGain.getNextValue();
            for (int ch = 0; ch < channels; ++ch)
                sub.getChannelPointer ((size_t) ch)[i] *= g;
        }

        auto up = oversampling->processSamplesUp (sub);
        const int n4 = n * oversamplingFactor;

        const float w0 = modeBlend.getCurrentValue();
        const float w1 = modeBlend.skip (n);
        const bool crossfading = w0 < 1.0f || w1 < 1.0f;
        for (int ch = 0; ch < channels; ++ch)
        {
            auto* d = up.getChannelPointer ((size_t) ch);
            if (crossfading)
                for (int i = 0; i < n4; ++i)
                {
                    const float w = w0 + (w1 - w0) * (float) i / (float) n4;
                    d[i] = shape (previousMode, d[i]) * (1.0f - w) + shape (currentMode, d[i]) * w;
                }
            else
                for (int i = 0; i < n4; ++i)
                    d[i] = shape (currentMode, d[i]);
        }

        oversampling->processSamplesDown (sub);

        for (int i = 0; i < n; ++i)
        {
            const float hz = toneHz.getNextValue();
            if (! juce::exactlyEqual (hz, lastToneHz))
                updateToneCoefficient (hz);
            const float out = outGain.getNextValue();

            for (int ch = 0; ch < channels; ++ch)
            {
                auto& s = sub.getChannelPointer ((size_t) ch)[i];
                const auto c = (size_t) ch;

                const float y = s - dcX[c] + dcCoeff * dcY[c];     // DC blocker (~20 Hz)
                dcX[c] = s;
                dcY[c] = y;

                const float v = (y - toneState[c]) * toneG;        // tone: passa-baixas de 1 polo
                const float lp = v + toneState[c];
                toneState[c] = lp + v;

                s = lp * out;
            }
        }
    }
}
