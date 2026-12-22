#pragma once

#include "PedalBase.h"

#include <complex>

/** Ordem do oversampling (1 = 2x, 2 = 4x), escolhida por medida (Distortion no máximo, Filter no mínimo, 0,25 V, aliasing até 20 kHz a 1,23 / 2,21 / 3,31 kHz,
    CPU de um bloco de 128 com L = R a 48 kHz): 2x dá -35 / -29 / -31 dB (Vintage; reprova) a 34 us; 4x dá -56 / -57 / -45 dB (Modern -52 / -52 / -48) a 66 us;
    8x dá -78 / -68 / -60 dB a 126 us. Fica 4x: tão limpo quanto o Centauro e o ODC, e 8x dobra a CPU para um ganho que ninguém ouve. */
inline constexpr int ratoOsOrder = 2;

/** Rato: modelo do circuito do distortion de op-amp com diodos ao terra (Pro Co RAT e RAT 2), componente a componente.
    Fontes: esquema da simulação do RAT 2 no LTSpice (JoshFalejczyk, GitHub), que parte da análise do ElectroSmash e do esquema de
    versões do Aron Nelson; datasheets do LM308 (TI/National, SNOSBS5A) e do OP07 (TI, SLOS099H). O que é calibração está em Rato.cpp.

    entrada (22 nF; 1 M de polarização; 1 k + 1 nF antes do +: graves abaixo de ~7 Hz)
      -> op-amp não inversor: 1 + Zf / Zi, Zf = Distortion (100 k A) || 100 pF, Zi = (560 Ω + 4,7 µF) || (47 Ω + 2,2 µF).
         O op-amp é o polo dominante (GBW), com a entrada diferencial em tanh (slew) e a saída presa pelos trilhos: o laço fechado é
         resolvido por amostra (trapézio + Newton), então a resposta, o slew e a saturação vêm dos mesmos dados do componente.
      -> 4,7 µF + 1 k e o clipe: 2 diodos 1N4148 antiparalelos ao terra (nó resolvido por trapézio + Newton, PedalBase.h)
      -> Filter: 1,5 k + pot de 100 k A (aumenta no sentido horário) e 3,3 nF; 22 nF + 1 M até o gate do JFET (carga do filtro)
      -> seguidor JFET (2N5458) e Volume (100 k A).

    Chave Vintage / Modern: só o op-amp muda (a mesma arquitetura): LM308 com 30 pF de compensação, ou OP07 (dados em Rato.cpp).

    Unidade: 1,0 da amostra = 1 V no circuito. Processa até 2 canais. */
struct RatoChannel
{
    analog::Iir<2>::State in {}, load {}, gate {};   // entrada; admitância do filtro vista do nó dos diodos; tensão no gate do JFET
    analog::Iir<3>::State fb {};                     // realimentação: da saída do op-amp ao seu "-"
    double vo = 0.0, u = 0.0;                        // op-amp: saída (em torno do Vref) e a corrente da entrada diferencial do passo anterior
    double vC7 = 0.0, i7 = 0.0, vD = 0.0;            // nó dos diodos: capacitor de acoplamento, corrente do ramo e tensão
};

class Rato : public PedalBase<Rato, RatoChannel, ratoOsOrder>
{
public:
    enum class Mode { vintage, modern };

    /** Dados do op-amp de cada modo (fontes em Rato.cpp). Trilhos em volts em torno do Vref, slew em V/s. */
    struct OpAmp { const char* name; double gbwHz, slewVps, railHi, railLo; };
    static const OpAmp& opAmp (Mode m) noexcept;

    // Knobs de 0 a 1, como no pedal. Suavizados. A chave de modo é uma rampa de 50 ms entre os dois conjuntos de parâmetros do op-amp.
    void setDistortion (float knob) noexcept { distortion.setTargetValue (juce::jlimit (0.0f, 1.0f, knob)); }
    void setFilter (float knob) noexcept     { filter.setTargetValue (juce::jlimit (0.0f, 1.0f, knob)); }
    void setVolume (float knob) noexcept     { volume.setTargetValue ((float) analog::audioTaper (knob)); }
    void setMode (Mode m) noexcept           { mode.setTargetValue (m == Mode::modern ? 1.0f : 0.0f); }

    /** Resposta de pequeno sinal (diodos quase desligados, op-amp linear) do circuito, pela fórmula. Os testes comparam o DSP com ela. */
    static std::complex<double> linearResponse (double hz, float distortion, float filter, float volume, Mode mode);

    /** Só o estágio do op-amp, pela fórmula: 1 / (F + s / wT), F = a realimentação. `gbwHz` = 0 é o op-amp ideal (ganho 1 + Zf / Zi). */
    static std::complex<double> ampGain (double hz, float distortion, double gbwHz);

#ifdef TIMBREX_TESTING
    /** Só no build de teste (escrita na thread de áudio): extremos que o op-amp atingiu desde o último `resetProbe` (todos os canais). */
    struct Probe { double maxSlewVps = 0.0, maxOut = 0.0, minOut = 0.0; };
    Probe getProbe() const noexcept { return probe; }
    void resetProbe() noexcept { probe = {}; }
#endif

    static constexpr double voltsPerUnit = 1.0;

private:
    friend class PedalBase<Rato, RatoChannel, ratoOsOrder>;
    using Channel = RatoChannel;

    void prepareFilters();
    void snap() noexcept;
    bool isMoving() noexcept { return distortion.isSmoothing() || filter.isSmoothing() || volume.isSmoothing() || mode.isSmoothing(); }
    void updateFilters (int baseSamples) noexcept;
    double tickOs (Channel& s, double x) noexcept;
    void setDistortionFilter (double d) noexcept;
    void setFilterFilters (double f) noexcept;
    void setOpAmp (double m) noexcept;

    analog::Iir<2> in, load, gate;
    analog::Iir<3> fb;
    double r7 = 0.0, g1 = 0.0, halfT = 0.0;   // trapézio do capacitor de 4,7 µF, e meio passo
    double slew = 0.0, invVlin = 0.0, railHi = 0.0, railLo = 0.0;   // op-amp na posição atual da chave
    juce::SmoothedValue<float> distortion { 0.5f }, filter { 0.5f }, volume { 0.1f }, mode { 0.0f };   // volume guarda o ganho do pot
    float lastDistortion = -1.0f, lastFilter = -1.0f, lastMode = -1.0f;
    double volumeGain = 0.1;
#ifdef TIMBREX_TESTING
    Probe probe;
#endif
};
