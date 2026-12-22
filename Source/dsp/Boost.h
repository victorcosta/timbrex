#pragma once

#include "PedalBase.h"

#include <complex>

/** Ordem do oversampling (0 = nenhum, 1 = 2x, 2 = 4x), escolhida por medida (ganho 26 dB, seno de 0,25 V, que prende o op-amp no trilho, aliasing até 20 kHz a 1,23 / 2,21 / 3,31 kHz;
    erro de pequeno sinal em 10 e 16 kHz; CPU de um bloco de 128 com L = R a 48 kHz; latência): 1x -47,8 / -41,5 / -35,7 dB, 1,6 dB, 7 us, 0 (reprova: erro de resposta e aliasing);
    2x -61,5 / -55,0 / -48,9 dB, 0,24 dB, 16 us, 4 amostras; 4x -74,8 / -66,3 / -63,0 dB, 0,05 dB, 27 a 36 us (1,0 a 1,35 %), 6 amostras. Fica 4x: abaixo de 20 dB o circuito é linear (aliasing < -140 dB),
    mas com +26 dB uma guitarra normal já prende o op-amp no trilho, e a 2x o aliasing ficava em -49 dB a 3,3 kHz (a 4x, -63 dB). O teste do Boost (testBoost) mede de novo se a ordem mudar. */
inline constexpr int boostOsOrder = 2;

/** Boost: o impulsionador limpo do MXR Micro Amp, componente a componente. Um op-amp não inversor com o ganho num pot (0 a 26 dB), sem tone e sem diodos:
    limpo com folga em ganho baixo e, empurrado, o op-amp bate nos trilhos (o "levemente sujo" do boost, sem diodos).
    Fonte: análise e esquema do ElectroSmash (https://www.electrosmash.com/mxr-microamp; só os valores dos componentes, dados) e o datasheet do TL061 (TI, SLOS074).
    O que é calibração está em Boost.cpp. O boost do JHS AT+ não tem esquema nem valores públicos e não é modelado.

    entrada (0,1 µF / 10 M de polarização: graves abaixo de ~0,16 Hz)
      -> TL061 não inversor: 1 + Zf / Zg, Zf = 56 k || 47 pF, Zg = Gain (pot de 500 k, aqui calculado em dB) + 2,7 k + 4,7 µF. O op-amp é o polo
         dominante (GBW), com a entrada diferencial em tanh (slew) e a saída presa pelos trilhos: o laço fechado é resolvido por amostra (`analog::solveOpAmp`,
         o mesmo do Rato), então a resposta, o slew e a saturação vêm dos mesmos dados do componente
      -> saída: 15 µF e 470 ohm em série, 10 k ao terra (graves abaixo de ~1 Hz) = divisor de -0,40 dB, com a saída sem carga.

    Controle: o ganho em dB na faixa de passagem (0 a +26 dB, o do circuito inteiro com o divisor de saída); a resistência do pot sai da fórmula do ganho. O pedal tem
    um pot de 500 k que só chega a ~+0,5 dB; aqui o pot vai até 1,2 M para o 0 dB ser unitário (sem coloração).

    Unidade: 1,0 da amostra = 1 V no circuito. Processa até 2 canais. */
struct BoostChannel
{
    analog::Iir<1>::State in {}, out {};   // acoplamentos de entrada e de saída
    analog::Iir<2>::State fb {};           // realimentação: da saída do op-amp ao seu "-"
    double vo = 0.0, u = 0.0;              // op-amp: saída (em torno do Vref) e a corrente da entrada diferencial do passo anterior
};

class Boost : public PedalBase<Boost, BoostChannel, boostOsOrder>
{
public:
    static constexpr float maxGainDb = 26.0f;

    /** Dados do op-amp (fontes em Boost.cpp). Trilhos em volts em torno do Vref, slew em V/s. */
    struct OpAmp { const char* name; double gbwHz, slewVps, railHi, railLo; };
    static const OpAmp& opAmp() noexcept;

    /** Ganho na faixa de passagem em dB, de 0 a `maxGainDb`. Suavizado (rampa de 50 ms, em dB). */
    void setGainDb (float db) noexcept { if (std::isfinite (db)) gain.setTargetValue (juce::jlimit (0.0f, maxGainDb, db)); }   // NaN/Inf do host: ignora

    /** Resposta de pequeno sinal (op-amp linear) do circuito, pela fórmula. Os testes comparam o DSP com ela. */
    static std::complex<double> linearResponse (double hz, float gainDb);

    /** Só o estágio do op-amp, pela fórmula: 1 / (F + s / wT), F = a realimentação. `gbwHz` = 0 é o op-amp ideal (ganho 1 + Zf / Zg). */
    static std::complex<double> ampGain (double hz, float gainDb, double gbwHz);

    /** A resistência do pot de ganho (ohms) que dá `gainDb` na faixa de passagem. */
    static double gainResistance (double gainDb);

#ifdef TIMBREX_TESTING
    /** Só no build de teste (escrita na thread de áudio): extremos que o op-amp atingiu desde o último `resetProbe` (todos os canais). */
    struct Probe { double maxOut = 0.0, minOut = 0.0; };
    Probe getProbe() const noexcept { return probe; }
    void resetProbe() noexcept { probe = {}; }
#endif

    static constexpr double voltsPerUnit = 1.0;

private:
    friend class PedalBase<Boost, BoostChannel, boostOsOrder>;
    using Channel = BoostChannel;

    void prepareFilters();
    void snap() noexcept;
    bool isMoving() noexcept { return gain.isSmoothing(); }
    void updateFilters (int baseSamples) noexcept;
    double tickOs (Channel& s, double x) noexcept;
    void setFeedback (double db) noexcept;

    analog::Iir<1> in, out;
    analog::Iir<2> fb;
    double halfT = 0.0, slew = 0.0, invVlin = 0.0, railHi = 0.0, railLo = 0.0;
    juce::SmoothedValue<float> gain { 6.0f };
    float lastGain = -1.0f;
#ifdef TIMBREX_TESTING
    Probe probe;
#endif
};
