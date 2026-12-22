#pragma once

#include "PedalBase.h"

#include <complex>

/** Ordem do oversampling (1 = 2x), escolhida por medida de aliasing e CPU (ver o teste do Centauro). */
inline constexpr int centauroOsOrder = 2;

/** Centauro: modelo do circuito do overdrive transparente (Klon Centaur), componente a componente.
    Fontes: ElectroSmash (esquema e análise), Aion Refractor (clone peça a peça) e o SPICE do ChowCentaur de Jatin Chowdhury, que concordam nos valores e na topologia. Conferido contra o
    ngspice (Tests/spice/drives.py); sem comparação com um pedal físico. O que é calibração (os diodos) está em Centauro.cpp.

    entrada: buffer (0,1 µF / 1 M: graves abaixo de ~1,6 Hz)
      -> três caminhos (o pot Gain, 100 k duplo linear, age nos caminhos 1 e 3):
         1. 0,1 µF, 10 k || 68 nF e a parte do pot ao Vref (o Gain atenua a entrada: no mínimo, mudo) -> op-amp não-inversor 1 + (422 k || 390 pF) / (R10b + 15 k || 82 nF),
            R10b = 2 k + o resto do pot; satura em +-3,5 V; depois 1 µF + 1 k -> nó D dos diodos de germânio (1N34A, antiparalelo) -> 1 µF -> X -> 47 k -> soma.
         2. FF1: passa-baixas de 106 Hz (1,5 k, 1 µF, 15 k) -> soma. Soma o grave ao sinal.
         3. FF2 (o sinal limpo): 5,1 k || 68 nF, 1,5 k, 1 k + 390 nF, a outra seção do pot (quanto mais Gain, menos FF2) e, do cursor W, 27 k e 12 k + 27 nF -> soma. O cursor também
            liga ao X por 22 k + 2,2 nF, então o agudo do caminho 1 passa por aqui.
         Os caminhos 1 (do op-amp em diante) e 3 são uma rede só, resolvida por amostra (trapézio, inversa 3 x 3 e Newton no nó dos diodos).
      -> soma: a corrente dos três caminhos x (392 k || 820 pF), em +18 / -9 V (satura em +-12 V)
      -> Treble: shelving ativo de 408 Hz, +17 a -7 dB (10 k linear), também em +18 / -9 V
      -> Output: 10 k linear com 560 Ω, a carga de 100 k e o acoplamento de 4,7 µF.

    Unidade: 1,0 da amostra = 1 V no circuito. A polaridade não é modelada (soma e tone invertem, o que se cancela). Processa até 2 canais. */
struct CentauroChannel
{
    analog::Iir<1>::State hpIn {}, plus {}, ff1 {}, sum {}, tone {}, out {};
    analog::Iir<2>::State amp {};
    analog::Iir<3>::State pre {};
    double vC9 = 0.0, i9 = 0.0, vC10 = 0.0, i10 = 0.0, vD = 0.0;   // nó dos diodos: capacitores (tensão e corrente) e a tensão dele
    double vC4 = 0.0, i4 = 0.0, vC6 = 0.0, i6 = 0.0, vC11 = 0.0, i11 = 0.0, vC12 = 0.0, i12 = 0.0;   // capacitores do FF2
};

class Centauro : public PedalBase<Centauro, CentauroChannel, centauroOsOrder>
{
public:
    // Knobs de 0 a 1, como no pedal. Suavizados.
    void setGain (float knob) noexcept   { gain.setTargetValue (juce::jlimit (0.0f, 1.0f, knob)); }
    void setTreble (float knob) noexcept { treble.setTargetValue (juce::jlimit (0.0f, 1.0f, knob)); }
    void setOutput (float knob) noexcept { output.setTargetValue (juce::jlimit (0.0f, 1.0f, knob)); }

    /** Resposta de pequeno sinal (diodos quase desligados) do circuito, pela fórmula. Os testes comparam o DSP com ela. */
    static std::complex<double> linearResponse (double hz, float gain, float treble, float output);

    /** Só o caminho limpo (FF1 + FF2, com o op-amp do ganho mudo), pela fórmula: o que o Gain não deixa o clipe apagar. */
    static std::complex<double> cleanResponse (double hz, float gain, float treble, float output);

    static constexpr double voltsPerUnit = 1.0;

private:
    friend class PedalBase<Centauro, CentauroChannel, centauroOsOrder>;
    using Channel = CentauroChannel;

    void prepareFilters();
    void snap() noexcept;
    bool isMoving() noexcept { return gain.isSmoothing() || treble.isSmoothing() || output.isSmoothing(); }
    void updateFilters (int baseSamples) noexcept;
    double tickOs (Channel& s, double x) noexcept;
    void setGainFilters (double g) noexcept;
    void setToneFilter (double t) noexcept;
    void setOutputFilter (double o) noexcept;

    analog::Iir<1> hpIn, plus, ff1, sum, tone, out;
    analog::Iir<2> amp;
    analog::Iir<3> pre;
    // rede dos diodos + FF2: capacitores em trapézio na taxa sobreamostrada (r = T / 2C, ou g = 2C / T; g com o resistor em série), a inversa simétrica dos nós E, W e X e a carga vista do D
    double r9 = 0.0, g1 = 0.0, r6 = 0.0, g6 = 0.0, r12 = 0.0, g12 = 0.0, r11 = 0.0, g11 = 0.0, g4 = 0.0, g10 = 0.0;
    double mEE = 0.0, mEW = 0.0, mEX = 0.0, mWW = 0.0, mWX = 0.0, mXX = 0.0, gLoad = 0.0;
    juce::SmoothedValue<float> gain { 0.5f }, treble { 0.5f }, output { 0.5f };
    float lastGain = -1.0f, lastTreble = -1.0f, lastOutput = -1.0f;
};
