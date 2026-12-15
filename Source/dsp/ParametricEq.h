#pragma once

#include <juce_dsp/juce_dsp.h>

#include <array>

/** EQ paramétrico: low cut, 5 bandas (1 = low shelf, 2 a 4 = peaking, 5 = high shelf) e high cut.
    Os cortes são `StateVariableTPTFilter` (12 dB/oct, Q de Butterworth), que aguenta frequência em movimento. Estéreo (`isMono() == false`), sem latência.
    Os parâmetros são suavizados e os coeficientes recalculados a cada 32 amostras
    enquanto algum valor se move (bandas: biquad TDF2 em double; sem alocação em `process`). */
class ParametricEq
{
public:
    static constexpr int numBands = 5;

    ParametricEq();

    void prepare (const juce::dsp::ProcessSpec& spec);
    void process (juce::dsp::ProcessContextReplacing<float>& context) noexcept;
    void reset() noexcept;
    int getLatencySamples() const noexcept { return 0; }

    // Unidades reais; valores fora da faixa são limitados. Todos suavizados.
    void setBand (int band, float freqHz, float gainDb, float q) noexcept;   // 20 a 20000 Hz, -18 a +18 dB, Q 0,1 a 10
    void setLowCutHz (float hz) noexcept;    // 20 a 500 Hz (20 Hz = praticamente desligado)
    void setHighCutHz (float hz) noexcept;   // 2000 a 20000 Hz (20000 Hz = praticamente desligado)

private:
    static constexpr int maxChannels = 2;
    static constexpr int controlInterval = 32;
    using Smoothed = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative>;

    struct Biquad
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
        std::array<double, maxChannels> z1 {}, z2 {};

        void setCoefficients (const std::array<double, 6>& c) noexcept
        {
            const double inv = 1.0 / c[3];
            b0 = c[0] * inv; b1 = c[1] * inv; b2 = c[2] * inv; a1 = c[4] * inv; a2 = c[5] * inv;
        }
        void reset() noexcept { z1.fill (0.0); z2.fill (0.0); }
        double process (size_t ch, double x) noexcept
        {
            const double y = b0 * x + z1[ch];
            z1[ch] = b1 * x - a1 * y + z2[ch];
            z2[ch] = b2 * x - a2 * y;
            return y;
        }
    };

    struct Band
    {
        Smoothed freq { 1000.0f }, q { 0.7071f };
        juce::SmoothedValue<float> gainDb { 0.0f };
        Biquad filter;
    };

    void updateCoefficients() noexcept;
    bool isSmoothing() const noexcept;

    std::array<Band, numBands> bands;
    Smoothed lowCut { 20.0f }, highCut { 20000.0f };
    juce::dsp::StateVariableTPTFilter<float> lowCutFilter, highCutFilter;
    double sampleRate = 48000.0;
    int numChannels = 0;
    int untilUpdate = 0;
};
