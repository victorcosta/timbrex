#pragma once

#include "PedalBase.h"

#include <complex>

/** Ordem do oversampling (1 = 2x, 2 = 4x), escolhida por medida: ver o teste do Yellow Distortion (aliasing e CPU) e o ROADMAP (TBX-716). */
inline constexpr int yellowOsOrder = 2;

/** Yellow Distortion: o Boss DS-1 (revisão pós-1994, esquema "DS1-A"), componente a componente, e a chave Standard / Custom do DS-1W (Waza Craft).
    O Standard é o DS-1. O Custom não é o DS-1W inteiro: é o DS-1 mais as mudanças da posição Custom do DS-1W (clipe, realimentação do op-amp, tone e
    Level) lidas de um esquema traçado por amador, com aproximações (op-amp discreto modelado como o NJM2904, capacitores SMD sem valor no traçado, diodos
    genéricos, R36 + C26 e o C28 de 1 µF não modelados).
    Fontes (detalhes e o que é calibração em YellowDist.cpp):
      - DS-1: análise e esquema "DS1-A" do ElectroSmash (https://www.electrosmash.com/posts/boss-ds1-distortion-anaysis/);
      - DS-1W: esquema traçado por dylan159 no freestompboxes (https://www.freestompboxes.org/viewtopic.php?t=32664), fonte única e amadora;
      - NJM2904 (Nisshinbo): GBW e slew do op-amp.

    entrada (buffer; 47 nF / 470 k: ~7 Hz)
      -> booster Q2 (2SC2240) em emissor comum com realimentação em derivação (R7 470 k + C4 250 pF), R8 10 k no coletor, R9 22 ohm no emissor; entra por
         C2 0,47 µF + C3 47 nF (R4 100 k, R5 100 k): modelo de Ebers-Moll completo (satura de forma assimétrica), resolvido por amostra (Newton 3x3);
         sai por C5 68 nF / R10 100 k
      -> op-amp não inversor: 1 + Zf / Zg, Zf = Distortion (100 k linear, a parte do cursor à saída) || 100 pF, Zg = 4,7 k + 0,47 µF + o resto do pot.
         O op-amp é o polo dominante (GBW) com a entrada diferencial em tanh (slew) e a saída presa pelos trilhos; laço resolvido por amostra
         (`analog::solveOpAmp`, o mesmo do Rato)
      -> 2,2 k + 0,47 µF e o clipe: 1 par de 1N4148 antiparalelos ao Vref (`analog::solveDiodeChain`), com 10 nF e o tone em paralelo
      -> tone (passa-baixas 6,8 k / 0,1 µF e passa-altas 22 nF / 2,2 k + 6,8 k; pot de 20 k) e Level (100 k linear)
      -> buffer de saída (47 nF / 500 k; 1 µF / 100 k).

    Chave Standard / Custom: o Standard é o circuito acima. O Custom muda o clipe (2 pares de diodos em série com 470 ohm e R40 + R44 de série), a
    realimentação do op-amp (R43 + C30 em paralelo com o topo do pot, ligados depois do R40, que é o mesmo R40 da série do clipe, e sem o C7), o tone (33 nF e
    68 nF) e o Level (carga de 47 k no cursor). Cada estágio do Custom está marcado em YellowDist.cpp como "conferido no esquema" ou "aproximação", com a
    fonte: o op-amp discreto dele, o C30 e os diodos não puderam ser validados por inteiro. A troca é uma rampa de 50 ms.

    Unidade: 1,0 da amostra = 1 V no circuito. Processa até 2 canais. */
struct YellowChannel
{
    analog::Iir<1>::State in {};
    analog::Iir<2>::State out {}, hpOut {};   // tone + Level (do nó dos diodos à saída do pot) e os acoplamentos do buffer de saída
    analog::Iir<3>::State load {};            // admitância (10 nF + tone) vista do nó dos diodos
    double fbV7 = 0.0, fbI7 = 0.0, fbV8 = 0.0, fbI8 = 0.0, fbV30 = 0.0, fbI30 = 0.0;   // realimentação do op-amp: capacitores C7, C8 e C30 (tensão e corrente)
    double b = 0.0, c = 0.0, e = 0.0;         // booster: base, coletor e emissor (V, absolutos)
    double vC2 = 0.0, i2 = 0.0, vC3 = 0.0, i3 = 0.0, vC4 = 0.0, i4 = 0.0, vC5 = 0.0, i5 = 0.0;   // capacitores do booster (trapézio): tensão e corrente
    double vo = 0.0, u = 0.0;                 // op-amp: saída (em torno do Vref) e a corrente da entrada diferencial do passo anterior
    double vC9 = 0.0, i9 = 0.0;               // nó dos diodos: capacitor de acoplamento (tensão e corrente; a corrente é a do clipe, que o R40 do Custom também lê)
    double v = 0.0, iDiodes = 0.0, gDiodes = 0.0;   // nó dos diodos da amostra anterior: tensão, corrente e condutância da cadeia (o R40 do Custom acopla o clipe à realimentação)
};

class YellowDist : public PedalBase<YellowDist, YellowChannel, yellowOsOrder>
{
public:
    enum class Mode { standard, custom };

    // Knobs de 0 a 1, como no pedal (os três pots são lineares no esquema). Suavizados. A chave é uma rampa de 50 ms.
    void setDistortion (float knob) noexcept { distortion.setTargetValue (juce::jlimit (0.0f, 1.0f, knob)); }
    void setTone (float knob) noexcept       { tone.setTargetValue (juce::jlimit (0.0f, 1.0f, knob)); }
    void setLevel (float knob) noexcept      { level.setTargetValue (juce::jlimit (0.0f, 1.0f, knob)); }
    void setMode (Mode m) noexcept           { mode.setTargetValue (m == Mode::custom ? 1.0f : 0.0f); }

    /** Resposta de pequeno sinal (diodos quase desligados, booster e op-amp lineares no ponto de repouso) do circuito, pela fórmula. Os testes
        comparam o DSP com ela. */
    static std::complex<double> linearResponse (double hz, float distortion, float tone, float level, Mode mode);

    /** Só o booster (da fonte, depois do buffer, à entrada + do op-amp), pela fórmula nodal em torno do ponto de repouso. */
    static std::complex<double> boosterResponse (double hz);

    /** Só o estágio do op-amp, pela fórmula (com o GBW; `gbwHz` = 0 é o op-amp ideal). */
    static std::complex<double> ampGain (double hz, float distortion, Mode mode, double gbwHz);

    /** Só o tone + Level (do nó dos diodos à saída do pot, com a carga do buffer), pela fórmula. */
    static std::complex<double> toneResponse (double hz, float tone, float level, Mode mode);

    /** Ponto de repouso do booster (V): base, coletor, emissor. Para os testes. */
    struct Bias { double b, c, e; };
    static Bias boosterBias();

#ifdef TIMBREX_TESTING
    /** Só no build de teste (escrita na thread de áudio): extremos que a saída do booster (entrada + do op-amp), o op-amp e o nó dos diodos atingiram desde o último `resetProbe` (todos os canais). */
    struct Probe { double plusMax = 0.0, plusMin = 0.0, opMax = 0.0, opMin = 0.0, nodeMax = 0.0, nodeMin = 0.0; };
    Probe getProbe() const noexcept { return probe; }
    void resetProbe() noexcept { probe = {}; }
#endif

    static constexpr double voltsPerUnit = 1.0;

private:
    friend class PedalBase<YellowDist, YellowChannel, yellowOsOrder>;
    using Channel = YellowChannel;

    void prepareFilters();
    void snap() noexcept;
    Channel restState() const noexcept { return rest; }
    bool isMoving() noexcept { return distortion.isSmoothing() || tone.isSmoothing() || level.isSmoothing() || mode.isSmoothing(); }
    void updateFilters (int baseSamples) noexcept;
    double tickOs (Channel& s, double x) noexcept;
    void setFeedback (double d, double m) noexcept;
    void setNode (double m) noexcept;
    void setToneFilters (double t, double l, double m) noexcept;

    analog::Iir<1> in;
    analog::Iir<2> out, hpOut;
    analog::Iir<3> load;
    // booster: constantes da taxa sobreamostrada (condutâncias dos capacitores no trapézio) e o ponto de repouso
    double g2 = 0.0, g3 = 0.0, g4 = 0.0, gs = 0.0, beta = 0.0, r5 = 0.0, g5 = 0.0;
    Channel rest;   // estado de repouso (booster no ponto DC, capacitores carregados)
    // op-amp
    double halfT = 0.0, slew = 0.0, invVlin = 0.0;
    // realimentação do op-amp: a rede física com os estados dos capacitores (o Distortion mexe nas resistências, os capacitores seguem carregados),
    // resolvida em forma fechada: V(-) = (fbB0a + fbB0b alpha) V(saída) + histórico
    double fbYt = 0.0, fbG7 = 0.0, fbG8 = 0.0, fbR8 = 0.0, fbG30 = 0.0, fbR30 = 0.0, fbS = 0.0, fbB0a = 0.0, fbB0b = 0.0, fbInvD = 0.0;
    // nó dos diodos (na posição atual da chave)
    double r9 = 0.0, g1 = 0.0, chainPairs = 1.0, chainR = 0.0;
    juce::SmoothedValue<float> distortion { 0.5f }, tone { 0.5f }, level { 0.5f }, mode { 0.0f };
    float lastDistortion = -1.0f, lastTone = -1.0f, lastLevel = -1.0f, lastMode = -1.0f;
#ifdef TIMBREX_TESTING
    Probe probe;
#endif
};
