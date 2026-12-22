#pragma once

#include "PedalBase.h"

#include <complex>

/** Ordem do oversampling (1 = 2x), escolhida por medida de aliasing e CPU (ver o teste do Centauro). */
inline constexpr int centauroOsOrder = 2;

/** Centauro: modelo do circuito do overdrive transparente (Klon Centaur), componente a componente.
    Fontes: análise do ElectroSmash (estágios, ganhos e filtros) e o código do ChowCentaur de Jatin Chowdhury
    (BSD-3-Clause, compatível com a AGPL-3), de onde vêm os valores dos componentes. A topologia foi refeita aqui em
    funções de transferência exatas (bilinear), sem copiar o código dele. O que é calibração está em Centauro.cpp.

    entrada: buffer (0,1 µF / 1 M: graves abaixo de ~1,6 Hz)
      -> três caminhos (o pot Gain, 100 k duplo A, age nos caminhos 1 e 3):
         1. op-amp não-inversor: 1 + (422 k || 390 pF) / (R10b + 15 k || 82 nF), R10b = 2 k + a parte do pot; satura em +-3,5 V;
            depois 1 µF + 1 k -> nó dos diodos de germânio para o terra (1N34A, antiparalelo) -> 1 µF + 47 k -> soma.
            Resolvido por amostra (trapézio + Newton) nos dois capacitores e nos diodos.
         2. FF1: passa-baixas de 106 Hz (1,5 k, 1 µF, 15 k) -> soma. Soma o grave ao sinal.
         3. FF2: rede de 4 capacitores a partir do buffer, com a outra seção do pot Gain: quanto mais Gain, menos FF2.
      -> soma: a corrente dos três caminhos x (392 k || 820 pF), em +18 / -9 V (satura em +-12 V)
      -> Treble: shelving ativo de 408 Hz, +17 a -7 dB (10 k linear), também em +18 / -9 V
      -> Output: 10 k log com 560 Ω, a carga de 100 k e o acoplamento de 4,7 µF.

    Unidade: 1,0 da amostra = 1 V no circuito. A polaridade não é modelada (soma e tone invertem, o que se cancela). Processa até 2 canais. */
struct CentauroChannel
{
    analog::Iir<1>::State hpIn {}, ff1 {}, sum {}, tone {}, out {};
    analog::Iir<2>::State amp {};
    analog::Iir<3>::State pre {};
    analog::Iir<5>::State ff2 {};
    double vC9 = 0.0, i1 = 0.0, vC10 = 0.0, i2 = 0.0, vD = 0.0;   // nó dos diodos: capacitores, correntes e tensão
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

    /** Só o caminho limpo (FF1 + FF2), pela fórmula: o que o Gain não deixa o clipe apagar. */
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

    analog::Iir<1> hpIn, ff1, sum, tone, out;
    analog::Iir<2> amp;
    analog::Iir<3> pre;
    analog::Iir<5> ff2;
    double r9 = 0.0, r10 = 0.0, g1 = 0.0, g2 = 0.0;   // trapézio dos dois capacitores do nó dos diodos, na taxa sobreamostrada
    juce::SmoothedValue<float> gain { 0.5f }, treble { 0.5f }, output { 0.5f };
    float lastGain = -1.0f, lastTreble = -1.0f, lastOutput = -1.0f;
};
