#pragma once

#include <pch.h>

class ReflectionNetwork
{
public:
    explicit ReflectionNetwork (double sampleRate)
        : delays { chowdsp::make_array<ReflectionDelay, 4> (static_cast<int> (2.25 * sampleRate)) }
    {
    }

    void prepare (const dsp::ProcessSpec& spec)
    {
        fs = (float) spec.sampleRate;

        for (auto& d : delays)
            d.prepare (spec);

        shelfFilter.reset();
    }

    void reset()
    {
        for (int i = 0; i < 4; ++i)
            resetDelay (i);
    }

    // patch (Timbrex): zera uma linha por vez (o reset() do DelayLine não zera as amostras, pch.h); a linha 0 leva junto o
    // filtro de prateleira, que o prepare zerava e o reset não
    void resetDelay (int i)
    {
        clearDelayLine (delays[(size_t) i]);
        if (i == 0)
            shelfFilter.reset();
    }

    void setParams (float reverbSize, float t60, float mix, float damping)
    {
        constexpr float baseDelaysSec[4] = { 0.07f, 0.17f, 0.23f, 0.29f };

        float delaySamples alignas (16)[4];
        for (int i = 0; i < 4; ++i)
        {
            delaySamples[i] = baseDelaysSec[i] * reverbSize * fs;
            delays[(size_t) i].setDelay (delaySamples[i]);
        }

        // patch (Timbrex): feedback em double — xsimd::pow + -ffast-math no GCC encurtava o RT60 no Linux
        const double base = 0.001 * std::pow (10.0, (double) mix);
        const double denom = (double) t60 * (double) fs;
        float fb alignas (16)[4];
        for (int i = 0; i < 4; ++i)
            fb[i] = (float) std::exp (std::log (base) * (double) delaySamples[i] / denom);
        feedback = xsimd::load_aligned (fb);
        feedback *= 0.23f * mix * (0.735f + 0.235f * reverbSize);

        float dampDB = -3.0f - 9.0f * damping;
        shelfFilter.calcCoefs (1.0f, Decibels::decibelsToGain (dampDB), 800.0f, fs);
    }

    inline float popSample (int ch) noexcept
    {
        float output alignas (16)[4];
        for (int i = 0; i < 4; ++i)
            output[i] = delays[(size_t) i].popSample (ch);

        auto outVec = xsimd::load_aligned (output);

        // householder matrix
        constexpr auto householderFactor = -2.0f / (float) VecType::size;
        outVec += xsimd::reduce_add (outVec) * householderFactor;

        outVec *= feedback;
        return shelfFilter.processSample (xsimd::reduce_add (outVec) / (float) VecType::size);
    }

    inline void pushSample (int ch, float x) noexcept
    {
        for (auto& d : delays)
            d.pushSample (ch, x);
    }

private:
    using VecType = xsimd::batch<float>;
    using ReflectionDelay = chowdsp::DelayLine<float, chowdsp::DelayLineInterpolationTypes::Lagrange3rd>;
    std::array<ReflectionDelay, 4> delays;

    VecType feedback {};
    float fs = 48000.0f;

    chowdsp::ShelfFilter<float> shelfFilter;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReflectionNetwork)
};
