#include "Vocare.h"

namespace
{
    // Válvulas: ECC83 = a 12AX7A da RCA do Dreamer; EL84 ajustada às curvas da Mullard e aos pontos da Philips. Origem e erros em Tests/spice/amps.py.
    struct Tubes
    {
        const tube::Triode ax7 { 7.544e-4, 2.9087, 96.511, 1.751, 0.7117 };
        const tube::GridDiode grid { 6.177e-4, 9.901, 1.314 }, gridPair { 2.0 * 3.83e-4, 9.901, 1.14 };
        /** v / (v^n + k^n)^(1/n): reta na origem, 1 no patamar. */
        static std::pair<double, double> knee (double v, double k, double n)
        {
            if (v <= 0.0) return { 0.0, 0.0 };
            const double kn = std::pow (k, n), s = std::pow (v, n) + kn, r = std::pow (s, -1.0 / n);
            return { v * r, kn * r / s };
        }
        // Duas EL84 em paralelo
        const tube::Pentode pair { 2.0 * 0.0086588, 0.48186, 23.672, 1.1942, 1.0 / 465.93,
            [] (double v) { return knee (v, 52.192, 2.5667); },
            [] (double v) { const auto [y, d] = knee (v, 65.141, 2.1848); return std::pair { 0.50014 - 0.39589 * y, -0.39589 * d }; } };
        // GZ34 com 280-0-280 V e 16 uF: corrente média de carga contra a queda até o pico efetivo
        const tube::Curve<513> rectifier { 0.0, 512.0, [] (double d)
        {
            const double x = std::max (d, 1.0e-9);
            return std::pair { 1.026e-4 * std::pow (x, 1.62), 1.026e-4 * 1.62 * std::pow (x, 0.62) };
        } };
    };
    const Tubes& tubes() { static const Tubes t; return t; }

    // Fonte. O pico efetivo dá os 320 V anotados nas telas; `idleB` = o canal Vib-Trem e o oscilador, que ficam ligados (estimativa)
    constexpr double peakSupply = 445.0, Ca = 16.0e-6, Cb = 16.0e-6, Cc = 8.0e-6, Cd = 8.0e-6, Ce = 32.0e-6, chokeL = 15.0, chokeR = 450.0, idleB = 4.8e-3;
    constexpr double Rc = 22.0e3, Rd = 22.0e3, Re = 10.0e3, Rscreen = 50.0, Rcathode = 50.0, Ccathode = 250.0e-6, Rplate = 220.0e3, Rtop = 100.0e3, Rmix = 220.0e3, cutPot = 250.0e3;
    constexpr double stiff = 1.0e4;       // condutância de uma fonte que entrega corrente de verdade (S)

    // O que uma rede vê da outra
    constexpr double inverterLoad = 1.9e6;                        // a entrada do inversor, com o resistor de grade seguindo o catodo
    constexpr double mixR = 125.0e3;                               // a resistência com que a 3 vê a mistura: ver `mixSource`
    /** A rede 2 entrega a mistura já com a carga linear do inversor. A 3 a refaz como fonte: a tensão mais a queda, em `mixR`, da corrente que a 2 entregou. Com a carga prevista
        isso é exato para qualquer posição do tone; o `mixR` só pesa quando a grade do inversor conduz. */
    double mixSource (double x, double wiper) noexcept { return x + mixR * (wiper - 2.0 * x) / Rmix; }
    struct Boundary { double cin2, idleG, cin3; };
    const Boundary& boundary()
    {
        static const Boundary b = []
        {
            const auto& t = tubes();
            const auto o = t.ax7 (-1.38, 171.4, t.grid), n = t.ax7 (-1.67, 171.2, t.grid), v = t.ax7 (-1.54, 165.7, t.grid);
            // O seguidor repousa com a grade em +0,35 V, conduzindo: mesmo com o catodo acompanhando, ele carrega a placa do estágio tanto quanto o resistor de 100 k
            const auto f = t.ax7 (0.35, 107.6, t.grid);
            const double drive = f.gg + f.gm, load = f.gg * (1.0 - drive / (drive + f.gp + 1.0 / 56.0e3 + 1.0 / 100.0e3));
            return Boundary { 1.6e-12 + 1.7e-12 * (1.0 + o.gm / (o.gp + 1.0 / Rtop + load)),       // Miller do Top Boost
                              (n.gm + n.gp) / (1.0 + Rplate * n.gp),                               // o triodo do canal Normal, visto do catodo comum
                              0.8e-12 + 1.7e-12 * (1.0 + 0.5 * v.gm / (v.gp + 1.0 / 100.0e3 + 1.0 / 220.0e3)) };   // Miller do inversor: cada lado amplifica metade do sinal
        }();
        return b;
    }

    double taper (double x) { return analog::audioTaper (x); }
    double pot (double r) { return std::max (r, 1.0); }

    using N1 = tube::Network<6, 3, 6, 4, 2>;
    using N2 = tube::Network<11, 4, 7, 2, 5>;
    using N3 = tube::Network<27, 9, 16, 4, 3>;

    // Entradas: guitarra, +B do 1o estágio, catodo do Top Boost, tensão equivalente do triodo parado. Saídas: grade do Top Boost, placa do 1o.
    void build1 (N1& n, double vol, double bright)
    {
        enum { g1, p1, k1, v, g2, ka };
        const double a = taper (vol);
        n.source (g1, 0, 1.0 / 34.0e3);
        n.source (p1, 1, 1.0 / Rplate);
        n.source (k1, 3, boundary().idleG);
        n.resistor (k1, -1, 1500.0);
        n.capacitor (k1, -1, 25.0e-6);
        n.capacitor (g1, p1, 1.7e-12);
        n.capacitor (g1, k1, 1.6e-12);
        n.capacitor (p1, v, 500.0e-12);
        n.resistor (v, g2, pot ((1.0 - a) * 500.0e3));
        n.resistor (g2, -1, pot (a * 500.0e3));
        // O 100 pF da chave: do lado do sinal (bright = 1) ou do terra (0); no meio do caminho, repartido. Em Dark sobra 0,1 pF ao sinal: com zero, a carga que ele
        // guardava ficaria presa no trapézio, alternando de sinal para sempre
        n.capacitor (v, g2, std::max (100.0e-12 * bright, 0.1e-12));
        n.capacitor (g2, -1, boundary().cin2 + 100.0e-12 * (1.0 - bright));
        n.source (ka, 2);
        n.port (g1, k1);
        n.port (p1, k1);
        n.port (g2, ka);
        n.output (g2);
        n.output (p1);
    }

    // Entradas: grade, +B do Top Boost. Saídas: a mistura antes do inversor, placa e catodo do estágio, catodo do seguidor, cursor do Treble.
    void build2 (N2& n, double tre, double bas)
    {
        enum { g2, ka, pa, ve, kf, t1, tw, tb, j, w, x };
        const double t = taper (tre), b = taper (bas);
        n.source (g2, 0);
        n.source (ve, 1, stiff);
        n.resistor (ka, -1, 1500.0);
        n.capacitor (ka, -1, 25.0e-6);
        n.resistor (ve, pa, Rtop);
        n.capacitor (ve, pa, 1.7e-12);
        n.capacitor (pa, kf, 1.6e-12);
        n.resistor (kf, -1, 56.0e3);
        n.capacitor (kf, t1, 50.0e-12);
        n.resistor (t1, tw, pot ((1.0 - t) * 1.0e6));
        n.resistor (tw, tb, pot (t * 1.0e6));
        n.resistor (kf, j, 100.0e3);
        n.capacitor (j, tb, 0.022e-6);
        n.capacitor (j, w, 0.022e-6);
        n.resistor (w, -1, 10.0e3);
        n.resistor (tb, w, pot (b * 1.0e6));
        n.resistor (w, -1, pot ((1.0 - b) * 1.0e6));
        n.resistor (tw, x, Rmix);
        n.resistor (x, -1, Rmix);                         // o Volume do canal Normal, em 0
        n.resistor (x, -1, inverterLoad);
        n.capacitor (x, -1, boundary().cin3);
        n.port (g2, ka);
        n.port (pa, ka);
        n.port (pa, kf);
        n.port (ve, kf);
        n.output (x);
        n.output (pa);
        n.output (ka);
        n.output (kf);
        n.output (tw);
    }

    // Entradas: a mistura, +B das placas, +B do inversor, catodo das EL84. Saídas: alto-falante, placas do inversor. A última porta é o Cut.
    void build3 (N3& n)
    {
        enum { x, g5, k5, tl, g6, p5, p6, ga, gb, cu, g7, g8, p7, p8, a7, a8, e, e2, e3, out, s1, s2, s3, kk, w7, w8, wo, numNodes };
        const double ratio = std::sqrt (4000.0 / 8.0);
        n.source (x, 0, 1.0 / mixR);
        n.capacitor (x, g5, 0.047e-6);
        n.capacitor (g6, -1, 0.047e-6);
        n.resistor (g5, tl, 1.0e6);
        n.resistor (g6, tl, 1.0e6);
        n.resistor (k5, tl, 1200.0);
        n.resistor (tl, -1, 47.0e3);
        n.source (p5, 2, 1.0 / 100.0e3);
        n.source (p6, 2, 1.0 / 100.0e3);
        n.capacitor (g5, p5, 1.7e-12);
        n.capacitor (g5, k5, 1.6e-12);
        n.capacitor (g6, p6, 1.7e-12);
        n.capacitor (g6, k5, 1.6e-12);
        n.capacitor (p5, ga, 0.15e-6);
        n.capacitor (p6, gb, 0.15e-6);
        n.resistor (ga, -1, 220.0e3);
        n.resistor (gb, -1, 220.0e3);
        n.resistor (ga, cu, cutPot);                     // o Cut todo aberto; o knob fecha a porta em paralelo
        n.capacitor (cu, gb, 0.0047e-6);
        n.resistor (ga, g7, 750.0);                      // dois de 1,5 k, um por válvula
        n.resistor (gb, g8, 750.0);
        n.source (kk, 3, stiff);
        // Transformador: Hammond 1750V, substituta da original (4000:8 ohm, 2 x 70,3 e 0,72 ohm, 5,14 mH de fuga). e = a tensão de placa a placa
        n.resistor (a7, p7, 70.3);
        n.resistor (a8, p8, 70.3);
        n.winding (w7, { { a7, 1.0 }, { e, 0.5 } }, 1);
        n.winding (w8, { { a8, 1.0 }, { e, -0.5 } }, 1);
        n.inductor (e, -1, 30.0);                        // estimada: 6,3 H a 1 V no catálogo, mais com a corrente de trabalho
        n.capacitor (e, -1, 100.0e-12);
        n.inductor (e, e2, 5.14e-3);
        n.resistor (e2, e3, 0.36 * ratio * ratio);
        n.winding (wo, { { e3, 1.0 }, { out, -ratio } });
        // Alto-falante: Celestion Blue de 8 ohm sem gabinete, medido por Zollner, a 0,27 dB
        constexpr double Rm = 100.68, Q = 10.116, w0 = juce::MathConstants<double>::twoPi * 86.518;
        n.resistor (out, s1, 6.3662);
        n.inductor (s1, s2, 0.33177e-3);
        n.inductor (s2, s3, 0.70034e-3);
        n.resistor (s2, s3, 8.0144);
        n.resistor (s3, -1, Rm);
        n.inductor (s3, -1, Rm / (w0 * Q));
        n.capacitor (s3, -1, Q / (w0 * Rm));
        n.port (g5, k5); n.port (p5, k5);
        n.port (g6, k5); n.port (p6, k5);
        n.port (g7, kk); n.port (p7, kk);
        n.port (g8, kk); n.port (p8, kk);
        n.port (ga, cu);
        n.output (out);
        n.output (p5);
        n.output (p6);
        static_assert (numNodes == 27);
    }

    auto preamp (const Tubes& t)      // um triodo e a grade do seguinte
    {
        return [&t] (const std::array<double, 3>& p, std::array<double, 3>& i, tube::Slopes<3>& d) noexcept
        {
            tube::triode (t.ax7, t.grid, 0, p, i, d);
            i[2] = t.grid (p[2], d.own[2]);
        };
    }
    auto topBoost (const Tubes& t)    // o estágio e o seguidor de catodo, acoplados direto
    {
        return [&t] (const std::array<double, 4>& p, std::array<double, 4>& i, tube::Slopes<4>& d) noexcept
        {
            tube::triode (t.ax7, t.grid, 0, p, i, d);
            tube::triode (t.ax7, t.grid, 2, p, i, d);
        };
    }
    /** Inversor e potência. `screens` = a fonte das telas, medida do catodo. */
    auto power (const Tubes& t, double screens, std::array<double, 2>& vs, std::array<double, 2>& is)
    {
        return [&t, screens, &vs, &is] (const std::array<double, 8>& p, std::array<double, 8>& i, tube::Slopes<8>& d) noexcept
        {
            tube::triode (t.ax7, t.grid, 0, p, i, d);
            tube::triode (t.ax7, t.grid, 2, p, i, d);
            for (size_t n = 0; n < 2; ++n)
                tube::pentode (t.pair, t.gridPair, 4 + 2 * n, screens, Rscreen, vs[n], is[n], p, i, d);
        };
    }

    // O repouso: ver Dreamer.cpp. Não depende dos knobs nem da taxa.
    struct Rest
    {
        VocareChannel s;
        std::array<double, 6> v1; std::array<double, 7> v2; std::array<double, 16> v3;   // Network::restValues
        double idle;                                               // tensão equivalente do triodo do canal Normal
        Vocare::Bias bias;
    };

    Rest findRest()
    {
        const auto& t = tubes();
        Rest r {};
        N1 n1 (0.0); N2 n2 (0.0); N3 n3 (0.0);
        build1 (n1, 0.5, 1.0); build2 (n2, 0.5, 0.5); build3 (n3);
        tube::Matrices<3, 6, 4, 2> m1; tube::Matrices<4, 7, 2, 5> m2; tube::Matrices<9, 16, 4, 3> open; tube::Matrices<8, 16, 4, 3> m3;
        n1.compile (m1); n2.compile (m2); n3.compile (open);
        tube::closePort (open, 0.0, m3);

        auto& s = r.s;
        s.va = 334.0; s.vb = 320.0; s.vc = 292.0; s.vd = 296.0; s.ve = 280.0; s.kk = 10.0; s.ka = 1.38;
        s.vs = { 309.0, 309.0 };
        s.p1 = { -1.67, 171.0, -1.38 }; s.p2 = { -1.38, 171.4, 0.35, 107.0 }; s.p3 = { -1.5, 166.0, -1.5, 166.0, -10.0, 317.0, -10.0, 317.0 };
        std::array<double, 2> o1 {}; std::array<double, 5> o2 {}; std::array<double, 3> o3 {};
        std::array<double, 3> i1 {}; std::array<double, 4> i2 {}; std::array<double, 8> i3 {};
        std::array<double, 4> u1 {}, u3 {}; std::array<double, 2> u2 {};
        double k1 = 1.67;
        for (int n = 0; n < 6000; ++n)
        {
            std::array<double, 6> x1 {}; std::array<double, 7> x2 {}; std::array<double, 16> x3 {};
            {   // corrente do triodo parado, com a grade no terra e o catodo em k1
                double vp = 170.0, i = 0.0;
                for (int k = 0; k < 60; ++k) { const auto o = t.ax7 (-k1, vp - k1, t.grid); i = o.ip; vp -= (vp - s.vd + Rplate * i) / (1.0 + Rplate * o.gp); }
                r.idle = k1 + i / boundary().idleG;
            }
            u1 = { 0.0, s.vd, s.ka, r.idle };
            i1 = tube::step (m1, u1, x1, s.p1, o1, preamp (t), 200);
            k1 += 0.2 * (o1[1] - s.p1[1] - k1);
            u2 = { 0.0, s.ve };
            i2 = tube::step (m2, u2, x2, s.p2, o2, topBoost (t), 200);
            s.ka += 0.2 * (o2[2] - s.ka);
            u3 = { 0.0, s.va, s.vc, s.kk };
            i3 = tube::step (m3, u3, x3, s.p3, o3, power (t, s.vb - s.kk, s.vs, s.is), 200);
            // A fonte em corrente contínua: cada nó pela corrente que sai dele
            const double iE = (s.ve - o2[1]) / Rtop + i2[3], iD = 2.0 * (s.vd - o1[1]) / Rplate, iC = (2.0 * s.vc - o3[1] - o3[2]) / 100.0e3;
            const double iB = iC + iD + iE + s.is[0] + s.is[1] + idleB, iA = iB + i3[5] + i3[7];
            double g;
            const double charge = t.rectifier (peakSupply - s.va, g);
            s.kk += 0.05 * (Rcathode * (i3[4] + i3[5] + i3[6] + i3[7] + s.is[0] + s.is[1]) - s.kk);
            s.va += 0.05 * (charge - iA) / g;
            s.iChoke = iB;
            s.vb += 0.05 * (s.va - chokeR * iB - s.vb);
            s.vc += 0.05 * (s.vb - Rc * iC - s.vc);
            s.vd += 0.05 * (s.vb - Rd * iD - s.vd);
            s.ve += 0.05 * (s.vb - Re * iE - s.ve);
        }
        s.q1 = s.p1; s.q2 = s.p2; s.q3 = s.p3;
        r.v1 = n1.restValues (u1, i1); r.v2 = n2.restValues (u2, i2);
        std::array<double, 9> i9 {};
        std::copy (i3.begin(), i3.end(), i9.begin());
        r.v3 = n3.restValues (u3, i9);
        r.bias = { s.va, s.vb, s.vc, s.vd, s.ve, o1[1], k1, o2[1], s.ka, o2[3], o3[1], o3[2], o3[1] - s.p3[1], s.kk };
        return r;
    }
    const Rest& theRest() { static const Rest r = findRest(); return r; }
}

Vocare::Bias Vocare::bias() { return theRest().bias; }

void Vocare::prepareFilters()
{
    for (auto* v : { &volume, &treble, &bass, &cut, &bright })
    {
        v->reset (sampleRate, 0.05);
        v->setCurrentAndTargetValue (v->getTargetValue());
    }
    N1 n1 (osRate); N2 n2 (osRate); N3 n3 (osRate);
    build1 (n1, 0.5, 1.0); build2 (n2, 0.5, 0.5); build3 (n3);
    n3.compile (net3Open);
    last.fill (-1.0);
    setKnobs();
    const auto& r = theRest();
    rest = r.s;
    n1.charge (r.v1, rest.x1); n2.charge (r.v2, rest.x2); n3.charge (r.v3, rest.x3);
}

void Vocare::snap() noexcept
{
    for (auto* v : { &volume, &treble, &bass, &cut, &bright })
        v->setCurrentAndTargetValue (v->getTargetValue());
    setKnobs();
    state.fill (rest);
}

void Vocare::updateFilters (int baseSamples) noexcept
{
    for (auto* v : { &volume, &treble, &bass, &cut, &bright })
        v->skip (baseSamples);
    // Knob girando: a 96 e 192 kHz o circuito é refeito no mesmo ritmo dos 48 kHz, e não a cada amostra. Ao parar, vai ao valor final.
    if (++sinceKnobs >= juce::roundToInt (sampleRate / 48000.0) || ! isMoving())
    {
        sinceKnobs = 0;
        setKnobs();
    }
}

void Vocare::setKnobs() noexcept
{
    const std::array<double, 5> now { volume.getCurrentValue(), treble.getCurrentValue(), bass.getCurrentValue(), cut.getCurrentValue(), bright.getCurrentValue() };
    const auto old = std::exchange (last, now);
    if (! juce::exactlyEqual (now[0], old[0]) || ! juce::exactlyEqual (now[4], old[4]))
    {
        N1 n (osRate);
        build1 (n, now[0], now[4]);
        n.compile (net1);
    }
    if (! juce::exactlyEqual (now[1], old[1]) || ! juce::exactlyEqual (now[2], old[2]))
    {
        N2 n (osRate);
        build2 (n, now[1], now[2]);
        n.compile (net2);
    }
    if (! juce::exactlyEqual (now[3], old[3]))
        tube::closePort (net3Open, 1.0 / pot (cutPot * taper (1.0 - now[3])) - 1.0 / cutPot, net3);
}

double Vocare::tickOs (Channel& s, double in) noexcept
{
    in = juce::jlimit (-100.0, 100.0, in);   // amostras absurdas de um bloco com defeito não chegam ao circuito nem ao filtro do oversampling
    const auto& t = tubes();
    const auto& r = theRest();
#ifdef TIMBREX_TESTING
    if (std::exchange (poisonNext, false)) s.x3[0] = std::numeric_limits<double>::quiet_NaN();
#endif
    std::array<double, 2> o1; std::array<double, 5> o2; std::array<double, 3> o3;
    tube::predict (s.p1, s.q1); tube::predict (s.p2, s.q2); tube::predict (s.p3, s.q3);
    tube::step (net1, { in, s.vd, s.ka, r.idle }, s.x1, s.p1, o1, preamp (t));
    const auto i2 = tube::step (net2, { o1[0], s.ve }, s.x2, s.p2, o2, topBoost (t));
    const auto i3 = tube::step (net3, { mixSource (o2[0], o2[4]), s.va, s.vc, s.kk }, s.x3, s.p3, o3, power (t, s.vb - s.kk, s.vs, s.is));
    s.ka = o2[2];

    // Fonte e catodo das EL84: andam devagar (dezenas de ms), então o passo explícito basta
    const double dt = 1.0 / osRate, screens = s.is[0] + s.is[1];
    const double iC = (s.vb - s.vc) / Rc, iD = (s.vb - s.vd) / Rd, iE = (s.vb - s.ve) / Re;
    double g;
    const double charge = t.rectifier (peakSupply - s.va, g);
    s.kk += dt / Ccathode * (i3[4] + i3[5] + i3[6] + i3[7] + screens - s.kk / Rcathode);
    s.va += dt / Ca * (charge - s.iChoke - i3[5] - i3[7]);
    s.iChoke += dt / chokeL * (s.va - s.vb - chokeR * s.iChoke);
    s.vb += dt / Cb * (s.iChoke - screens - idleB - iC - iD - iE);
    s.vc += dt / Cc * (iC - (2.0 * s.vc - o3[1] - o3[2]) / 100.0e3);
    s.vd += dt / Cd * (iD - (2.0 * s.vd - o1[1] - r.bias.p1) / Rplate);      // o triodo parado: a placa quase não se mexe
    s.ve += dt / Ce * (iE - (s.ve - o2[1]) / Rtop - i2[3]);   // a corrente de grade do seguidor já passa pelo Rtop
#ifdef TIMBREX_TESTING
    probe = { o1[0], o2[3], s.p3[0] - s.p3[1] + o3[1], s.p3[4] + s.kk, o3[0] };   // o 3o na própria grade do inversor
#endif
    return o3[0] / voltsPerUnit;
}

#ifdef TIMBREX_TESTING
void Vocare::runCircuit (const double* in, double* out, int n, Node node, double* supply) noexcept
{
    snap();
    for (int i = 0; i < n; ++i)
    {
        tickOs (state[0], in[i]);
        out[i] = probe[(size_t) node];
        if (supply != nullptr) supply[i] = state[0].vb;
    }
}
#endif
