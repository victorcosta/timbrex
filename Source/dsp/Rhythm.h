#pragma once

#include <juce_core/juce_core.h>

#include <array>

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
}
