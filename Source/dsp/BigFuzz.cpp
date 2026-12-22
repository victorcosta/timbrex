#include "BigFuzz.h"

#include <limits>

namespace
{
    using namespace analog;
    using C = std::complex<double>;
    using Parts = BigFuzz::Parts;

    // ====================================================================================================================================
    // Componentes. Nomes e numeração do Kit Rae (BigMuffPage.com): Q4 = booster de entrada, Q3 e Q2 = estágios de clipe, Q1 = saída.
    // Cada versão é UMA revisão documentada, lida do esquema traçado pelo Kit Rae (os três esquemas dizem "linear taper potentiometers"):
    //   Triangle   = "Version 1 Big Muff - Triangle 72#2" (1972-73). O Kit Rae diz que é a base da maioria dos clones de Triangle, embora rara no original; a
    //                BOM "Triangle Version" da General Guitar Gadgets (2014March24) segue este circuito e diverge dele em alguns capacitores e nos pots. O original
    //                é PNP (FS37000); aqui fica NPN (o circuito espelhado soa igual, só inverte a polaridade da saída, que o pedal não fixa).
    //                Os dois estágios de clipe NÃO são iguais (o único caso nas três versões): Q3 com R18 = 12 k e R21 = 150 ohm, Q2 com R11 = 22 k e R10 = 82 ohm.
    //                Reconferido na revisão (2026-12-22) no esquema do Kit Rae (bigmuffpage.com, "Big Muff Pi versions schematics part 1", imagem
    //                "KITS V1 72-2 SCHEMATIC") e na BOM Triangle da GGG, que traz a mesma assimetria: não é erro de leitura.
    //   Ram's Head = "Version 2 Big Muff - Violet 1st Version - 1973 #4" (traçado de 18 exemplares iguais; "vi mais V2 com este circuito do que qualquer
    //                outro"). Escolhido entre as revisões V2 por ser a mais comum. As BOMs "Violet Ram's Head" e "Ram's Head" da GGG são outras variantes
    //                (divergem desta em resistores e capacitores): nenhuma das duas é esta.
    //   Russian    = "Version 7C Bubble Font Green Russian, Black Russian / Version 8 Small Box Black Russian" (o mesmo netlist do Big-Bubble-Muff, MIT,
    //                conferido por ele contra o ngspice). Diverge da BOM "Green Russian" da GGG no R4 (ficou o do Kit Rae) e nos pots.
    // Iguais nas três: C1, C4, C5, C13, C3 e C2 de 0,1 µF; C8 de 0,01 µF; R3 de 100 k; R4 de 2,7 k; os três pots de 100 k lineares.
    // Escolhas (não vêm das revisões): os mesmos transistores e diodos nas três (BC547C e 1N914, abaixo) e a carga de 1 MΩ na saída.
    // ====================================================================================================================================
    //                 R2      C1      R14     R9      C10       R13     R22    C4      R23    C5      R19     R20     R17     C12       C6       R18     R21
    //                 C13     R12     R16     R15     C11       C7       R11     R10    C9        R5      R8      C8      C3      R7      R3      R6      R4     C2
    const Parts table[3] = {
        { 33.0e3, 0.1e-6, 82.0e3, 390.0e3, 560.0e-12, 22.0e3, 82.0,  0.1e-6, 820.0, 0.1e-6, 8.2e3,  82.0e3, 390.0e3, 560.0e-12, 0.05e-6, 12.0e3, 150.0,
          0.1e-6, 8.2e3,  82.0e3, 390.0e3, 560.0e-12, 0.05e-6, 22.0e3, 82.0,  0.004e-6,  39.0e3, 39.0e3, 0.01e-6, 0.1e-6, 390.0e3, 100.0e3, 12.0e3, 2.7e3, 0.1e-6 },   // Triangle 72#2
        { 33.0e3, 0.1e-6, 100.0e3, 470.0e3, 470.0e-12, 12.0e3, 100.0, 0.1e-6, 560.0, 0.1e-6, 8.2e3, 100.0e3, 470.0e3, 470.0e-12, 0.1e-6, 12.0e3, 100.0,
          0.1e-6, 8.2e3, 100.0e3, 470.0e3, 470.0e-12, 0.1e-6,  12.0e3, 100.0, 0.004e-6,  33.0e3, 33.0e3, 0.01e-6, 0.1e-6, 470.0e3, 100.0e3, 12.0e3, 2.7e3, 0.1e-6 },  // Violet 1st, 1973 #4
        { 39.0e3, 0.1e-6, 100.0e3, 470.0e3, 470.0e-12, 12.0e3, 390.0, 0.1e-6, 1.0e3, 0.1e-6, 10.0e3, 100.0e3, 470.0e3, 470.0e-12, 0.047e-6, 12.0e3, 390.0,
          0.1e-6, 10.0e3, 100.0e3, 470.0e3, 470.0e-12, 0.047e-6, 12.0e3, 390.0, 0.0039e-6, 22.0e3, 20.0e3, 0.01e-6, 0.1e-6, 470.0e3, 100.0e3, 10.0e3, 2.7e3, 0.1e-6 }, // V7C / V8
    };
    constexpr double Vcc = 9.0;
    // Pots: cada lado leva +1 ohm (o total não muda com o knob, então o ponto de repouso do Q2, que vê o tone em CC, também não; o Big-Bubble-Muff prende cada lado
    // em >= 1 ohm, a diferença só aparece nas pontas e é de 1 ohm).
    constexpr double potP = 100.0e3, potEnd = 1.0, Rload = 1.0e6;

    // Interpolação da chave (0 = Triangle, 1 = Ram's Head, 2 = Russian): cada componente anda em linha reta entre as versões vizinhas (rampa de 50 ms).
    constexpr size_t numParts = sizeof (Parts) / sizeof (double);
    static_assert (sizeof (Parts) == numParts * sizeof (double) && std::is_trivially_copyable_v<Parts>);
    Parts mixParts (double ver) noexcept
    {
        ver = juce::jlimit (0.0, 2.0, std::isfinite (ver) ? ver : 2.0);
        const int k = ver >= 1.0 ? 1 : 0;
        const double f = ver - k;
        std::array<double, numParts> a, b;
        std::memcpy (a.data(), &table[k], sizeof (Parts));
        std::memcpy (b.data(), &table[k + 1], sizeof (Parts));
        for (size_t j = 0; j < numParts; ++j) a[j] += f * (b[j] - a[j]);
        Parts p;
        std::memcpy (&p, a.data(), sizeof (Parts));
        return p;
    }

    // ---------------------------------------------------------------- dispositivos
    // Transistor: o núcleo de Ebers-Moll (transporte) do modelo SPICE do BC547C (Philips, biblioteca do LTspice), o mesmo subconjunto que o Big-Bubble-Muff usa e
    // mediu contra o modelo completo (Gummel-Poon): IS = 4,679e-14, NF = 1,01, NR = 1,019, BF = 458,7, BR = 11,57; sem efeito Early, alta injeção, fuga,
    // resistências e capacitâncias. Diodo: o 1N914 da onsemi (IS = 2,52 nA, N = 1,752), sem RS, CJO e TT. Vt a 27 °C, a constante do ngspice.
    constexpr double Vt = 0.025864917;
    constexpr double qIs = 4.679e-14, qBf = 458.7, qBr = 11.57, vtF = 1.01 * Vt, vtR = 1.019 * Vt;
    constexpr double dIs = 2.52e-9, dNVt = 1.752 * Vt;
    const double vcritF = vtF * std::log (vtF / (std::sqrt (2.0) * qIs)), vcritR = vtR * std::log (vtR / (std::sqrt (2.0) * qIs)),
                 vcritD = dNVt * std::log (dNVt / (std::sqrt (2.0) * dIs));

    // Correntes de coletor e de base e as derivadas (cb = dIc/db, ...). Coletor reverso abaixo de -1 V: e^-38 = 0.
    struct Bjt { double ic, ib, cb, cc, ce, bb, bc, be; };
    inline Bjt bjt (double b, double c, double e) noexcept
    {
        const double vbc = b - c;
        const double ef = std::exp (std::min ((b - e) / vtF, 50.0)), er = vbc < -1.0 ? 0.0 : std::exp (std::min (vbc / vtR, 50.0));
        const double iF = qIs * (ef - 1.0), iR = qIs * (er - 1.0), gf = qIs * ef / vtF, gr = qIs * er / vtR, kr = 1.0 + 1.0 / qBr;
        return { iF - kr * iR, iF / qBf + iR / qBr, gf - kr * gr, kr * gr, -gf, gf / qBf + gr / qBr, -gr / qBr, -gf / qBf };
    }

    // Par de diodos antiparalelos: corrente e condutância na tensão v
    struct Pair { double i, g; };
    inline Pair diodes (double v) noexcept
    {
        const double e = std::exp (juce::jlimit (-50.0, 50.0, v / dNVt)), ei = 1.0 / e;
        return { dIs * (e - ei), dIs / dNVt * (e + ei) };
    }

    // Limite de junção do SPICE (pnjlim, ngspice devsup.c): quanto do passo `dv` a junção em `v0` pode andar. Se o passo leva a junção além do vcrit (onde a
    // exponencial já domina), ela anda só Vt ln (1 + passo / Vt) (e, vindo de muito acima, cai direto ao vcrit). O Newton escala o passo inteiro pelo menor
    // fator (como o booster do Yellow Distortion). Sem isso o passo salta para o lado direito da exponencial e volta só Vt por iteração.
    inline double limitScale (double v0, double dv, double vt, double vcrit) noexcept
    {
        if (v0 + dv > vcrit && std::abs (dv) > 2.0 * vt)
        {
            const double arg = 1.0 + dv / vt;
            const double vLim = v0 > 0.0 ? (arg > 0.0 ? v0 + vt * std::log (arg) : vcrit) : vt * std::log ((v0 + dv) / vt);
            return (vLim - v0) / dv;
        }
        return 1.0;
    }

    // O maior fator (até 1) do passo `d` a partir de `x` que respeita o limite de junção em todas: base-emissor e base-coletor dos quatro transistores e os dois
    // pares de diodos, nos dois sentidos.
    inline double junctionScale (const std::array<double, 14>& x, const std::array<double, 14>& d) noexcept
    {
        double lam = 1.0;
        for (const auto& [b, c, e] : { std::array<size_t, 3> { 0, 1, 2 }, { 3, 4, 5 }, { 7, 8, 9 }, { 11, 12, 13 } })
            lam = std::min ({ lam, limitScale (x[b] - x[e], d[b] - d[e], vtF, vcritF), limitScale (x[b] - x[c], d[b] - d[c], vtR, vcritR) });
        for (const auto& [dn, c] : { std::pair<size_t, size_t> { 6, 4 }, { 10, 8 } })
        {
            const double vd = x[dn] - x[c], dd = d[dn] - d[c];
            lam = std::min ({ lam, limitScale (vd, dd, dNVt, vcritD), limitScale (-vd, -dd, dNVt, vcritD) });
        }
        return lam;
    }

    // Um estágio linearizado: incógnitas b, c, e e (se `clip`) d, o nó entre o capacitor e os diodos; `s` é a segunda coluna do lado direito (o acoplamento com a
    // base do estágio seguinte). Elimina d e e (pivôs positivos por construção, gd + G6 e gE + gm (1 + 1/BF), que dominam a coluna) e resolve b, c por Cramer:
    // sem busca de pivô, sem desvio. Falso se o determinante 2x2 é nulo ou NaN. Em `r` e `s` ficam as soluções. Sem alocação.
    struct Stage { double a[4][4]; double r[4], s[4]; };
    inline bool solveStage (Stage& m, bool clip) noexcept
    {
        const auto elim = [&m] (int k, int row)
        {
            const double f = m.a[row][k] / m.a[k][k];
            for (int j = 0; j < k; ++j) m.a[row][j] -= f * m.a[k][j];
            m.r[row] -= f * m.r[k];
            m.s[row] -= f * m.s[k];
        };
        if (clip) { elim (3, 0); elim (3, 1); }   // a linha de e não tem d
        elim (2, 0);
        elim (2, 1);
        const double det = m.a[0][0] * m.a[1][1] - m.a[0][1] * m.a[1][0];
        if (! (std::abs (det) > 1.0e-300))
            return false;
        const double inv = 1.0 / det;
        const double r0 = (m.r[0] * m.a[1][1] - m.a[0][1] * m.r[1]) * inv, r1 = (m.a[0][0] * m.r[1] - m.a[1][0] * m.r[0]) * inv;
        const double s0 = (m.s[0] * m.a[1][1] - m.a[0][1] * m.s[1]) * inv, s1 = (m.a[0][0] * m.s[1] - m.a[1][0] * m.s[0]) * inv;
        m.r[0] = r0; m.r[1] = r1; m.s[0] = s0; m.s[1] = s1;
        m.r[2] = (m.r[2] - m.a[2][0] * r0 - m.a[2][1] * r1) / m.a[2][2];
        m.s[2] = (m.s[2] - m.a[2][0] * s0 - m.a[2][1] * s1) / m.a[2][2];
        if (clip)
        {
            m.r[3] = (m.r[3] - m.a[3][0] * r0 - m.a[3][1] * r1) / m.a[3][3];
            m.s[3] = (m.s[3] - m.a[3][0] * s0 - m.a[3][1] * s1) / m.a[3][3];
        }
        return true;
    }

    // Um estágio em CC (com os capacitores abertos os estágios se separam). Base: gBg ao terra, gBv ao +9 V, gFb ao coletor; coletor: gCol ao +9 V e gLoad ao terra
    // (o tone, em CC, no Q2); emissor: gE.
    struct DcStage { double gBg, gBv, gFb, gCol, gLoad, gE; };

    // Correntes que saem da base, do coletor e do emissor (A): zero no repouso
    std::array<double, 3> dcResidual (const DcStage& g, double b, double c, double e) noexcept
    {
        const auto q = bjt (b, c, e);
        return { g.gBg * b + g.gBv * (b - Vcc) + g.gFb * (b - c) + q.ib, g.gCol * (c - Vcc) + g.gFb * (c - b) + g.gLoad * c + q.ic, g.gE * e - q.ic - q.ib };
    }

    // Ponto de repouso de um estágio: Newton 3x3 com o limite de junção, fora da thread de áudio
    std::array<double, 3> dcStage (const DcStage& g)
    {
        double b = 0.7, c = 4.5, e = 0.1;
        bool converged = false;
        for (int k = 0; k < 500 && ! converged; ++k)
        {
            const auto q = bjt (b, c, e);
            const auto f = dcResidual (g, b, c, e);
            Stage st { { { g.gBg + g.gBv + g.gFb + q.bb, -g.gFb + q.bc, q.be, 0.0 },
                         { -g.gFb + q.cb, g.gCol + g.gFb + g.gLoad + q.cc, q.ce, 0.0 },
                         { -(q.cb + q.bb), -(q.cc + q.bc), g.gE - (q.ce + q.be), 0.0 } },
                       { -f[0], -f[1], -f[2], 0.0 }, {} };
            if (! solveStage (st, false))
                break;
            const auto& r = st.r;
            // o limite só encurta o passo (vindo de muito acima do vcrit ele pediria mais que o passo inteiro)
            const double lam = std::min ({ 1.0, limitScale (b - e, r[0] - r[2], vtF, vcritF), limitScale (b - c, r[0] - r[1], vtR, vcritR) });
            b += lam * r[0];
            c += lam * r[1];
            e += lam * r[2];
            converged = std::max ({ std::abs (r[0]), std::abs (r[1]), std::abs (r[2]) }) < 1.0e-13;
        }
        jassert (converged);   // o teste confere o resíduo de toda a tabela de repouso (`restResidual`)
        return { b, c, e };
    }

    // Capacitores, na ordem de `BigFuzzChannel::v` e `i`. Tensão no sentido da corrente: C1 (N1 -> b4), C10 (c4 -> b4), C4 (c4 -> S3), C5 (S2 -> N5), C12 (c3 -> b3),
    // C6 (b3 -> d3), C13 (c3 -> N13), C11 (c2 -> b2), C7 (b2 -> d2), C9 (c2 -> T3), C8 (T1 -> terra), C3 (T2 -> b1), C2 (c1 -> V3).
    enum Cap { cC1, cC10, cC4, cC5, cC12, cC6, cC13, cC11, cC7, cC9, cC8, cC3, cC2 };
}

// ================================================================================================================================ fórmulas
const BigFuzz::Parts& BigFuzz::parts (Version v) { return table[(size_t) v]; }

namespace
{
    // Os quatro estágios em CC (Q4, Q3, Q2, Q1) com os componentes `p`, e onde ficam base, coletor e emissor de cada um em BigFuzzChannel::x
    std::array<DcStage, 4> dcStagesOf (const Parts& p)
    {
        return { { { 1.0 / p.R14, 0.0, 1.0 / p.R9, 1.0 / p.R13, 0.0, 1.0 / p.R22 },
                   { 1.0 / p.R20, 0.0, 1.0 / p.R17, 1.0 / p.R18, 0.0, 1.0 / p.R21 },
                   { 1.0 / p.R16, 0.0, 1.0 / p.R15, 1.0 / p.R11, 1.0 / (p.R8 + potP + 2.0 * potEnd + p.R5), 1.0 / p.R10 },   // o tone em CC: R8 + pot + R5
                   { 1.0 / p.R3, 1.0 / p.R7, 0.0, 1.0 / p.R6, 0.0, 1.0 / p.R4 } } };
    }
    constexpr size_t stageBase[4] = { 0, 3, 7, 11 };   // b, c, e seguidos

    // Ponto de repouso do circuito com os componentes `p`
    std::array<double, 14> biasOf (const Parts& p)
    {
        std::array<double, 14> x {};
        const auto st = dcStagesOf (p);
        for (size_t k = 0; k < 4; ++k)
        {
            const auto q = dcStage (st[k]);
            for (size_t j = 0; j < 3; ++j) x[stageBase[k] + j] = q[j];
        }
        x[6] = x[4];    // sem corrente nos diodos, d = c
        x[10] = x[8];
        return x;
    }
}

std::array<double, 14> BigFuzz::bias (Version v) { return biasOf (table[(size_t) v]); }

const BigFuzz::RestTable& BigFuzz::restTable()
{
    // Não depende da taxa nem dos knobs: uma vez por processo (estática local, inicialização segura entre threads), no primeiro `prepare`
    static const RestTable t = []
    {
        RestTable r;
        for (size_t k = 0; k < r.size(); ++k) r[k] = biasOf (mixParts ((double) k / restSteps));
        return r;
    }();
    return t;
}

#ifdef TIMBREX_TESTING
double BigFuzz::restResidual()
{
    double worst = 0.0;
    const auto& t = restTable();
    for (size_t k = 0; k < t.size(); ++k)
    {
        const auto st = dcStagesOf (mixParts ((double) k / restSteps));
        for (size_t s = 0; s < 4; ++s)
            for (const double f : dcResidual (st[s], t[k][stageBase[s]], t[k][stageBase[s] + 1], t[k][stageBase[s] + 2]))
                worst = std::max (worst, std::abs (f));
    }
    return worst;
}
#endif

std::array<std::complex<double>, BigFuzz::numNodes> BigFuzz::smallSignal (double hz, float sustainKnob, float toneKnob, float volumeKnob, Version ver)
{
    // Nodal complexo do circuito inteiro, linearizado no ponto de repouso (transistores pelas derivadas de Ebers-Moll, diodos parados: 2 Is / nVt), com a entrada = 1 V.
    // Independente da rede no tempo de `setCircuit` / `tickOs`: os testes comparam o DSP com isto.
    const auto& p = table[(size_t) ver];
    const double sus = juce::jlimit (0.0f, 1.0f, sustainKnob), tn = juce::jlimit (0.0f, 1.0f, toneKnob), vol = juce::jlimit (0.0f, 1.0f, volumeKnob);
    const C s (0.0, juce::MathConstants<double>::twoPi * hz);
    constexpr int N = numNodes;
    std::array<std::array<C, N>, N> y {};
    std::array<C, N> rhs {};
    const auto add = [&] (int a, int b, C g)   // admitância entre dois nós (-1 = terra ou alimentação)
    {
        if (a >= 0) y[(size_t) a][(size_t) a] += g;
        if (b >= 0) y[(size_t) b][(size_t) b] += g;
        if (a >= 0 && b >= 0) { y[(size_t) a][(size_t) b] -= g; y[(size_t) b][(size_t) a] -= g; }
    };
    const auto addR = [&] (int a, int b, double r) { add (a, b, 1.0 / r); };
    const auto addC = [&] (int a, int b, double c) { add (a, b, s * c); };
    const auto x = bias (ver);
    const auto addQ = [&] (int b, int c, int e, double vb, double vc, double ve)
    {
        const auto q = bjt (vb, vc, ve);
        const double dIc[3] = { q.cb, q.cc, q.ce }, dIb[3] = { q.bb, q.bc, q.be };
        const int nodes[3] = { b, c, e };
        for (int k = 0; k < 3; ++k)
        {
            y[(size_t) b][(size_t) nodes[k]] += dIb[k];
            y[(size_t) c][(size_t) nodes[k]] += dIc[k];
            y[(size_t) e][(size_t) nodes[k]] -= dIc[k] + dIb[k];
        }
    };
    const double gd0 = 2.0 * dIs / dNVt;

    add (n1, -1, 1.0 / p.R2);                // R2 da entrada (1 V) a N1
    rhs[(size_t) n1] += 1.0 / p.R2;
    addC (n1, b4, p.C1);
    addR (b4, -1, p.R14); addR (c4, b4, p.R9); addC (c4, b4, p.C10); addR (c4, -1, p.R13); addR (e4, -1, p.R22);
    addQ (b4, c4, e4, x[0], x[1], x[2]);
    addC (c4, s3, p.C4); addR (s3, s2, (1.0 - sus) * potP + potEnd); addR (s2, -1, sus * potP + potEnd + p.R23); addC (s2, n5, p.C5); addR (n5, b3, p.R19);
    addR (b3, -1, p.R20); addR (c3, b3, p.R17); addC (c3, b3, p.C12); addC (b3, d3, p.C6); add (d3, c3, gd0); addR (c3, -1, p.R18); addR (e3, -1, p.R21);
    addQ (b3, c3, e3, x[3], x[4], x[5]);
    addC (c3, n13, p.C13); addR (n13, b2, p.R12);
    addR (b2, -1, p.R16); addR (c2, b2, p.R15); addC (c2, b2, p.C11); addC (b2, d2, p.C7); add (d2, c2, gd0); addR (c2, -1, p.R11); addR (e2, -1, p.R10);
    addQ (b2, c2, e2, x[7], x[8], x[9]);
    addC (c2, t3, p.C9); addR (t3, -1, p.R5); addR (c2, t1, p.R8); addC (t1, -1, p.C8);
    addR (t3, t2, (1.0 - tn) * potP + potEnd); addR (t2, t1, tn * potP + potEnd); addC (t2, b1, p.C3);
    addR (b1, -1, p.R7); addR (b1, -1, p.R3); addR (c1, -1, p.R6); addR (e1, -1, p.R4);
    addQ (b1, c1, e1, x[11], x[12], x[13]);
    addC (c1, v3, p.C2); addR (v3, out, (1.0 - vol) * potP + potEnd); addR (out, -1, vol * potP + potEnd); addR (out, -1, Rload);
    return solveComplex<N> (y, rhs);
}

// ================================================================================================================================ DSP
void BigFuzz::prepareFilters()
{
    for (auto* v : { &sustain, &tone, &volume, &version })
    {
        v->reset (sampleRate, 0.05);
        v->setCurrentAndTargetValue (v->getTargetValue());
    }
    restX = &restTable();   // o repouso ao longo da chave (a rampa passa pelas posições intermediárias), para o rebalanceamento
    lastSustain = lastTone = lastVolume = lastVersion = -1.0f;
}

void BigFuzz::snap() noexcept
{
    for (auto* v : { &sustain, &tone, &volume, &version })
        v->setCurrentAndTargetValue (v->getTargetValue());
    setCircuit (sustain.getCurrentValue(), tone.getCurrentValue(), volume.getCurrentValue(), version.getCurrentValue());
    rest = restAt (lastVersion, lastTone);
    state.fill (rest);
}

BigFuzz::Channel BigFuzz::restState() const noexcept { return rest; }

BigFuzz::Channel BigFuzz::restAt (double ver, double tn) const noexcept
{
    // O ponto de repouso na posição `ver` da chave e do Tone, com os capacitores carregados e sem corrente: nas três versões é a solução estacionária exata do sistema
    // discreto; entre elas (a rampa de 50 ms da chave), a interpolação da tabela `restX` (1/128 de versão; o repouso não é linear nos componentes: medido, com a guitarra
    // parada, a troca dava 1,1 V de estouro interpolando só entre as versões, 0,25 V a 1/16 e 4 mV a 1/128).
    ver = std::isfinite (ver) ? juce::jlimit (0.0, 2.0, ver) : 2.0;
    tn = std::isfinite (tn) ? juce::jlimit (0.0, 1.0, tn) : 0.5;
    const auto& t = *restX;
    const size_t k = (size_t) juce::jmin ((int) t.size() - 2, (int) (ver * restSteps));
    const double f = ver * restSteps - (double) k;
    const auto p = mixParts (ver);
    Channel s;
    for (size_t j = 0; j < 14; ++j) s.x[j] = t[k][j] + f * (t[k + 1][j] - t[k][j]);
    s.xPrev = s.x;
    const auto& x = s.x;
    const double rtb = tn * potP + potEnd, rta = (1.0 - tn) * potP + potEnd, iTone = x[8] / (p.R8 + rta + rtb + p.R5);   // o tone em CC, do coletor do Q2 ao terra
    const double t1 = x[8] - p.R8 * iTone, t2 = t1 - rtb * iTone, t3 = p.R5 * iTone;
    s.v = { -x[0], x[1] - x[0], x[1], -x[3], x[4] - x[3], x[3] - x[4], x[4] - x[7], x[8] - x[7], x[7] - x[8], x[8] - t3, t1, t2 - x[11], x[12] };
    return s;
}

void BigFuzz::setCircuit (double sus, double tn, double vol, double ver) noexcept
{
    const auto p = mixParts (ver);
    const double h = 0.5 / osRate;   // T / 2: o resistor equivalente de um capacitor no trapézio é h / C
    auto& n = net;
    n.rC1 = h / p.C1; n.gIn = 1.0 / (p.R2 + n.rC1);
    n.G10 = p.C10 / h; n.g14 = 1.0 / p.R14; n.g9 = 1.0 / p.R9; n.g13 = 1.0 / p.R13; n.g22 = 1.0 / p.R22;

    // Sustain: C4 + o lado de cima do pot (até o cursor S2), o lado de baixo + R23 ao terra, e C5 + R19 até a base do Q3. S2 é eliminado: um par de portas
    // (corrente que sai do coletor do Q4: kAA (c4 - hA) - kAC (b3 + hC); que entra na base do Q3: kAC (c4 - hA) - kCC (b3 + hC)).
    n.rC4 = h / p.C4; n.rC5 = h / p.C5;
    const double gA = 1.0 / ((1.0 - sus) * potP + potEnd + n.rC4), gB = 1.0 / (sus * potP + potEnd + p.R23), gC = 1.0 / (p.R19 + n.rC5), gS = gA + gB + gC;
    n.kAA = gA * (gB + gC) / gS; n.kAC = gA * gC / gS; n.kCC = gC * (gA + gB) / gS;

    n.g20 = 1.0 / p.R20; n.g17 = 1.0 / p.R17; n.G12 = p.C12 / h; n.G6 = p.C6 / h; n.g18 = 1.0 / p.R18; n.g21 = 1.0 / p.R21;
    n.rC13 = h / p.C13; n.gN = 1.0 / (p.R12 + n.rC13);
    n.g16 = 1.0 / p.R16; n.g15 = 1.0 / p.R15; n.G11 = p.C11 / h; n.G7 = p.C7 / h; n.g11 = 1.0 / p.R11; n.g10 = 1.0 / p.R10;

    // Tone: nós T3 (C9 / R5 / lado dos agudos do pot), T2 (cursor, vai ao C3) e T1 (R8 / C8 / lado dos graves). M T = c2 [G9, 0, gR8] + b1 [0, G3, 0] + históricos.
    n.G9 = p.C9 / h; n.G8 = p.C8 / h; n.G3 = p.C3 / h; n.gR8 = 1.0 / p.R8;
    const double g5 = 1.0 / p.R5, gta = 1.0 / ((1.0 - tn) * potP + potEnd), gtb = 1.0 / (tn * potP + potEnd);
    const double m00 = n.G9 + g5 + gta, m01 = -gta, m11 = gta + gtb + n.G3, m12 = -gtb, m22 = n.gR8 + gtb + n.G8;   // simétrica, m02 = 0
    const double c00 = m11 * m22 - m12 * m12, c01 = -(m01 * m22), c02 = m01 * m12, c11 = m00 * m22, c12 = -(m00 * m12), c22 = m00 * m11 - m01 * m01;
    const double invDet = 1.0 / (m00 * c00 + m01 * c01);
    n.mInv = { { { c00 * invDet, c01 * invDet, c02 * invDet }, { c01 * invDet, c11 * invDet, c12 * invDet }, { c02 * invDet, c12 * invDet, c22 * invDet } } };
    for (size_t r = 0; r < 3; ++r)
    {
        n.ta[r] = n.mInv[r][0] * n.G9 + n.mInv[r][2] * n.gR8;
        n.tb[r] = n.mInv[r][1] * n.G3;
    }
    n.yc = n.G9 + n.gR8 - n.G9 * n.ta[0] - n.gR8 * n.ta[2];
    n.ycb = -(n.G9 * n.tb[0] + n.gR8 * n.tb[2]);
    n.ybc = n.G3 * n.ta[1];
    n.yb = n.G3 * (n.tb[1] - 1.0);

    n.g7 = 1.0 / p.R7; n.g3 = 1.0 / p.R3; n.g6 = 1.0 / p.R6; n.g4 = 1.0 / p.R4;
    // Saída: C2 + o lado de cima do Volume, até o cursor; o lado de baixo em paralelo com a carga
    const double rBot = vol * potP + potEnd;
    n.rC2 = h / p.C2; n.rPar = rBot * Rload / (rBot + Rload); n.gO = 1.0 / (n.rC2 + (1.0 - vol) * potP + potEnd + n.rPar);
    lastSustain = (float) sus; lastTone = (float) tn; lastVolume = (float) vol; lastVersion = (float) ver;
}

void BigFuzz::updateFilters (int baseSamples) noexcept
{
    const float su = sustain.skip (baseSamples), tn = tone.skip (baseSamples), vo = volume.skip (baseSamples), ve = version.skip (baseSamples);
    if (! juce::exactlyEqual (tn, lastTone) || ! juce::exactlyEqual (ve, lastVersion))
    {
        // Rebalanceia as cargas para o ponto de repouso novo. O pot do Tone tem CC (do coletor do Q2 ao terra por R8 + pot + R5): girar o Tone move a tensão CC do cursor,
        // e o C3 passa o degrau à base do Q1; a chave de versão muda a polarização dos quatro estágios, e os acoplamentos passam o degrau adiante. No pedal seria um tranco
        // (no Tone, ao girar rápido); aqui a automação ou a chave dariam um estouro de até ~1 V com a guitarra parada. Somar a diferença dos repousos às tensões dos capacitores
        // (e ao chute do Newton) tira só esse degrau: o regime é o mesmo do circuito.
        const auto to = restAt (ve, tn);   // o de partida é o `rest`, o de chegada do passo anterior
        for (auto& s : state)
        {
            for (size_t k = 0; k < s.v.size(); ++k) s.v[k] += to.v[k] - rest.v[k];
            for (size_t k = 0; k < s.x.size(); ++k)
            {
                s.x[k] += to.x[k] - rest.x[k];
                s.xPrev[k] += to.x[k] - rest.x[k];
            }
        }
        rest = to;
    }
    if (! juce::exactlyEqual (su, lastSustain) || ! juce::exactlyEqual (tn, lastTone) || ! juce::exactlyEqual (vo, lastVolume) || ! juce::exactlyEqual (ve, lastVersion))
        setCircuit (su, tn, vo, ve);
}

double BigFuzz::tickOs (Channel& s, double vin) noexcept
{
    const Net& n = net;
    auto& v = s.v;
    auto& ci = s.i;
    auto& x = s.x;
#ifdef TIMBREX_TESTING
    if (poisonNext)
    {
        poisonNext = false;
        x[0] = std::numeric_limits<double>::quiet_NaN();
    }
#endif

    // Históricos dos capacitores (trapézio): ramo R + C em série, i = g (va - vb - h), h = v + (T/2C) i; capacitor sozinho, i = G (va - vb) - I, I = G v + i.
    const double hIn = v[cC1] + n.rC1 * ci[cC1], I10 = n.G10 * v[cC10] + ci[cC10];
    const double hA = v[cC4] + n.rC4 * ci[cC4], hC = v[cC5] + n.rC5 * ci[cC5];
    const double I12 = n.G12 * v[cC12] + ci[cC12], I6 = n.G6 * v[cC6] + ci[cC6], hN = v[cC13] + n.rC13 * ci[cC13];
    const double I11 = n.G11 * v[cC11] + ci[cC11], I7 = n.G7 * v[cC7] + ci[cC7];
    const double I9 = n.G9 * v[cC9] + ci[cC9], I8 = n.G8 * v[cC8] + ci[cC8], I3 = n.G3 * v[cC3] + ci[cC3], hO = v[cC2] + n.rC2 * ci[cC2];
    std::array<double, 3> t0;   // nós do tone com c2 = b1 = 0
    for (size_t r = 0; r < 3; ++r)
        t0[r] = -n.mInv[r][0] * I9 + n.mInv[r][1] * I3 + n.mInv[r][2] * I8;
    const double jc = -I9 - n.G9 * t0[0] - n.gR8 * t0[2], jb = n.G3 * t0[1] - I3;

    // Newton no circuito inteiro (14 incógnitas). A jacobiana é tridiagonal por blocos (Q4 | Q3 | Q2 | Q1, cada bloco só vê o vizinho por um ramo linear:
    // coletor de um com a base do seguinte), então a eliminação vai bloco a bloco: cada um é resolvido com a base do seguinte como incógnita (Δ = p - q Δb),
    // o que entra na linha da base do seguinte; o último sai direto e a volta substitui. O mesmo Newton da matriz cheia, a ~1/6 do custo.
    int limit = maxIterations;
#ifdef TIMBREX_TESTING
    if (testMaxIterations > 0) limit = testMaxIterations;
#endif
    // Chute inicial: a extrapolação linear das duas amostras anteriores (na taxa sobreamostrada o sinal anda quase em linha reta), com o mesmo limite de junção
    // do Newton. Sem o limite, o Q1 entrando em saturação (a base sobe e o coletor despenca em poucas amostras) levava a junção base-coletor a ~2,5 V, onde a
    // exponencial já está presa, e o Newton não voltava mais (medido no Triangle com Sustain e Tone no máximo).
    {
        std::array<double, 14> dp;
        for (size_t k = 0; k < 14; ++k) dp[k] = x[k] - s.xPrev[k];
        s.xPrev = x;
        const double lam = junctionScale (x, dp);
        for (size_t k = 0; k < 14; ++k) x[k] += lam * dp[k];
    }
    double m = HUGE_VAL;
    int it = 0;
    bool converged = false;
    while (it < limit)
    {
        ++it;
        const double b4 = x[0], c4 = x[1], e4 = x[2], b3 = x[3], c3 = x[4], e3 = x[5], d3 = x[6], b2 = x[7], c2 = x[8], e2 = x[9], d2 = x[10], b1 = x[11], c1 = x[12], e1 = x[13];
        const auto q4 = bjt (b4, c4, e4), q3 = bjt (b3, c3, e3), q2 = bjt (b2, c2, e2), q1 = bjt (b1, c1, e1);
        const auto p3 = diodes (d3 - c3), p2 = diodes (d2 - c2);
        const double iA = n.kAA * (c4 - hA) - n.kAC * (b3 + hC), iC = n.kAC * (c4 - hA) - n.kCC * (b3 + hC);
        const double iN = n.gN * (c3 - b2 - hN);
        const double iTc = n.yc * c2 + n.ycb * b1 + jc, iTb = n.ybc * c2 + n.yb * b1 + jb;

        // Q4: b4, c4, e4 (coluna de acoplamento: b3 na linha de c4)
        Stage s4 { { { n.gIn + n.g14 + n.g9 + n.G10 + q4.bb, -(n.g9 + n.G10) + q4.bc, q4.be, 0.0 },
                     { -(n.g9 + n.G10) + q4.cb, n.g13 + n.g9 + n.G10 + n.kAA + q4.cc, q4.ce, 0.0 },
                     { -(q4.cb + q4.bb), -(q4.cc + q4.bc), n.g22 - (q4.ce + q4.be), 0.0 } },
                   { -(n.gIn * (b4 + hIn - vin) + n.g14 * b4 + n.g9 * (b4 - c4) - n.G10 * (c4 - b4) + I10 + q4.ib),
                     -(n.g13 * (c4 - Vcc) + n.g9 * (c4 - b4) + n.G10 * (c4 - b4) - I10 + q4.ic + iA),
                     -(n.g22 * e4 - q4.ic - q4.ib), 0.0 },
                   { 0.0, -n.kAC, 0.0, 0.0 } };
        if (! solveStage (s4, false)) break;

        // Q3: b3, c3, e3, d3 (a linha de b3 recebe o Q4 eliminado; coluna de acoplamento: b2 na linha de c3)
        const double beta4 = -n.kAC;
        Stage s3 { { { n.kCC + n.g20 + n.g17 + n.G12 + n.G6 + q3.bb - beta4 * s4.s[1], -(n.g17 + n.G12) + q3.bc, q3.be, -n.G6 },
                     { -(n.g17 + n.G12) + q3.cb, n.g18 + n.g17 + n.G12 + p3.g + n.gN + q3.cc, q3.ce, -p3.g },
                     { -(q3.cb + q3.bb), -(q3.cc + q3.bc), n.g21 - (q3.ce + q3.be), 0.0 },
                     { -n.G6, -p3.g, 0.0, p3.g + n.G6 } },
                   { -(-iC + n.g20 * b3 + n.g17 * (b3 - c3) - n.G12 * (c3 - b3) + I12 + n.G6 * (b3 - d3) - I6 + q3.ib) - beta4 * s4.r[1],
                     -(n.g18 * (c3 - Vcc) + n.g17 * (c3 - b3) + n.G12 * (c3 - b3) - I12 - p3.i + q3.ic + iN),
                     -(n.g21 * e3 - q3.ic - q3.ib),
                     -(p3.i - n.G6 * (b3 - d3) + I6) },
                   { 0.0, -n.gN, 0.0, 0.0 } };
        if (! solveStage (s3, true)) break;

        // Q2: b2, c2, e2, d2 (coluna de acoplamento: b1 na linha de c2, pelo tone)
        const double beta3 = -n.gN;
        Stage s2 { { { n.gN + n.g16 + n.g15 + n.G11 + n.G7 + q2.bb - beta3 * s3.s[1], -(n.g15 + n.G11) + q2.bc, q2.be, -n.G7 },
                     { -(n.g15 + n.G11) + q2.cb, n.g11 + n.g15 + n.G11 + p2.g + n.yc + q2.cc, q2.ce, -p2.g },
                     { -(q2.cb + q2.bb), -(q2.cc + q2.bc), n.g10 - (q2.ce + q2.be), 0.0 },
                     { -n.G7, -p2.g, 0.0, p2.g + n.G7 } },
                   { -(-iN + n.g16 * b2 + n.g15 * (b2 - c2) - n.G11 * (c2 - b2) + I11 + n.G7 * (b2 - d2) - I7 + q2.ib) - beta3 * s3.r[1],
                     -(n.g11 * (c2 - Vcc) + n.g15 * (c2 - b2) + n.G11 * (c2 - b2) - I11 - p2.i + q2.ic + iTc),
                     -(n.g10 * e2 - q2.ic - q2.ib),
                     -(p2.i - n.G7 * (b2 - d2) + I7) },
                   { 0.0, n.ycb, 0.0, 0.0 } };
        if (! solveStage (s2, true)) break;

        // Q1: b1, c1, e1 (o último: sai direto)
        const double beta2 = -n.ybc;
        Stage s1 { { { n.g7 + n.g3 - n.yb + q1.bb - beta2 * s2.s[1], q1.bc, q1.be, 0.0 },
                     { q1.cb, n.g6 + n.gO + q1.cc, q1.ce, 0.0 },
                     { -(q1.cb + q1.bb), -(q1.cc + q1.bc), n.g4 - (q1.ce + q1.be), 0.0 } },
                   { -(-iTb + n.g7 * (b1 - Vcc) + n.g3 * b1 + q1.ib) - beta2 * s2.r[1],
                     -(n.g6 * (c1 - Vcc) + q1.ic + n.gO * (c1 - hO)),
                     -(n.g4 * e1 - q1.ic - q1.ib), 0.0 },
                   {} };
        if (! solveStage (s1, false)) break;

        // volta: Δ de cada bloco = p - q Δ(base do seguinte)
        std::array<double, 14> d;
        d[11] = s1.r[0]; d[12] = s1.r[1]; d[13] = s1.r[2];
        for (size_t k = 0; k < 4; ++k) d[7 + k] = s2.r[k] - s2.s[k] * d[11];
        for (size_t k = 0; k < 4; ++k) d[3 + k] = s3.r[k] - s3.s[k] * d[7];
        for (size_t k = 0; k < 3; ++k) d[k] = s4.r[k] - s4.s[k] * d[3];

        m = 0.0;
        for (const double dk : d) m = std::max (m, std::abs (dk));
        if (! std::isfinite (m)) break;   // fica a estimativa anterior (finita)

        const double lam = junctionScale (x, d);
        for (size_t k = 0; k < 14; ++k) x[k] += lam * d[k];
        if (m < 1.0e-5)   // Newton é quadrático: o erro depois deste passo é ~m^2 / (2 Vt) = 2e-9 V (1e-4 dá o mesmo erro contra o ngspice; 1e-5 por folga)
        {
            converged = true;
            break;
        }
    }
    TBX_FUZZ_ITERATIONS (it);
    if (! converged)
        TBX_EXHAUSTED (fuzz, m);

    // Atualiza os capacitores com a solução (convergida ou a melhor estimativa)
    const double b4 = x[0], c4 = x[1], b3 = x[3], c3 = x[4], d3 = x[6], b2 = x[7], c2 = x[8], d2 = x[10], b1 = x[11], c1 = x[12];
    const auto charge = [&] (Cap k, double i, double r) { v[k] += r * (i + ci[k]); ci[k] = i; };     // ramo R + C: a tensão anda pela corrente
    const auto set = [&] (Cap k, double vk, double g, double I) { v[k] = vk; ci[k] = g * vk - I; };   // capacitor sozinho: a tensão é a dos nós
    charge (cC1, n.gIn * (vin - b4 - hIn), n.rC1);
    set (cC10, c4 - b4, n.G10, I10);
    charge (cC4, n.kAA * (c4 - hA) - n.kAC * (b3 + hC), n.rC4);
    charge (cC5, n.kAC * (c4 - hA) - n.kCC * (b3 + hC), n.rC5);
    set (cC12, c3 - b3, n.G12, I12);
    set (cC6, b3 - d3, n.G6, I6);
    charge (cC13, n.gN * (c3 - b2 - hN), n.rC13);
    set (cC11, c2 - b2, n.G11, I11);
    set (cC7, b2 - d2, n.G7, I7);
    const double t3 = t0[0] + n.ta[0] * c2 + n.tb[0] * b1, t2 = t0[1] + n.ta[1] * c2 + n.tb[1] * b1, t1 = t0[2] + n.ta[2] * c2 + n.tb[2] * b1;
    set (cC9, c2 - t3, n.G9, I9);
    set (cC8, t1, n.G8, I8);
    set (cC3, t2 - b1, n.G3, I3);
    const double iOut = n.gO * (c1 - hO);
    charge (cC2, iOut, n.rC2);
    // Estado não finito em qualquer estágio (NaN no estado, um knob NaN): o NaN pode ficar preso num estágio sem chegar à saída (o Newton desiste no primeiro bloco e os
    // seguintes ficam parados), então a saída vira NaN aqui e o PedalBase leva o canal ao repouso.
    double sum = 0.0;
    for (const double q : x) sum += q;
    for (const double q : v) sum += q;
    if (! std::isfinite (sum))
        return std::numeric_limits<double>::quiet_NaN();
#ifdef TIMBREX_TESTING
    const double cs[4] = { c4, c3, c2, c1 };
    for (size_t k = 0; k < 4; ++k) { probe.cMax[k] = juce::jmax (probe.cMax[k], cs[k]); probe.cMin[k] = juce::jmin (probe.cMin[k], cs[k]); }
    probe.clip3Max = juce::jmax (probe.clip3Max, d3 - c3); probe.clip3Min = juce::jmin (probe.clip3Min, d3 - c3);
    probe.clip2Max = juce::jmax (probe.clip2Max, d2 - c2); probe.clip2Min = juce::jmin (probe.clip2Min, d2 - c2);
#endif
    return iOut * n.rPar;
}
