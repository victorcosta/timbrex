#include "Cruncher.h"

namespace
{
    using namespace analog;
    using C = std::complex<double>;

    // ====================================================================================================================================
    // Componentes. Nomes e valores do esquema do Madbean Turnabout (a imagem do post do Prentiss Effects; o texto do post dá a análise), conferidos contra os layouts do Crunch Box V2
    // (tagboardeffects) e do JHS Angry Charlie (effectslayouts). O Turnabout é "baseado no JHS Andy Timmons / Angry Charlie" (rótulo do próprio esquema).
    //
    // Regra do projeto (como no Yellow Distortion): o que vem do esquema aparece como CONFERIDO, com a fonte; o que é calibração para chegar ao AT, que NÃO tem esquema
    // público, aparece como CALIBRAÇÃO ou ESCOLHA, e nunca como modelo do circuito.
    //
    //   1. Topologia e valores dos dois estágios, da entrada, do clipe, do EQ, do Air e do Volume: CONFERIDO no esquema do Turnabout (a imagem é legível; os layouts do Crunch Box V2
    //      e do Angry Charlie têm os mesmos valores: 22 nF, 1 k, 1 nF, 1 M, 220 nF, 1 k, 100 pF, 10 k, 1 M, 100 pF, 100 nF, 470 ohm, 22 nF x 2, e os pots Gain 100 k, Tone 10 k, Volume 100 k).
    //   2. Estágio 1 (op-amp não inversor): a perna de terra é 1 k (R5) + 220 nF (C4), a realimentação é 1 k (R4) + o Drive (100 k linear) em paralelo com 100 pF (C3). O ganho vai de
    //      1 + 1 k / 1 k = 2 a 1 + 101 k / 1 k = 102 (o Prentiss escreve 101: ignora o R4) acima de 1 / (2 pi R5 C4) = 723 Hz, e é 1 abaixo (o C4 abre a perna em CC). O texto do Prentiss chama o 723 Hz de "passa-baixas
    //      na realimentação"; pelo esquema é o canto do ganho (passa-altas na perna de terra). O C4 é 220 nF nas três fontes (a divergência 47 nF x 220 nF do estudo: o esquema legível e o layout
    //      do Angry Charlie dão 220 nF).
    //   2b. O pot de Drive age nos DOIS estágios (Turnabout, Aion Crescent e o Guv'nor, de onde vem a linhagem): o cursor é a saída do estágio 1, um lado do pot realimenta esse estágio e o
    //      outro (o pino 3) vai ao C5, em série com os 10 k do estágio 2. Até 2026-12-22 o Timbrex usava 10 k fixos, com até 21 dB a mais no Drive baixo (TBX-728).
    //   3. Estágio 2 (inversor): 10 k de entrada mais o resto do pot de Drive (110 k no Drive 0: ganho 9; 10 k no máximo: ganho 100), com 100 nF de acoplamento (159 Hz no Drive máximo) e
    //      1 M || 100 pF de realimentação: queda de 6 dB/oitava acima de 1,59 kHz.
    //   4. Clipe: C7 + 470 ohm até o nó, com o par antiparalelo ao terra. A chave do AT (Headroom) é a do Turnabout: 25 W = BAT41, 50 W = LED, 100 W = sem diodos
    //      (Prentiss: "o JHS Andy Timmons usa LEDs no 50W, BAT41 no 25W e nenhum diodo no 100W"). Os diodos são CALIBRAÇÃO (PedalBase.h).
    //   5. EQ: reostato de 10 k em série e 22 nF ao terra (passa-baixas de 723 Hz com o pot todo a 15 kHz com ele zerado, contando os 470 ohm). O esquema marca "10 kC" e os layouts do Angry
    //      Charlie e do Crunch Box dizem curva C / "Rev Log": o reostato é o trecho do cursor ao lado de 22 nF (o extremo horário), então a resistência é 10 k x taper A (1 - knob): no
    //      meio do curso 1 k (um comentário de leitor no post do Prentiss diz "linear"; os três esquemas/layouts dizem C: ESCOLHA, a curva C). EQ no máximo = mais agudo.
    //      Air: 25 k linear (B) entre o nó do EQ (extremo horário) e 22 nF ao terra (extremo anti-horário), com o cursor no Volume: no mínimo o Volume vê o 22 nF direto (passa-baixas
    //      de 1 / (2 pi 25 k 22 nF) = 289 Hz, o "289,5 Hz" do Prentiss); no máximo o Air é transparente. Air no máximo = mais agudo.
    //   6. Volume: o esquema do Turnabout marca 100 k B (linear) e o Prentiss recomenda 100 k A: ESCOLHA, curva A (a mesma lei do Green Drive e do Rato). No AT real a curva é desconhecida.
    //
    //   O que é do AT e não do Turnabout (as duas diferenças que o Prentiss lista, e uma divergência):
    //   7. C7 = 2,2 µF (o Turnabout tem 1 µF): do texto do Prentiss e do layout do Angry Charlie (2,2 µF). Soma médio-grave: o corte do C7 com 470 ohm + ~100 k de carga fica abaixo de 1 Hz, mas
    //      com o clipe conduzindo (470 ohm + a resistência do diodo) o canto passa para ~150 Hz e o C7 vira um passa-altas dinâmico.
    //   8. Air do Angry Charlie V1/V2 e (segundo um comentário de leitor) do AT: 100 nF em paralelo com os 22 nF do Air (122 nF; canto de 52 Hz no Air mínimo). O esquema do Turnabout
    //      e o texto do Prentiss ("só duas diferenças significativas": o C7 e o clipe) não têm esse capacitor: NÃO MODELADO, ficou o 22 nF do Turnabout. É o primeiro ajuste de ouvido
    //      a considerar se o Air mínimo do AT real for mais escuro que este.
    //   9. O boost do AT+ não existe aqui (TBX-720). A fonte do op-amp (o Turnabout põe um 1N5817 em série com os 9 V): a alimentação do op-amp é 9 - 0,3 V.
    // ====================================================================================================================================
    constexpr double C1 = 22.0e-9, R2 = 1.0e3, R3 = 1.0e6, C2 = 1.0e-9;               // entrada: acoplamento, série, polarização (1 M ao meio da alimentação) e o filtro de RF
    constexpr double R4 = 1.0e3, potDrive = 100.0e3, C3 = 100.0e-12;                  // estágio 1, realimentação: 1 k + Drive (100 k linear) || 100 pF
    constexpr double R5 = 1.0e3, C4 = 220.0e-9;                                       // estágio 1, perna de terra
    constexpr double C5 = 100.0e-9, R6 = 10.0e3, R7 = 1.0e6, C6 = 100.0e-12;          // estágio 2: acoplamento, entrada e realimentação
    constexpr double C7 = 2.2e-6, R8 = 470.0;                                         // do estágio 2 ao clipe (C7: o do AT, 2,2 µF)
    constexpr double eqPot = 10.0e3, C8 = 22.0e-9, airPot = 25.0e3, C9 = 22.0e-9, volumePot = 100.0e3;   // EQ, Air e a carga do Volume no cursor do Air
    constexpr double gL = 1.0 / volumePot, G7 = 1.0 / R7;

    // Op-amp LM833 (o do Turnabout e do Crunch Box; o AT não diz): GBW 15 MHz e slew 7 V/µs típicos (ON Semiconductor LM833/D e ST: 15 MHz a 100 kHz; TI dá 16 MHz; slew 7 V/µs, 5 mínimo).
    // GBW e slew são os da folha a ±15 V e valem aqui como APROXIMAÇÃO a 9 V (ambos caem um pouco com menos alimentação; a folha não dá o ponto de 9 V).
    // Excursão: ±13,5 V típico em ±15 V com 10 k (TI), ou seja ~1,5 V dos trilhos. CALIBRAÇÃO: o mesmo 1,5 V a 8,7 V de alimentação (9 V menos o 1N5817), ±2,85 V em torno do meio
    // (4,35 V); a folha não dá o ponto de 9 V.
    constexpr Cruncher::OpAmp lm833 { 15.0e6, 7.0e6, 2.85, -2.85 };

    // Posição 100 W: o Is do LED dividido por 1e20 leva o joelho do LED de 1,7 V a ~4 V, acima de qualquer saída do op-amp (a chave anda por essa curva na rampa de 50 ms).
    constexpr double noneDecades = 20.0;

    // Resistência mínima de 1 ohm (o cursor nunca fecha em zero). Sem std::max de propósito: com um knob NaN do host ele devolveria 1 e esconderia o NaN, e o estado não seria recuperado.
    double atLeast1 (double r)       { return r < 1.0 ? 1.0 : r; }
    double eqResistance (double e)   { return atLeast1 (eqPot * audioTaper (1.0 - e)); }
    double airTop (double a)         { return atLeast1 ((1.0 - a) * airPot); }
    double airBottom (double a)      { return atLeast1 (a * airPot); }

    // Entrada: V+ / Vin = s C1 R3 / ((1 + s C1 R2)(1 + s R3 C2) + s C1 R3)
    Tf inputTf() { return { Poly (0.0, C1 * R3), pole (C1 * R2) * pole (R3 * C2) + Poly (0.0, C1 * R3) }; }

    // EQ + Air + a carga do Volume, do nó do clipe (X) ao cursor do Air (W). Nós: A (o EQ, com C8), W (cursor do Air, carregado por 100 k), C (o 22 nF do Air).
    //   o ramo do C9 visto de W: Y_C = s C9 / (1 + s Rb C9);  Y_W = gL + Y_C = nW / dW;  dS = ga dW + nW;  nA = s C8 dS + ga nW
    //   D = gt dS + nA;  Y(X) = gt nA / D;  W / X = gt ga dW / D      (gt = 1 / reostato do EQ, ga = 1 / parte de cima do Air)
    // Os dois de grau 2 sobre o mesmo D. `toneNodal` abaixo confere pela cadeia de impedâncias.
    struct ToneNet { Tf load, out; };
    ToneNet toneNet (double e, double a)
    {
        const double gt = 1.0 / eqResistance (e), ga = 1.0 / airTop (a), tau9 = airBottom (a) * C9;
        const Poly dW = pole (tau9), nW (gL, gL * tau9 + C9);
        const Poly dS = ga * dW + nW;
        const Poly nA = Poly (0.0, C8) * dS + ga * nW;
        const Poly d = gt * dS + nA;
        return { { gt * nA, d }, { (gt * ga) * dW, d } };
    }

    struct ToneSolved { C y, w; };   // admitância vista de X e W / X, pela cadeia de impedâncias (independente de `toneNet`)
    ToneSolved toneNodal (double hz, double e, double a)
    {
        const C s (0.0, juce::MathConstants<double>::twoPi * hz);
        const double rt = eqResistance (e), rtop = airTop (a), rb = airBottom (a);
        const C zW = 1.0 / (gL + 1.0 / (rb + 1.0 / (s * C9)));
        const C zA = 1.0 / (s * C8 + 1.0 / (rtop + zW));
        return { 1.0 / (rt + zA), zA / (rt + zA) * zW / (rtop + zW) };
    }
}

// ================================================================================================================================ fórmulas
const Cruncher::OpAmp& Cruncher::opAmp() noexcept { return lm833; }

analog::Diode Cruncher::diode (double m) noexcept
{
    m = juce::jlimit (0.0, 2.0, m);
    const analog::Diode &b = analog::schottkyBAT41, &l = analog::redLed;
    if (m <= 1.0)
        return { std::exp (std::log (b.Is) + m * (std::log (l.Is) - std::log (b.Is))), b.nVt + m * (l.nVt - b.nVt), b.vMax + m * (l.vMax - b.vMax) };
    return { l.Is * std::pow (10.0, -noneDecades * (m - 1.0)), l.nVt, 20.0 };
}

std::complex<double> Cruncher::inputResponse (double hz)
{
    const C s (0.0, juce::MathConstants<double>::twoPi * hz);
    return s * C1 * R3 / ((1.0 + s * C1 * R2) * (1.0 + s * R3 * C2) + s * C1 * R3);
}

std::complex<double> Cruncher::stage1Gain (double hz, float driveKnob, double gbwHz)
{
    const C s (0.0, juce::MathConstants<double>::twoPi * hz);
    const double rf = R4 + potDrive * juce::jlimit (0.0f, 1.0f, driveKnob);
    const C zf = rf / (1.0 + s * rf * C3), zg = R5 + 1.0 / (s * C4);
    const C f = zg / (zg + zf);   // V(-) / saída
    return 1.0 / (f + (gbwHz > 0.0 ? s / (juce::MathConstants<double>::twoPi * gbwHz) : C (0.0)));
}

std::complex<double> Cruncher::stage2Gain (double hz, float driveKnob, double gbwHz)
{
    const C s (0.0, juce::MathConstants<double>::twoPi * hz);
    const C yin = 1.0 / (R6 + potDrive * (1.0 - juce::jlimit (0.0f, 1.0f, driveKnob)) + 1.0 / (s * C5)), yf = G7 + s * C6;
    return -yin / (yf + (yin + yf) * (gbwHz > 0.0 ? s / (juce::MathConstants<double>::twoPi * gbwHz) : C (0.0)));
}

std::complex<double> Cruncher::toneResponse (double hz, float eqKnob, float airKnob)
{
    return toneNodal (hz, juce::jlimit (0.0f, 1.0f, eqKnob), juce::jlimit (0.0f, 1.0f, airKnob)).w;
}

std::complex<double> Cruncher::linearResponse (double hz, float driveKnob, float eqKnob, float airKnob, float volumeKnob, Headroom h)
{
    const C s (0.0, juce::MathConstants<double>::twoPi * hz);
    const C hin = inputResponse (hz);
    const double gbw = lm833.gbwHz;
    const auto tone = toneNodal (hz, juce::jlimit (0.0f, 1.0f, eqKnob), juce::jlimit (0.0f, 1.0f, airKnob));

    // nó do clipe com o diodo parado: R8 + C7 do estágio 2; a carga é o EQ + Air e a condutância de pequeno sinal do par (zero sem diodos)
    const auto d = diode (h == Headroom::w25 ? 0.0 : h == Headroom::w50 ? 1.0 : 2.0);
    const double gd = h == Headroom::w100 ? 0.0 : 2.0 * d.Is / d.nVt;
    const C zl = 1.0 / (gd + tone.y), zs = R8 + 1.0 / (s * C7);
    return hin * stage1Gain (hz, driveKnob, gbw) * stage2Gain (hz, driveKnob, gbw) * (zl / (zl + zs)) * tone.w * analog::audioTaper (volumeKnob);
}

// ================================================================================================================================ DSP
void Cruncher::prepareFilters()
{
    for (auto* v : { &drive, &eq, &air, &volume, &headroom })
    {
        v->reset (sampleRate, 0.05);
        v->setCurrentAndTargetValue (v->getTargetValue());
    }
    const double T = 1.0 / osRate;
    in.set (inputTf(), 2.0 * osRate);
    halfT = 0.5 * T;
    slew = lm833.slewVps;
    invVlin = juce::MathConstants<double>::twoPi * lm833.gbwHz / slew;
    railHi = lm833.railHi;
    railLo = lm833.railLo;

    g3 = 2.0 * C3 / T;
    r4 = T / (2.0 * C4);
    gg = 1.0 / (R5 + r4);
    r5 = T / (2.0 * C5);
    g6 = 2.0 * C6 / T;
    r7 = T / (2.0 * C7);
    g1 = 1.0 / (R8 + r7);
    lastDrive = lastEq = lastAir = lastHeadroom = -1.0f;
}

void Cruncher::snap() noexcept
{
    for (auto* v : { &drive, &eq, &air, &volume, &headroom })
        v->setCurrentAndTargetValue (v->getTargetValue());
    setDriveNetwork (drive.getCurrentValue());
    setToneFilters (eq.getCurrentValue(), air.getCurrentValue());
    setClipper (headroom.getCurrentValue());
    volumeGain = volume.getCurrentValue();
}

// Só as resistências mudam com o Drive (a realimentação do estágio 1 e a entrada do estágio 2); os capacitores (C3, C4 e C5) seguem carregados.
void Cruncher::setDriveNetwork (double d) noexcept
{
    gf = 1.0 / (R4 + potDrive * d);
    invS1 = 1.0 / (gf + g3 + gg);
    b01 = (gf + g3) * invS1;
    gin = 1.0 / (R6 + potDrive * (1.0 - d) + r5);
    invS2 = 1.0 / (gin + G7 + g6);
    b02 = (G7 + g6) * invS2;
    lastDrive = (float) d;
}

void Cruncher::setToneFilters (double e, double a) noexcept
{
    const auto net = toneNet (e, a);
    const double K = 2.0 * osRate;
    load.set (net.load, K);
    out.set (net.out, K);
    lastEq = (float) e;
    lastAir = (float) a;
}

// m = 0 (25 W, BAT41) a 2 (100 W, sem diodos), passando pelo LED em 1. Durante a rampa de 50 ms o diodo anda em linha reta nos parâmetros do modelo (`diode`): o estado (C7) é contínuo.
void Cruncher::setClipper (double m) noexcept
{
    clip = diode (m);
    clipOff = m >= 2.0;
    lastHeadroom = (float) m;
}

void Cruncher::updateFilters (int baseSamples) noexcept
{
    const float d = drive.skip (baseSamples), e = eq.skip (baseSamples), a = air.skip (baseSamples), m = headroom.skip (baseSamples);
    if (! juce::exactlyEqual (d, lastDrive))
        setDriveNetwork (d);
    if (! juce::exactlyEqual (e, lastEq) || ! juce::exactlyEqual (a, lastAir))
        setToneFilters (e, a);
    if (! juce::exactlyEqual (m, lastHeadroom))
        setClipper (m);
    volumeGain = volume.skip (baseSamples);
}

double Cruncher::tickOs (Channel& s, double x) noexcept
{
    // Estágio 1: V(-) = b01 vo + hist, da rede (Rf || C3 até a saída; R5 + C4 até o terra). A saída do op-amp é o estado do integrador, presa nos trilhos (preso, a derivada é zero).
    const double vPlus = in.process (x, s.in);
    const double ih3 = g3 * s.vC3 + s.i3, h4 = s.vC4 + r4 * s.i4;
    const double hist1 = (gg * h4 - ih3) * invS1;
    double t1 = 0.0;
    const double vFree1 = analog::solveOpAmp (s.vo1, s.u1, vPlus, hist1, b01, halfT, slew, invVlin, &t1);
    const double vo1 = juce::jlimit (railLo, railHi, vFree1);
    if (! juce::exactlyEqual (vo1, vFree1))   // preso nos trilhos: a corrente da entrada diferencial é a do ponto preso
        t1 = std::tanh ((vPlus - hist1 - b01 * vo1) * invVlin);
    double u1 = slew * t1;
    if ((vo1 >= railHi && u1 > 0.0) || (vo1 <= railLo && u1 < 0.0))
        u1 = 0.0;
    const double vm1 = b01 * vo1 + hist1;
    s.vC3 = vo1 - vm1;
    s.i3 = g3 * s.vC3 - ih3;
    const double i4 = gg * (vm1 - h4);
    s.vC4 += r4 * (i4 + s.i4);
    s.i4 = i4;

    // Estágio 2 (inversor): o ponto de soma recebe o estágio 1 por C5 + R6 e a saída por R7 || C6; V+ = 0 (o meio da alimentação).
    const double ih6 = g6 * s.vC6 + s.i6, h5 = s.vC5 + r5 * s.i5;
    const double hist2 = (gin * (vo1 - h5) - ih6) * invS2;
    double t2 = 0.0;
    const double vFree2 = analog::solveOpAmp (s.vo2, s.u2, 0.0, hist2, b02, halfT, slew, invVlin, &t2);
    const double vo2 = juce::jlimit (railLo, railHi, vFree2);
    if (! juce::exactlyEqual (vo2, vFree2))
        t2 = std::tanh ((-hist2 - b02 * vo2) * invVlin);
    double u2 = slew * t2;
    if ((vo2 >= railHi && u2 > 0.0) || (vo2 <= railLo && u2 < 0.0))
        u2 = 0.0;
    const double vm2 = b02 * vo2 + hist2;
    s.vC6 = vo2 - vm2;
    s.i6 = g6 * s.vC6 - ih6;
    const double i5 = gin * (vo1 - vm2 - h5);
    s.vC5 += r5 * (i5 + s.i5);
    s.i5 = i5;
#ifdef TIMBREX_TESTING
    probe.s1Max = juce::jmax (probe.s1Max, vo1);
    probe.s1Min = juce::jmin (probe.s1Min, vo1);
    probe.s2Max = juce::jmax (probe.s2Max, vo2);
    probe.s2Min = juce::jmin (probe.s2Min, vo2);
    probe.maxSlewVps = juce::jmax (probe.maxSlewVps, std::abs (vo1 - s.vo1) * osRate, std::abs (vo2 - s.vo2) * osRate);
#endif
    s.vo1 = vo1;
    s.u1 = u1;
    s.vo2 = vo2;
    s.u2 = u2;

    // Nó do clipe: vo2 -> C7 -> R8 -> nó; o EQ + Air (admitância Y, em forma de Norton) e o par de diodos ao terra (a posição 100 W não tem diodos).
    const double h1 = s.vC7 + r7 * s.i7;
    const double yHist = load.history (s.load), gl = load.b[0], h2 = -yHist / gl;
    const double v = clipOff ? ((vo2 - h1) * g1 + h2 * gl) / (g1 + gl) : analog::solveDiodeNode (vo2, h1, g1, h2, gl, clip, s.v);
    const double i7 = (vo2 - v - h1) * g1;
    s.vC7 += r7 * (i7 + s.i7);
    s.i7 = i7;
    s.v = v;
#ifdef TIMBREX_TESTING
    probe.nodeMax = juce::jmax (probe.nodeMax, v);
    probe.nodeMin = juce::jmin (probe.nodeMin, v);
#endif
    analog::Iir<2>::push (v, gl * v + yHist, s.load);

    return out.process (v, s.out) * volumeGain;
}
