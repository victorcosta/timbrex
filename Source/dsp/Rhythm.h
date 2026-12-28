#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <cmath>
#include <utility>

/** Figuras rítmicas das modulações com Sync (ADR-012 §4): quantas semínimas dura um ciclo. 1/1 são quatro semínimas, seja qual for o compasso. */
namespace rhythm
{
    struct Figure { const char* name; double beats; };

    inline constexpr std::array<Figure, 15> figures {{
        { "4/1", 16.0 }, { "2/1", 8.0 }, { "1/1", 4.0 },
        { "1/2 dotted", 3.0 },    { "1/2", 2.0 },   { "1/2T", 4.0 / 3.0 },
        { "1/4 dotted", 1.5 },    { "1/4", 1.0 },   { "1/4T", 2.0 / 3.0 },
        { "1/8 dotted", 0.75 },   { "1/8", 0.5 },   { "1/8T", 1.0 / 3.0 },
        { "1/16 dotted", 0.375 }, { "1/16", 0.25 }, { "1/16T", 1.0 / 6.0 },
    }};
    /** Rotary: voltas da corneta, uma figura para cada velocidade. */
    inline constexpr std::array<Figure, 3> slowRotary {{ { "1/1", 4.0 }, { "1/2", 2.0 }, { "1/4", 1.0 } }};
    inline constexpr std::array<Figure, 3> fastRotary {{ { "1/8", 0.5 }, { "1/8T", 1.0 / 3.0 }, { "1/16", 0.25 } }};

    template <size_t N> juce::StringArray names (const std::array<Figure, N>& list)
    {
        juce::StringArray out;
        for (const auto& f : list)
            out.add (f.name);
        return out;
    }

    /** Ciclos por segundo da figura neste BPM. */
    template <size_t N> double cycleHz (const std::array<Figure, N>& list, double bpm, int index) noexcept
    {
        return bpm / 60.0 / list[(size_t) juce::jlimit (0, (int) N - 1, index)].beats;
    }

    /** Leva o ciclo de um LFO à batida (TBX-743). A cada process(), begin() diz onde o ciclo deveria estar na primeira amostra; a diferença entra
        aos poucos, em 50 ms e pelo lado mais curto, para um salto da DAW ou uma troca de figura não estalar. Sem posição o LFO roda livre. */
    class BeatLock
    {
    public:
        static constexpr double glideSeconds = 0.05;

        void setPhase (double newTarget) noexcept { target = newTarget; }   // 0 a 1; negativo = sem posição
        void reset() noexcept { fresh = true; left = 0; step = 0.0; }

        void begin (double& phase, double increment, double sampleRate) noexcept
        {
            if (target < 0.0)
            {
                left = 0;
                fresh = false;
                return;
            }
            double error = target - (phase + increment);
            error -= std::round (error);
            if (std::exchange (fresh, false))   // ainda não soou: começa no lugar certo
            {
                phase += error;
                left = 0;
            }
            else if (std::abs (error) < 1.0e-7)
                left = 0;
            else
            {
                const double glide = glideSeconds * sampleRate;
                if (left == 0)
                    left = juce::jmax (1, juce::roundToInt (glide));
                left = juce::jmax (left, juce::roundToInt (2.0 * std::abs (error) * glide));   // outro salto no meio: nunca mais rápido que meio ciclo em 50 ms
                step = error / left;
            }
        }

        double next() noexcept { return left > 0 ? (--left, step) : 0.0; }

    private:
        double target = -1.0, step = 0.0;
        int left = 0;
        bool fresh = true;
    };
}
