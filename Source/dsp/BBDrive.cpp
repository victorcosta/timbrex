#include "BBDrive.h"

namespace
{
    using namespace analog;

    // Componentes: esquema da General Guitar Gadgets (ggg_mbb_sc.pdf, "original BluesBreaker pedal in a black enclosure"), igual ao Aion Cerulean no modo V2.
    // Algumas unidades de fábrica têm 27 k / 33 k / 10 pF no estágio 1 (a V1 da Aion, menos ganho): não modeladas.
    constexpr double Cin = 10.0e-9, Rbias = 1.0e6;                                // entrada
    constexpr double Ra = 4.7e3, Rb = 3.3e3, Cleg = 10.0e-9, Cfb = 47.0e-12;      // estágio 1: Ra e (Rb + Cleg) até o nó J, e outro Cleg de J ao terra; o capacitor da realimentação
    constexpr double gainPot = 100.0e3;                                           // Gain: 100 k linear, dividido entre os dois estágios
    constexpr double Rin2 = 10.0e3, Cin2 = 100.0e-9;                              // estágio 2: entrada (as duas metades em série de 4,7 k / 220 nF)
    constexpr double Rf2 = 220.0e3, Rs = 6.8e3;                                   // estágio 2: realimentação e o resistor dos diodos
    constexpr double Is = 2.52e-9, nVt = 1.752 * 0.02585;                         // 1N914/1N4148 (modelo SPICE usual, como no Green Drive)
    constexpr double diodeArg = 2.0 * nVt;                                        // 2 diodos em série por sentido
    constexpr double Rser = 1.0e3, R10 = 6.8e3, Clp = 10.0e-9, Ctone = 10.0e-9, tonePot = 25.0e3, volumePot = 100.0e3;   // série, filtro, Tone e carga do Volume
    constexpr double Cout = 100.0e-9, Rout = 1.5e6;                               // acoplamento de saída (com o resistor ao terra depois do Volume)
    constexpr double opampSwing = 3.5;                                            // TL072 a 9 V: ~±3,5 V em torno do bias

    // Estágio 1: H = 1 + Zf / Zg, Zf = Rfb / (1 + s Cfb Rfb) (a parte do pot em paralelo com 47 pF) e Zg = Ra || (Rb + 1 / s Cleg) + 1 / s Cleg (os dois capacitores em escada).
    Tf stage1Tf (double g)
    {
        const double rfb = g * gainPot;
        const Poly leg = pole (Cleg * (Ra + Rb)), zg = leg + Poly (0.0, Cleg * Ra) * pole (Cleg * Rb);   // 1 / Zg = s Cleg leg / zg
        const Poly den = pole (Cfb * rfb) * zg;
        return { den + rfb * (Poly (0.0, Cleg) * leg), den };
    }

    // Estágio 2, entrada: corrente no resistor de entrada (A por V) = s C / (1 + s C R), R = 10 k + a outra parte do pot
    Tf couplingTf (double g) { return { Poly (0.0, Cin2), Poly (1.0, Cin2 * (Rin2 + (1.0 - g) * gainPot)) }; }

    // Saída: o pot Tone vai da saída do estágio 2 (por 1 k) ao Ctone; o cursor W alimenta R10 e Clp (e a carga do Volume). Tone = 1: o cursor na entrada (só o R10 + Clp, claro);
    // Tone = 0: 26 k antes do Ctone e depois o R10 + Clp (dois passa-baixas, escuro). Yb = s Ctone / p e Yx = (s Clp + 1 / Rvol) / q são as cargas do cursor.
    Tf postTf (double tone)
    {
        const double rs = Rser + (1.0 - tone) * tonePot;
        const Poly p = pole (Ctone * tone * tonePot), yx (1.0 / volumePot, Clp), q = Poly (1.0) + R10 * yx;
        return Tf { p, p * q + rs * (Poly (0.0, Ctone) * q + yx * p) } * Tf { Poly (0.0, Cout * Rout), pole (Cout * Rout) };
    }
}

std::complex<double> BBDrive::linearResponse (double hz, float gainKnob, float toneKnob, float volumeKnob)
{
    using C = std::complex<double>;
    const C s (0.0, juce::MathConstants<double>::twoPi * hz);
    const double g = juce::jlimit (0.0, 1.0, (double) gainKnob), t = juce::jlimit (0.0, 1.0, (double) toneKnob);

    const C hin = s * Cin * Rbias / (1.0 + s * Cin * Rbias);
    const double rfb = g * gainPot;
    const C zf = rfb / (1.0 + s * Cfb * rfb);
    const C zLeg = 1.0 / (s * Cleg), h1 = 1.0 + zf / (1.0 / (1.0 / Ra + 1.0 / (Rb + zLeg)) + zLeg);

    // estágio 2: V = I Zf. Diodos parados: ramo de 6,8 k + 4 diodos com a condutância de pequeno sinal Is / (n Vt)
    const double branch = 1.0 / (Rs + nVt / Is);
    const double zf2 = 1.0 / (1.0 / Rf2 + branch);
    const C h2 = zf2 / (Rin2 + (1.0 - g) * gainPot + 1.0 / (s * Cin2));

    const C zx = 1.0 / (s * Clp + 1.0 / volumePot), zw = 1.0 / (1.0 / (t * tonePot + 1.0 / (s * Ctone)) + 1.0 / (R10 + zx));
    const C hx = zw / (zw + Rser + (1.0 - t) * tonePot) * zx / (zx + R10);
    const C hout = s * Cout * Rout / (1.0 + s * Cout * Rout);
    return hin * h1 * h2 * hx * hout * analog::audioTaper (volumeKnob);
}

void BBDrive::prepareFilters()
{
    for (auto* v : { &gain, &tone, &volume })
    {
        v->reset (sampleRate, 0.05);
        v->setCurrentAndTargetValue (v->getTargetValue());
    }
    const double tau = Cin * Rbias;
    hpIn.set ({ Poly (0.0, tau), pole (tau) }, 2.0 * osRate);
    lastGain = lastTone = -1.0f;
}

void BBDrive::snap() noexcept
{
    for (auto* v : { &gain, &tone, &volume })
        v->setCurrentAndTargetValue (v->getTargetValue());
    setGainFilters (gain.getCurrentValue());
    setPostFilter (tone.getCurrentValue());
    volumeGain = volume.getCurrentValue();
}

void BBDrive::setGainFilters (double g) noexcept
{
    stage1.set (stage1Tf (g), 2.0 * osRate);
    coupling.set (couplingTf (g), 2.0 * osRate);
    lastGain = (float) g;
}

void BBDrive::setPostFilter (double t) noexcept
{
    post.set (postTf (t), 2.0 * osRate);
    lastTone = (float) t;
}

void BBDrive::updateFilters (int baseSamples) noexcept
{
    if (const float g = gain.skip (baseSamples); ! juce::exactlyEqual (g, lastGain))
        setGainFilters (g);
    if (const float t = tone.skip (baseSamples); ! juce::exactlyEqual (t, lastTone))
        setPostFilter (t);
    volumeGain = volume.skip (baseSamples);
}

double BBDrive::tickOs (Channel& s, double x) noexcept
{
    const double v1 = softLimit (stage1.process (hpIn.process (x, s.hpIn), s.stage1), opampSwing);
    const double i = coupling.process (v1, s.coupling);   // corrente no resistor de entrada do estágio 2

    // Realimentação: i = u / Rf + (1 + Rs / Rf) 2 Is sinh (u / 2nVt), u = tensão nos diodos; saída = u + Rs i_diodo.
    constexpr double k = 1.0 + Rs / Rf2, dk = k * 2.0 * Is / diodeArg;
    double u = s.u;
    for (int n = 0; n < 16; ++n)
    {
        const double a = u / diodeArg, e = std::exp (a), en = 1.0 / e;
        const double f = u / Rf2 + k * 2.0 * Is * 0.5 * (e - en) - i;
        const double df = 1.0 / Rf2 + dk * 0.5 * (e + en);
        const double du = juce::jlimit (-0.25, 0.25, f / df);
        u = juce::jlimit (-2.0, 2.0, u - du);   // 2 diodos em série a 0,35 mA (o teto da entrada do estágio 2) ficam em ~1,1 V
        if (std::abs (du) < 1.0e-12)
            break;
    }
    s.u = u;
    return post.process (softLimit (u + Rs * 2.0 * Is * std::sinh (u / diodeArg), opampSwing), s.post) * volumeGain;
}
