#include "Compressor.h"

namespace
{
    constexpr float detectorReleaseMs = 15.0f;
    constexpr float dbPerLog2 = 6.0205999f;   // 20 * log10 (2)
}

float Compressor::timeToCoeff (float ms) const noexcept
{
    return std::exp (-1.0f / (ms * 0.001f * (float) sampleRate));
}

void Compressor::prepare (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
    thresholdDb.reset (sampleRate, 0.02);
    slope.reset (sampleRate, 0.02);
    makeup.reset (sampleRate, 0.02);
    mix.reset (sampleRate, 0.02);
    detectorRelease = timeToCoeff (detectorReleaseMs);
    attackCoeff = timeToCoeff (attackMs);
    releaseCoeff = timeToCoeff (releaseMs);
    reset();
}

void Compressor::reset() noexcept
{
    envelope = 0.0f;
    reductionDb = 0.0f;
}

void Compressor::setThresholdDb (float db) noexcept { thresholdDb.setTargetValue (juce::jlimit (-60.0f, 0.0f, db)); }
void Compressor::setRatio (float ratio) noexcept    { slope.setTargetValue (1.0f - 1.0f / juce::jlimit (1.0f, 20.0f, ratio)); }
void Compressor::setMakeupDb (float db) noexcept    { makeup.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (0.0f, 24.0f, db))); }
void Compressor::setMix (float m) noexcept          { mix.setTargetValue (juce::jlimit (0.0f, 1.0f, m)); }

void Compressor::setAttackMs (float ms) noexcept
{
    attackMs = juce::jlimit (0.1f, 100.0f, ms);
    attackCoeff = timeToCoeff (attackMs);
}

void Compressor::setReleaseMs (float ms) noexcept
{
    releaseMs = juce::jlimit (10.0f, 1000.0f, ms);
    releaseCoeff = timeToCoeff (releaseMs);
}

void Compressor::process (juce::dsp::ProcessContextReplacing<float>& context) noexcept
{
    auto& block = context.getOutputBlock();
    const int channels = (int) block.getNumChannels();
    const int n = (int) block.getNumSamples();

    for (int i = 0; i < n; ++i)
    {
        float peak = 0.0f;
        for (int ch = 0; ch < channels; ++ch)
            peak = juce::jmax (peak, std::abs (block.getChannelPointer ((size_t) ch)[i]));

        // Detector de pico: ataque instantâneo, release curto (só alisa o ripple de graves).
        envelope = juce::jmax (peak, envelope * detectorRelease);
        if (envelope < 1.0e-9f)
            envelope = 0.0f;

        const float levelDb = dbPerLog2 * std::log2 (juce::jmax (envelope, 1.0e-6f));
        const float over = levelDb - thresholdDb.getNextValue();
        const float sl = slope.getNextValue();
        const float target = over > 0.0f ? over * sl : 0.0f;

        const float coeff = target > reductionDb ? attackCoeff : releaseCoeff;
        reductionDb = coeff * reductionDb + (1.0f - coeff) * target;
        if (reductionDb < 1.0e-6f && target == 0.0f)
            reductionDb = 0.0f;

        const float wetGain = std::exp2 (-reductionDb / dbPerLog2) * makeup.getNextValue();
        const float m = mix.getNextValue();

        for (int ch = 0; ch < channels; ++ch)
        {
            auto& s = block.getChannelPointer ((size_t) ch)[i];
            s = s * (1.0f - m) + s * wetGain * m;
        }
    }
}
