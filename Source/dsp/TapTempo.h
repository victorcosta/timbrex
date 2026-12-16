#pragma once

#include <juce_core/juce_core.h>

#include <array>

/** Tap tempo: o intervalo médio dos últimos toques. Só para a thread de interface (sem relação com o áudio).

    Um toque depois de mais de `resetAfterMs` sem tocar recomeça a contagem. O resultado é a média dos
    últimos `maxIntervals` intervalos, limitada a [minMs, maxMs]. Com um só toque ainda não há tempo (0). */
class TapTempo
{
public:
    static constexpr double resetAfterMs = 2000.0;
    static constexpr int maxIntervals = 4;

    /** Registra um toque em `nowMs` (relógio monotônico, em ms) e devolve o tempo em ms, ou 0 se ainda não dá. */
    float tap (double nowMs, float minMs, float maxMs) noexcept
    {
        if (count > 0 && (nowMs - lastMs > resetAfterMs || nowMs <= lastMs))
            count = 0;

        if (count > 0)
            intervals[(size_t) (head++ % maxIntervals)] = nowMs - lastMs;
        else
            head = 0;

        lastMs = nowMs;
        count = juce::jmin (count + 1, maxIntervals + 1);
        if (count < 2)
            return 0.0f;

        const int n = count - 1;
        double sum = 0.0;
        for (int i = 0; i < n; ++i)
            sum += intervals[(size_t) i];
        return juce::jlimit (minMs, maxMs, (float) (sum / n));
    }

    void reset() noexcept { count = 0; }

private:
    std::array<double, maxIntervals> intervals {};
    double lastMs = 0.0;
    int count = 0, head = 0;
};
