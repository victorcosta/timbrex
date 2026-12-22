#pragma once

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <atomic>
#include <complex>
#include <memory>

/** Green Drive: modelo do circuito do overdrive verde clássico (TS808/TS9), componente a componente
    (R.G. Keen, "The Technology of the Tube Screamer"; esquema e BOM do kit TS808/TS9 da Pedal Parts).

    entrada (0,02 µF / 511k e 1 µF / 10k: graves abaixo de ~16 Hz)
      -> clipping, a 4x: não-inversor com Zi = 4,7k + 47 nF (o ganho cai abaixo de 720 Hz: o "mid hump") e
         Zf = (51k + Drive 500k A) || 47 pF || 2 x 1N4148 em antiparalelo. Saída = entrada + tensão no Zf, resolvida
         por amostra (regra do trapézio + Newton na equação do diodo).
      -> tone: 1k + 0,22 µF (e 10k ao bias) no +; pot de 20k do + ao -, cursor em 220 + 0,22 µF; realimentação de 1k.
         Função de transferência exata do esquema, discretizada pela bilinear (a 4x).
      -> level: 1k + pot de 100k B (linear, como no esquema).
      -> seguidor de emissor de saída: o 808 e o TS9 diferem aqui (e no op-amp, que não entra no modelo): 100 Ω em série e 10k
         ao terra no 808, 470 Ω e 100k no TS9 (Keen). No modelo só entra o divisor desses dois resistores: o 808 sai 0,046 dB
         abaixo do TS9. O TS9 é a referência e mantém o ganho de sempre (não aplica o divisor dele, ~-0,04 dB), para presets
         e sessões antigos saírem bit a bit iguais. O que ficou fora, com o motivo, está em `outputDivider` (GreenDrive.cpp).

    Unidade: 1,0 da amostra = 1 V no circuito (guitarra calibrada pelo app com pico em ~-12 dBFS = ~0,25 V; o Keen
    cita 30 a 100 mV típicos). Processa todos os canais do contexto (até 2), cada um com o seu estado. */
class GreenDrive
{
public:
    void prepare (const juce::dsp::ProcessSpec& spec);   // aloca (oversampling)
    void process (juce::dsp::ProcessContextReplacing<float>& context) noexcept;

    enum class Mode { ts9, ts808 };
    void reset() noexcept;
    int getLatencySamples() const noexcept { return latency.load(); }

    // Knobs de 0 a 1, como no pedal. Suavizados.
    void setDrive (float knob) noexcept;
    void setTone (float knob) noexcept;
    void setLevel (float knob) noexcept;
    void setMode (Mode m) noexcept;   // a troca passa por uma rampa de 50 ms (sem estalo)

    /** Resposta de pequeno sinal (diodos quase desligados) do circuito, pela fórmula. Os testes comparam o DSP com ela. */
    static std::complex<double> linearResponse (double hz, float drive, float tone, float level, Mode mode = Mode::ts9);

    static constexpr double voltsPerUnit = 1.0;

private:
    static constexpr int maxChannels = 2, oversamplingFactor = 4, toneUpdateInterval = 16;

    struct Channel
    {
        double hp1x = 0.0, hp1y = 0.0, hp2x = 0.0, hp2y = 0.0;   // acoplamentos da entrada
        double vC3 = 0.0, iPrev = 0.0, vf = 0.0, fPrev = 0.0;    // clipping: capacitor de 47 nF, corrente, tensão no Zf
        double z1 = 0.0, z2 = 0.0;                               // biquad do tone (forma direta II transposta)
    };

    void updateTone (double tone) noexcept;

    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    std::atomic<int> latency { 0 };   // escrito no prepare, lido pelo timer do processor
    int maxBlock = 0, numChannels = 0;
    double sampleRate = 48000.0, hp1a = 0.0, hp1b = 0.0, hp2a = 0.0, hp2b = 0.0;
    std::array<Channel, maxChannels> state {};
    std::array<double, 5> tb {};   // b0 b1 b2 a1 a2 do tone
    juce::SmoothedValue<float> drive { 0.5f }, tone { 0.5f }, level { 0.5f }, outputRatio { 1.0f };   // outputRatio: ganho do modo em relação ao TS9
    float lastTone = -1.0f;
    bool snapToTargets = true;
};
