#include "Centauro.h"

namespace
{
    using namespace analog;

    // Componentes: valores do ChowCentaur (Jatin Chowdhury, BSD-3-Clause) e da análise do ElectroSmash
    constexpr double Cbuf = 0.1e-6, Rbuf = 10.0e3 + 1.0e6;                        // entrada: 0,1 µF / (10 k + 1 M)
    constexpr double C3 = 0.1e-6, C5 = 68.0e-9, R6 = 10.0e3;                      // depois do buffer: acoplamento e a parte do pot do lado do op-amp
    constexpr double R7 = 1.5e3, R19 = 15.0e3, C16 = 1.0e-6;                      // FF1
    constexpr double gainPot = 100.0e3;                                           // Gain: 100 k duplo, A (calibração: o ChowCentaur varre o pot linear); as duas seções andam juntas
    constexpr double R10a = 2.0e3, R11 = 15.0e3, R12 = 422.0e3, C7 = 82.0e-9, C8 = 390.0e-12;   // op-amp do ganho
    constexpr double C9 = 1.0e-6, R13 = 1.0e3, C10 = 1.0e-6, R14 = 47.0e3;        // nó dos diodos
    constexpr double R5 = 5.1e3, C4 = 68.0e-9, R8 = 1.5e3, R9 = 1.0e3, C6 = 390.0e-9;   // FF2: entrada, e os dois ramos ao terra
    constexpr double R15 = 22.0e3, R16 = 47.0e3, R17 = 27.0e3, R18 = 12.0e3, C11 = 2.2e-9, C12 = 27.0e-9;   // FF2: o resto
    constexpr double R20 = 392.0e3, C13 = 820.0e-12;                              // soma
    constexpr double Ctreble = 3.9e-9, R22 = 100.0e3, R24 = 100.0e3, R21 = 1.8e3, R23 = 4.7e3, treblePot = 10.0e3;   // Treble
    constexpr double C15 = 4.7e-6, R25 = 560.0, outputPot = 10.0e3, outputLoad = 100.0e3;   // Output e a carga
    // Diodos de germânio (1N34A): calibração. O ElectroSmash dá VF = 0,35 V; Is = 300 nA e n = 1,3 dão 0,27 V a 1 mA e 0,34 V a 10 mA.
    constexpr double Is = 300.0e-9, nVt = 1.3 * 0.02585;
    constexpr double opampSwing = 3.5, sumSwing = 12.0;   // op-amp a 9 V e o de soma, a +18 / -9 V

    double gainPart (double g) { return audioTaper (g) * gainPot; }

    // Pré: C3 em série com o pot (R6 || C5 em série com a parte do pot) em paralelo com FF1 (R7 + R19 || C16). H = s C3 / (s C3 + Y).
    Tf preTf (double g)
    {
        const double rg = gainPart (g);
        const Poly d1 { R6 + rg, C5 * R6 * rg }, n1 = pole (C5 * R6);
        const Poly d2 { R7 + R19, C16 * R19 * R7 }, n2 = pole (C16 * R19);
        const Poly num = Poly (0.0, C3) * d1 * d2;
        return { num, num + n1 * d2 + n2 * d1 };
    }

    // FF1: corrente em R19 por volt depois do acoplamento: 1 / ((R7 + R19) + s C16 R7 R19), passa-baixas de 106 Hz
    Tf ff1Tf() { return { Poly (1.0), Poly (R7 + R19, C16 * R19 * R7) }; }

    // Op-amp: 1 + Zf / Zg, Zf = R12 || C8, Zg = R10b + R11 || C7
    Tf ampTf (double g)
    {
        const double r10b = R10a + gainPot - gainPart (g);
        const double a2 = r10b + R11, a1 = C7 * r10b * R11 + C8 * R12 * a2, a0 = C7 * C8 * r10b * R11 * R12;
        Tf t;
        t.d.c[0] = a2; t.d.c[1] = a1; t.d.c[2] = a0;
        t.n.c[0] = a2 + R12; t.n.c[1] = a1 + C7 * R11 * R12; t.n.c[2] = a0;
        return t;
    }

    // FF2: da saída do buffer até a corrente que entra na soma (A por V).
    // YF = admitância no nó F (RVbot, R17, C12 + R18, C11 + R15 + R16); E = depois de R5 || C4; V_F / B = (1 + s C4 R5)(1 + s C6 R9) dF / Q.
    Tf ff2Tf (double g)
    {
        const double rTop = gainPart (g), rBot = juce::jmax (gainPot - rTop, 1.0), r1516 = R15 + R16;
        const Poly a = pole (C12 * R18), b = pole (C11 * r1516);
        const Poly nF = (1.0 / rBot + 1.0 / R17) * a * b + Poly (0.0, C12) * b + Poly (0.0, C11) * a, dF = a * b;
        const Poly w = rTop * nF + dF;
        const Poly c4 = pole (C4 * R5), c6 = pole (C6 * R9);
        const Poly p = (1.0 / R8) * c6 * w + Poly (0.0, C6) * w + nF * c6;
        const Poly q = c4 * c6 * w + R5 * p;
        return { c4 * c6 * dF * Poly (0.0, C11), q * b };
    }

    // Treble: H = (s C (G1 + G2) + G1 (G2 + G3)) / (s C (G3 + G4) + G4 (G2 + G3)), pelo nó do pot (positivo: a inversão do tone e a da soma se cancelam)
    Tf toneTf (double treble)
    {
        const double g1 = 1.0 / R22, g4 = 1.0 / R24, g2 = 1.0 / (R21 + (1.0 - treble) * treblePot), g3 = 1.0 / (R23 + treble * treblePot);
        const double k = g4 * (g2 + g3);
        return { Poly (g1 * (g2 + g3) / k, Ctreble * (g1 + g2) / k), Poly (1.0, Ctreble * (g3 + g4) / k) };
    }

    // Output: C15 em série com 560 Ω + a parte de cima do pot, a parte de baixo em paralelo com a carga de 100 k
    Tf outputTf (double output)
    {
        const double x = audioTaper (output), r1 = R25 + (1.0 - x) * outputPot, rp = x * outputPot, r2 = rp * outputLoad / (rp + outputLoad);
        return { Poly (0.0, C15 * r2), Poly (1.0, C15 * (r1 + r2)) };
    }

    using C = std::complex<double>;

    // Fórmula do circuito (pequeno sinal, diodos parados): corrente que o clipe e a parte limpa levam à soma, e o resto até a saída
    struct Response { C clip, clean, tail; };
    Response response (double hz, double g, double t, double outputKnob)
    {
        const C s (0.0, juce::MathConstants<double>::twoPi * hz);
        const double rg = gainPart (g), r10b = R10a + gainPot - rg;

        const C hbuf = s * Cbuf * Rbuf / (1.0 + s * Cbuf * Rbuf);
        const C z1 = rg + 1.0 / (1.0 / R6 + s * C5), z2 = R7 + 1.0 / (1.0 / R19 + s * C16), zA = 1.0 / (1.0 / z1 + 1.0 / z2);
        const C hpre = zA / (zA + 1.0 / (s * C3));
        const C hamp = 1.0 + (1.0 / (1.0 / R12 + s * C8)) / (r10b + 1.0 / (1.0 / R11 + s * C7));

        // nó dos diodos parados: R14 + C10 em paralelo com a condutância de pequeno sinal do par
        const C y2 = 1.0 / (R14 + 1.0 / (s * C10)), zD = 1.0 / (y2 + 2.0 * Is / nVt);
        const C iClip = hbuf * hpre * hamp * zD * y2 / (1.0 / (s * C9) + R13 + zD);
        const C iFf1 = hbuf * hpre / (R7 + R19 + s * C16 * R7 * R19);
        const double rBot = juce::jmax (gainPot - rg, 1.0);
        const C yF = 1.0 / rBot + 1.0 / R17 + 1.0 / (R18 + 1.0 / (s * C12)) + 1.0 / (R15 + R16 + 1.0 / (s * C11)), zF = 1.0 / yF;
        const C yE = 1.0 / R8 + 1.0 / (R9 + 1.0 / (s * C6)) + 1.0 / (rg + zF), zE = 1.0 / yE, zP6 = 1.0 / (1.0 / R5 + s * C4);
        const C iFf2 = hbuf * zE / (zE + zP6) * zF / (rg + zF) / (R15 + R16 + 1.0 / (s * C11));

        const double k1 = 1.0 / R22, k4 = 1.0 / R24, k2 = 1.0 / (R21 + (1.0 - t) * treblePot), k3 = 1.0 / (R23 + t * treblePot);
        const C htone = (s * Ctreble * (k1 + k2) + k1 * (k2 + k3)) / (s * Ctreble * (k3 + k4) + k4 * (k2 + k3));
        const double x = audioTaper (outputKnob), r1 = R25 + (1.0 - x) * outputPot, rp = x * outputPot, r2 = rp * outputLoad / (rp + outputLoad);
        const C hout = s * C15 * r2 / (1.0 + s * C15 * (r1 + r2));
        return { iClip, iFf1 + iFf2, R20 / (1.0 + s * R20 * C13) * htone * hout };
    }
}

std::complex<double> Centauro::linearResponse (double hz, float gainKnob, float trebleKnob, float outputKnob)
{
    const auto r = response (hz, juce::jlimit (0.0f, 1.0f, gainKnob), juce::jlimit (0.0f, 1.0f, trebleKnob), outputKnob);
    return (r.clip + r.clean) * r.tail;
}

std::complex<double> Centauro::cleanResponse (double hz, float gainKnob, float trebleKnob, float outputKnob)
{
    const auto r = response (hz, juce::jlimit (0.0f, 1.0f, gainKnob), juce::jlimit (0.0f, 1.0f, trebleKnob), outputKnob);
    return r.clean * r.tail;
}

void Centauro::prepareFilters()
{
    for (auto* v : { &gain, &treble, &output })
    {
        v->reset (sampleRate, 0.05);
        v->setCurrentAndTargetValue (v->getTargetValue());
    }
    const double K = 2.0 * osRate, T = 1.0 / osRate;
    const double tau = Cbuf * Rbuf;
    hpIn.set ({ Poly (0.0, tau), pole (tau) }, K);
    ff1.set (ff1Tf(), K);
    sum.set ({ Poly (R20), pole (R20 * C13) }, K);
    r9 = T / (2.0 * C9);
    r10 = T / (2.0 * C10);
    g1 = 1.0 / (R13 + r9);
    g2 = 1.0 / (R14 + r10);
    lastGain = lastTreble = lastOutput = -1.0f;
}

void Centauro::snap() noexcept
{
    for (auto* v : { &gain, &treble, &output })
        v->setCurrentAndTargetValue (v->getTargetValue());
    setGainFilters (gain.getCurrentValue());
    setToneFilter (treble.getCurrentValue());
    setOutputFilter (output.getCurrentValue());
}

void Centauro::setGainFilters (double g) noexcept
{
    const double K = 2.0 * osRate;
    pre.set (preTf (g), K);
    amp.set (ampTf (g), K);
    ff2.set (ff2Tf (g), K);
    lastGain = (float) g;
}

void Centauro::setToneFilter (double t) noexcept
{
    tone.set (toneTf (t), 2.0 * osRate);
    lastTreble = (float) t;
}

void Centauro::setOutputFilter (double o) noexcept
{
    out.set (outputTf (o), 2.0 * osRate);
    lastOutput = (float) o;
}

void Centauro::updateFilters (int baseSamples) noexcept
{
    if (const float g = gain.skip (baseSamples); ! juce::exactlyEqual (g, lastGain))
        setGainFilters (g);
    if (const float t = treble.skip (baseSamples); ! juce::exactlyEqual (t, lastTreble))
        setToneFilter (t);
    if (const float o = output.skip (baseSamples); ! juce::exactlyEqual (o, lastOutput))
        setOutputFilter (o);
}

double Centauro::tickOs (Channel& s, double x) noexcept
{
    const double buffered = hpIn.process (x, s.hpIn);
    const double a = pre.process (buffered, s.pre);
    const double iFf1 = ff1.process (a, s.ff1), iFf2 = ff2.process (buffered, s.ff2);
    const double vo = softLimit (amp.process (a, s.amp), opampSwing);

    // Nó dos diodos: vo -> C9 -> R13 -> D; D tem o par de diodos ao terra e o ramo C10 + R14 até a soma. Trapézio nos dois capacitores.
    const double h9 = s.vC9 + r9 * s.i1, h10 = s.vC10 + r10 * s.i2;
    double v = s.vD;
    for (int n = 0; n < 24; ++n)
    {
        const double e = std::exp (v / nVt), en = 1.0 / e;
        const double f = (vo - v - h9) * g1 - (v - h10) * g2 - Is * (e - en);
        const double df = -g1 - g2 - Is / nVt * (e + en);
        const double dv = juce::jlimit (-0.3, 0.3, f / df);
        v = juce::jlimit (-1.5, 1.5, v - dv);
        if (std::abs (dv) < 1.0e-12)
            break;
    }
    const double i1 = (vo - v - h9) * g1, i2 = (v - h10) * g2;
    s.vC9 += r9 * (i1 + s.i1);
    s.vC10 += r10 * (i2 + s.i2);
    s.i1 = i1;
    s.i2 = i2;
    s.vD = v;

    const double summed = softLimit (sum.process (i2 + iFf1 + iFf2, s.sum), sumSwing);
    return out.process (softLimit (tone.process (summed, s.tone), sumSwing), s.out);
}
