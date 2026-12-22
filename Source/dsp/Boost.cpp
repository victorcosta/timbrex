#include "Boost.h"

namespace
{
    using namespace analog;
    using C = std::complex<double>;

    // Componentes: análise do ElectroSmash do MXR MicroAmp (nomes do esquema deles). R5 é o pot de ganho de 500 k, que aqui vem do ganho em dB (ver `Boost::gainResistance`).
    constexpr double C1 = 0.1e-6, R2 = 10.0e6;              // entrada: acoplamento e polarização do "+" (R1, 22 M, fica antes do C1 e só carrega a fonte)
    constexpr double R4 = 56.0e3, C2 = 47.0e-12;            // realimentação (topo)
    constexpr double R6 = 2.7e3, C3 = 4.7e-6;               // perna ao terra, depois do pot: o C3 faz o ganho em CC ser 1
    constexpr double C5 = 15.0e-6, R9 = 470.0, R10 = 10.0e3;   // saída: acoplamento, e o divisor R9 (série) / R10 (paralelo)
    constexpr double tauIn = C1 * R2, tauOut = C5 * R10;    // 0,16 Hz e 1,06 Hz (a mesma conta do ElectroSmash: C5 com R10)
    constexpr double outGain = R10 / (R9 + R10);            // 0,955 (-0,40 dB), com a saída sem carga

    // Op-amp TL061 (TI SLOS074, TL06x), nos valores típicos: GBW 1 MHz e slew 3,5 V/us (a ±15 V). CALIBRAÇÃO, o que não é do datasheet: o datasheet dá a excursão
    // de saída a ±15 V (±13,5 V típico com 10 k) e uma curva contra a alimentação; a 9 V ela vira ~1,5 V dos trilhos, ou seja ±3,0 V em torno do Vref (4,5 V). Os
    // trilhos são simétricos de propósito (sem dado da assimetria desta unidade) e a curva de saturação é a do Rato: o integrador do op-amp preso nos trilhos.
    // Na conferência do texto do datasheet baixado (o PDF não é legível por máquina) só a existência do gráfico "Maximum Peak Output Voltage" foi verificada;
    // GBW e slew são os valores de memória da tabela de características elétricas e valem como aproximação até alguém conferir na folha.
    const Boost::OpAmp tl061 { "TL061", 1.0e6, 3.5e6, 3.0, -3.0 };

    // Entrada e saída: um passa-altas de um polo cada
    Tf highPass (double tau) { return { Poly (0.0, tau), pole (tau) }; }

    // Realimentação, da saída ao "-": F = Zg / (Zg + Zf), Zg = r5 + R6 + 1/(s C3), Zf = R4 || 1/(s C2)
    //   = (1 + s (r5 + R6) C3)(1 + s R4 C2) / ((1 + s (r5 + R6) C3)(1 + s R4 C2) + s C3 R4)
    Tf feedbackTf (double r5)
    {
        const Poly z = pole ((r5 + R6) * C3) * pole (R4 * C2);
        return { z, z + Poly (0.0, C3 * R4) };
    }
}

const Boost::OpAmp& Boost::opAmp() noexcept { return tl061; }

double Boost::gainResistance (double gainDb)
{
    // ganho do estágio (1 + R4 / (R5 + R6)) vezes o divisor de saída = o ganho pedido
    const double stage = std::pow (10.0, juce::jlimit (0.0, (double) maxGainDb, gainDb) / 20.0) / outGain;
    return juce::jmax (0.0, R4 / (stage - 1.0) - R6);
}

std::complex<double> Boost::ampGain (double hz, float gainDb, double gbwHz)
{
    const C s (0.0, juce::MathConstants<double>::twoPi * hz);
    const double rg = gainResistance (gainDb) + R6;
    const C zg = rg + 1.0 / (s * C3), zf = R4 / (1.0 + s * R4 * C2);
    const C f = zg / (zg + zf);
    return 1.0 / (f + (gbwHz > 0.0 ? s / (juce::MathConstants<double>::twoPi * gbwHz) : C (0.0)));
}

std::complex<double> Boost::linearResponse (double hz, float gainDb)
{
    const C s (0.0, juce::MathConstants<double>::twoPi * hz);
    return s * tauIn / (1.0 + s * tauIn) * ampGain (hz, gainDb, tl061.gbwHz) * outGain * (s * tauOut / (1.0 + s * tauOut));
}

void Boost::prepareFilters()
{
    gain.reset (sampleRate, 0.05);
    gain.setCurrentAndTargetValue (gain.getTargetValue());
    const double K = 2.0 * osRate;
    in.set (highPass (tauIn), K);
    out.set (highPass (tauOut), K);
    halfT = 0.5 / osRate;
    slew = tl061.slewVps;
    invVlin = juce::MathConstants<double>::twoPi * tl061.gbwHz / slew;
    railHi = tl061.railHi;
    railLo = tl061.railLo;
    lastGain = -1.0f;
}

void Boost::snap() noexcept
{
    gain.setCurrentAndTargetValue (gain.getTargetValue());
    setFeedback (gain.getCurrentValue());
}

void Boost::setFeedback (double db) noexcept
{
    fb.set (feedbackTf (gainResistance (db)), 2.0 * osRate);
    lastGain = (float) db;
}

void Boost::updateFilters (int baseSamples) noexcept
{
    if (const float g = gain.skip (baseSamples); ! juce::exactlyEqual (g, lastGain))
        setFeedback (g);
}

double Boost::tickOs (Channel& s, double x) noexcept
{
    // Op-amp: a saída é o estado do integrador (como no op-amp com compensação Miller), presa nos trilhos. Preso, a derivada é zero.
    const double vPlus = in.process (x, s.in);
    const double hist = fb.history (s.fb), b0 = fb.b[0];
    const double vFree = analog::solveOpAmp (s.vo, s.u, vPlus, hist, b0, halfT, slew, invVlin);
    const double vo = juce::jlimit (railLo, railHi, vFree);
    double u = slew * std::tanh ((vPlus - hist - b0 * vo) * invVlin);
    if ((vo >= railHi && u > 0.0) || (vo <= railLo && u < 0.0))
        u = 0.0;
#ifdef TIMBREX_TESTING
    probe.maxOut = juce::jmax (probe.maxOut, vo);
    probe.minOut = juce::jmin (probe.minOut, vo);
#endif
    analog::Iir<2>::push (vo, b0 * vo + hist, s.fb);
    s.vo = vo;
    s.u = u;
    return out.process (vo, s.out) * outGain;
}
