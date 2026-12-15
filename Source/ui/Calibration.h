#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <optional>

/** Calibração da entrada (DESIGN.md §6 passo 2): mede o pico durante alguns segundos e calcula o ganho de
    entrada que o leva a -12 dBFS. Lógica pura, sem janela nem processor: o teste usa sinal sintético. */
namespace ui::calibration
{
    inline constexpr float targetPeakDb = -12.0f;
    inline constexpr float silenceDb = -50.0f;   // pico abaixo disso: não chegou sinal
    inline constexpr double durationSeconds = 5.0;

    struct Result
    {
        float peakDb;     // pico medido (com o ganho que estava ligado)
        float gainDb;     // ganho de entrada novo, dentro de [minGainDb, maxGainDb]
        bool limited;     // o ganho ideal passou do limite do parâmetro
    };

    /** `measuredPeak` é linear e já inclui `currentGainDb` (o medidor do processor fica depois do ganho).
        Sem resultado se o pico indica silêncio. */
    inline std::optional<Result> compute (float measuredPeak, float currentGainDb, float minGainDb, float maxGainDb)
    {
        const float peakDb = juce::Decibels::gainToDecibels (measuredPeak, -100.0f);
        if (peakDb < silenceDb)
            return std::nullopt;

        const float wanted = currentGainDb + targetPeakDb - peakDb;
        const float gain = juce::jlimit (minGainDb, maxGainDb, wanted);
        return Result { peakDb, std::round (gain * 10.0f) / 10.0f, ! juce::approximatelyEqual (gain, wanted) };   // 0,1 dB: o passo do parâmetro
    }

    /** Janela de medição: `start`, depois `feed` com o pico de cada intervalo e o tempo dele. */
    class Session
    {
    public:
        void start()                { elapsed = 0.0; peak = 0.0f; running = true; }
        void stop()                 { running = false; }
        bool isRunning() const      { return running; }
        bool isDone() const         { return running && elapsed >= durationSeconds; }
        double getElapsed() const   { return elapsed; }
        float getPeak() const       { return peak; }

        void feed (float intervalPeak, double dtSeconds)
        {
            if (! running)
                return;
            peak = juce::jmax (peak, intervalPeak);
            elapsed += dtSeconds;
        }

    private:
        double elapsed = 0.0;
        float peak = 0.0f;
        bool running = false;
    };
}
