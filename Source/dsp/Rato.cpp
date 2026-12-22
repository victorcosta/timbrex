#include "Rato.h"

namespace
{
    using namespace analog;

    // Componentes: esquema da simulação do RAT 2 no LTSpice (JoshFalejczyk), base do ElectroSmash. Pots: Distortion 100 k A, Filter 100 k A
    // (ligado para o sentido horário aumentar a resistência), Volume 100 k A (BOM de clone: "log / audio"; o Filter tem taper incerto).
    constexpr double C1 = 22.0e-9, R2 = 1.0e6, R3 = 1.0e3, C2 = 1.0e-9;          // entrada: acoplamento, polarização (1 M; a simulação do RAT 2 usa 2,2 M, que só muda o corte abaixo de ~7 Hz) e o filtro de RF
    constexpr double R4 = 47.0, C5 = 2.2e-6, R5 = 560.0, C6 = 4.7e-6;             // as duas pernas ao terra do op-amp
    constexpr double C4 = 100.0e-12, distortionPot = 100.0e3;                     // realimentação: o pot em paralelo com 100 pF
    constexpr double C7 = 4.7e-6, R6 = 1.0e3;                                     // do op-amp até os diodos
    constexpr double R7 = 1.5e3, filterPot = 100.0e3, C8 = 3.3e-9, C9 = 22.0e-9, R8 = 1.0e6;   // Filter e o acoplamento até o gate do JFET
    constexpr double tau1 = R4 * C5, tau2 = R5 * C6, tau8 = R8 * C9;

    // CALIBRAÇÃO: ganho do seguidor de JFET, gm Rs / (1 + gm Rs), com Rs = 10 k e o gm típico do 2N5458 (3,5 mS; datasheet: 1,5 a 5,5 mS).
    // Um nível, sem timbre. O acoplamento de saída (µF contra o pot de 100 k: < 1 Hz) e a capacitância do gate ficaram fora.
    constexpr double followerGain = 0.972;

    constexpr Diode diode = silicon1N4148;   // 1N914 nos RATs antigos e 1N4148 nos de 1988 em diante: o mesmo diodo para o modelo

    double distortionResistance (double d) { return audioTaper (d) * distortionPot; }
    double filterResistance (double f)     { return R7 + audioTaper (f) * filterPot; }

    // Entrada: V+ / Vin = s C1 R2 / ((1 + s C1 R2)(1 + s R3 C2) + s R2 C2)
    Tf inputTf() { return { Poly (0.0, C1 * R2), pole (C1 * R2) * pole (R3 * C2) + Poly (0.0, R2 * C2) }; }

    // Realimentação, da saída ao "-": F = Zi / (Zi + Zf) = (1 + s Rd C4) / ((1 + s Rd C4) + Rd Yi), Yi = soma das duas pernas
    Tf feedbackTf (double rd)
    {
        const Poly z = pole (rd * C4) * pole (tau1) * pole (tau2);
        const Poly legs = Poly (0.0, C5) * pole (tau2) + Poly (0.0, C6) * pole (tau1);
        return { z, z + rd * legs };
    }

    // Filter com a carga do gate: Yf = s C8 + s C9 / (1 + s tau8) é a admitância depois do resistor rt; o nó dos diodos vê
    // Y = Yf / (1 + rt Yf) e o gate recebe sua tensão por s tau8 / (1 + s tau8) (o divisor C9 / R8). O denominador é comum.
    Poly filterDen (double rt)
    {
        Poly d (1.0, tau8 + rt * (C8 + C9));
        d.c[2] = rt * C8 * tau8;
        return d;
    }
    Tf loadTf (double rt)
    {
        Poly n (0.0, C8 + C9);
        n.c[2] = C8 * tau8;
        return { n, filterDen (rt) };
    }
    Tf gateTf (double rt) { return { Poly (0.0, tau8), filterDen (rt) }; }

    // Integrador do op-amp (polo dominante) com a entrada diferencial em tanh: dv/dt = slew tanh (e / Vlin), com e = V+ - F{v}.
    // Em pequeno sinal é v' = wT e (wT = 2 pi GBW, Vlin = slew / wT); com |e| grande o v anda na taxa máxima do op-amp (o slew).
    // Trapézio: g(v) = v - vPrev - halfT (u (v) + uPrev) = 0, com F{v} = hist + b0 v (b0 > 0: a parte instantânea da realimentação).
    // g é crescente e |u| <= slew, então a raiz fica em [lo, hi]: Newton, e bisseção se o passo sair do intervalo. No máximo 12 iterações.
    inline double solveOpAmp (double vPrev, double uPrev, double vPlus, double hist, double b0, double halfT, double slew, double invVlin) noexcept
    {
        double lo = vPrev + halfT * (uPrev - slew), hi = vPrev + halfT * (uPrev + slew);
        double v = juce::jlimit (lo, hi, vPrev + 2.0 * halfT * uPrev);
        for (int n = 0; n < 12; ++n)
        {
            const double t = std::tanh ((vPlus - hist - b0 * v) * invVlin);
            const double g = v - vPrev - halfT * (slew * t + uPrev);
            (g > 0.0 ? hi : lo) = v;
            const double step = g / (1.0 + halfT * slew * invVlin * b0 * (1.0 - t * t));
            if (std::abs (step) < 1.0e-12)
                return v - step;
            const double next = v - step;
            v = (next >= lo && next <= hi) ? next : 0.5 * (lo + hi);
        }
        return v;
    }

    using C = std::complex<double>;
}

/* Op-amp de cada modo, todos os dados dos datasheets. Trilhos em torno do Vref (4,5 V), com o pedal a 9 V.
   LM308 (30 pF de compensação, a do esquema): GBW 1 MHz e slew 0,25 V/µs (tabela do LM108 da National/TI, "Bandwidth typ 1 MHz, Slew rate typ
   0,25 V/µs"; o ElectroSmash cita 0,3 V/µs; a dispersão entre as fontes é de ±20 %). Excursão: ±14 V típico em ±15 V com 10 k (TI SNOSBS5A),
   ou seja ~1 V dos trilhos: ±3,5 V em 9 V. Alimentação mínima ±2 V: opera a 9 V.
   OP07 (TI SLOS099H, OP07C/D): GBW 0,6 MHz típico (0,4 mínimo) e slew 0,3 V/µs (medido a ±5 V com 2 k). Excursão: ±13 V típico em ±15 V com 10 k,
   ou seja 2 V dos trilhos: ±2,5 V em 9 V.
   Fora do modelo (de propósito): a documentação do projeto GuitarPedal (Torvalds, GitHub, rat.md) mede um OP07CP no pedal com a saída 0,89 V abaixo do trilho
   de cima e 1,56 V acima do terra (a alimentação não é dita). Com 9 V isso seria +3,61 / -2,94 V. Não entrou porque é uma medida só e não há a equivalente do
   LM308: a assimetria sozinha tira o duty cycle de 50 % (o op-amp é um buffer em CC, o que força a média de volta a zero) e põe o 2º harmônico do Modern em
   -17 dB e o patamar em +0,66 / -0,55 V, uma diferença maior que todas as outras juntas e sem dado do outro lado para compará-la. */
const Rato::OpAmp& Rato::opAmp (Mode m) noexcept
{
    static constexpr OpAmp amps[] = { { "LM308", 1.0e6, 0.25e6, 3.5, -3.5 }, { "OP07", 0.6e6, 0.3e6, 2.5, -2.5 } };
    return amps[m == Mode::modern ? 1 : 0];
}

std::complex<double> Rato::ampGain (double hz, float distortionKnob, double gbwHz)
{
    const C s (0.0, juce::MathConstants<double>::twoPi * hz);
    const double rd = distortionResistance (juce::jlimit (0.0f, 1.0f, distortionKnob));
    const C zf = rd / (1.0 + s * rd * C4);
    const C yi = s * C5 / (1.0 + s * tau1) + s * C6 / (1.0 + s * tau2);
    const C f = 1.0 / (1.0 + zf * yi);
    return 1.0 / (f + (gbwHz > 0.0 ? s / (juce::MathConstants<double>::twoPi * gbwHz) : C (0.0)));
}

std::complex<double> Rato::linearResponse (double hz, float distortionKnob, float filterKnob, float volumeKnob, Mode m)
{
    const C s (0.0, juce::MathConstants<double>::twoPi * hz);
    const C hin = s * C1 * R2 / ((1.0 + s * C1 * R2) * (1.0 + s * R3 * C2) + s * R2 * C2);
    const C hamp = ampGain (hz, distortionKnob, opAmp (m).gbwHz);

    // nó dos diodos parados: R6 + C7 do op-amp, e de carga o filtro em paralelo com a condutância de pequeno sinal do par
    const double rt = filterResistance (juce::jlimit (0.0f, 1.0f, filterKnob));
    const C yf = s * C8 + s * C9 / (1.0 + s * tau8), yLoad = yf / (1.0 + rt * yf);
    const C zl = 1.0 / (2.0 * diode.Is / diode.nVt + yLoad), zs = R6 + 1.0 / (s * C7);
    const C hdiodes = zl / (zl + zs);
    const C hgate = 1.0 / (1.0 + rt * yf) * s * tau8 / (1.0 + s * tau8);
    return hin * hamp * hdiodes * hgate * followerGain * analog::audioTaper (volumeKnob);
}

void Rato::prepareFilters()
{
    for (auto* v : { &distortion, &filter, &volume, &mode })
    {
        v->reset (sampleRate, 0.05);
        v->setCurrentAndTargetValue (v->getTargetValue());
    }
    const double T = 1.0 / osRate;
    in.set (inputTf(), 2.0 * osRate);
    r7 = T / (2.0 * C7);
    g1 = 1.0 / (R6 + r7);
    halfT = 0.5 * T;
    lastDistortion = lastFilter = lastMode = -1.0f;
}

void Rato::snap() noexcept
{
    for (auto* v : { &distortion, &filter, &volume, &mode })
        v->setCurrentAndTargetValue (v->getTargetValue());
    setDistortionFilter (distortion.getCurrentValue());
    setFilterFilters (filter.getCurrentValue());
    setOpAmp (mode.getCurrentValue());
    volumeGain = volume.getCurrentValue();
}

void Rato::setDistortionFilter (double d) noexcept
{
    fb.set (feedbackTf (distortionResistance (d)), 2.0 * osRate);
    lastDistortion = (float) d;
}

void Rato::setFilterFilters (double f) noexcept
{
    const double rt = filterResistance (f), K = 2.0 * osRate;
    load.set (loadTf (rt), K);
    gate.set (gateTf (rt), K);
    lastFilter = (float) f;
}

// m = 0 (LM308) a 1 (OP07). Durante a rampa de 50 ms os dados do op-amp andam em linha reta entre os dois: o estado (a saída) é contínuo.
void Rato::setOpAmp (double m) noexcept
{
    const auto &a = opAmp (Mode::vintage), &b = opAmp (Mode::modern);
    const auto mix = [m] (double x, double y) { return x + m * (y - x); };
    slew = mix (a.slewVps, b.slewVps);
    invVlin = juce::MathConstants<double>::twoPi * mix (a.gbwHz, b.gbwHz) / slew;
    railHi = mix (a.railHi, b.railHi);
    railLo = mix (a.railLo, b.railLo);
    lastMode = (float) m;
}

void Rato::updateFilters (int baseSamples) noexcept
{
    if (const float d = distortion.skip (baseSamples); ! juce::exactlyEqual (d, lastDistortion))
        setDistortionFilter (d);
    if (const float f = filter.skip (baseSamples); ! juce::exactlyEqual (f, lastFilter))
        setFilterFilters (f);
    if (const float m = mode.skip (baseSamples); ! juce::exactlyEqual (m, lastMode))
        setOpAmp (m);
    volumeGain = volume.skip (baseSamples);
}

double Rato::tickOs (Channel& s, double x) noexcept
{
    // Op-amp: a saída é o estado do integrador (como no op-amp com compensação Miller), presa nos trilhos. Preso, a derivada é zero.
    const double vPlus = in.process (x, s.in);
    const double hist = fb.history (s.fb), b0 = fb.b[0];
    const double vFree = solveOpAmp (s.vo, s.u, vPlus, hist, b0, halfT, slew, invVlin);
    const double vo = juce::jlimit (railLo, railHi, vFree);
    double u = slew * std::tanh ((vPlus - hist - b0 * vo) * invVlin);
    if ((vo >= railHi && u > 0.0) || (vo <= railLo && u < 0.0))
        u = 0.0;
    probe.maxSlewVps = juce::jmax (probe.maxSlewVps, std::abs (vo - s.vo) * osRate);
    probe.maxOut = juce::jmax (probe.maxOut, vo);
    probe.minOut = juce::jmin (probe.minOut, vo);
    analog::Iir<3>::push (vo, b0 * vo + hist, s.fb);
    s.vo = vo;
    s.u = u;

    // Nó dos diodos: vo -> C7 -> R6 -> nó; o filtro (admitância Y, em forma de Norton com g2 = b0 de Y) e o par de diodos ao terra.
    const double h1 = s.vC7 + r7 * s.i7;
    const double yHist = load.history (s.load), g2 = load.b[0];
    const double v = solveDiodeNode (vo, h1, g1, -yHist / g2, g2, diode, s.vD);
    const double i1 = (vo - v - h1) * g1;
    s.vC7 += r7 * (i1 + s.i7);
    s.i7 = i1;
    s.vD = v;
    analog::Iir<2>::push (v, g2 * v + yHist, s.load);

    return gate.process (v, s.gate) * followerGain * volumeGain;
}
