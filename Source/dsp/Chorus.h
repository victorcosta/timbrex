#pragma once

#include <juce_dsp/juce_dsp.h>

#include "Rhythm.h"

/** Chorus e flanger: linha de atraso modulada por um LFO senoidal, com os dois canais
    defasados em 90 graus (largura estéreo). Todos os parâmetros são suavizados.

    - chorus:  atraso central 5 a 30 ms, sem feedback.
    - flanger: atraso central 0,2 a 10 ms, feedback de -0,9 a 0,9 (negativo inverte a polaridade).

    Mesma forma de um Block do ADR-004 (sem herdar): prepare, process, reset, getLatencySamples.
    O JUCE tem juce::dsp::Chorus, mas ele não suaviza os parâmetros, não tem defasagem
    estéreo nem faixa de atraso de flanger; por isso esta classe é própria. */
class Chorus
{
public:
    enum class Mode { chorus, flanger };

    void prepare (const juce::dsp::ProcessSpec& spec);
    void process (juce::dsp::ProcessContextReplacing<float>& context) noexcept;
    void reset() noexcept;
    int getLatencySamples() const noexcept { return 0; }

    void setMode (Mode newMode) noexcept;
    void setRate (float hz) noexcept;           // 0,05 a 10 Hz
    /** Com Sync: a velocidade da figura, que pode passar da faixa do knob. Menor ou igual a 0 = vale o setRate. */
    void setSyncedRate (float hz) noexcept { syncedHz = hz; }
    /** Onde o ciclo deve estar na primeira amostra do próximo process(), de 0 a 1; negativo = roda livre (TBX-743). */
    void setBeatPhase (double target) noexcept { beat.setPhase (target); }
    void setDepth (float ms) noexcept;          // excursão do atraso (pico), 0 a 10 ms
    void setDelay (float ms) noexcept;          // atraso central; a faixa depende do modo
    void setFeedback (float amount) noexcept;   // só no flanger, -0,9 a 0,9
    void setMix (float mix) noexcept;           // 0 = seco, 1 = só o atraso

private:
    void applyTargets() noexcept;

    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Lagrange3rd> line { 1 };
    juce::SmoothedValue<float> rateSm, depthSm, delaySm, feedbackSm, mixSm;

    Mode mode = Mode::chorus;
    float syncedHz = 0.0f, rateHz = 0.8f, depthMs = 2.0f, delayMs = 12.0f, feedback = 0.0f, mix = 0.5f;
    double sampleRate = 48000.0;
    double phase = 0.0;
    rhythm::BeatLock beat;
    int preparedChannels = 2;

    static constexpr float maxDelayMs = 30.0f, maxDepthMs = 10.0f;
};
