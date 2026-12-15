#pragma once

#include <juce_dsp/juce_dsp.h>

/** Wah: filtro passa-banda ressonante (StateVariableTPTFilter do JUCE) com a frequência central
    varrida em escala exponencial de 400 a 2200 Hz.

    - Modo pedal: a posição (0 = calcanhar, 1 = ponta) vem de setPedalPosition(); o mapeamento do
      CC MIDI para esse valor é do TBX-502.
    - Modo automático: um seguidor de envelope da entrada (ataque de 3 ms, decaimento ajustável)
      move a posição; sensibilidade maior = o mesmo nível abre mais o filtro.

    A saída é 100% filtrada (como o pedal), com o pico do filtro em +6 dB.
    Mesma forma de um Block do ADR-004 (sem herdar). */
class Wah
{
public:
    enum class Mode { pedal, automatic };

    static constexpr float minHz = 400.0f, maxHz = 2200.0f;

    void prepare (const juce::dsp::ProcessSpec& spec);
    void process (juce::dsp::ProcessContextReplacing<float>& context) noexcept;
    void reset() noexcept;
    int getLatencySamples() const noexcept { return 0; }

    void setMode (Mode newMode) noexcept { mode = newMode; }
    void setPedalPosition (float position) noexcept;   // 0 a 1
    void setSensitivity (float amount) noexcept;       // 0 a 1 (modo automático)
    void setDecay (float ms) noexcept;                 // 20 a 1000 ms (modo automático)
    void setResonance (float q) noexcept;              // Q do filtro, 1 a 12

    /** Frequência central (Hz) para uma posição 0..1. */
    static float positionToHz (float position) noexcept;

private:
    static constexpr int updateInterval = 8;   // amostras entre atualizações dos coeficientes

    juce::dsp::StateVariableTPTFilter<float> filter;
    juce::SmoothedValue<float> pedalSm, sensitivitySm, resonanceSm;

    Mode mode = Mode::pedal;
    float pedal = 0.5f, sensitivity = 0.5f, decayMs = 150.0f, resonance = 5.0f;
    double sampleRate = 48000.0;
    int preparedChannels = 2;
    float envelope = 0.0f, position = 0.0f;
    float attackCoef = 0.0f, decayCoef = 0.0f, positionCoef = 0.0f;
};
