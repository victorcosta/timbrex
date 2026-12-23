#include "Centauro.h"

namespace
{
    using namespace analog;

    // Componentes: ElectroSmash, Aion Refractor e o SPICE do ChowCentaur (GainStage2.asc), que batem entre si. O DSP do ChowCentaur (não o SPICE dele) lê só a corrente do R16 no FF2 e a
    // tensão antes do R6 na entrada do op-amp; o Timbrex herdou os dois erros e perdia quase todo o caminho limpo acima de ~500 Hz (corrigido em 2026-12-22, contra o ngspice).
    constexpr double Cbuf = 0.1e-6, Rbuf = 10.0e3 + 1.0e6;                        // entrada: 0,1 µF / (10 k + 1 M)
    constexpr double C3 = 0.1e-6, C5 = 68.0e-9, R6 = 10.0e3;                      // depois do buffer: acoplamento e a parte do pot do lado do op-amp
    constexpr double R7 = 1.5e3, R19 = 15.0e3, C16 = 1.0e-6;                      // FF1
    constexpr double gainPot = 100.0e3;                                           // Gain: 100 k duplo, linear (100kB); as duas seções andam juntas
    constexpr double R10a = 2.0e3, R11 = 15.0e3, R12 = 422.0e3, C7 = 82.0e-9, C8 = 390.0e-12;   // op-amp do ganho
    constexpr double C9 = 1.0e-6, R13 = 1.0e3, C10 = 1.0e-6;                      // nó dos diodos
    constexpr double R5 = 5.1e3, C4 = 68.0e-9, R8 = 1.5e3, R9 = 1.0e3, C6 = 390.0e-9;   // FF2: entrada, e os dois ramos ao terra
    constexpr double R15 = 22.0e3, R16 = 47.0e3, R17 = 27.0e3, R18 = 12.0e3, C11 = 2.2e-9, C12 = 27.0e-9;   // do cursor do pot (W): R17 e C12 + R18 à soma, C11 + R15 ao nó X (entre C10 e R16)
    constexpr double R20 = 392.0e3, C13 = 820.0e-12;                              // soma
    constexpr double Ctreble = 3.9e-9, R22 = 100.0e3, R24 = 100.0e3, R21 = 1.8e3, R23 = 4.7e3, treblePot = 10.0e3;   // Treble (10 k linear)
    constexpr double C15 = 4.7e-6, R25 = 560.0, outputPot = 10.0e3, outputLoad = 100.0e3;   // Output (10 k linear, "10kB") e a carga
    constexpr Diode diode = germanium1N34A;   // o par de diodos do clipe (calibração: ver PedalBase.h)
    constexpr double opampSwing = 3.5, sumSwing = 12.0;   // op-amp a 9 V e o de soma, a +18 / -9 V

    // Pré: C3 em série com o pot (R6 || C5 em série com a parte do pot) em paralelo com FF1 (R7 + R19 || C16). H = s C3 / (s C3 + Y).
    Tf preTf (double g)
    {
        const double rg = g * gainPot;
        const Poly d1 { R6 + rg, C5 * R6 * rg }, n1 = pole (C5 * R6);
        const Poly d2 { R7 + R19, C16 * R19 * R7 }, n2 = pole (C16 * R19);
        const Poly num = Poly (0.0, C3) * d1 * d2;
        return { num, num + n1 * d2 + n2 * d1 };
    }

    // Do nó depois do C3 (o do pré) à entrada + do op-amp: R6 || C5 em série e a parte do pot até o Vref (Gain no mínimo: a entrada vai ao Vref e o op-amp emudece)
    Tf plusTf (double g)
    {
        const double rg = juce::jmax (g * gainPot, 1.0);   // com zero ohm o polo cairia em z = -1 e o estado alternaria para sempre
        return { Poly (rg, C5 * R6 * rg), Poly (R6 + rg, C5 * R6 * rg) };
    }

    // FF1: corrente em R19 por volt depois do acoplamento: 1 / ((R7 + R19) + s C16 R7 R19), passa-baixas de 106 Hz
    Tf ff1Tf() { return { Poly (1.0), Poly (R7 + R19, C16 * R19 * R7) }; }

    // Op-amp: 1 + Zf / Zg, Zf = R12 || C8, Zg = R10b + R11 || C7
    Tf ampTf (double g)
    {
        const double r10b = R10a + gainPot - g * gainPot;
        const double a2 = r10b + R11, a1 = C7 * r10b * R11 + C8 * R12 * a2, a0 = C7 * C8 * r10b * R11 * R12;
        Tf t;
        t.d.c[0] = a2; t.d.c[1] = a1; t.d.c[2] = a0;
        t.n.c[0] = a2 + R12; t.n.c[1] = a1 + C7 * R11 * R12; t.n.c[2] = a0;
        return t;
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
        const double r1 = R25 + (1.0 - output) * outputPot, rp = output * outputPot, r2 = rp * outputLoad / (rp + outputLoad);
        return { Poly (0.0, C15 * r2), Poly (1.0, C15 * (r1 + r2)) };
    }

    using C = std::complex<double>;

    // Fórmula do circuito (pequeno sinal, diodos parados), pelo nodal completo das incógnitas E (depois do R5 || C4), W (cursor da seção B do Gain), X (entre C10 e R16) e D (diodos).
    // `amp` = 0 desliga o op-amp do ganho: sobra o que o caminho limpo leva à soma.
    C response (double hz, double g, double t, double o, double amp)
    {
        const C s (0.0, juce::MathConstants<double>::twoPi * hz);
        const double rg = g * gainPot, r10b = R10a + gainPot - rg;

        const C hbuf = s * Cbuf * Rbuf / (1.0 + s * Cbuf * Rbuf);
        const C z6 = 1.0 / (1.0 / R6 + s * C5), z1 = rg + z6, z2 = R7 + 1.0 / (1.0 / R19 + s * C16), zA = 1.0 / (1.0 / z1 + 1.0 / z2);
        const C hpre = zA / (zA + 1.0 / (s * C3));
        const C vo = amp * hpre * rg / z1 * (1.0 + (1.0 / (1.0 / R12 + s * C8)) / (r10b + 1.0 / (1.0 / R11 + s * C7)));
        const C iFf1 = hpre / (R7 + R19 + s * C16 * R7 * R19);

        const double gTop = 1.0 / juce::jmax (rg, 1.0), gBot = 1.0 / juce::jmax (gainPot - rg, 1.0);
        const C y5 = 1.0 / R5 + s * C4, y6 = 1.0 / (R9 + 1.0 / (s * C6)), ySum = 1.0 / R17 + 1.0 / (R18 + 1.0 / (s * C12)), y11 = 1.0 / (R15 + 1.0 / (s * C11)), y10 = s * C10,
                y9 = 1.0 / (R13 + 1.0 / (s * C9));
        const auto v = solveComplex<4> ({ { { y5 + 1.0 / R8 + y6 + gTop, -gTop, 0.0, 0.0 },
                                            { -gTop, gTop + gBot + ySum + y11, -y11, 0.0 },
                                            { 0.0, -y11, y11 + 1.0 / R16 + y10, -y10 },
                                            { 0.0, 0.0, -y10, y10 + y9 + 2.0 * diode.Is / diode.nVt } } },
                                        { y5, 0.0, 0.0, y9 * vo });

        const double k1 = 1.0 / R22, k4 = 1.0 / R24, k2 = 1.0 / (R21 + (1.0 - t) * treblePot), k3 = 1.0 / (R23 + t * treblePot);
        const C htone = (s * Ctreble * (k1 + k2) + k1 * (k2 + k3)) / (s * Ctreble * (k3 + k4) + k4 * (k2 + k3));
        const double r1 = R25 + (1.0 - o) * outputPot, rp = o * outputPot, r2 = rp * outputLoad / (rp + outputLoad);
        const C hout = s * C15 * r2 / (1.0 + s * C15 * (r1 + r2));
        return hbuf * (v[1] * ySum + v[2] / R16 + iFf1) * R20 / (1.0 + s * R20 * C13) * htone * hout;
    }

    double knob (float k) { return juce::jlimit (0.0f, 1.0f, k); }
}

std::complex<double> Centauro::linearResponse (double hz, float gainKnob, float trebleKnob, float outputKnob) { return response (hz, knob (gainKnob), knob (trebleKnob), knob (outputKnob), 1.0); }
std::complex<double> Centauro::cleanResponse (double hz, float gainKnob, float trebleKnob, float outputKnob) { return response (hz, knob (gainKnob), knob (trebleKnob), knob (outputKnob), 0.0); }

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
    g1 = 1.0 / (R13 + r9);
    r6 = T / (2.0 * C6);
    g6 = 1.0 / (R9 + r6);
    r12 = T / (2.0 * C12);
    g12 = 1.0 / (R18 + r12);
    r11 = T / (2.0 * C11);
    g11 = 1.0 / (R15 + r11);
    g4 = 2.0 * C4 / T;
    g10 = 2.0 * C10 / T;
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
    plus.set (plusTf (g), K);
    // Inversa da matriz (simétrica, 3 x 3, tridiagonal) dos nós E, W e X com os capacitores em trapézio: só o Gain mexe nela, e os capacitores seguem carregados
    const double gTop = 1.0 / juce::jmax (g * gainPot, 1.0), gBot = 1.0 / juce::jmax ((1.0 - g) * gainPot, 1.0);
    const double a = 1.0 / R5 + g4 + 1.0 / R8 + g6 + gTop, b = gTop + gBot + 1.0 / R17 + g12 + g11, c = g11 + 1.0 / R16 + g10;
    const double det = a * (b * c - g11 * g11) - gTop * gTop * c;
    mEE = (b * c - g11 * g11) / det;
    mEW = gTop * c / det;
    mEX = gTop * g11 / det;
    mWW = a * c / det;
    mWX = a * g11 / det;
    mXX = (a * b - gTop * gTop) / det;
    gLoad = g10 * (1.0 - g10 * mXX);   // o que o nó dos diodos vê através do C10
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
    const double iFf1 = ff1.process (a, s.ff1);
    const double vo = softLimit (amp.process (plus.process (a, s.plus), s.amp), opampSwing);

    // A rede dos diodos e do FF2 junta (o C11 + R15 liga os dois), em trapézio: E, W e X saem pela inversa e o nó D (diodos) pelo Newton, com o resto visto pelo C10 em forma de Norton.
    const double h4 = g4 * s.vC4 + s.i4, h6 = s.vC6 + r6 * s.i6, h12 = s.vC12 + r12 * s.i12, h11 = s.vC11 + r11 * s.i11, h10 = g10 * s.vC10 + s.i10, h9 = s.vC9 + r9 * s.i9;
    const double jE = (1.0 / R5 + g4) * buffered - h4 + g6 * h6, jW = g12 * h12 - g11 * h11, jX = g11 * h11 - h10;
    const double x0 = mEX * jE + mWX * jW + mXX * jX;
    const double d = solveDiodeNode (vo, h9, g1, (g10 * x0 + h10) / gLoad, gLoad, diode, s.vD);
    const double jXd = jX + g10 * d, e = mEE * jE + mEW * jW + mEX * jXd, w = mEW * jE + mWW * jW + mWX * jXd, xn = mEX * jE + mWX * jW + mXX * jXd;

    const double i9 = (vo - d - h9) * g1, i6 = (e - h6) * g6, i12 = (w - h12) * g12, i11 = (xn - w - h11) * g11;
    s.vC9 += r9 * (i9 + s.i9);     s.i9 = i9;
    s.vC6 += r6 * (i6 + s.i6);     s.i6 = i6;
    s.vC12 += r12 * (i12 + s.i12); s.i12 = i12;
    s.vC11 += r11 * (i11 + s.i11); s.i11 = i11;
    s.vC4 = buffered - e;          s.i4 = g4 * s.vC4 - h4;
    s.vC10 = d - xn;               s.i10 = g10 * s.vC10 - h10;
    s.vD = d;

    const double summed = softLimit (sum.process (iFf1 + w / R17 + i12 + xn / R16, s.sum), sumSwing);
    return out.process (softLimit (tone.process (summed, s.tone), sumSwing), s.out);
}
