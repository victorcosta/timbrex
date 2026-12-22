#include "YellowDist.h"

namespace
{
    using namespace analog;
    using C = std::complex<double>;

    // ====================================================================================================================================
    // Componentes. Nomes do esquema "DS1-A" do ElectroSmash (DS-1) e, no Custom, do esquema traçado do DS-1W (dylan159, freestompboxes, 2023-05-23).
    //
    // O Standard é o DS-1 (DS1-A). O Custom NÃO é o DS-1W inteiro: é o DS-1 mais as mudanças da posição Custom do DS-1W (clipe, realimentação, tone e Level),
    // lidas do traçado, com as aproximações listadas abaixo.
    //
    // Regra do projeto para o Custom: o que não pôde ser validado por inteiro contra o esquema aparece como aproximação, com a fonte, e não como modelo
    // do circuito. O traçado é de um DS-1W emprestado, fonte única e amadora ("confiante, especialmente no caminho do sinal", sem garantia de estar
    // livre de erro); os capacitores SMD não têm valor nele. Cada estágio do Custom, com a marca:
    //   CONFERIDO    = o valor está legível no traçado (e, onde há, bate com a simulação do tone stack que o próprio autor publicou);
    //   APROXIMAÇÃO  = o valor não está no traçado, está em dúvida ou vem de outra fonte (marcada).
    //   1. Booster e buffers: topologia igual à do DS-1 e valores legíveis iguais (R7 470 k, R8 100 k, R12 22 ohm, R11 10 k, C4 47 nF, R16 100 k): CONFERIDO.
    //      C2, C8 (o 250 pF) e C11 (o 68 nF) são SMD sem valor: APROXIMAÇÃO, os do DS-1. R4 é 1 M (DS-1: 100 k; só abaixo de ~5 Hz) e o transistor é
    //      2SC4117GR (DS-1: 2SC2240): não modelados.
    //   2. Op-amp: DISCRETO (par diferencial de JFET, espelho de corrente, PNP e seguidor NPN, todos com fonte de corrente), sem GBW, slew nem excursão
    //      no traçado; o autor só diz que o ganho em malha aberta é alto e que a malha fechada coincide com a do DS-1W. APROXIMAÇÃO: o NJM2904 nos dois modos.
    //   3. Realimentação (R39 22 k, R40 1 k, R43 150 k): CONFERIDO, e a topologia também, lida no traçado: o R40 é um resistor só (saída do op-amp -> R35 100 ohm
    //      -> nó A, onde o pot Distortion pega a realimentação -> R40 -> nó F), e do F saem o R43 + C30 (até o ponto de soma, pela chave U2B) e o R44 (até o clipe).
    //      A realimentação do ramo do C30 é tirada depois do R40 e a corrente do clipe cai nele (~1 V com os diodos conduzindo): o modelo tem isso (corrente do
    //      clipe em série com o R40 no ramo do C30; `feedbackNodal`, `tickOs`). O R35 fica dentro da malha (o pot e o ponto de soma são alimentados depois dele,
    //      então ele não entra em série com o clipe). C30 (SMD sem valor): APROXIMAÇÃO, 2,7 nF = o C10 do "DS-R", a versão simplificada do mesmo
    //      autor (CC BY-NC-SA; só o valor entra), que ele diz ter a mesma resposta em malha fechada do DS-1W na simulação. R36 3,3 k + C26 100 nF (do ponto
    //      de soma ao terra): NÃO MODELADO, o autor escreve que como estão no traçado o ganho fica alto em qualquer posição do Distortion, o que não bate
    //      com a experiência dele, desconfia de um fator 10 no valor e os omite no DS-R (seguiu-se o autor). C28 1 µF no terra do pot (o 0,47 µF do DS-1):
    //      o traçado mostra 1 µF nos dois modos, é do pedal (DS-1 x DS-1W) e não da chave: mantém-se 0,47 µF (efeito não modelado, pela mesma fórmula do ganho do
    //      op-amp: com o Distortion no máximo o corte de -3 dB iria de 72 Hz para 34 Hz, o ganho subiria 3,9 dB a 40 Hz, 2,1 dB a 72 Hz, 1,3 dB a 100 Hz e 0,4 dB a
    //      200 Hz; o teste do Yellow confere esses números). C7 100 pF: não existe no trecho da realimentação do traçado (CONFERIDO pela ausência)
    //      e vai a zero no Custom.
    //   4. Clipe: D12/D14 + R47 470 ohm + D13/D15 (a chave U2A os põe em curto no Standard) e R40 + R44 = 2 k de série (o R40 é o mesmo do item 3): CONFERIDO. Os diodos são "D" genérico
    //      (duplos SMD): APROXIMAÇÃO, 1N4148. C33 (acoplamento, SMD sem valor): APROXIMAÇÃO, 0,47 µF como no Standard.
    //   5. Tone: C38 33 nF (o Standard usa o C39 22 nF), C41 68 nF (Standard: C43 100 nF), R61 6,8 k, R62 2,2 k, R63 6,8 k, pot 20 k: CONFERIDO.
    //   6. Level: pot 100 k linear e, no Custom, R71 47 k ao Vref (com C46 10 µF): CONFERIDO ("o volume é com taper no Custom", diz o autor).
    // ====================================================================================================================================
    constexpr double Vcc = 9.0, Vref = 4.5;

    // Entrada: C1 47 nF com R2 470 k (o buffer a transistor é unitário e não entra)
    constexpr double C1 = 47.0e-9, R2 = 470.0e3;

    // Booster (Q2, 2SC2240): C2 0,47 µF + R4 100 k ao Vref, C3 47 nF até a base, R5 100 k da base ao terra, R7 470 k + C4 250 pF do coletor à base,
    // R8 10 k do coletor ao +9 V, R9 22 ohm no emissor; saída por C5 68 nF com R10 100 k ao Vref (o op-amp tem entrada de alta impedância).
    constexpr double C2 = 0.47e-6, R4 = 100.0e3, C3 = 47.0e-9, R5 = 100.0e3, R7 = 470.0e3, C4 = 250.0e-12, R8 = 10.0e3, R9 = 22.0, C5 = 68.0e-9, R10 = 100.0e3;
    constexpr double gR4 = 1.0 / R4, gR5 = 1.0 / R5, gR7 = 1.0 / R7, gR8 = 1.0 / R8, gR9 = 1.0 / R9;

    // Transistor (Ebers-Moll de transporte, sem capacitâncias nem efeito Early). CALIBRAÇÃO: Is = 1e-14 A (Vbe ~ 0,64 V a 0,4 mA); betaR = 3 (típico,
    // só aparece na saturação). betaF = 70, e não o hFE de folha de dados (200 a 700 a 2 mA, que cai a 0,3 mA): com 70 o ponto de repouso sai com o
    // coletor em 5,8 V e o ganho de alta frequência em 35 dB, os dois números do ElectroSmash (betaF = 200 daria 4,7 V e 36,2 dB).
    constexpr double Is = 1.0e-14, Vt = 0.02585, betaF = 70.0, betaR = 3.0;

    // Op-amp de ganho variável: Distortion 100 k linear (a lei do esquema), R13 4,7 k + C8 0,47 µF no terra (o traçado do DS-1W tem C28 1 µF: ver o item 3), C7 100 pF sobre
    // a parte da realimentação.
    constexpr double potD = 100.0e3, R13 = 4.7e3, C8 = 0.47e-6, C7 = 100.0e-12;

    // Op-amp (NJM2904, entre os op-amps que o ElectroSmash lista para o DS1-A; folha de dados Nisshinbo): GBW 0,6 MHz e slew 0,5 V/µs típicos. Excursão em
    // volts em torno do Vref (4,5 V, pedal a 9 V): +3,0 (VOH = V+ - 1,5 V, pela folha de dados) e -4,4 (VOL ~ 0,1 V é o valor típico da família LM358, não
    // confirmado no NJM2904). CALIBRAÇÃO: o BA728N e o M5223AL do mesmo circuito têm outros dados; o desvio entre eles não foi medido.
    constexpr double opGbw = 0.6e6, opSlew = 0.5e6, railHi = 3.0, railLo = -4.4;

    // Nó dos diodos: R14 2,2 k + C9 0,47 µF até 2 x 1N4148 (1 par antiparalelo) ao Vref, C10 10 nF em paralelo.
    constexpr double R14 = 2.2e3, C9 = 0.47e-6, C10 = 10.0e-9;
    constexpr Diode diode = silicon1N4148;

    // Tone e Level: passa-baixas R16 6,8 k + C12 0,1 µF; passa-altas C11 22 nF + R15 2,2 k, com R17 6,8 k ao Vref; pot Tone 20 k (linear) entre os dois;
    // Level 100 k (linear), R18 10 k e a carga do buffer de saída (R19 || R20 = 500 k).
    constexpr double R16 = 6.8e3, C12 = 0.1e-6, C11 = 22.0e-9, R15 = 2.2e3, R17 = 6.8e3, potT = 20.0e3, potL = 100.0e3, R18 = 10.0e3, Rload = 500.0e3;

    // Buffer de saída: C13 47 nF com R19 || R20 e C14 1 µF com R23 100 k (só tiram a CC; o ElectroSmash calcula 3,4 Hz e 1,6 Hz com 1 M)
    constexpr double C13 = 47.0e-9, C14 = 1.0e-6, R23 = 100.0e3;

    // ---- Custom (DS-1W): valores e a marca de cada um na tabela acima ----
    constexpr double R39 = 22.0e3, R40 = 1.0e3, R43 = 150.0e3, C30 = 2.7e-9;   // realimentação (C30: aproximação)
    constexpr double R44 = 1.0e3, R47 = 470.0, R14custom = R40 + R44;           // série até os diodos (R40 + R44, o R40 é um só); R47 entre os dois pares
    constexpr double C11custom = 33.0e-9, C12custom = 68.0e-9;                  // tone: C38 e C41
    constexpr double R71 = 47.0e3;                                              // carga do Level

    // Parâmetros do circuito na posição `m` da chave (0 = Standard, 1 = Custom). Em `m` entre os dois (a rampa de 50 ms) cada parâmetro anda em linha
    // reta: o capacitor C30 e a carga R71 entram aos poucos, o C7 sai, o segundo par de diodos e o R47 crescem (o R14 de 2,2 k vira R40 + R44).
    struct ModeParams { double c7, c30, r14, pairs, rChain, c11, c12, g71; };
    ModeParams modeParams (double m)
    {
        const auto mix = [m] (double a, double b) { return a + m * (b - a); };
        return { mix (C7, 0.0), mix (0.0, C30), mix (R14, R14custom), mix (1.0, 2.0), mix (0.0, R47), mix (C11, C11custom), mix (C12, C12custom), mix (0.0, 1.0 / R71) };
    }

    // ---------------------------------------------------------------- booster (Ebers-Moll)
    // O que o resto do circuito soma nos nós da base (b), do coletor (c) e do emissor (e) em cada amostra: a corrente do ramo de entrada (alpha - beta b,
    // com C2, R4 e C3 já eliminados), o capacitor C4 (condutância g4 e histórico ih4) e o ramo C5 + R10 do coletor (g5, h5).
    struct BoosterTerms { double alpha, beta, g4, ih4, g5, h5; };

    // Newton 3x3 nas tensões absolutas b, c, e (KCL dos três nós), com o limite de junção abaixo; as exponenciais saturam em 50 Vt. Sem alocação.
    const double vcrit = Vt * std::log (Vt / (std::sqrt (2.0) * Is)), boxV = 1000.0;   // vcrit = 0,73 V; boxV: só rede de segurança (o sinal e a alimentação ficam bem abaixo)
    void boosterNewton (const BoosterTerms& k, double& b, double& c, double& e, int maxIter) noexcept
    {
        double m = 0.0;
        for (int n = 0; n < maxIter; ++n)
        {
            const double vbe = b - e, vbc = b - c;
            const double ef = std::exp (std::min (vbe / Vt, 50.0)), er = vbc < -1.0 ? 0.0 : std::exp (std::min (vbc / Vt, 50.0));   // coletor reverso (a 1 V ou mais): e^-39 = 0
            const double gf = Is * ef / Vt, gr = Is * er / Vt, rr = gr * (1.0 + 1.0 / betaR);
            const double ic = Is * (ef - 1.0) - Is * (er - 1.0) * (1.0 + 1.0 / betaR), ib = Is * (ef - 1.0) / betaF + Is * (er - 1.0) / betaR;
            const double dIbb = gf / betaF + gr / betaR, dIbc = -gr / betaR, dIbe = -gf / betaF;
            const double dIcb = gf - rr, dIcc = rr, dIce = -gf;

            const double f1 = k.alpha - k.beta * b - b * gR5 - (b - c) * gR7 - k.g4 * (b - c) + k.ih4 - ib;
            const double f2 = (Vcc - c) * gR8 + (b - c) * gR7 + k.g4 * (b - c) - k.ih4 - ic - k.g5 * (c - Vref - k.h5);
            const double f3 = ic + ib - e * gR9;
            const double j11 = -k.beta - gR5 - gR7 - k.g4 - dIbb, j12 = gR7 + k.g4 - dIbc, j13 = -dIbe;
            const double j21 = gR7 + k.g4 - dIcb, j22 = -gR8 - gR7 - k.g4 - dIcc - k.g5, j23 = -dIce;
            const double j31 = dIcb + dIbb, j32 = dIcc + dIbc, j33 = dIce + dIbe - gR9;

            const double det = j11 * (j22 * j33 - j23 * j32) - j12 * (j21 * j33 - j23 * j31) + j13 * (j21 * j32 - j22 * j31);
            if (! (std::abs (det) > 1.0e-300))
            {
                TBX_EXHAUSTED (booster, HUGE_VAL);   // Jacobiana singular: também conta como não convergido
                return;
            }
            // J d = r, r = -f (Cramer)
            const double r1 = -f1, r2 = -f2, r3 = -f3;
            double d1 = (r1 * (j22 * j33 - j23 * j32) - j12 * (r2 * j33 - j23 * r3) + j13 * (r2 * j32 - j22 * r3)) / det;
            double d2 = (j11 * (r2 * j33 - j23 * r3) - r1 * (j21 * j33 - j23 * j31) + j13 * (j21 * r3 - r2 * j31)) / det;
            double d3 = (j11 * (j22 * r3 - r2 * j32) - j12 * (j21 * r3 - r2 * j31) + r1 * (j21 * j32 - j22 * j31)) / det;
            m = std::max ({ std::abs (d1), std::abs (d2), std::abs (d3) });
            // Limite das junções (o pnjlim do SPICE) no passo inteiro: se vbe ou vbc passa do vcrit (a exponencial já domina), o passo é escalado
            // para que a junção ande só Vt ln (1 + passo / Vt) (e, vindo de uma junção muito acima, caia direto ao vcrit). Sem isso o Newton salta
            // para o lado direito da exponencial, de onde só volta a Vt por iteração (20 a 40 iterações) e acaba parando longe da raiz.
            double lam = 1.0;
            const double v0s[2] = { vbe, vbc }, dvs[2] = { d1 - d3, d1 - d2 };
            for (int j = 0; j < 2; ++j)
                if (v0s[j] + dvs[j] > vcrit && std::abs (dvs[j]) > 2.0 * Vt)
                {
                    const double arg = 1.0 + dvs[j] / Vt;
                    const double vLimited = v0s[j] > 0.0 ? (arg > 0.0 ? v0s[j] + Vt * std::log (arg) : vcrit) : Vt * std::log ((v0s[j] + dvs[j]) / Vt);
                    lam = std::min (lam, (vLimited - v0s[j]) / dvs[j]);
                }
            b = juce::jlimit (-boxV, boxV, b + lam * d1);
            c = juce::jlimit (-boxV, boxV, c + lam * d2);
            e = juce::jlimit (-boxV, boxV, e + lam * d3);
            if (m < 1.0e-6)   // Newton é quadrático: o erro depois deste passo é ~m^2 / (2 Vt) = 2e-11 V
                return;
        }
        TBX_EXHAUSTED (booster, m);
    }

    // ---------------------------------------------------------------- op-amp: realimentação F(s) = V(-) / V(saída)
    // Distortion (p, de 0 a 1) divide o pot: Rt = potD p do cursor à saída (com C7), e potD (1 - p) do cursor ao terra, em série com R13 e C8. No Custom
    // (c30 > 0) o ponto de soma (J) recebe também R39 (do cursor) e R40 + R43 + C30 (da saída). A rede entra no DSP como ela é (nós W e J, capacitores
    // em trapézio) e não como um filtro de coeficientes: com o knob em movimento só as resistências mudam e os capacitores seguem carregados. `ampGain`
    // confere o resultado contra o nodal em frequência.

    // ---------------------------------------------------------------- tone + Level
    // Nós: T (pot Tone, lado do passa-baixas), N (entre C11 e R15), P (R15, R17 e o outro lado do pot), W (cursor do Tone). Nó dos diodos X.
    //   T: (gA + s C12 + gTW) T - gTW W = gA X;   P: (Yc + gR + gPW) P - gPW W = Yc X;   W: (gTW + gPW + gW) W = gTW T + gPW P
    // com Yc = s C11 / (1 + s C11 R15) (C11 e R15 em série) e gW a carga do cursor: Rtop + (Rbot || (R18 + Rload) || R71) do pot de Level.
    // Eliminando T e P: W / X = Nw / Dw e a admitância vista de X é Y = Ny / Dw (todos de grau 2). Conferido contra o nodal em `toneResponse`.
    struct ToneNet { Tf load, out; };
    ToneNet toneNet (double t, double l, const ModeParams& mp)
    {
        const double rtw = std::max (t * potT, 1.0), rpw = std::max ((1.0 - t) * potT, 1.0);   // o cursor nunca fecha em zero ohm
        const double gA = 1.0 / R16, gTW = 1.0 / rtw, gPW = 1.0 / rpw, gR = 1.0 / R17;
        const double rtop = (1.0 - l) * potL, rbot = l * potL, gL = 1.0 / (R18 + Rload) + mp.g71, rb2 = rbot / (1.0 + rbot * gL), rw = rtop + rb2;
        const double d = gTW + gPW + 1.0 / rw, tau15 = mp.c11 * R15, g2 = gR + gPW;

        const Poly a (gA + gTW, mp.c12), cp (g2, mp.c11 + g2 * tau15), d1 = pole (tau15), sC11 (0.0, mp.c11);
        const Poly acp = a * cp;
        const Poly nw = (gTW * gA) * cp + gPW * (sC11 * a);
        const Poly dw = d * acp + (-gTW * gTW) * cp + (-gPW * gPW) * (a * d1);
        const Poly q1 = Poly (gTW, mp.c12) * (d * cp + (-gPW * gPW) * d1) + (-gTW * gTW) * cp + (-gTW * gPW) * sC11;
        const Poly q2 = (g2 * d - gPW * gPW) * a + Poly (-g2 * gTW * gTW - gPW * gTW * gA);
        const Poly ny = gA * q1 + sC11 * q2;
        const double k = rb2 / (rtop + rb2) * Rload / (R18 + Rload);
        return { { ny + Poly (0.0, C10) * dw, dw }, { k * nw, dw } };
    }

    // ---------------------------------------------------------------- sistema linear complexo (Gauss com pivô), para as fórmulas de pequeno sinal
    template <int N>
    std::array<C, N> solveComplex (std::array<std::array<C, N>, N> a, std::array<C, N> b)
    {
        for (int i = 0; i < N; ++i)
        {
            int piv = i;
            for (int r = i + 1; r < N; ++r)
                if (std::abs (a[(size_t) r][(size_t) i]) > std::abs (a[(size_t) piv][(size_t) i])) piv = r;
            std::swap (a[(size_t) i], a[(size_t) piv]);
            std::swap (b[(size_t) i], b[(size_t) piv]);
            for (int r = i + 1; r < N; ++r)
            {
                const C f = a[(size_t) r][(size_t) i] / a[(size_t) i][(size_t) i];
                for (int cc = i; cc < N; ++cc) a[(size_t) r][(size_t) cc] -= f * a[(size_t) i][(size_t) cc];
                b[(size_t) r] -= f * b[(size_t) i];
            }
        }
        std::array<C, N> x {};
        for (int i = N - 1; i >= 0; --i)
        {
            C acc = b[(size_t) i];
            for (int cc = i + 1; cc < N; ++cc) acc -= a[(size_t) i][(size_t) cc] * x[(size_t) cc];
            x[(size_t) i] = acc / a[(size_t) i][(size_t) i];
        }
        return x;
    }

    // F(s) do op-amp pelo nodal em frequência (independente da rede no tempo de `setFeedback`): incógnitas W (cursor), J (ponto de soma) e, no Custom, F (o nó
    // depois do R40, de onde saem o R43 + C30 até J e o R44 até o clipe), com a saída = 1. `yClip` = admitância de F ao terra pelo ramo R44 + C9 + nó dos diodos
    // (só o Custom; a corrente do clipe cai no R40 e muda a tensão do ramo do C30). Devolve J (= V(-)) e F.
    struct Feedback { C j, f; };
    Feedback feedbackNodal (double hz, double p, const ModeParams& mp, C yClip)
    {
        const C s (0.0, juce::MathConstants<double>::twoPi * hz);
        const double rt = std::max (potD * p, 1.0e-3);
        const C yt = (1.0 + s * rt * mp.c7) / rt;                              // saída -> cursor: Rt || C7
        const C yb = 1.0 / (potD * (1.0 - p) + R13 + 1.0 / (s * C8));          // cursor -> terra
        const double y39 = 1.0 / R39;
        if (mp.c30 > 0.0)
        {
            const C y43 = 1.0 / (R43 + 1.0 / (s * mp.c30));                    // F -> ponto de soma
            const double y40 = 1.0 / R40;
            const auto x = solveComplex<3> ({ { { yt + yb + y39, -y39, 0.0 }, { -y39, y39 + y43, -y43 }, { 0.0, -y43, y40 + y43 + yClip } } }, { yt, 0.0, y40 });
            return { x[1], x[2] };
        }
        const auto x = solveComplex<2> ({ { { yt + yb + y39, -y39 }, { -y39, y39 } } }, { yt, 0.0 });
        return { x[1], 1.0 };
    }

    // Ganho do estágio do op-amp, 1 / (F + s / wT) (`gbwHz` = 0: ideal), e a tensão em F para saída = 1
    C ampStage (double hz, double p, const ModeParams& mp, C yClip, double gbwHz, C& f)
    {
        const C s (0.0, juce::MathConstants<double>::twoPi * hz);
        const auto fb = feedbackNodal (hz, p, mp, yClip);
        f = fb.f;
        return 1.0 / (fb.j + (gbwHz > 0.0 ? s / (juce::MathConstants<double>::twoPi * gbwHz) : C (0.0)));
    }
}

// ================================================================================================================================ fórmulas
YellowDist::Bias YellowDist::boosterBias()
{
    double b = 0.65, c = 5.8, e = 0.007;
    boosterNewton ({ 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 }, b, c, e, 300);
    return { b, c, e };
}

std::complex<double> YellowDist::ampGain (double hz, float distortionKnob, Mode m, double gbwHz)
{
    C f;
    return ampStage (hz, juce::jlimit (0.0f, 1.0f, distortionKnob), modeParams (m == Mode::custom ? 1.0 : 0.0), 0.0, gbwHz, f);
}

namespace
{
    // Nodal complexo do tone + Level: devolve a tensão no cursor do Tone (W) e a admitância vista do nó dos diodos, para X = 1.
    struct ToneSolved { C w, y; double k; };
    ToneSolved toneNodal (double hz, double t, double l, const ModeParams& mp)
    {
        const C s (0.0, juce::MathConstants<double>::twoPi * hz);
        const double rtw = std::max (t * potT, 1.0), rpw = std::max ((1.0 - t) * potT, 1.0);
        const double gA = 1.0 / R16, gTW = 1.0 / rtw, gPW = 1.0 / rpw, gR = 1.0 / R17, gF = 1.0 / R15;
        const double rtop = (1.0 - l) * potL, rbot = l * potL, gL = 1.0 / (R18 + Rload) + mp.g71, rb2 = rbot / (1.0 + rbot * gL), gW = 1.0 / (rtop + rb2);
        const C yC11 = s * mp.c11;
        // incógnitas T, N, P, W com X = 1
        const auto x = solveComplex<4> ({ { { gA + s * mp.c12 + gTW, 0.0, 0.0, -gTW },
                                            { 0.0, yC11 + gF, -gF, 0.0 },
                                            { 0.0, -gF, gF + gR + gPW, -gPW },
                                            { -gTW, 0.0, -gPW, gTW + gPW + gW } } },
                                        { gA, yC11, 0.0, 0.0 });
        return { x[3], gA * (1.0 - x[0]) + yC11 * (1.0 - x[1]), rb2 / (rtop + rb2) * Rload / (R18 + Rload) };
    }
}

std::complex<double> YellowDist::toneResponse (double hz, float toneKnob, float levelKnob, Mode m)
{
    const auto sol = toneNodal (hz, juce::jlimit (0.0f, 1.0f, toneKnob), juce::jlimit (0.0f, 1.0f, levelKnob), modeParams (m == Mode::custom ? 1.0 : 0.0));
    return sol.w * sol.k;
}

std::complex<double> YellowDist::boosterResponse (double hz)
{
    const C s (0.0, juce::MathConstants<double>::twoPi * hz);
    // nodal em torno do ponto de repouso (X = nó entre C2 e C3); a saída é a tensão em R10 (a entrada + do op-amp) sobre a da fonte
    const auto q = boosterBias();
    const double vbe = q.b - q.e, vbc = q.b - q.c;
    const double gf = Is * std::exp (vbe / Vt) / Vt, gr = Is * std::exp (vbc / Vt) / Vt, rr = gr * (1.0 + 1.0 / betaR), gpi = gf / betaF, gmu = gr / betaR;
    const C y2 = s * C2, y3 = s * C3, y4 = s * C4, y5 = s * C5 / (1.0 + s * C5 * R10);
    const auto x = solveComplex<4> ({ { { y2 + gR4 + y3, -y3, 0.0, 0.0 },
                                        { -y3, y3 + gR5 + gR7 + y4 + gpi + gmu, -(gR7 + y4) - gmu, -gpi },
                                        { 0.0, -(gR7 + y4) + gf - rr, gR8 + y5 + gR7 + y4 + rr, -gf },
                                        { 0.0, -(gf - rr + gpi + gmu), gmu - rr, gR9 + gf + gpi } } },
                                    { y2, 0.0, 0.0, 0.0 });
    return x[2] * s * C5 * R10 / (1.0 + s * C5 * R10);
}

std::complex<double> YellowDist::linearResponse (double hz, float distortionKnob, float toneKnob, float levelKnob, Mode m)
{
    const C s (0.0, juce::MathConstants<double>::twoPi * hz);
    const double mm = m == Mode::custom ? 1.0 : 0.0, tk = juce::jlimit (0.0f, 1.0f, toneKnob), lk = juce::jlimit (0.0f, 1.0f, levelKnob);
    const auto mp = modeParams (mm);
    const double tau1 = C1 * R2;
    const C hin = s * tau1 / (1.0 + s * tau1);

    const C hboost = boosterResponse (hz);

    // nó dos diodos parados: R14 + C9 do op-amp; a carga é o par (condutância de pequeno sinal da cadeia), C10 e o tone
    const auto tone = toneNodal (hz, tk, lk, mp);
    const double gd = 1.0 / (mp.pairs * diode.nVt / (2.0 * diode.Is) + mp.rChain);
    const C zl = 1.0 / (gd + s * C10 + tone.y);

    // Standard: o op-amp tem o clipe como carga ideal (fonte de tensão), e a fonte do nó é a saída. Custom: o R40 é compartilhado, a realimentação do C30 sai
    // de F (depois dele) e é carregada pelo clipe, e o nó dos diodos é alimentado por F através do R44 + C9.
    C hamp, hnode;
    if (m == Mode::custom)
    {
        const C zc = R44 + 1.0 / (s * C9);
        C f;
        hamp = ampStage (hz, juce::jlimit (0.0f, 1.0f, distortionKnob), mp, 1.0 / (zc + zl), opGbw, f);
        hnode = f * zl / (zl + zc);
    }
    else
    {
        C f;
        hamp = ampStage (hz, juce::jlimit (0.0f, 1.0f, distortionKnob), mp, 0.0, opGbw, f);
        hnode = zl / (zl + mp.r14 + 1.0 / (s * C9));
    }

    const double tauA = C13 * Rload, tauB = C14 * R23;
    const C hout = s * tauA / (1.0 + s * tauA) * s * tauB / (1.0 + s * tauB);
    return hin * hboost * hamp * hnode * tone.w * tone.k * hout;
}

// ================================================================================================================================ DSP
void YellowDist::prepareFilters()
{
    for (auto* v : { &distortion, &tone, &level, &mode })
    {
        v->reset (sampleRate, 0.05);
        v->setCurrentAndTargetValue (v->getTargetValue());
    }
    const double T = 1.0 / osRate, K = 2.0 * osRate;
    in.set ({ Poly (0.0, C1 * R2), pole (C1 * R2) }, K);
    {
        const double ta = C13 * Rload, tb = C14 * R23;
        Poly n;
        n.c[2] = ta * tb;
        hpOut.set ({ n, pole (ta) * pole (tb) }, K);
    }
    g2 = 2.0 * C2 / T; g3 = 2.0 * C3 / T; g4 = 2.0 * C4 / T;
    gs = g2 + g3 + gR4;
    beta = g3 * (g2 + gR4) / gs;
    r5 = T / (2.0 * C5);
    g5 = 1.0 / (R10 + r5);
    halfT = 0.5 * T;
    slew = opSlew;
    invVlin = juce::MathConstants<double>::twoPi * opGbw / opSlew;
    r9 = T / (2.0 * C9);

    // estado de repouso: transistor no ponto DC, capacitores carregados (sem isso o booster levaria ~100 ms para assentar a cada prepare)
    const auto q = boosterBias();
    rest = {};
    rest.b = q.b; rest.c = q.c; rest.e = q.e;
    rest.vC3 = Vref - q.b;
    rest.vC4 = q.b - q.c;
    rest.vC5 = q.c - Vref;
    lastDistortion = lastTone = lastLevel = lastMode = -1.0f;
}

void YellowDist::snap() noexcept
{
    for (auto* v : { &distortion, &tone, &level, &mode })
        v->setCurrentAndTargetValue (v->getTargetValue());
    state.fill (rest);
    lastMode = mode.getCurrentValue();
    setFeedback (distortion.getCurrentValue(), mode.getCurrentValue());
    setNode (mode.getCurrentValue());
    setToneFilters (tone.getCurrentValue(), level.getCurrentValue(), mode.getCurrentValue());
}

void YellowDist::setFeedback (double d, double m) noexcept
{
    const auto mp = modeParams (m);
    const double T = 1.0 / osRate, rt = potD * d, rb = R13 + potD * (1.0 - d), g39 = 1.0 / R39;
    fbG7 = mp.c7 > 1.0e-15 ? 2.0 * mp.c7 / T : 0.0;   // sem o C7 (Custom) o estado do trapézio com g = 0 só alternaria de sinal a cada amostra
    fbYt = 1.0 / std::max (rt, 1.0e-3) + fbG7;
    fbR8 = T / (2.0 * C8);
    fbG8 = 1.0 / (rb + fbR8);
    if (mp.c30 > 1.0e-15)
    {
        fbR30 = T / (2.0 * mp.c30);
        fbG30 = 1.0 / (R40 + R43 + fbR30);
    }
    else
        fbR30 = fbG30 = 0.0;
    fbS = fbYt + fbG8 + g39;
    const double den = fbS * (g39 + fbG30) - g39 * g39;
    fbB0a = fbYt * g39 / den;
    fbB0b = fbS * fbG30 / den;   // o `alpha` do acoplamento do R40 (tickOs) multiplica esta parte: b0 = fbB0a + fbB0b alpha
    fbInvD = 1.0 / den;
    lastDistortion = (float) d;
}

void YellowDist::setNode (double m) noexcept
{
    const auto mp = modeParams (m);
    g1 = 1.0 / (mp.r14 + r9);
    chainPairs = mp.pairs;
    chainR = mp.rChain;
}

void YellowDist::setToneFilters (double t, double l, double m) noexcept
{
    const auto net = toneNet (t, l, modeParams (m));
    load.set (net.load, 2.0 * osRate);
    out.set (net.out, 2.0 * osRate);
    lastTone = (float) t;
    lastLevel = (float) l;
}

void YellowDist::updateFilters (int baseSamples) noexcept
{
    const float d = distortion.skip (baseSamples), t = tone.skip (baseSamples), l = level.skip (baseSamples), m = mode.skip (baseSamples);
    const bool modeMoved = ! juce::exactlyEqual (m, lastMode);
    if (modeMoved || ! juce::exactlyEqual (d, lastDistortion))
        setFeedback (d, m);
    if (modeMoved)
    {
        setNode (m);
        lastMode = m;
    }
    if (modeMoved || ! juce::exactlyEqual (t, lastTone) || ! juce::exactlyEqual (l, lastLevel))
        setToneFilters (t, l, m);
}

double YellowDist::tickOs (Channel& s, double x) noexcept
{
    // Booster: C2 (da fonte a X), R4 (X ao Vref) e C3 (X à base) eliminam X; o resto é o Newton 3x3 do transistor.
    const double vs = Vref + in.process (x, s.in);
    const double ih2 = g2 * s.vC2 + s.i2, ih3 = g3 * s.vC3 + s.i3, ih4 = g4 * s.vC4 + s.i4;
    const double num = g2 * vs - ih2 + ih3 + gR4 * Vref;
    const double h5 = s.vC5 + r5 * s.i5;
    double b = s.b, c = s.c, e = s.e;
    boosterNewton ({ g3 * num / gs - ih3, beta, g4, ih4, g5, h5 }, b, c, e, 40);
    const double xn = (num + g3 * b) / gs;
    s.vC2 = vs - xn;  s.i2 = g2 * s.vC2 - ih2;
    s.vC3 = xn - b;   s.i3 = g3 * s.vC3 - ih3;
    s.vC4 = b - c;    s.i4 = g4 * s.vC4 - ih4;
    const double i5 = g5 * (c - Vref - h5);
    s.vC5 += r5 * (i5 + s.i5);
    s.i5 = i5;
    s.b = b; s.c = c; s.e = e;
    const double vPlus = R10 * i5;   // entrada + do op-amp, em torno do Vref
#ifdef TIMBREX_TESTING
    probe.plusMax = juce::jmax (probe.plusMax, vPlus);
    probe.plusMin = juce::jmin (probe.plusMin, vPlus);
#endif

    // Op-amp: a saída é o estado do integrador, presa nos trilhos (preso, a derivada é zero). V(-) = b0 vo + hist, da rede de realimentação.
    // No Custom o R40 é um só (saída -> R40 -> nó F; o R43 + C30 e o R44 saem de F): a corrente do clipe i1 cai nele antes do ramo do C30, uma fonte em série
    // (R40 i1) no ramo. i1 depende do clipe, que depende da saída: entra como o primeiro passo de Newton do nó dos diodos a partir da raiz anterior (com os
    // históricos de agora), i1 = i10 + sigma vSrc, o que muda só a fonte do ramo (alpha vo) e o histórico, sem resolver o clipe dentro do laço do op-amp.
    // Fica de fora o termo G R40^2 sigma (< 0,3 %) da corrente do ramo. (Medido: com o i1 da amostra anterior, sem o passo de Newton, o laço de ganho ~0,3 positivo
    // errava 0,2 dB contra a fórmula entre 4 e 10 kHz; com duas passadas completas (op-amp e clipe) o erro era o mesmo de agora, por 80 % mais CPU no Custom.)
    constexpr double g39 = 1.0 / R39;
    const double ih7 = fbG7 * s.fbV7 + s.fbI7, h8 = s.fbV8 + fbR8 * s.fbI8, h30 = s.fbV30 + fbR30 * s.fbI30;
    const double h1 = s.vC9 + r9 * s.i9, yHist = load.history (s.load), gl = load.b[0], h2 = -yHist / gl;
    double alpha = 1.0, h30c = h30;
    if (fbG30 > 0.0)
    {
        const double gSum = g1 + gl + s.gDiodes, vNode0 = (-g1 * h1 + gl * h2 - s.iDiodes + s.gDiodes * s.v) / gSum;   // nó dos diodos a vSrc = 0
        alpha = 1.0 - R40 * g1 * (gl + s.gDiodes) / gSum;
        h30c = h30 + R40 * g1 * (-h1 - vNode0);
    }
    const double hist = (g39 * (fbG8 * h8 - ih7) - fbS * fbG30 * h30c) * fbInvD, b0 = fbB0a + fbB0b * alpha;
    const double vFree = analog::solveOpAmp (s.vo, s.u, vPlus, hist, b0, halfT, slew, invVlin);
    const double vo = juce::jlimit (railLo, railHi, vFree);
    double u = slew * std::tanh ((vPlus - hist - b0 * vo) * invVlin);
    if ((vo >= railHi && u > 0.0) || (vo <= railLo && u < 0.0))
        u = 0.0;
#ifdef TIMBREX_TESTING
    probe.opMax = juce::jmax (probe.opMax, vo);
    probe.opMin = juce::jmin (probe.opMin, vo);
#endif
    const double i30 = fbG30 * (alpha * vo - (b0 * vo + hist) - h30c);   // corrente do ramo R43 + C30 (só no Custom: fbG30 = 0 no Standard)
    {
        const double j = b0 * vo + hist, w = (fbYt * vo - ih7 + fbG8 * h8 + g39 * j) / fbS;
        if (fbG7 > 0.0)
        {
            s.fbV7 = vo - w;
            s.fbI7 = fbG7 * s.fbV7 - ih7;
        }
        else
            s.fbV7 = s.fbI7 = 0.0;
        const double i8 = fbG8 * (w - h8);
        s.fbV8 += fbR8 * (i8 + s.fbI8);
        s.fbI8 = i8;
        if (fbG30 > 0.0)
        {
            s.fbV30 += fbR30 * (i30 + s.fbI30);
            s.fbI30 = i30;
        }
        else
            s.fbV30 = s.fbI30 = 0.0;
    }
    s.vo = vo;
    s.u = u;

    // Nó dos diodos: a fonte da cadeia é F = vo - R40 i30, com o R40 + R44 (o R14 do Custom) em série; a carga é C10 e o tone (admitância Y em forma de Norton)
    // e a cadeia de diodos ao Vref.
    const double vSrc = vo - R40 * i30;
    const double v = analog::solveDiodeChain (vSrc, h1, g1, h2, gl, diode, chainPairs, chainR, s.iDiodes, &s.gDiodes);
    const double i1 = (vSrc - v - h1) * g1;
    s.v = v;
    s.vC9 += r9 * (i1 + s.i9);
    s.i9 = i1;
#ifdef TIMBREX_TESTING
    probe.nodeMax = juce::jmax (probe.nodeMax, v);
    probe.nodeMin = juce::jmin (probe.nodeMin, v);
#endif
    analog::Iir<3>::push (v, gl * v + yHist, s.load);

    return hpOut.process (out.process (v, s.out), s.hpOut);
}
