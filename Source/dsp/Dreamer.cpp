#include "Dreamer.h"

namespace
{
    // Válvulas: ajustadas às curvas da RCA; a corrente de grade da 12AX7 é a medida por Dempwolf e Zoelzer (DAFx-11). Origem e erros em Tests/spice/amps.py.
    struct Tubes
    {
        const tube::Triode ax7 { 7.544e-4, 2.9087, 96.511, 1.751, 0.7117 };          // 7025 = 12AX7A
        const tube::Triode at7 { 4.3014e-3, 1.5268, 58.282, 1.2, -0.19662 };
        const tube::GridDiode grid { 6.177e-4, 9.901, 1.314 }, grid6 { 3.83e-4, 9.901, 1.14 };
        // 6V6GT: Ic = f (Vg2 / mu + Vgk); placa Ic (1 + lam Vp) 2/pi atan (Vp / k); tela Ic (a - b 2/pi atan (Vp / k2))
        static constexpr double mu6 = 9.1601;
        const tube::Curve<513> space6 { -64.0, 64.0, [] (double x) { return tube::smoothPower (x, 5.8733e-4, 0.19518, 1.5921); } };
        const tube::Curve<2561> plate6 { -256.0, 1024.0, [] (double v)
        {
            constexpr double lam = 2.3812e-4, k = 14.798, c = 2.0 / juce::MathConstants<double>::pi;
            if (v < 0.0) return std::pair { 0.0, 0.0 };   // placa negativa: ver `clampG`
            return std::pair { (1.0 + lam * v) * c * std::atan (v / k), c * (lam * std::atan (v / k) + (1.0 + lam * v) * k / (k * k + v * v)) };
        } };
        const tube::Curve<2561> screen6 { -256.0, 1024.0, [] (double v)
        {
            constexpr double a = 0.98619, b = 0.94734, k = 7.7449, c = 2.0 / juce::MathConstants<double>::pi;
            return std::pair { a - b * c * std::atan (v / k), -b * c * k / (k * k + v * v) };
        } };
        // GZ34 com o 125P23B (330-0-330 V, 220,4 ohm): corrente média de carga contra a queda até o pico de 467 V
        const tube::Curve<513> rectifier { 0.0, 512.0, [] (double d)
        {
            const double x = std::max (d, 1.0e-9);
            return std::pair { 7.69e-5 * std::pow (x, 1.66), 7.69e-5 * 1.66 * std::pow (x, 0.66) };
        } };
    };
    const Tubes& tubes() { static const Tubes t; return t; }

    // Placa abaixo de zero: a válvula não puxa mais, e só o contragolpe do transformador chega lá. Vira uma condutância fixa, sem depender da grade: além de não ser físico,
    // deixar a grade mandar ali punha o Newton em ciclo entre +250 e -300 V.
    constexpr double clampG = 10.0e-3;

    constexpr double peakSupply = 467.0, biasVolts = -35.0;
    // Fonte. O choke (TR2) é estimado: 4 H e 125 ohm. O consumo fixo das telas inclui o acionador do reverb, que no original fica ligado (4,7 mA).
    constexpr double Ca = 32.0e-6, Cs = 16.0e-6, chokeL = 4.0, chokeR = 125.0, Rdrop = 10.0e3, idleB = 4.7e-3, Rscreen = 470.0;

    // O que uma rede vê da outra, pelas derivadas da 7025 no repouso (os dois últimos estágios do pré repousam no mesmo ponto: -1,45 V de grade, 176 V de placa)
    constexpr double Rplate = 100.0e3, Rmix = 220.0e3, Rintensity = 50.0e3, mixLoad = 250.0e3;   // mixLoad: o canal Normal e a grade do inversor, vistos da mistura
    struct Boundary
    {
        // Miller das grades acionadas por outra rede: Cgk + Cgp (1 + ganho), com o ganho do estágio carregado
        double cin2, cin4;
        // Um triodo parado, de grade aterrada, no mesmo catodo: em volta do repouso é uma condutância ligada a uma tensão fixa, e a placa dele anda `idleGain` por volt no catodo
        double idleG, idleGain, idleOut;
        // A saída do estágio extra. A rede 3 a entrega com a carga média da mistura; a 4 a refaz como fonte com esta resistência, porque a grade do inversor, quando conduz,
        // puxa o estágio (sem isto, o corte com Volume alto sai fora do lugar)
        double out3, unload3;
    };
    const Boundary& boundary()
    {
        static const Boundary b = []
        {
            const auto& t = tubes();
            const auto o = t.ax7 (-1.45, 176.0, t.grid);
            const auto miller = [&] (double load) { return 1.6e-12 + 1.7e-12 * (1.0 + o.gm / (o.gp + 1.0 / Rplate + load)); };
            Boundary r {};
            r.cin2 = miller (1.0 / 1.0e6 + 1.0 / 3.45e6);
            r.cin4 = miller (1.0 / Rintensity + 1.0 / (Rmix + mixLoad));
            r.idleG = (o.gm + o.gp) / (1.0 + Rplate * o.gp);
            r.idleGain = r.idleG * Rplate;
            r.idleOut = 1.0 / (o.gp + 1.0 / Rplate);
            r.out3 = 1.0 / (o.gp + 1.0 / Rplate + 1.0 / Rintensity);
            r.unload3 = 1.0 + r.out3 / (Rmix + mixLoad);
            return r;
        }();
        return b;
    }

    double taper (double x) { return analog::audioTaper (x); }
    double pot (double r) { return std::max (r, 1.0); }

    using N1 = tube::Network<10, 3, 8, 3, 2>;
    using N2 = tube::Network<7, 3, 5, 4, 3>;
    using N3 = tube::Network<5, 2, 2, 3, 3>;
    using N4 = tube::Network<28, 8, 16, 5, 3>;

    // Entradas: guitarra, +B do pré, catodo do 2o estágio. Saídas: grade do 2o estágio, placa do 1o.
    void build1 (N1& n, double vol, double tre, double bas)
    {
        enum { g1, p1, k1, t1, s, t3, m, tw, g2, ka };
        const double v = taper (vol), t = taper (tre), b = taper (bas);
        n.source (g1, 0, 1.0 / 34.0e3);
        n.source (p1, 1, 1.0 / 100.0e3);
        n.resistor (k1, -1, 1500.0);
        n.capacitor (k1, -1, 25.0e-6);
        n.capacitor (g1, p1, 1.7e-12);
        n.capacitor (g1, k1, 1.6e-12);
        n.capacitor (p1, t1, 250.0e-12);
        n.resistor (p1, s, 100.0e3);
        n.capacitor (s, t3, 0.1e-6);
        n.capacitor (s, m, 0.047e-6);
        n.resistor (t1, tw, pot ((1.0 - t) * 250.0e3));
        n.resistor (tw, t3, pot (t * 250.0e3));
        n.resistor (t3, m, pot (b * 250.0e3));
        n.resistor (m, -1, 6800.0);                      // o Middle, fixo no original
        n.resistor (tw, g2, pot ((1.0 - v) * 1.0e6));
        n.resistor (g2, -1, pot (v * 1.0e6));
        n.capacitor (tw, g2, 47.0e-12);
        n.capacitor (g2, -1, boundary().cin2);
        n.source (ka, 2);
        n.port (g1, k1);
        n.port (p1, k1);
        n.port (g2, ka);                                 // a grade do 2o estágio só conduz aqui; a placa dele é da rede seguinte
        n.output (g2);
        n.output (p1);
    }

    // Entradas: grade do 2o estágio, +B do pré, catodo do estágio extra, tensão equivalente do triodo parado. Saídas: grade do estágio extra, placa e catodo do 2o.
    void build2 (N2& n)
    {
        enum { g2, ka, p2, n1, r1, g4, ke };
        n.source (g2, 0);
        n.source (p2, 1, 1.0 / 100.0e3);
        n.source (ke, 2);
        n.source (ka, 3, boundary().idleG);
        n.resistor (ka, -1, 820.0);
        n.capacitor (ka, -1, 25.0e-6);
        n.capacitor (p2, n1, 0.02e-6);
        n.capacitor (n1, r1, 500.0e-12);                 // a entrada do reverb
        n.resistor (r1, -1, 1.0e6);
        n.resistor (n1, g4, 3.3e6);
        n.capacitor (n1, g4, 10.0e-12);
        n.resistor (g4, -1, 220.0e3);
        n.resistor (g4, -1, 470.0e3);                    // o retorno do reverb, com o Reverb em 0
        n.capacitor (g4, -1, boundary().cin4);
        n.port (g2, ka);
        n.port (p2, ka);
        n.port (g4, ke);
        n.output (g4);
        n.output (p2);
        n.output (ka);
    }

    // Entradas: grade, +B do pré, tensão equivalente do triodo parado. Saídas: a saída do estágio, placa e catodo.
    void build3 (N3& n)
    {
        enum { g4, ke, p4, q, x };
        n.source (g4, 0);
        n.source (p4, 1, 1.0 / 100.0e3);
        n.source (ke, 2, boundary().idleG);
        n.resistor (ke, -1, 820.0);
        n.capacitor (ke, -1, 25.0e-6);
        n.capacitor (p4, q, 0.1e-6);
        n.resistor (q, -1, Rintensity);                  // o potenciômetro Intensity
        n.resistor (q, x, Rmix);
        n.resistor (x, -1, mixLoad);                      // o que a mistura vê: o canal Normal e a grade do inversor
        n.port (g4, ke);
        n.port (p4, ke);
        n.output (q);
        n.output (p4);
        n.output (ke);
    }

    // Entradas: saída do estágio extra, +B das placas, +B do inversor, bias, 2o estágio do canal Normal. Saídas: alto-falante, placas do inversor.
    void build4 (N4& n)
    {
        enum { x, g5, k5, tl, fb, g6, pa, pb, ga, gb, g7, g8, p7, p8, a7, a8, e, e2, e3, out, s1, s2, s3, xn, pn, w7, w8, wo, numNodes };
        const double ratio = std::sqrt (6600.0 / 8.0);
        n.source (x, 0, 1.0 / (Rmix + boundary().out3));
        n.resistor (x, xn, Rmix);                        // o canal Normal, parado, na mistura
        n.capacitor (xn, pn, 0.047e-6);
        n.source (pn, 4, 1.0 / boundary().idleOut);                 // a saída do 2o estágio dele (rp // 100 k), que o catodo comum ainda move
        n.capacitor (x, g5, 0.001e-6);
        n.resistor (g5, tl, 1.0e6);
        n.resistor (g6, tl, 1.0e6);
        n.resistor (k5, tl, 470.0);
        n.resistor (tl, fb, 22.0e3);
        n.capacitor (g6, fb, 0.1e-6);
        n.resistor (fb, -1, 47.0);
        n.resistor (out, fb, 820.0);
        n.source (pa, 2, 1.0 / 82.0e3);
        n.source (pb, 2, 1.0 / 100.0e3);
        n.capacitor (g5, pa, 1.5e-12);
        n.capacitor (g5, k5, 2.2e-12);
        n.capacitor (g6, pb, 1.5e-12);
        n.capacitor (g6, k5, 2.2e-12);
        n.capacitor (pa, ga, 0.1e-6);
        n.capacitor (pb, gb, 0.1e-6);
        n.source (ga, 3, 1.0 / 220.0e3);
        n.source (gb, 3, 1.0 / 220.0e3);
        n.resistor (ga, g7, 1500.0);
        n.resistor (gb, g8, 1500.0);
        // Transformador: Hammond 1750H, substituta direta da 125A1A (6600:8 ohm, 428 e 0,41 ohm, 21,4 H, 13,54 mH). e = a tensão de placa a placa
        n.resistor (a7, p7, 214.0);
        n.resistor (a8, p8, 214.0);
        n.winding (w7, { { a7, 1.0 }, { e, 0.5 } }, 1);
        n.winding (w8, { { a8, 1.0 }, { e, -0.5 } }, 1);
        n.inductor (e, -1, 21.4);
        n.capacitor (e, -1, 100.0e-12);                  // enrolamento: estimativa, a folha não traz
        n.inductor (e, e2, 13.54e-3);
        n.resistor (e2, e3, 0.41 * ratio * ratio);
        n.winding (wo, { { e3, 1.0 }, { out, ratio } });
        // Alto-falante: a impedância do Jensen C12K-2 medida pelo fabricante, a 0,43 dB
        constexpr double Rm = 174.7, Q = 10.75, w0 = juce::MathConstants<double>::twoPi * 75.33;
        n.resistor (out, s1, 7.145);
        n.inductor (s1, s2, 0.5291e-3);
        n.inductor (s2, s3, 1.113e-3);
        n.resistor (s2, s3, 9.243);
        n.resistor (s3, -1, Rm);
        n.inductor (s3, -1, Rm / (w0 * Q));
        n.capacitor (s3, -1, Q / (w0 * Rm));
        n.port (g5, k5); n.port (pa, k5);
        n.port (g6, k5); n.port (pb, k5);
        n.port (g7, -1); n.port (p7, -1);
        n.port (g8, -1); n.port (p8, -1);
        n.output (out);
        n.output (pa);
        n.output (pb);
        static_assert (numNodes == 28);
    }

    /** Partida do Newton: continua a reta das duas últimas amostras. */
    template <size_t P>
    void predict (std::array<double, P>& p, std::array<double, P>& before) noexcept
    {
        for (size_t i = 0; i < P; ++i)
        {
            const double next = 2.0 * p[i] - before[i];
            before[i] = p[i];
            p[i] = i % 2 == 0 ? tube::limitGrid (next, p[i]) : tube::limitPlate (next, p[i]);
        }
    }

    // Resolve as portas de uma rede e devolve as correntes; `x` e `o` saem prontos
    template <int P, int S, int U, int O, class Devices>
    std::array<double, (size_t) P> step (const tube::Matrices<P, S, U, O>& n, const std::array<double, (size_t) U>& u, std::array<double, (size_t) S>& x,
                                         std::array<double, (size_t) P>& p, std::array<double, (size_t) O>& o, Devices&& devices, int limit = tube::maxIterations) noexcept
    {
        std::array<double, (size_t) P> p0 {};
        tube::addProduct (p0, n.Pu, u);
        tube::addProduct (p0, n.Ps, x);
        const auto i = tube::solve<P> (p, p0, n.K, devices, limit);
        o = {};
        tube::addProduct (o, n.Ou, u);
        tube::addProduct (o, n.Os, x);
        tube::addProduct<-1> (o, n.Ok, i);
        std::array<double, (size_t) S> next {};
        tube::addProduct (next, n.Xu, u);
        tube::addProduct (next, n.Xs, x);
        tube::addProduct<-1> (next, n.Xk, i);
        x = next;
        return i;
    }

    template <size_t P>
    void triode (const tube::Triode& t, const tube::GridDiode& grid, size_t at, const std::array<double, P>& p, std::array<double, P>& i, tube::Slopes<(int) P>& d) noexcept
    {
        const auto o = t (p[at], p[at + 1], grid);
        i[at] = o.ig;      d.own[at] = o.gg;
        i[at + 1] = o.ip;  d.own[at + 1] = o.gp;  d.cross[at + 1] = o.gm;
    }

    auto preamp (const Tubes& t)      // um triodo e a grade do seguinte
    {
        return [&t] (const std::array<double, 3>& p, std::array<double, 3>& i, tube::Slopes<3>& d) noexcept
        {
            triode (t.ax7, t.grid, 0, p, i, d);
            i[2] = t.grid (p[2], d.own[2]);
        };
    }
    auto single (const Tubes& t)
    {
        return [&t] (const std::array<double, 2>& p, std::array<double, 2>& i, tube::Slopes<2>& d) noexcept { triode (t.ax7, t.grid, 0, p, i, d); };
    }
    /** Inversor e potência. A tela tem 470 ohm em série, sem capacitor: com a grade positiva a corrente dela puxa a própria tensão com ganho perto de 1, então ela é
        resolvida junto (com uma amostra de atraso, o laço oscilava). `vs` = as duas telas, partida e resultado; `is` = as correntes. */
    auto power (const Tubes& t, double vb, std::array<double, 2>& vs, std::array<double, 2>& is)
    {
        return [&t, vb, &vs, &is] (const std::array<double, 8>& p, std::array<double, 8>& i, tube::Slopes<8>& d) noexcept
        {
            triode (t.at7, t.grid, 0, p, i, d);
            triode (t.at7, t.grid, 2, p, i, d);
            for (size_t n = 0; n < 2; ++n)
            {
                const size_t g = 4 + 2 * n;
                i[g] = t.grid6 (p[g], d.own[g]);
                double dPlate, dScreen, slope = 0.0, ic = 0.0, h = 0.0;
                const double plate = t.plate6 (p[g + 1], dPlate), r = Rscreen * t.screen6 (p[g + 1], dScreen);
                for (int k = 0; k < 8; ++k)          // Vs = vb - r Ic (Vs / mu + Vg): crescente e convexa, o Newton não escapa; quase sempre uma volta basta
                {
                    ic = t.space6 (vs[n] / Tubes::mu6 + p[g], slope);
                    h = r * slope / Tubes::mu6;
                    const double e = (vs[n] - vb + r * ic) / (1.0 + h);
                    vs[n] -= e;
                    ic -= slope / Tubes::mu6 * e;
                    if (std::abs (e) < 1.0e-4) break;
                }
                const double byGrid = slope / (1.0 + h), byPlate = -byGrid / Tubes::mu6 * Rscreen * ic * dScreen;   // com a tela acompanhando
                const bool below = p[g + 1] < 0.0;
                i[g + 1] = ic * plate + (below ? clampG * p[g + 1] : 0.0);
                d.cross[g + 1] = byGrid * plate;
                d.own[g + 1] = ic * dPlate + byPlate * plate + (below ? clampG : 0.0);
                is[n] = ic * r / Rscreen;
            }
        };
    }

    // O repouso: corrente contínua, com os capacitores abertos. Não depende dos knobs (o tone e o Volume só veem o sinal) nem da taxa.
    struct Rest
    {
        DreamerChannel s;          // as tensões; os estados x* dependem da taxa e saem de v1 a v4
        std::array<double, 8> v1; std::array<double, 5> v2; std::array<double, 2> v3; std::array<double, 16> v4;   // Network::restValues
        double idleA, idleE;       // tensão equivalente dos triodos parados
        Dreamer::Bias bias;
    };

    Rest findRest()
    {
        const auto& t = tubes();
        Rest r {};
        N1 n1 (0.0); N2 n2 (0.0); N3 n3 (0.0); N4 n4 (0.0);
        build1 (n1, 0.5, 0.5, 0.5); build2 (n2); build3 (n3); build4 (n4);
        tube::Matrices<3, 8, 3, 2> m1; tube::Matrices<3, 5, 4, 3> m2; tube::Matrices<2, 2, 3, 3> m3; tube::Matrices<8, 16, 5, 3> m4;
        n1.compile (m1); n2.compile (m2); n3.compile (m3); n4.compile (m4);

        auto& s = r.s;
        s.va = 410.0; s.vb = 407.0; s.vc = 320.0; s.vd = 266.0;
        s.vs = { 406.0, 406.0 };
        s.ka = s.ke = 1.45;
        s.p1 = { -1.4, 172.0, -1.45 }; s.p2 = { -1.45, 175.0, -1.45 }; s.p3 = { -1.45, 175.0 };
        s.p4 = { -1.5, 103.0, -1.5, 96.0, biasVolts, 405.0, biasVolts, 405.0 };
        std::array<double, 2> o1 {}; std::array<double, 3> o2 {}, o3 {}, o4 {};
        std::array<double, 3> i1 {}, i2 {}; std::array<double, 2> i3 {}; std::array<double, 8> i4 {};
        std::array<double, 3> u1 {}, u3 {}; std::array<double, 4> u2 {}; std::array<double, 5> u4 {};
        const auto idle = [&] (double k, double vd)    // corrente do triodo parado com catodo em k: carga de 100 k
        {
            double vp = 170.0, i = 0.0;
            for (int n = 0; n < 60; ++n) { const auto o = t.ax7 (-k, vp - k, t.grid); i = o.ip; vp -= (vp - vd + 1.0e5 * i) / (1.0 + 1.0e5 * o.gp); }
            return k + i / boundary().idleG;
        };
        for (int n = 0; n < 4000; ++n)
        {
            std::array<double, 8> x1 {}; std::array<double, 5> x2 {}; std::array<double, 2> x3 {}; std::array<double, 16> x4 {};
            r.idleA = idle (s.ka, s.vd);
            r.idleE = idle (s.ke, s.vd);
            u1 = { 0.0, s.vd, s.ka };
            i1 = step (m1, u1, x1, s.p1, o1, preamp (t), 200);
            u2 = { 0.0, s.vd, s.ke, r.idleA };
            i2 = step (m2, u2, x2, s.p2, o2, preamp (t), 200);
            u3 = { 0.0, s.vd, r.idleE };
            i3 = step (m3, u3, x3, s.p3, o3, single (t), 200);
            u4 = { 0.0, s.va, s.vc, biasVolts, 0.0 };
            i4 = step (m4, u4, x4, s.p4, o4, power (t, s.vb, s.vs, s.is), 200);
            s.ka += 0.2 * (o2[2] - s.ka);
            s.ke += 0.2 * (o3[2] - s.ke);
            // A fonte em corrente contínua: cada nó pela corrente que sai dele
            const double iD = (2.0 * (s.vd - o1[1]) + 3.0 * (s.vd - o2[1]) + s.vd - o3[1]) / 1.0e5;   // seis triodos no pré; os três parados como os iguais a eles
            const double iC = iD + (s.vc - o4[1]) / 82.0e3 + (s.vc - o4[2]) / 100.0e3;
            const double iB = iC + s.is[0] + s.is[1] + idleB, iA = iB + i4[5] + i4[7];
            double g;
            const double charge = t.rectifier (peakSupply - s.va, g);
            s.va += 0.05 * (charge - iA) / g;
            s.iChoke = iB;
            s.vb += 0.05 * (s.va - chokeR * iB - s.vb);
            s.vc += 0.05 * (s.vb - Rdrop * iC - s.vc);
            s.vd += 0.05 * (s.vc - Rdrop * iD - s.vd);
        }
        s.q1 = s.p1; s.q2 = s.p2; s.q3 = s.p3; s.q4 = s.p4;
        r.v1 = n1.restValues (u1, i1); r.v2 = n2.restValues (u2, i2); r.v3 = n3.restValues (u3, i3); r.v4 = n4.restValues (u4, i4);
        r.bias = { s.va, s.vb, s.vc, s.vd, o1[1], o1[1] - s.p1[1], o2[1], s.ka, o3[1], s.ke, o4[1], o4[2], o4[1] - s.p4[1] };
        return r;
    }
    const Rest& theRest() { static const Rest r = findRest(); return r; }
}

Dreamer::Bias Dreamer::bias() { return theRest().bias; }

void Dreamer::prepareFilters()
{
    for (auto* v : { &volume, &treble, &bass })
    {
        v->reset (sampleRate, 0.05);
        v->setCurrentAndTargetValue (v->getTargetValue());
    }
    lastTone.fill (-1.0);
    setTone();
    N1 n1 (osRate); N2 n2 (osRate); N3 n3 (osRate); N4 n4 (osRate);
    build1 (n1, 0.5, 0.5, 0.5); build2 (n2); build3 (n3); build4 (n4);
    n2.compile (net2); n3.compile (net3); n4.compile (net4);
    const auto& r = theRest();
    rest = r.s;
    n1.charge (r.v1, rest.x1); n2.charge (r.v2, rest.x2); n3.charge (r.v3, rest.x3); n4.charge (r.v4, rest.x4);
}

void Dreamer::snap() noexcept
{
    for (auto* v : { &volume, &treble, &bass })
        v->setCurrentAndTargetValue (v->getTargetValue());
    setTone();
    state.fill (rest);
}

void Dreamer::updateFilters (int baseSamples) noexcept
{
    volume.skip (baseSamples);
    treble.skip (baseSamples);
    bass.skip (baseSamples);
    setTone();
}

void Dreamer::setTone() noexcept
{
    const std::array<double, 3> now { volume.getCurrentValue(), treble.getCurrentValue(), bass.getCurrentValue() };
    if (now == lastTone) return;
    lastTone = now;
    N1 n (osRate);
    build1 (n, now[0], now[1], now[2]);
    n.compile (net1);
}

double Dreamer::tickOs (Channel& s, double in) noexcept
{
    in = juce::jlimit (-100.0, 100.0, in);   // muito acima de qualquer sinal; amostras absurdas de um bloco com defeito não chegam ao circuito nem ao filtro do oversampling
    const auto& t = tubes();
    const auto& r = theRest();
    const auto& b = boundary();
#ifdef TIMBREX_TESTING
    if (std::exchange (poisonNext, false)) s.x4[0] = std::numeric_limits<double>::quiet_NaN();
#endif
    std::array<double, 2> o1; std::array<double, 3> o2, o3, o4;
    predict (s.p1, s.q1); predict (s.p2, s.q2); predict (s.p3, s.q3); predict (s.p4, s.q4);
    step (net1, { in, s.vd, s.ka }, s.x1, s.p1, o1, preamp (t));
    step (net2, { o1[0], s.vd, s.ke, r.idleA }, s.x2, s.p2, o2, preamp (t));
    step (net3, { o2[0], s.vd, r.idleE }, s.x3, s.p3, o3, single (t));
    const auto i4 = step (net4, { o3[0] * b.unload3, s.va, s.vc, biasVolts, b.idleGain * (s.ka - r.bias.ka) }, s.x4, s.p4, o4, power (t, s.vb, s.vs, s.is));
    s.ka = o2[2];
    s.ke = o3[2];

    // Fonte: anda devagar (dezenas de ms), então o passo explícito basta
    const double dt = 1.0 / osRate;
    const double iDrop1 = (s.vb - s.vc) / Rdrop, iDrop2 = (s.vc - s.vd) / Rdrop;
    double g;
    const double iD = (s.vd - o1[1]) / 1.0e5 + (s.vd - o2[1]) / 1.0e5 + (s.vd - o3[1]) / 1.0e5
                      + (3.0 * s.vd - r.bias.p1 - 2.0 * r.bias.p2) / 1.0e5;                    // os três parados: a placa quase não se mexe
    const double iC = (s.vc - o4[1]) / 82.0e3 + (s.vc - o4[2]) / 100.0e3;
    s.va += dt / Ca * (t.rectifier (peakSupply - s.va, g) - s.iChoke - i4[5] - i4[7]);
    s.iChoke += dt / chokeL * (s.va - s.vb - chokeR * s.iChoke);
    s.vb += dt / Cs * (s.iChoke - s.is[0] - s.is[1] - idleB - iDrop1);
    s.vc += dt / Cs * (iDrop1 - iC - iDrop2);
    s.vd += dt / Cs * (iDrop2 - iD);
#ifdef TIMBREX_TESTING
    probe = { o1[0], o2[0], o3[0], s.p4[4], o4[0] };
#endif
    return o4[0] / voltsPerUnit;
}

#ifdef TIMBREX_TESTING
void Dreamer::runCircuit (const double* in, double* out, int n, Node node, double* supply) noexcept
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
