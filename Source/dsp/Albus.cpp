#include "Albus.h"

namespace
{
    // Válvulas: a 12AX7A da RCA do Dreamer (7025) e a 6L6GC ajustada às curvas da GE. Origem e erros em Tests/spice/amps.py.
    struct Tubes
    {
        const tube::Triode ax7 { 7.544e-4, 2.9087, 96.511, 1.751, 0.7117 };
        const tube::GridDiode grid { 6.177e-4, 9.901, 1.314 }, gridPair { 2.0 * 1.3364e-3, 9.901, 0.9944 };
        /** v / (v^n + k^n)^(1/n): reta na origem, 1 no patamar. */
        static std::pair<double, double> knee (double v, double k, double n)
        {
            if (v <= 0.0) return { 0.0, 0.0 };
            const double kn = std::pow (k, n), s = std::pow (v, n) + kn, r = std::pow (s, -1.0 / n);
            return { v * r, kn * r / s };
        }
        // Duas 6L6GC em paralelo
        const tube::Pentode pair { 2.0 * 4.1089e-4, 0.089514, 8.4324, 1.7273, 1.0 / 122.15,
            [] (double v) { return knee (v, 64.774, 6.5113); },
            [] (double v) { const auto [y, d] = knee (v, 61.123, 1.7303); return std::pair { 0.4523 - 0.38538 * y, -0.38538 * d }; } };
        // Diodos com 348-0-348 V: corrente média de carga contra a queda até o pico, 4 sqrt (2) / (3 pi R sqrt (Vp)) queda^1,5
        const tube::Curve<513> rectifier { 0.0, 512.0, [] (double d)
        {
            const double x = std::max (d, 1.0e-9), g = 4.0 * std::sqrt (2.0) / (3.0 * juce::MathConstants<double>::pi * supplyR * std::sqrt (peakSupply));
            return std::pair { g * std::pow (x, 1.5), 1.5 * g * std::sqrt (x) };
        } };
        static constexpr double peakSupply = 490.7, supplyR = 50.0;   // R calibrada para dar os 440 V medidos no amp
    };
    const Tubes& tubes() { static const Tubes t; return t; }

    constexpr double biasVolts = -45.0;   // não medido no 124: dá um repouso típico, de 40 mA por válvula
    constexpr double Ca = 150.0e-6, Cs = 22.0e-6, chokeL = 4.0, chokeR = 108.0, Rc = 2.2e3, Rd = 22.0e3, Re = 2.2e3, Rfet = 158.2e3, Rscreen = 235.0;
    constexpr double Rplate = 100.0e3, Rinv1 = 112.5e3, Rinv2 = 122.5e3;
    constexpr double driveIn = 220.0e3 + 245.5e3 + 100.0e3, driveTrim = 100.0e3 / driveIn;   // a entrada do overdrive: 220 k e o trimmer de 345,5 k parado em 100 k
    constexpr double masterPot = 1.0e6, masterFloor = 4.0 / masterPot;   // a menor condutância que o Master mostra ao inversor: com ele no meio da resistência
    constexpr double nominalLoad = 1.0 / masterPot, inverterLoad = 1.9e6, presencePot = 2.0e3;

    double taper (double x) { return analog::audioTaper (x); }
    double pot (double r) { return std::max (r, 1.0); }
    /** Contato que fecha aos poucos: de aberto a 1 ohm em escala logarítmica, porque é a proporção entre as resistências que se ouve. */
    double contact (double x) { return x <= 0.0 ? 1.0e-12 : std::pow (10.0, 9.0 * (std::min (x, 1.0) - 1.0)); }

    using N1 = tube::Network<19, 4, 16, 2, 4>;
    using N2 = tube::Network<10, 4, 10, 2, 3>;
    using N3 = tube::Network<28, 10, 17, 5, 4>;

    struct Tone { double volume, treble, middle, bass, rock, jazz, deep, bright, load; };   // load = a condutância que a saída do pré alimenta

    constexpr Tone anyTone { 0.5, 0.5, 0.5, 0.5, 1.0, 0.0, 0.0, 0.0, nominalLoad };   // para o repouso, que não depende dos knobs

    // Entradas: guitarra, +B. Saídas: a saída do pré, as duas placas, a grade do 2o triodo.
    void build1 (N1& n, const Tone& k)
    {
        enum { g1, p1, k1, mi, tt, ts, bt, mw, bb, bw, vi, tb, c7, vw, g2, y, p2, k2, co, numNodes };
        const double v = taper (k.volume), b = taper (k.bass);
        n.source (g1, 0, 1.0 / 33.0e3);
        n.source (p1, 1, 1.0 / Rplate);
        n.resistor (k1, -1, 1500.0);
        n.capacitor (k1, -1, 10.0e-6);
        n.capacitor (g1, p1, 1.7e-12);
        n.capacitor (g1, k1, 1.6e-12);
        n.capacitor (p1, mi, 0.002e-6);
        n.resistor (mi, -1, 4.7e6);
        n.capacitor (mi, tt, 300.0e-12);
        n.conductance (mi, tt, contact (k.deep));
        n.resistor (p1, ts, 150.0e3);
        n.capacitor (ts, bt, 0.1e-6);
        n.capacitor (ts, mw, 0.01e-6);
        n.resistor (mw, -1, pot (taper (k.middle) * 250.0e3));
        n.capacitor (bt, bb, 0.001e-6);
        n.resistor (bb, -1, 10.0e3);
        n.resistor (bt, bw, pot ((1.0 - b) * 500.0e3));
        n.resistor (bw, bb, pot (b * 500.0e3));
        n.resistor (tt, vi, pot ((1.0 - k.treble) * 250.0e3));
        n.resistor (vi, tb, pot (k.treble * 250.0e3));
        // Rock: o Bass em reostato e o Treble apoiado nele. Jazz: o Bass vai por 100 k à saída, e o Treble se apoia no capacitor. PAB: tudo solto
        n.conductance (bw, bt, contact (k.rock));
        n.conductance (tb, bt, contact (k.rock));
        n.resistor (bw, vi, 100.0e3 + 1.0 / contact (k.jazz));
        n.conductance (tb, c7, contact (k.jazz));        // o contato, e não o capacitor, abre aos poucos: encolher um capacitor carregado faz a tensão dele pular
        n.capacitor (c7, -1, 0.005e-6);
        n.resistor (vi, vw, pot ((1.0 - v) * 1.0e6));
        n.resistor (vw, -1, pot (v * 1.0e6));
        n.capacitor (vi, vw, std::max (300.0e-12 * k.bright, 0.1e-12));   // nunca zero: ver o 100 pF do Vocare
        n.resistor (vw, g2, 220.0e3);
        n.capacitor (vw, g2, 500.0e-12);
        n.capacitor (g2, y, 0.05e-6);
        n.resistor (y, p2, 40.0e6);
        n.source (p2, 1, 1.0 / Rplate);
        n.resistor (k2, -1, 1500.0);
        n.capacitor (k2, -1, 10.0e-6);
        n.capacitor (g2, p2, 1.7e-12);
        n.capacitor (g2, k2, 1.6e-12);
        n.capacitor (p2, co, 0.05e-6);
        n.conductance (co, -1, k.load);
        n.port (g1, k1); n.port (p1, k1);
        n.port (g2, k2); n.port (p2, k2);
        n.output (co);
        n.output (p1);
        n.output (p2);
        n.output (g2);
        static_assert (numNodes == 19);
    }

    // Entradas: a saída do pré, +B. Saídas: o cursor do Ratio e as duas placas. `load` = a condutância do Master.
    void build2 (N2& n, double overdrive, double ratio, double load)
    {
        enum { g3, p3, k3, d1, lw, g4, p4, k4, d2, oo, numNodes };
        n.source (g3, 0, 1.0 / (68.0e3 + (driveIn - 100.0e3) * driveTrim));      // o divisor de entrada, visto da grade: a entrada já vem multiplicada por `driveTrim`
        n.source (p3, 1, 1.0 / Rplate);
        n.resistor (k3, -1, 1500.0);
        n.capacitor (k3, -1, 4.7e-6);
        n.capacitor (g3, p3, 1.7e-12);
        n.capacitor (g3, k3, 1.6e-12);
        n.capacitor (p3, k3, 270.0e-12);
        n.capacitor (p3, d1, 0.01e-6);
        n.resistor (d1, lw, 100.0e3 + pot ((1.0 - overdrive) * 250.0e3));
        n.resistor (lw, -1, pot (overdrive * 250.0e3));
        n.resistor (lw, g4, 180.0e3);
        n.source (p4, 1, 1.0 / Rplate);
        n.resistor (k4, -1, 1500.0);
        n.capacitor (k4, -1, 4.7e-6);
        n.capacitor (g4, p4, 1.7e-12);
        n.capacitor (g4, k4, 1.6e-12);
        n.capacitor (p4, k4, 270.0e-12);
        n.capacitor (p4, d2, 0.005e-6);
        n.resistor (d2, oo, 150.0e3 + pot ((1.0 - ratio) * 100.0e3));
        n.resistor (oo, -1, pot (ratio * 100.0e3));
        n.conductance (oo, -1, load);
        n.port (g3, k3); n.port (p3, k3);
        n.port (g4, k4); n.port (p4, k4);
        n.output (oo);
        n.output (p3);
        n.output (p4);
        static_assert (numNodes == 10);
    }

    // Entradas: a corrente do Master (em volts sobre `masterFloor`), +B das placas, +B do inversor, bias, a entrada do Master. Saídas: alto-falante, placas do inversor, a entrada dele.
    // As duas últimas portas são o Presence e o Master.
    void build3 (N3& n)
    {
        enum { x, g5, k5, tl, fb, g6, pw, p5, p6, ga, gb, g7, g8, p7, p8, a7, a8, e, e2, e3, out, s1, s2, s3, m, w7, w8, wo, numNodes };
        const double turns = std::sqrt (2000.0 / 4.0);
        n.source (x, 0, masterFloor);
        n.source (m, 4);
        n.capacitor (m, x, 15.0e-12);
        n.capacitor (x, g5, 0.02e-6);
        n.resistor (g5, tl, 1.0e6);
        n.resistor (g6, tl, 1.0e6);
        n.resistor (k5, tl, 820.0);
        n.resistor (tl, fb, 24.0e3);
        n.capacitor (g6, fb, 0.1e-6);
        n.resistor (fb, -1, 390.0);
        n.resistor (out, fb, 4.7e3);
        n.resistor (fb, pw, presencePot);                // o Presence no mínimo; o knob fecha a porta em paralelo
        n.capacitor (pw, -1, 1.0e-6);
        n.source (p5, 2, 1.0 / Rinv1);
        n.source (p6, 2, 1.0 / Rinv2);
        n.capacitor (g5, p5, 1.7e-12);
        n.capacitor (g5, k5, 1.6e-12);
        n.capacitor (g6, p6, 1.7e-12);
        n.capacitor (g6, k5, 1.6e-12);
        n.capacitor (p5, ga, 0.1e-6);
        n.capacitor (p6, gb, 0.1e-6);
        n.source (ga, 3, 1.0 / 220.0e3);
        n.source (gb, 3, 1.0 / 220.0e3);
        n.resistor (ga, g7, 2550.0);                     // dois de 5,1 k, um por válvula
        n.resistor (gb, g8, 2550.0);
        // Transformador: Hammond 1750W, substituta direta da original (2000:4 ohm, 22,8 e 0,41 ohm, 1,31 mH de fuga). e = a tensão de placa a placa
        n.resistor (a7, p7, 11.4);
        n.resistor (a8, p8, 11.4);
        n.winding (w7, { { a7, 1.0 }, { e, 0.5 } }, 1);
        n.winding (w8, { { a8, 1.0 }, { e, -0.5 } }, 1);
        n.inductor (e, -1, 12.0);                        // estimada: 2,5 H a 1 V no catálogo, mais com a corrente de trabalho
        n.capacitor (e, -1, 100.0e-12);
        n.inductor (e, e2, 1.31e-3);
        n.resistor (e2, e3, 0.41 * turns * turns);
        n.winding (wo, { { e3, 1.0 }, { out, turns } });
        // Dois EVM12L em paralelo: a ressonância da folha do fabricante e a bobina do Celestion Blue, a única curva medida que temos
        constexpr double coil = 5.4, Q = 4.37, Rm = coil * Q / 0.245, w0 = juce::MathConstants<double>::twoPi * 55.0;
        n.resistor (out, s1, coil / 2.0);
        n.inductor (s1, s2, 0.33177e-3 / 2.0);
        n.inductor (s2, s3, 0.70034e-3 / 2.0);
        n.resistor (s2, s3, 8.0144 / 2.0);
        n.resistor (s3, -1, Rm / 2.0);
        n.inductor (s3, -1, Rm / 2.0 / (w0 * Q));
        n.capacitor (s3, -1, 2.0 * Q / (w0 * Rm));
        n.port (g5, k5); n.port (p5, k5);
        n.port (g6, k5); n.port (p6, k5);
        n.port (g7, -1); n.port (p7, -1);
        n.port (g8, -1); n.port (p8, -1);
        n.port (fb, pw);
        n.port (x, -1);
        n.output (out);
        n.output (p5);
        n.output (p6);
        n.output (x);
        static_assert (numNodes == 28);
    }

    auto twoTriodes (const Tubes& t)
    {
        return [&t] (const std::array<double, 4>& p, std::array<double, 4>& i, tube::Slopes<4>& d) noexcept
        {
            tube::triode (t.ax7, t.grid, 0, p, i, d);
            tube::triode (t.ax7, t.grid, 2, p, i, d);
        };
    }
    /** Inversor e potência. `vb` = a fonte das telas. */
    auto power (const Tubes& t, double vb, std::array<double, 2>& vs, std::array<double, 2>& is)
    {
        return [&t, vb, &vs, &is] (const std::array<double, 8>& p, std::array<double, 8>& i, tube::Slopes<8>& d) noexcept
        {
            tube::triode (t.ax7, t.grid, 0, p, i, d);
            tube::triode (t.ax7, t.grid, 2, p, i, d);
            for (size_t n = 0; n < 2; ++n)
                tube::pentode (t.pair, t.gridPair, 4 + 2 * n, vb, Rscreen, vs[n], is[n], p, i, d);
        };
    }

    // O repouso: ver Dreamer.cpp. Não depende dos knobs nem da taxa.
    struct Rest
    {
        AlbusChannel s;
        std::array<double, 16> v1; std::array<double, 10> v2; std::array<double, 17> v3;   // Network::restValues
        Albus::Bias bias;
        std::array<double, 10> x2 {}; std::array<double, 4> p2 {}; std::array<double, 3> o2 {};   // quanto o repouso do canal overdrive anda por volt da fonte dele
    };

    Rest findRest()
    {
        const auto& t = tubes();
        Rest r {};
        N1 n1 (0.0); N2 n2 (0.0); N3 n3 (0.0);
        build1 (n1, anyTone); build2 (n2, 0.5, 0.5, nominalLoad); build3 (n3);
        tube::Matrices<4, 16, 2, 4> m1; tube::Matrices<4, 10, 2, 3> m2; tube::Matrices<10, 17, 5, 4> open; tube::Matrices<9, 17, 5, 4> half; tube::Matrices<8, 17, 5, 4> m3;
        n1.compile (m1); n2.compile (m2); n3.compile (open);
        tube::closePort (open, 0.0, half);
        tube::closePort (half, 0.0, m3);

        auto& s = r.s;
        s.va = 442.0; s.vb = 440.0; s.vc = 422.0; s.vd = 294.0; s.ve = 286.0;
        s.vs = { 439.0, 439.0 };
        s.p1 = { -1.48, 186.0, -1.48, 186.0 }; s.p2 = { -1.52, 191.0, -1.52, 191.0 };
        s.p3 = { -1.9, 234.0, -1.9, 230.0, biasVolts, 441.0, biasVolts, 441.0 };
        std::array<double, 4> o1 {}, o3 {}; std::array<double, 3> o2 {};
        std::array<double, 4> i1 {}, i2 {}; std::array<double, 8> i3 {};
        std::array<double, 2> u1 {}, u2 {}; std::array<double, 5> u3 {};
        for (int n = 0; n < 6000; ++n)
        {
            std::array<double, 16> x1 {}; std::array<double, 10> x2 {}; std::array<double, 17> x3 {};
            u1 = { 0.0, s.ve };
            i1 = tube::step (m1, u1, x1, s.p1, o1, twoTriodes (t), 200);
            u2 = { 0.0, s.vd };
            i2 = tube::step (m2, u2, x2, s.p2, o2, twoTriodes (t), 200);
            u3 = { 0.0, s.va, s.vc, biasVolts, 0.0 };
            i3 = tube::step (m3, u3, x3, s.p3, o3, power (t, s.vb, s.vs, s.is), 200);
            // A fonte em corrente contínua: cada nó pela corrente que sai dele
            const double iE = (2.0 * s.ve - o1[1] - o1[2]) / Rplate + s.ve / Rfet, iD = iE + (2.0 * s.vd - o2[1] - o2[2]) / Rplate;
            const double iC = iD + (s.vc - o3[1]) / Rinv1 + (s.vc - o3[2]) / Rinv2, iB = iC + s.is[0] + s.is[1], iA = iB + i3[5] + i3[7];
            double g;
            const double charge = t.rectifier (Tubes::peakSupply - s.va, g);
            s.va += 0.05 * (charge - iA) / g;
            s.iChoke = iB;
            s.vb += 0.05 * (s.va - chokeR * iB - s.vb);
            s.vc += 0.05 * (s.vb - Rc * iC - s.vc);
            s.vd += 0.05 * (s.vc - Rd * iD - s.vd);
            s.ve += 0.05 * (s.vd - Re * iE - s.ve);
        }
        s.q1 = s.p1; s.q2 = s.p2; s.q3 = s.p3;
        r.v1 = n1.restValues (u1, i1); r.v2 = n2.restValues (u2, i2);
        {   // o mesmo repouso com a fonte 30 V abaixo: entre os dois ele anda quase em reta
            auto p = s.p2; auto o = o2; std::array<double, 10> x {};
            const std::array<double, 2> u { 0.0, s.vd - 30.0 };
            for (int n = 0; n < 50; ++n) { x = {}; i2 = tube::step (m2, u, x, p, o, twoTriodes (t), 200); }
            const auto v = n2.restValues (u, i2);
            for (size_t n = 0; n < v.size(); ++n) r.x2[n] = (r.v2[n] - v[n]) / 30.0;
            for (size_t n = 0; n < p.size(); ++n) r.p2[n] = (s.p2[n] - p[n]) / 30.0;
            for (size_t n = 0; n < o.size(); ++n) r.o2[n] = (o2[n] - o[n]) / 30.0;
        }
        std::array<double, 10> i10 {};
        std::copy (i3.begin(), i3.end(), i10.begin());
        r.v3 = n3.restValues (u3, i10);
        r.bias = { s.va, s.vb, s.vc, s.vd, s.ve, o1[1], o1[1] - s.p1[1], o1[2], o2[1], o2[1] - s.p2[1], o2[2], o3[1], o3[2], o3[1] - s.p3[1] };
        return r;
    }
    const Rest& theRest() { static const Rest r = findRest(); return r; }
}

Albus::Bias Albus::bias() { return theRest().bias; }

void Albus::prepareFilters()
{
    for (auto* k : knobs())
    {
        k->reset (sampleRate, 0.05);
        k->setCurrentAndTargetValue (k->getTargetValue());
    }
    N1 n1 (osRate); N2 n2 (osRate); N3 n3 (osRate);
    build1 (n1, anyTone); build2 (n2, 0.5, 0.5, nominalLoad); build3 (n3);
    n3.compile (net3Open);
    last.fill (-1.0);
    setKnobs();
    const auto& r = theRest();
    rest = r.s;
    n1.charge (r.v1, rest.x1); n2.charge (r.v2, rest.x2); n2.charge (r.x2, restSlope); n3.charge (r.v3, rest.x3);
}

void Albus::snap() noexcept
{
    for (auto* k : knobs())
        k->setCurrentAndTargetValue (k->getTargetValue());
    setKnobs();
    state.fill (rest);
}

void Albus::updateFilters (int baseSamples) noexcept
{
    for (auto* k : knobs())
        k->skip (baseSamples);
    // Knob girando: a rede do pré é grande, e o circuito é refeito a cada 4 amostras de 48 kHz. Ao parar, vai ao valor final.
    if (++sinceKnobs >= 4 * juce::roundToInt (sampleRate / 48000.0) || ! isMoving())
    {
        sinceKnobs = 0;
        setKnobs();
    }
}

void Albus::setKnobs() noexcept
{
    std::array<double, 13> now;
    const auto all = knobs();
    for (size_t i = 0; i < now.size(); ++i) now[i] = all[i]->getCurrentValue();
    const auto old = std::exchange (last, now);
    const auto moved = [&] (size_t from, size_t to) { return ! std::equal (now.begin() + (std::ptrdiff_t) from, now.begin() + (std::ptrdiff_t) to, old.begin() + (std::ptrdiff_t) from); };
    const double m = taper (now[10]), up = 1.0 / pot ((1.0 - m) * masterPot), down = 1.0 / pot (m * masterPot);
    const double load = 1.0 / (1.0 / up + 1.0 / (down + 1.0 / inverterLoad));       // o que o Master pede do canal que soa
    driven = now[12];
    if (moved (0, 8) || moved (10, 11) || moved (12, 13))
    {
        N1 n (osRate);
        build1 (n, { now[0], now[1], now[2], now[3], now[4], now[5], now[6], now[7], (1.0 - driven) * load + driven / driveIn });
        n.compile (net1);
    }
    if (moved (8, 11))
    {
        N2 n (osRate);
        build2 (n, now[8], now[9], load);
        n.compile (net2);
    }
    if (moved (10, 12))
    {
        if (moved (10, 11)) tube::closePort (net3Open, up + down - masterFloor, net3Master);
        tube::closePort (net3Master, 1.0 / pot (presencePot * (1.0 - now[11])) - 1.0 / presencePot, net3);
        masterDrive = up / masterFloor;
    }
}

double Albus::tickOs (Channel& s, double in) noexcept
{
    in = juce::jlimit (-100.0, 100.0, in);   // amostras absurdas de um bloco com defeito não chegam ao circuito nem ao filtro do oversampling
    const auto& t = tubes();
    const auto& r = theRest();
#ifdef TIMBREX_TESTING
    if (std::exchange (poisonNext, false)) s.x3[0] = std::numeric_limits<double>::quiet_NaN();
#endif
    const double sag = s.vd - rest.vd;
    std::array<double, 4> o1, o3; std::array<double, 3> o2 { 0.0, r.bias.p3 + r.o2[1] * sag, r.bias.p4 + r.o2[2] * sag };   // com o canal parado
    tube::predict (s.p1, s.q1); tube::predict (s.p3, s.q3);
    tube::step (net1, { in, s.ve }, s.x1, s.p1, o1, twoTriodes (t));
    const double clean = o1[0];
    if (driven > 0.0)
    {
        if (s.resting > 0.0)   // o canal volta de onde o amp o deixou: em repouso, mas com a fonte de agora, que pode estar cedida. Do repouso normal, a diferença soaria
        {
            for (size_t n = 0; n < s.x2.size(); ++n) s.x2[n] = rest.x2[n] + restSlope[n] * sag;
            for (size_t n = 0; n < s.p2.size(); ++n) s.p2[n] = s.q2[n] = rest.p2[n] + r.p2[n] * sag;
            s.resting = 0.0;
        }
        tube::predict (s.p2, s.q2);
        tube::step (net2, { driven * clean * driveTrim, s.vd }, s.x2, s.p2, o2, twoTriodes (t));
    }
    else
        s.resting = 1.0;
    const double mix = (1.0 - driven) * clean + driven * o2[0];
    const auto i3 = tube::step (net3, { mix * masterDrive, s.va, s.vc, biasVolts, mix }, s.x3, s.p3, o3, power (t, s.vb, s.vs, s.is));

    // Fonte: anda devagar (dezenas de ms), então o passo explícito basta
    const double dt = 1.0 / osRate, iC = (s.vb - s.vc) / Rc, iD = (s.vc - s.vd) / Rd, iE = (s.vd - s.ve) / Re;
    double g;
    s.va += dt / Ca * (t.rectifier (Tubes::peakSupply - s.va, g) - s.iChoke - i3[5] - i3[7]);
    s.iChoke += dt / chokeL * (s.va - s.vb - chokeR * s.iChoke);
    s.vb += dt / Cs * (s.iChoke - s.is[0] - s.is[1] - iC);
    s.vc += dt / Cs * (iC - (s.vc - o3[1]) / Rinv1 - (s.vc - o3[2]) / Rinv2 - iD);
    s.vd += dt / Cs * (iD - (2.0 * s.vd - o2[1] - o2[2]) / Rplate - iE);
    s.ve += dt / Cs * (iE - (2.0 * s.ve - o1[1] - o1[2]) / Rplate - s.ve / Rfet);
#ifdef TIMBREX_TESTING
    probe = { o1[3], clean, o3[3], s.p3[4], o3[0] };
#endif
    return o3[0] / voltsPerUnit;
}

#ifdef TIMBREX_TESTING
void Albus::runCircuit (const double* in, double* out, int n, Node node, double* supply) noexcept
{
    snap();
    for (int i = 0; i < n; ++i)
    {
        tickOs (state[0], in[i]);
        out[i] = probe[(size_t) node];
        if (supply != nullptr) supply[i] = state[0].va;
    }
}
#endif
