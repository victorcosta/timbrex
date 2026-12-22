#include "Boost.h"

namespace
{
    using namespace analog;
    using C = std::complex<double>;

    // Componentes: análise do ElectroSmash do MXR MicroAmp (nomes do esquema deles). R5 é o pot de ganho de 500 k, que aqui vem do ganho em dB (ver `Boost::gainResistance`).
    constexpr double C1 = 0.1e-6, R2 = 10.0e6;              // entrada: acoplamento e polarização do "+" (R1, 22 M, fica antes do C1 e só carrega a fonte)
    constexpr double R4 = 56.0e3, C2 = 47.0e-12;            // realimentação (topo)
    constexpr double R6 = 2.7e3, C3 = 4.7e-6;               // perna ao terra, depois do pot: o C3 faz o ganho em CC ser 1
    // Saída: C5 e R9 em série com a saída do op-amp e R10 ao terra (o ElectroSmash escreve Zout = R10 || (R9 + Zop) e Gv = (1 + R4 / (R5 + R6)) R10 / (R9 + R10)). Com a saída
    // sem carga isso é um divisor e um passa-altas só, de constante C5 (R9 + R10) (o ElectroSmash simplifica para C5 R10, por R10 >> R9: 1,06 Hz contra os 1,01 Hz daqui).
    // APROXIMAÇÃO: a posição exata de R9 em relação ao C5 não foi vista no esquema (só o texto e as fórmulas); em série com o C5, antes ou depois dele, o resultado é o mesmo.
    constexpr double C5 = 15.0e-6, R9 = 470.0, R10 = 10.0e3;
    constexpr double tauIn = C1 * R2, tauOut = C5 * (R9 + R10);   // 0,16 Hz e 1,01 Hz
    constexpr double outGain = R10 / (R9 + R10);            // 0,955 (-0,40 dB), com a saída sem carga

    // Op-amp TL061 (TI SLOS074, TL06x): GBW 1 MHz e slew 3,5 V/us. Os dois valores típicos conferem com a página do produto na TI (ti.com/product/TL061, que também dá
    // 1,5 V de folga da saída aos trilhos e alimentação total de 7 a 30 V), mas essa página não diz em que alimentação foram medidos: pela folha, de memória, é ±15 V; a 9 V
    // eles tendem a ser menores (o op-amp real, mais lento e com menos banda do que aqui; não medido). O PDF da folha não é legível por máquina aqui. `Vlin` (o limite linear do
    // slew, `slew / (2 pi GBW)`, ~0,56 V) é derivado desses dois, não vem da folha. CALIBRAÇÃO, o que não é do datasheet: a 9 V a folga de 1,5 V dos trilhos dá ±3,0 V em
    // torno do Vref (4,5 V). Os trilhos são simétricos de propósito (sem dado da assimetria desta unidade) e a curva de saturação é a do Rato: o integrador do op-amp preso nos trilhos.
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
