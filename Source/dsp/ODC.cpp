#include "ODC.h"

namespace
{
    using namespace analog;

    // Componentes: esquema do Analog Is Not Dead (versão com o 1N34A). Pots: Drive 500 k A, Tone 10 k, Volume 500 k A (kits de clone;
    // o artigo simula o Drive com 1 M linear).
    constexpr double C1 = 22.0e-9, R3 = 10.0e3, R6 = 470.0e3;                    // entrada e polarização
    constexpr double R5 = 2.2e3, C4 = 100.0e-9, R8 = 18.0e3, C6 = 220.0e-12, drivePot = 500.0e3;   // op-amp 1
    constexpr double R9 = 10.0e3, C7 = 10.0e-9, R10 = 10.0e3, R12 = 220.0e3;     // até o clipe e depois dele
    constexpr double R13 = 150.0e3, C9 = 220.0e-12, R11 = 39.0e3, C8 = 100.0e-9; // op-amp 2
    constexpr double C10 = 10.0e-6, R15 = 33.0e3, R14 = 22.0e3, C11 = 47.0e-9, tonePot = 10.0e3, volumePot = 500.0e3;   // tone, chave HP/LP e Volume
    constexpr double opampSwing = 3.5;                                           // TL082 a 9 V: ~±3,5 V em torno do Vref
    constexpr double gLoad = 1.0 / (R10 + R12), divider = R12 / (R10 + R12);     // o nó do clipe vê 230 k até o Vref; a entrada do op-amp 2 vê 0,957

    // Clipe entre o nó (relativo ao Vref) e o Vref. CALIBRAÇÃO: o esquema do artigo dá M1 com porta e dreno no Vref e a fonte no nó (negativo: canal,
    // positivo: diodo do corpo); a curva simulada no artigo (+0,6 V / -1,0 V) fixa o limiar em ~0,9 V e K = 0,125 A/V². Um 2N7000 de
    // datasheet tem limiar típico de 2,1 V (0,8 a 3 V): é a constante que decide a assimetria. M2 + D1 só conduzem acima do diodo do corpo de M1: omitidos.
    constexpr double bodyIs = 1.0e-14, bodyVt = 0.02585;                         // diodo do corpo (positivo)
    constexpr double Vth = 0.9, slopeVt = 1.5 * 0.02585, K = 0.125;              // canal do MOSFET (negativo): lei EKV, quadrática acima do limiar
    constexpr double chanIk = 0.5 * K * (2.0 * slopeVt) * (2.0 * slopeVt);

    // i = corrente que sai do nó para o Vref; di = derivada. Crescente em v.
    void clipNetwork (double v, double& i, double& di) noexcept
    {
        const double eb = std::exp (v / bodyVt);
        const double w = (-v - Vth) / (2.0 * slopeVt), ew = std::exp (w), l = std::log1p (ew), sigma = ew / (1.0 + ew);
        i = bodyIs * (eb - 1.0) - chanIk * l * l;
        di = bodyIs / bodyVt * eb + chanIk * 2.0 * l * sigma / (2.0 * slopeVt);
    }

    // Op-amp 1: 1 + Zf / Zg, Zf = Rf || C6, Zg = R5 + C4
    Tf stage1Tf (double d)
    {
        const double rf = R8 + audioTaper (d) * drivePot;
        const Poly den = pole (C6 * rf) * pole (C4 * R5);
        return { den + Poly (0.0, C4 * rf), den };
    }

    // Op-amp 2: 1 + (R13 || C9) / (R11 + C8)
    Tf stage2Tf()
    {
        const Poly den = pole (C9 * R13) * pole (C8 * R11);
        return { den + Poly (0.0, C8 * R13), den };
    }

    // Depois do op-amp 2: C10, Rs (33 k, e 22 k em paralelo na chave HP), e C11 + Tone em série com o Volume na carga
    double seriesResistance (double highPeak) { return 1.0 / (1.0 / R15 + highPeak / R14); }

    Tf postTf (double tone, double highPeak)
    {
        const double rt = tone * tonePot, rs = seriesResistance (highPeak);
        const Poly branch = pole (C11 * rt);
        const Poly hot = Poly (0.0, C10 * volumePot) * branch;
        return { hot, pole (C10 * rs) * pole (C11 * (volumePot + rt)) + hot };
    }
}

std::complex<double> ODC::linearResponse (double hz, float driveKnob, float toneKnob, float volumeKnob, bool highPeak)
{
    using C = std::complex<double>;
    const C s (0.0, juce::MathConstants<double>::twoPi * hz);

    const C hin = s * C1 * (R3 + R6) / (1.0 + s * C1 * (R3 + R6));
    const double rf = R8 + analog::audioTaper (driveKnob) * drivePot;
    const C h1 = 1.0 + (rf / (1.0 + s * C6 * rf)) / (R5 + 1.0 / (s * C4));
    const C hA = (1.0 / R9) / (1.0 / R9 + gLoad + s * C7);
    const C h2 = 1.0 + (R13 / (1.0 + s * C9 * R13)) / (R11 + 1.0 / (s * C8));

    const double rt = juce::jlimit (0.0f, 1.0f, toneKnob) * tonePot;
    const C zT = 1.0 / (1.0 / volumePot + 1.0 / (rt + 1.0 / (s * C11)));
    const C hpost = zT / (zT + seriesResistance (highPeak ? 1.0 : 0.0) + 1.0 / (s * C10));
    return hin * h1 * hA * divider * h2 * hpost * analog::audioTaper (volumeKnob);
}

void ODC::prepareFilters()
{
    for (auto* v : { &drive, &tone, &volume, &peak })
    {
        v->reset (sampleRate, 0.05);
        v->setCurrentAndTargetValue (v->getTargetValue());
    }
    const double K2 = 2.0 * osRate, tau = C1 * (R3 + R6);
    hpIn.set ({ Poly (0.0, tau), pole (tau) }, K2);
    stage2.set (stage2Tf(), K2);
    a7 = 2.0 * C7 * osRate;
    lastDrive = lastTone = lastPeak = -1.0f;
}

void ODC::snap() noexcept
{
    for (auto* v : { &drive, &tone, &volume, &peak })
        v->setCurrentAndTargetValue (v->getTargetValue());
    setDriveFilter (drive.getCurrentValue());
    setPostFilter (tone.getCurrentValue(), peak.getCurrentValue());
    volumeGain = volume.getCurrentValue();
}

void ODC::setDriveFilter (double d) noexcept
{
    stage1.set (stage1Tf (d), 2.0 * osRate);
    lastDrive = (float) d;
}

void ODC::setPostFilter (double t, double highPeak) noexcept
{
    post.set (postTf (t, highPeak), 2.0 * osRate);
    lastTone = (float) t;
    lastPeak = (float) highPeak;
}

void ODC::updateFilters (int baseSamples) noexcept
{
    if (const float d = drive.skip (baseSamples); ! juce::exactlyEqual (d, lastDrive))
        setDriveFilter (d);
    const float t = tone.skip (baseSamples), k = peak.skip (baseSamples);
    if (! juce::exactlyEqual (t, lastTone) || ! juce::exactlyEqual (k, lastPeak))
        setPostFilter (t, k);
    volumeGain = volume.skip (baseSamples);
}

double ODC::tickOs (Channel& s, double x) noexcept
{
    const double u = softLimit (stage1.process (hpIn.process (x, s.hpIn), s.stage1), opampSwing);

    // Nó do clipe: C7 dv/dt = (u - v) / R9 - v / 230 k - i_clipe (v). Trapézio + Newton (F é crescente em v).
    double v = s.vA, i = 0.0, di = 0.0;
    for (int n = 0; n < 24; ++n)
    {
        clipNetwork (v, i, di);
        const double f = a7 * (v - s.vA) - ((u - v) / R9 - gLoad * v - i) - s.gPrev;
        const double dv = juce::jlimit (-0.3, 0.3, f / (a7 + 1.0 / R9 + gLoad + di));
        v = juce::jlimit (-4.0, 4.0, v - dv);
        if (std::abs (dv) < 1.0e-12)
            break;
    }
    clipNetwork (v, i, di);
    s.gPrev = (u - v) / R9 - gLoad * v - i;
    s.vA = v;

    return post.process (softLimit (stage2.process (divider * v, s.stage2), opampSwing), s.post) * volumeGain;
}
