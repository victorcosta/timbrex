#pragma once

#include <juce_dsp/juce_dsp.h>

/** Compressor feed-forward com detector de pico ligado entre os canais (estéreo, `isMono() == false`),
    joelho duro, atenuação suavizada em dB (ataque/release) e mix paralelo. Sem latência.
    Limitação: o detector tem release fixo de ~15 ms, que se soma ao release escolhido. */
class Compressor
{
public:
    void prepare (const juce::dsp::ProcessSpec& spec);
    void process (juce::dsp::ProcessContextReplacing<float>& context) noexcept;
    void reset() noexcept;
    int getLatencySamples() const noexcept { return 0; }

    // Unidades reais; valores fora da faixa são limitados.
    void setThresholdDb (float db) noexcept;    // -60 a 0 dB (suavizado)
    void setRatio (float ratio) noexcept;       // 1 a 20 (suavizado)
    void setAttackMs (float ms) noexcept;       // 0,1 a 100 ms (constante de tempo da atenuação)
    void setReleaseMs (float ms) noexcept;      // 10 a 1000 ms
    void setMakeupDb (float db) noexcept;       // 0 a 24 dB (suavizado)
    void setMix (float mix) noexcept;           // 0 (seco) a 1 (comprimido) (suavizado)

private:
    float timeToCoeff (float ms) const noexcept;

    juce::SmoothedValue<float> thresholdDb { -20.0f }, slope { 0.75f }, mix { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> makeup { 1.0f };

    double sampleRate = 48000.0;
    float attackMs = 10.0f, releaseMs = 100.0f;
    float attackCoeff = 0.0f, releaseCoeff = 0.0f, detectorRelease = 0.0f;
    float envelope = 0.0f, reductionDb = 0.0f;
};
