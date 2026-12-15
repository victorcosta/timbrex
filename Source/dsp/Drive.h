#pragma once

#include <atomic>

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <memory>

/** Drive em três modos (boost, overdrive, fuzz): ganho de entrada, waveshaper com
    oversampling 4x, DC blocker, tone (passa-baixas) e volume de saída.
    Processa todos os canais do contexto (estéreo, `isMono() == false` no ADR-004).
    A latência do oversampling vem de `getLatencySamples()`. */
class Drive
{
public:
    enum class Mode { boost, overdrive, fuzz };

    void prepare (const juce::dsp::ProcessSpec& spec);
    void process (juce::dsp::ProcessContextReplacing<float>& context) noexcept;
    void reset() noexcept;
    int getLatencySamples() const noexcept { return latency.load(); }

    // Unidades reais; valores fora da faixa são limitados. Todos suavizados.
    void setMode (Mode newMode) noexcept;       // crossfade de 10 ms entre os modos
    void setDriveDb (float db) noexcept;        // 0 a 40 dB (ganho antes do shaper)
    void setToneHz (float hz) noexcept;         // 500 a 12000 Hz (passa-baixas depois do shaper)
    void setLevelDb (float db) noexcept;        // -24 a +12 dB (volume de saída)

private:
    static constexpr int maxChannels = 2;
    static constexpr int oversamplingFactor = 4;
    using Gain = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative>;

    static float shape (Mode m, float x) noexcept;
    void updateToneCoefficient (float hz) noexcept;

    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    std::atomic<int> latency { 0 };   // escrito no prepare, lido pelo timer do processor
    int maxBlock = 0;
    int numChannels = 0;
    double sampleRate = 48000.0;

    Gain preGain { 1.0f }, outGain { 1.0f };
    juce::SmoothedValue<float> toneHz { 6000.0f };
    juce::SmoothedValue<float> modeBlend { 1.0f };   // 0 = modo anterior, 1 = modo atual
    Mode currentMode = Mode::overdrive, previousMode = Mode::overdrive;

    float toneG = 0.0f, lastToneHz = -1.0f, dcCoeff = 0.995f;
    std::array<float, maxChannels> toneState {}, dcX {}, dcY {};
};
