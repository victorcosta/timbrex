#include "DualDelay.h"

#include "MixLaw.h"

#include <algorithm>
#include <cmath>

namespace
{
    struct Figure { const char* name; double beats; };
    constexpr std::array<Figure, DualDelay::numDivisions> figures {{
        { "1/1", 4.0 },
        { "1/2 dotted", 3.0 },   { "1/2", 2.0 },   { "1/2T", 4.0 / 3.0 },
        { "1/4 dotted", 1.5 },   { "1/4", 1.0 },   { "1/4T", 2.0 / 3.0 },
        { "1/8 dotted", 0.75 },  { "1/8", 0.5 },   { "1/8T", 1.0 / 3.0 },
        { "1/16 dotted", 0.375 }, { "1/16", 0.25 }, { "1/16T", 1.0 / 6.0 },
    }};
}

juce::StringArray DualDelay::divisionNames()
{
    juce::StringArray names;
    for (const auto& f : figures)
        names.add (f.name);
    return names;
}

double DualDelay::beatsOf (int division) noexcept { return figures[(size_t) juce::jlimit (0, numDivisions - 1, division)].beats; }

double DualDelay::echoSeconds (double bpm, int division) noexcept
{
    if (! std::isfinite (bpm) || bpm <= 0.0)
        bpm = 120.0;
    auto seconds = beatsOf (division) * 60.0 / juce::jlimit (1.0, 1000.0, bpm);
    while (seconds > maxEchoSeconds + 1.0e-6)
        seconds *= 0.5;
    return seconds;
}

DualDelay::LoopGains DualDelay::loopGains (float feedback, double left, double right) noexcept
{
    const auto f = (double) juce::jlimit (0.0f, maxFeedback, feedback);
    const double shortest = juce::jmin (left, right);
    const auto over = [f, shortest] (double time) { return (float) std::pow (f, time / shortest); };   // 0 elevado a > 0 = 0
    return { { over (left), over (right) }, over (left + right) };
}

void DualDelay::prepare (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
    for (auto& line : lines)
        line.assign ((size_t) std::ceil (maxEchoSeconds * sampleRate) + 1, 0.0f);
    fadeLength = juce::jmax (1, (int) (rampSeconds * sampleRate));
    for (auto* s : { &sideGain[0], &sideGain[1], &pingPongGain, &pingPongAmount, &mixSmoothed, &lowpassCoef, &highpassCoef, &highpassAmount })
        s->reset (sampleRate, rampSeconds);
    reset();
}

void DualDelay::reset() noexcept
{
    writePos = written = 0;
    fading = false;
    fresh = true;
    lowpassState = {};
    highpassState = {};
}

void DualDelay::setTimes (double bpm, int leftDivision, int rightDivision) noexcept
{
    const auto samples = [this, bpm] (int division)
    { return juce::jlimit (1, juce::jmax (1, (int) lines[0].size() - 1), juce::roundToInt (echoSeconds (bpm, division) * sampleRate)); };
    target = { samples (leftDivision), samples (rightDivision) };
}

float DualDelay::read (size_t side, int delay) const noexcept
{
    if (delay > written)
        return 0.0f;
    const int pos = writePos - delay;
    return lines[side][(size_t) (pos < 0 ? pos + (int) lines[side].size() : pos)];
}

float DualDelay::onePoleCoef (float hz) const noexcept
{
    return 1.0f - std::exp (-juce::MathConstants<float>::twoPi * juce::jlimit (1.0f, 0.45f * (float) sampleRate, hz) / (float) sampleRate);
}

void DualDelay::updateTargets() noexcept
{
    const auto gains = loopGains (feedback, target[0], target[1]);
    const auto set = [this] (Smoothed& s, float v) { fresh ? s.setCurrentAndTargetValue (v) : s.setTargetValue (v); };
    set (sideGain[0], gains.side[0]);
    set (sideGain[1], gains.side[1]);
    set (pingPongGain, gains.pingPong);
    set (pingPongAmount, mode == Mode::pingPong ? 1.0f : 0.0f);
    set (mixSmoothed, juce::jlimit (0.0f, 1.0f, mix));
    set (lowpassCoef, lowpassCutoff >= lowpassOffHz ? 1.0f : onePoleCoef (lowpassCutoff));
    set (highpassCoef, onePoleCoef (juce::jmax (highpassOffHz, highpassCutoff)));
    set (highpassAmount, highpassCutoff <= highpassOffHz ? 0.0f : 1.0f);   // mistura com o direto: liga e desliga sem degrau
    if (fresh)
        current = target;
    fresh = false;
}

void DualDelay::process (const juce::dsp::AudioBlock<float>& block, bool monoOutput) noexcept
{
    if (lines[0].empty() || block.getNumChannels() == 0)
        return;
    updateTargets();

    const bool stereoIn = block.getNumChannels() > 1, sumEchoes = monoOutput || ! stereoIn;
    float* left = block.getChannelPointer (0);
    float* right = stereoIn ? block.getChannelPointer (1) : left;
    const int size = (int) lines[0].size();

    for (int i = 0; i < (int) block.getNumSamples(); ++i)
    {
        if (! fading && target != current)
        {
            next = target;
            fadePos = 0;
            fading = true;
        }

        const std::array<float, 2> in { left[i], right[i] };
        std::array<float, 2> echo { read (0, current[0]), read (1, current[1]) };
        if (fading)
        {
            const float t = (float) ++fadePos / (float) fadeLength, w = t * t * (3.0f - 2.0f * t);
            for (size_t s = 0; s < 2; ++s)
                echo[s] += w * (read (s, next[s]) - echo[s]);
            if (fadePos >= fadeLength)
            {
                current = next;
                fading = false;
            }
        }

        const float lpA = lowpassCoef.getNextValue(), hpA = highpassCoef.getNextValue(), hpMix = highpassAmount.getNextValue();
        std::array<float, 2> back;
        for (size_t s = 0; s < 2; ++s)
        {
            lowpassState[s] += lpA * (echo[s] - lowpassState[s]);
            highpassState[s] += hpA * (lowpassState[s] - highpassState[s]);
            back[s] = lowpassState[s] - hpMix * highpassState[s];
        }

        const float p = pingPongAmount.getNextValue(), gain = pingPongGain.getNextValue();
        const float dualL = in[0] + sideGain[0].getNextValue() * back[0], dualR = in[1] + sideGain[1].getNextValue() * back[1];
        const float pingL = 0.5f * (in[0] + in[1]) + gain * back[1], pingR = back[0];
        lines[0][(size_t) writePos] = dualL + p * (pingL - dualL);
        lines[1][(size_t) writePos] = dualR + p * (pingR - dualR);
        writePos = writePos + 1 == size ? 0 : writePos + 1;
        written = juce::jmin (written + 1, size);

        if (sumEchoes)
            echo.fill ((echo[0] + echo[1]) * (0.5f + 0.5f * p));

        const float m = mixSmoothed.getNextValue(), dryGain = MixLaw::dry (m), wetGain = MixLaw::wet (m);
        left[i] = in[0] * dryGain + echo[0] * wetGain;
        if (stereoIn)
            right[i] = in[1] * dryGain + echo[1] * wetGain;
    }
}
