#pragma once

#include <juce_dsp/juce_dsp.h>

#include <array>

/** EQ genérico do Amp (TBX-417), depois da captura: não é um tone stack, então em 0 dB não mexe no som.
    Bass = low shelf 120 Hz, Middle = peaking 650 Hz, Treble = peaking 2,8 kHz, Presence = high shelf 5,5 kHz; ±12 dB.
    Mono, sem latência, sem alocação em `process`. Ganhos suavizados (30 ms), coeficientes recalculados a cada 32 amostras.
    Tudo em 0 dB e parado: não processa (saída = entrada, bit a bit). `active` = false (sem captura) passa o sinal intacto;
    ao ficar ativo os ganhos sobem do neutro pela rampa. */
class AmpEq
{
public:
    enum Band { bass, middle, treble, presence, numBands };
    static constexpr float maxDb = 12.0f;

    void prepare (double sampleRate, bool active = true);
    void setGainDb (int band, float db) noexcept;   // limitado a ±12 dB
    void process (float* mono, int numSamples, bool active = true) noexcept;
    void reset() noexcept;

private:
    static constexpr int controlInterval = 32;

    // Forma direta I em double: guarda só entradas e saídas passadas, então trocar os coeficientes durante a rampa não deixa
    // transitório. A TDF2 (a do ParametricEq) estalava aqui a 96 e 192 kHz, onde o estado depende dos coeficientes antigos.
    struct Biquad
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
        double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;

        void setCoefficients (const std::array<double, 6>& c) noexcept
        {
            const double inv = 1.0 / c[3];
            b0 = c[0] * inv; b1 = c[1] * inv; b2 = c[2] * inv; a1 = c[4] * inv; a2 = c[5] * inv;
        }
        void reset() noexcept { x1 = x2 = y1 = y2 = 0.0; }
        bool isFinite() const noexcept { return std::isfinite (y1) && std::isfinite (y2); }
        double process (double x) noexcept
        {
            const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = x; y2 = y1; y1 = y;
            return y;
        }
    };

    void updateCoefficients (bool advance = true) noexcept;   // advance = false: só recalcula no valor atual (reset)
    bool isSmoothing() const noexcept;
    bool targetIsFlat() const noexcept;
    void goNeutral() noexcept;

    std::array<juce::SmoothedValue<float>, numBands> gainDb;
    std::array<Biquad, numBands> filters;
    double sampleRate = 48000.0;
    int untilUpdate = 0;
    int tailLeft = 0;           // amostras que ainda processa depois de chegar ao neutro (a cauda do estado zera)
    bool running = false;       // processando (fora do neutro ou na cauda)
    bool wasActive = true;
};
