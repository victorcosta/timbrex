#pragma once

#include <juce_dsp/juce_dsp.h>

/** Low Cut (passa-altas) ou High Cut (passa-baixas) do Gabinete (TBX-417): 12 dB/oct, Butterworth, `StateVariableTPTFilter`
    (aguenta a frequência em movimento). Mono, sem latência, sem alocação em `process`.
    O extremo da faixa é Off: bypass de verdade (saída = entrada, bit a bit). Ligar e desligar passam por uma transição de 20 ms
    entre o filtrado e o seco; a frequência é suavizada (30 ms, escala logarítmica). `active` = false (sem IR) passa o sinal
    intacto; ao ficar ativo o filtro entra pela mesma transição. */
class CutFilter
{
public:
    enum class Type { lowCut, highCut };
    static constexpr float lowCutOffHz = 20.0f, lowCutMaxHz = 500.0f;      // Low Cut: Off (mínimo) e 20 a 500 Hz
    static constexpr float highCutMinHz = 1000.0f, highCutOffHz = 20000.0f; // High Cut: 1 a 20 kHz e Off (máximo)

    explicit CutFilter (Type t) : type (t), target (t == Type::lowCut ? lowCutOffHz : highCutOffHz) {}   // começa em Off

    void prepare (double sampleRate, bool active = true);
    void setCutoffHz (float hz) noexcept;   // no extremo (ou além): Off
    void process (float* mono, int numSamples, bool active = true) noexcept;
    void reset() noexcept;

private:
    static constexpr int controlInterval = 32;

    bool isOff (float hz) const noexcept { return type == Type::lowCut ? hz <= lowCutOffHz : hz >= highCutOffHz; }
    float clampHz (float hz) const noexcept;

    const Type type;
    juce::dsp::StateVariableTPTFilter<float> svf;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> cutoff { 1000.0f };
    juce::SmoothedValue<float> wet { 0.0f };   // 0 = seco, 1 = filtrado
    float target = 0.0f;                       // pedido por setCutoffHz (pode ser Off)
    double sampleRate = 48000.0;
    int untilUpdate = 0;
    bool wasActive = true;
};
