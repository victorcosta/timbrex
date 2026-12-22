#include "ODC.h"

namespace
{
    using namespace analog;

    // Componentes da revisão v1.4 (a partir do nº 16061), por duas fontes que concordam: Aion Titan (tabela da v1.1 à v1.7) e PCB Guitar Mania TOC (coluna V4). O esquema do Analog Is
    // Not Dead, usado antes, mistura revisões (10 nF no clipe é da v1.5; 100 nF no ganho, até a v1.3) e o Drive de 500 k era da v1.1 e da v1.2.
    // Volume: 500 k; a curva A (log) vem da PCB Guitar Mania, do Tone Start e do Alberto Dessì ("replaced the volume pot with a logarithmic one"). A Aion diz B (linear): INCERTO,
    // ninguém publicou a medida de uma unidade. O relato de um dono das duas (volume unitário por volta de 11 h na v1.4 e de 8 h na v1.7) bate com o A.
    constexpr double C1 = 22.0e-9, R3 = 10.0e3, R6 = 470.0e3;                    // entrada e polarização
    constexpr double R5 = 2.2e3, C4 = 68.0e-9, R8 = 18.0e3, C6 = 220.0e-12, drivePot = 1.0e6;   // op-amp 1 (Drive 1 M A)
    constexpr double R9 = 10.0e3, C7 = 1.0e-9;                                   // até o clipe (depois dele, 10 k até a entrada do op-amp 2, que não puxa corrente)
    constexpr double R13 = 150.0e3, C9 = 220.0e-12, R11 = 39.0e3, C8 = 100.0e-9; // op-amp 2
    constexpr double C10 = 1.0e-6, R15 = 33.0e3, R14 = 22.0e3, C11 = 47.0e-9, tonePot = 10.0e3, toneEnd = 1.0e3, volumePot = 500.0e3;   // tone (pot + 1 k), chave HP/LP e Volume
    // TL082 a 9 V: ~±3,5 V em torno do Vref (estimativa). Corte seco, como o de um op-amp em malha fechada: a curva suave do `softLimit` já dobrava o sinal a 3 V e, como o op-amp 2 bate no
    // trilho só de um lado (+0,85 V x 4,85), escondia de 3 a 10 dB do 2º harmônico, a marca da v1.4.
    constexpr double opampSwing = 3.5;
    double rail (double x) { return juce::jlimit (-opampSwing, opampSwing, x); }

    // Clipe entre o nó e o Vref: dois 2N7000 ligados como diodo, em sentidos opostos, um deles em série com o 1N34A. Quem conduz são os diodos do CORPO (o canal só abriria no limiar,
    // ~2,1 V típico, e o nó não passa de ~0,9 V): para baixo o de Q1 (~0,6 V), para cima o de Q2 mais o 1N34A (~0,85 V). Assimétrico: é o que a v1.4 tem de próprio.
    // O par em série vira um diodo só: v = Vt ln (i / Is1) + n2 Vt ln (i / Is2) = (1 + n2) Vt ln (i / Is), com Is = (Is1 Is2^n2)^(1 / (1 + n2)); vale para i >> Is2 = 0,3 uA (abaixo disso
    // a corrente do clipe já é desprezível contra o R9). CALIBRAÇÃO: corpo do 2N7000 com Is = 1e-14 A e n = 1 (0,62 V a 0,25 mA, como na curva simulada pelo Analog Is Not
    // Dead) e o 1N34A comum (PedalBase.h); 1N34A reais variam muito.
    constexpr double bodyIs = 1.0e-14, bodyVt = 0.02585;
    const double seriesVt = bodyVt + germanium1N34A.nVt;
    const double seriesIs = std::exp ((bodyVt * std::log (bodyIs) + germanium1N34A.nVt * std::log (germanium1N34A.Is)) / seriesVt);

    // i = corrente que sai do nó para o Vref; di = derivada. Crescente em v.
    void clipNetwork (double v, double& i, double& di) noexcept
    {
        const double up = seriesIs * std::exp (v / seriesVt), down = bodyIs * std::exp (-v / bodyVt);
        i = (up - seriesIs) - (down - bodyIs);
        di = up / seriesVt + down / bodyVt;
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
        const double rt = toneEnd + tone * tonePot, rs = seriesResistance (highPeak);
        const Poly branch = pole (C11 * rt);
        const Poly hot = Poly (0.0, C10 * volumePot) * branch;
        return { hot, pole (C10 * rs) * pole (C11 * (volumePot + rt)) + hot };
    }
}

std::complex<double> ODC::linearResponse (double hz, float driveKnob, float toneKnob, float volumeKnob, bool highPeak)
{
    using C = std::complex<double>;
    const C s (0.0, juce::MathConstants<double>::twoPi * hz);

    const C hin = s * C1 * R6 / (1.0 + s * C1 * (R3 + R6));
    const double rf = R8 + analog::audioTaper (driveKnob) * drivePot;
    const C h1 = 1.0 + (rf / (1.0 + s * C6 * rf)) / (R5 + 1.0 / (s * C4));
    const C hA = 1.0 / (1.0 + s * C7 * R9);
    const C h2 = 1.0 + (R13 / (1.0 + s * C9 * R13)) / (R11 + 1.0 / (s * C8));

    const double rt = toneEnd + juce::jlimit (0.0f, 1.0f, toneKnob) * tonePot;
    const C zT = 1.0 / (1.0 / volumePot + 1.0 / (rt + 1.0 / (s * C11)));
    const C hpost = zT / (zT + seriesResistance (highPeak ? 1.0 : 0.0) + 1.0 / (s * C10));
    return hin * h1 * hA * h2 * hpost * analog::audioTaper (volumeKnob);
}

void ODC::prepareFilters()
{
    for (auto* v : { &drive, &tone, &volume, &peak })
    {
        v->reset (sampleRate, 0.05);
        v->setCurrentAndTargetValue (v->getTargetValue());
    }
    const double K2 = 2.0 * osRate;
    hpIn.set ({ Poly (0.0, C1 * R6), pole (C1 * (R3 + R6)) }, K2);   // o divisor de 10 k / 470 k: -0,18 dB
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
    const double u = rail (stage1.process (hpIn.process (x, s.hpIn), s.stage1));

    // Nó do clipe: C7 dv/dt = (u - v) / R9 - i_clipe (v). Trapézio + Newton (F é crescente em v).
    double v = s.vA, i = 0.0, di = 0.0, dv = 0.0;
    int n = 0;
    for (; n < 32; ++n)
    {
        clipNetwork (v, i, di);
        const double f = a7 * (v - s.vA) - ((u - v) / R9 - i) - s.gPrev;
        dv = juce::jlimit (-0.3, 0.3, f / (a7 + 1.0 / R9 + di));
        v = juce::jlimit (-1.5, 1.5, v - dv);   // a 0,35 mA (o teto do op-amp sobre o R9) o nó fica em -0,63 a +0,87 V
        if (std::abs (dv) < 1.0e-12)
            break;
    }
    if (n == 32)
        TBX_EXHAUSTED (diodeNode, dv);
    clipNetwork (v, i, di);
    s.gPrev = (u - v) / R9 - i;
    s.vA = v;

    return post.process (rail (stage2.process (v, s.stage2)), s.post) * volumeGain;
}
