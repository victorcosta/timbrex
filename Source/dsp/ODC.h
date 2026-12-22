#pragma once

#include "PedalBase.h"

#include <complex>

/** Ordem do oversampling (2 = 4x). A 2x a bilinear sem prewarp perdia agudos (até 3 dB em 16 kHz com o Tone no mínimo, a 48 kHz) e o
    aliasing com fundamentais de 2,21 e 3,31 kHz era de -50 / -47 dB; a 4x ficam em 0,7 dB e -61 / -71 dB, por +74 % de CPU (ver o teste do ODC). */
inline constexpr int odcOsOrder = 2;

/** ODC: modelo do circuito do overdrive com clipagem por MOSFET (Fulltone OCD), componente a componente.
    Fonte: esquema e análise do Analog Is Not Dead ("Circuit Analysis: Fulltone's OCD", versão com o 1N34A). O ElectroSmash
    não tem página do OCD. Valores dos pots (Drive 500 k A, Volume 500 k A) dos kits de clone; o que é calibração está em ODC.cpp.

    entrada (22 nF / (10 k + 470 k): graves abaixo de ~15 Hz)
      -> op-amp 1, não-inversor: 1 + Zf / Zg, Zf = (18 k + Drive 500 k A) || 220 pF, Zg = 2,2 k + 100 nF (mid hump em ~720 Hz); satura em +-3,5 V
      -> 10 k + 10 nF (1,6 kHz) e o clipe: dois MOSFETs 2N7000 e um 1N34A entre o nó e o Vref. Para baixo, um MOSFET ligado como diodo
         (limiar ~0,9 V, lei quadrática); para cima, o diodo do corpo (~0,6 V). Assimétrico. Resolvido por amostra (trapézio + Newton).
      -> 10 k + 220 k de polarização (0,957) e o op-amp 2, não-inversor: 1 + (150 k || 220 pF) / (39 k + 100 nF); satura em +-3,5 V
      -> 10 µF, o resistor de 33 k (e 22 k em paralelo na chave HP), 47 nF com o Tone (10 k) em série, e o Volume (500 k A).

    Unidade: 1,0 da amostra = 1 V no circuito. Processa até 2 canais. */
struct ODCChannel
{
    analog::Iir<1>::State hpIn {};
    analog::Iir<2>::State stage1 {}, stage2 {}, post {};
    double vA = 0.0, gPrev = 0.0;   // nó do clipe: tensão e a corrente líquida do passo anterior (trapézio)
};

class ODC : public PedalBase<ODC, ODCChannel, odcOsOrder>
{
public:
    // Knobs de 0 a 1, como no pedal. Suavizados. A chave HP/LP é uma rampa de 50 ms.
    void setDrive (float knob) noexcept  { drive.setTargetValue (juce::jlimit (0.0f, 1.0f, knob)); }
    void setTone (float knob) noexcept   { tone.setTargetValue (juce::jlimit (0.0f, 1.0f, knob)); }
    void setVolume (float knob) noexcept { volume.setTargetValue ((float) analog::audioTaper (knob)); }
    void setHighPeak (bool highPeak) noexcept { peak.setTargetValue (highPeak ? 1.0f : 0.0f); }

    /** Resposta de pequeno sinal (MOSFETs e diodos parados) do circuito, pela fórmula. Os testes comparam o DSP com ela. */
    static std::complex<double> linearResponse (double hz, float drive, float tone, float volume, bool highPeak);

    static constexpr double voltsPerUnit = 1.0;

private:
    friend class PedalBase<ODC, ODCChannel, odcOsOrder>;
    using Channel = ODCChannel;

    void prepareFilters();
    void snap() noexcept;
    bool isMoving() noexcept { return drive.isSmoothing() || tone.isSmoothing() || volume.isSmoothing() || peak.isSmoothing(); }
    void updateFilters (int baseSamples) noexcept;
    double tickOs (Channel& s, double x) noexcept;
    void setDriveFilter (double d) noexcept;
    void setPostFilter (double t, double highPeak) noexcept;

    analog::Iir<1> hpIn;
    analog::Iir<2> stage1, stage2, post;
    double a7 = 0.0;   // C7 / (T/2): trapézio do capacitor do nó do clipe
    juce::SmoothedValue<float> drive { 0.5f }, tone { 0.5f }, volume { 0.1f }, peak { 1.0f };   // volume guarda o ganho do pot
    float lastDrive = -1.0f, lastTone = -1.0f, lastPeak = -1.0f;
    double volumeGain = 0.1;
};
