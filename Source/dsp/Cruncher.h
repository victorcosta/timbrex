#pragma once

#include "PedalBase.h"

#include <complex>

/** Ordem do oversampling (1 = 2x, 2 = 4x), escolhida por medida: ver o teste do Cruncher (aliasing e CPU) e o ROADMAP (TBX-718). */
inline constexpr int cruncherOsOrder = 2;

/** Cruncher: o drive "amp-in-a-box" da linhagem Marshall Guv'nor / MI Audio Crunch Box, com os controles e a chave do JHS AT (Andy Timmons):
    Volume, Drive, EQ, Air e a chave Headroom (25 W / 50 W / 100 W). O boost do AT+ não entra (é o bloco Boost, TBX-720).

    Fontes (o que é do esquema e o que é calibração para o AT está em Cruncher.cpp):
      - esquema do Madbean Turnabout ("baseado no JHS Andy Timmons / Angry Charlie"), lido da imagem publicada em
        https://prentisseffects.blogspot.com/2017/06/madbean-turnabout-jhs-mi-audio-crunchbox.html (a análise do circuito é do mesmo post);
      - Crunch Box V2 e Angry Charlie: layouts em https://tagboardeffects.blogspot.com/2012/02/mi-audio-crunch-box-v2.html e
        http://effectslayouts.blogspot.com/2017/08/jhs-angry-charlie.html (valores e tipos de pot);
      - LM833 (ON Semiconductor / ST / TI): GBW, slew e excursão; BAT41 (Vishay): tensão direta.
    O AT não tem esquema público.

    entrada (22 nF; 1 k + 1 nF antes do +; 1 M de polarização: ~7 Hz)
      -> estágio 1, op-amp não inversor: 1 + Zf / Zg, Zf = (1 k + Drive 100 k B) || 100 pF, Zg = 1 k + 220 nF (o ganho vai de 2 a ~102
         acima de 723 Hz; abaixo o ganho cai a 1). O op-amp é o polo dominante (GBW) com a entrada diferencial em tanh (slew) e a saída presa pelos
         trilhos; o laço é resolvido por amostra (`analog::solveOpAmp`) com a rede física de realimentação (os capacitores guardam o estado quando
         o Drive mexe nas resistências)
      -> o resto do pot de Drive (ele age nos dois estágios) + 100 nF + 10 k -> estágio 2, op-amp inversor de ganho 9 (Drive 0) a 100 (Drive no máximo; 1 M || 100 pF): satura nos
         trilhos
      -> C7 (2,2 µF no AT; 1 µF no Turnabout) + 470 ohm e o clipe: par de diodos antiparalelos ao terra, escolhido pela chave Headroom
         (25 W = BAT41, 50 W = LED vermelho, 100 W = sem diodos: o clipe é só o op-amp), com `analog::solveDiodeNode`
      -> EQ (reostato de 10 k, curva C, e 22 nF ao terra: passa-baixas de 723 Hz a 15 kHz) e Air (25 k linear entre o nó do EQ e 22 nF ao terra,
         com o cursor no Volume: de um segundo passa-baixas de 289 Hz até transparente) e Volume (100 k de curva A).

    A chave Headroom é uma rampa de 50 ms; como os knobs, nunca estala. Unidade: 1,0 da amostra = 1 V no circuito. Processa até 2 canais. */
struct CruncherChannel
{
    analog::Iir<2>::State in {}, load {}, out {};   // entrada; admitância do EQ + Air vista do clipe; tensão no cursor do Air
    double vo1 = 0.0, u1 = 0.0, vC3 = 0.0, i3 = 0.0, vC4 = 0.0, i4 = 0.0;   // estágio 1: saída, corrente da entrada diferencial, C3 (100 pF) e C4 (220 nF)
    double vo2 = 0.0, u2 = 0.0, vC5 = 0.0, i5 = 0.0, vC6 = 0.0, i6 = 0.0;   // estágio 2: idem, com C5 (100 nF) e C6 (100 pF)
    double vC7 = 0.0, i7 = 0.0, v = 0.0;                                      // nó do clipe: acoplamento, corrente do ramo e tensão
};

class Cruncher : public PedalBase<Cruncher, CruncherChannel, cruncherOsOrder>
{
public:
    enum class Headroom { w25, w50, w100 };

    // Knobs de 0 a 1, como no pedal (EQ e Air no sentido horário = mais agudo). Suavizados; a chave é uma rampa de 50 ms.
    void setVolume (float knob) noexcept { volume.setTargetValue ((float) analog::audioTaper (knob)); }
    void setDrive (float knob) noexcept  { drive.setTargetValue (juce::jlimit (0.0f, 1.0f, knob)); }
    void setEq (float knob) noexcept     { eq.setTargetValue (juce::jlimit (0.0f, 1.0f, knob)); }
    void setAir (float knob) noexcept    { air.setTargetValue (juce::jlimit (0.0f, 1.0f, knob)); }
    void setHeadroom (Headroom h) noexcept { headroom.setTargetValue ((float) h); }

    /** Resposta de pequeno sinal (diodos quase desligados, op-amps lineares) do circuito, pela fórmula. Os testes comparam o DSP com ela. */
    static std::complex<double> linearResponse (double hz, float drive, float eq, float air, float volume, Headroom h);

    /** Só a entrada (22 nF, 1 k + 1 nF, 1 M): do jack ao + do estágio 1. */
    static std::complex<double> inputResponse (double hz);

    /** Só o estágio 1 (op-amp não inversor) e só o estágio 2 (inversor, do op-amp 1 à saída do 2), pela fórmula; `gbwHz` = 0 é o op-amp ideal. */
    static std::complex<double> stage1Gain (double hz, float drive, double gbwHz);
    static std::complex<double> stage2Gain (double hz, float drive, double gbwHz);

    /** Do nó do clipe ao cursor do Volume (EQ e Air, com a carga de 100 k do Volume), pela fórmula. */
    static std::complex<double> toneResponse (double hz, float eq, float air);

    /** O diodo (par antiparalelo) da posição da chave; `m` de 0 (25 W) a 2 (100 W), com as posições intermediárias da rampa. Para 100 W devolve um par com
        Is quase nula (o clipe é só o op-amp). Usado pelo clipe (`setClipper`) e pelos testes. */
    static analog::Diode diode (double m) noexcept;

    /** Dados do LM833 (fontes em Cruncher.cpp). Só os trilhos foram adaptados à alimentação de 9 V; GBW e slew são os da folha a +-15 V, usados como
        aproximação a 9 V (a folha não dá esses pontos). Trilhos em volts em torno do meio da alimentação, slew em V/s. */
    struct OpAmp { double gbwHz, slewVps, railHi, railLo; };
    static const OpAmp& opAmp() noexcept;

#ifdef TIMBREX_TESTING
    /** Só no build de teste (escrita na thread de áudio): extremos que as saídas dos dois op-amps e o nó do clipe atingiram desde o último `resetProbe`
        (todos os canais), e o maior slew observado. */
    struct Probe { double s1Max = 0.0, s1Min = 0.0, s2Max = 0.0, s2Min = 0.0, nodeMax = 0.0, nodeMin = 0.0, maxSlewVps = 0.0; };
    Probe getProbe() const noexcept { return probe; }
    void resetProbe() noexcept { probe = {}; }
#endif

    static constexpr double voltsPerUnit = 1.0;

private:
    friend class PedalBase<Cruncher, CruncherChannel, cruncherOsOrder>;
    using Channel = CruncherChannel;

    void prepareFilters();
    void snap() noexcept;
    bool isMoving() noexcept { return drive.isSmoothing() || eq.isSmoothing() || air.isSmoothing() || volume.isSmoothing() || headroom.isSmoothing(); }
    void updateFilters (int baseSamples) noexcept;
    double tickOs (Channel& s, double x) noexcept;
    void setDriveNetwork (double d) noexcept;
    void setToneFilters (double e, double a) noexcept;
    void setClipper (double m) noexcept;

    analog::Iir<2> in, load, out;
    // trapézio dos capacitores (taxa sobreamostrada) e dos dois op-amps (meio passo, slew e 1 / Vlin)
    double halfT = 0.0, slew = 0.0, invVlin = 0.0, railHi = 0.0, railLo = 0.0;
    // estágio 1: g3 = 2 C3 / T, r4 = T / 2 C4, gg = perna de terra (R5 + r4); gf = 1 / (R4 + Drive) e a realimentação b01 (V(-) = b01 vo + histórico)
    double g3 = 0.0, r4 = 0.0, gg = 0.0, gf = 0.0, invS1 = 0.0, b01 = 0.0;
    // estágio 2: o Drive muda a resistência de entrada (gin)
    double r5 = 0.0, gin = 0.0, g6 = 0.0, invS2 = 0.0, b02 = 0.0;
    // nó do clipe
    double r7 = 0.0, g1 = 0.0;
    analog::Diode clip {};
    bool clipOff = false;   // 100 W: sem diodos
    juce::SmoothedValue<float> drive { 0.5f }, eq { 0.5f }, air { 0.5f }, volume { 0.1f }, headroom { 1.0f };   // volume guarda o ganho do pot
    float lastDrive = -1.0f, lastEq = -1.0f, lastAir = -1.0f, lastHeadroom = -1.0f;
    double volumeGain = 0.1;
#ifdef TIMBREX_TESTING
    Probe probe;
#endif
};