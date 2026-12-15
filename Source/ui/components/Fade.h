#pragma once

#include "../Theme.h"

/** Valor 0..1 que anda até o alvo em `ms` milissegundos (ease-out), para hover, LED etc.
    Com "Reduzir movimento" (Theme::reducedMotion) salta direto ao alvo. */
class Fade final : private juce::Timer
{
public:
    explicit Fade (std::function<void()> onChange) : changed (std::move (onChange)) {}
    ~Fade() override { stopTimer(); }

    float get() const noexcept { return value; }

    void snapTo (float v) { stopTimer(); value = target = v; }

    void animateTo (float newTarget, int ms)
    {
        target = newTarget;
        if (Theme::reducedMotion() || ms <= 0)
            return snapTo (newTarget), changed();

        from = value;
        startMs = juce::Time::getMillisecondCounterHiRes();
        durationMs = ms;
        startTimerHz (60);
    }

private:
    void timerCallback() override
    {
        const double t = juce::jlimit (0.0, 1.0, (juce::Time::getMillisecondCounterHiRes() - startMs) / durationMs);
        const double eased = 1.0 - (1.0 - t) * (1.0 - t);   // ease-out
        value = from + (target - from) * (float) eased;
        if (t >= 1.0)
        {
            value = target;
            stopTimer();
        }
        changed();
    }

    std::function<void()> changed;
    float value = 0.0f, target = 0.0f, from = 0.0f;
    double startMs = 0.0, durationMs = 1.0;
};
