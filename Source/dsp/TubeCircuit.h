#pragma once

#include <juce_core/juce_core.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

/** Peças comuns dos amps modelados do circuito (TBX-713): uma rede linear (resistores, capacitores, indutores, transformador) ligada às válvulas por poucas
    portas não lineares. É o método K / DK nodal (Yeh, Abel e Smith; Holters e Zoelzer): a rede vira matrizes fixas, e por amostra só se resolve um Newton do
    tamanho das portas. Capacitores e indutores em trapézio. Sem alocação. */
namespace tube
{
#ifdef TIMBREX_TESTING
    /** Só no build de teste, que roda o circuito numa thread só: iterações de cada Newton. */
    struct Iterations
    {
        long solves = 0, total = 0, exhausted = 0;
        int worst = 0;
        void add (int n, bool gaveUp) noexcept { ++solves; total += n; exhausted += gaveUp; worst = std::max (worst, n); }
        void reset() noexcept { *this = {}; }
    };
    inline Iterations iterations;
  #define TBX_TUBE_ITERATIONS(n, gaveUp) tube::iterations.add (n, gaveUp)
#else
  #define TBX_TUBE_ITERATIONS(n, gaveUp) ((void) 0)
#endif

    /** Função de uma variável em tabela, com Hermite cúbica: valor e derivada contínuos, sem exp nem pow na thread de áudio. Fora da faixa segue em reta. */
    template <int N>
    class Curve
    {
    public:
        template <class F>   // f (x) -> { valor, derivada }
        Curve (double from, double to, F&& f) : lo (from), step ((to - from) / (N - 1)), inv (1.0 / step)
        {
            for (int i = 0; i < N; ++i)
            {
                const auto [y, d] = f (from + step * i);
                at[(size_t) i] = { y, d * step };
            }
        }

        double operator() (double x, double& slope) const noexcept
        {
            const double u = (x - lo) * inv;
            if (! (u > 0.0))      { slope = at.front().d * inv; return at.front().y + at.front().d * std::min (u, 0.0); }   // NaN cai aqui e segue NaN
            if (u >= N - 1.0)     { slope = at.back().d * inv;  return at.back().y + at.back().d * (u - (N - 1.0)); }
            const auto i = (size_t) u;
            const double t = u - (double) i;
            const auto& a = at[i];
            const auto& b = at[i + 1];
            const double c = b.y - a.y, c3 = a.d + b.d - 2.0 * c, c2 = c - a.d - c3;
            slope = (a.d + t * (2.0 * c2 + 3.0 * t * c3)) * inv;
            return a.y + t * (a.d + t * (c2 + t * c3));
        }

    private:
        struct Knot { double y, d; };
        double lo, step, inv;
        std::array<Knot, (size_t) N> at {};
    };

    /** ln (1 + e^x) e a derivada, sem estouro. */
    inline std::pair<double, double> softplus (double x) noexcept
    {
        return x > 30.0 ? std::pair { x, 1.0 } : std::pair { std::log1p (std::exp (x)), 1.0 / (1.0 + std::exp (-x)) };
    }

    /** g (softplus (c x) / c)^e e a derivada: a lei de 3/2 com o corte suave (Dempwolf e Zoelzer, DAFx-11). */
    inline std::pair<double, double> smoothPower (double x, double g, double c, double e) noexcept
    {
        const auto [s, d] = softplus (c * x);
        const double b = std::max (s / c, 1.0e-60);
        return { g * std::pow (b, e), g * e * std::pow (b, e - 1.0) * d };
    }

    /** Triodo: Ip = G softplus (C (Vpk / mu + Vgk + v0))^g (1 - e^(-Vpk / 6)), com a corrente de grade à parte. A forma é a de Dempwolf e Zoelzer (DAFx-11) mais o joelho perto
        de 0 V; os parâmetros vêm das curvas da RCA (Tests/spice/amps.py). */
    struct Triode
    {
        Triode (double G, double C, double muIn, double e, double v0In)
            : invMu (1.0 / muIn), v0 (v0In), space (-12.0, 20.0, [=] (double x) { return smoothPower (x, G, C, e); }),
              knee (0.0, 128.0, [] (double v) { return std::pair { 1.0 - std::exp (-v / 6.0), std::exp (-v / 6.0) / 6.0 }; }) {}

        /** Correntes que entram na grade e na placa e as derivadas. */
        struct Out { double ig, gg, ip, gm, gp; };
        template <class Grid>
        Out operator() (double vgk, double vpk, const Grid& grid) const noexcept
        {
            Out o { 0.0, 0.0, 0.0, 0.0, 0.0 };
            o.ig = grid (vgk, o.gg);
            if (! (vpk > 0.0)) return o;
            double k, dn = 0.0;
            const double ik = space (vpk * invMu + vgk + v0, k), n = vpk < 128.0 ? knee (vpk, dn) : 1.0;
            o.ip = ik * n;
            o.gm = k * n;
            o.gp = o.gm * invMu + ik * dn;
            return o;
        }

        const double invMu, v0;
        const Curve<1025> space;
        const Curve<257> knee;
    };

    /** Corrente de grade: Gg softplus (Cg Vgk)^x. */
    struct GridDiode
    {
        GridDiode (double G, double C, double e) : curve (-3.0, 29.0, [=] (double x) { return smoothPower (x, G, C, e); }) {}
        double operator() (double v, double& g) const noexcept { return curve (v, g); }
        const Curve<2049> curve;
    };

    /** Pentodo: Ic = f (Vg2 / mu + Vgk + Vp / muA), a mesma lei do triodo; placa Ic plateShare (Vp); tela Ic screenShare (Vp). `G` já conta as válvulas em paralelo.
        `invMuA` = quanto a placa ainda manda na corrente (0 = nada, só o que estiver em plateShare). */
    struct Pentode
    {
        template <class Plate, class Screen>   // f (v) -> { valor, derivada }, para v >= 0
        Pentode (double G, double C, double muIn, double e, double invMuAIn, Plate&& plateShare, Screen&& screenShare)
            : mu (muIn), invMuA (invMuAIn), space (-64.0, 96.0, [=] (double x) { return smoothPower (x, G, C, e); }),
              plate (-256.0, 1024.0, [&] (double v) { return v < 0.0 ? std::pair { 0.0, 0.0 } : plateShare (v); }),   // placa negativa: ver `clampG`
              screen (-256.0, 1024.0, screenShare) {}

        // Placa abaixo de zero: a válvula não puxa mais, e só o contragolpe do transformador chega lá. Vira uma condutância fixa, sem depender da grade: além de não ser físico,
        // deixar a grade mandar ali punha o Newton em ciclo entre +250 e -300 V.
        static constexpr double clampG = 10.0e-3;
        const double mu, invMuA;
        const Curve<641> space;   // até 96 V: a 6L6GC com 440 V na tela chega a 80
        const Curve<2561> plate, screen;
    };

    /** Matrizes de uma rede de P portas, S capacitores e indutores, U entradas e O saídas:
          portas  p = Pu u + Ps x - K i (p)      estados  x' = Xu u + Xs x - Xk i      saídas  o = Ou u + Os x - Ok i
        Guardadas por coluna, m[coluna][linha]: o produto vira soma de colunas, que o compilador vetoriza sem mudar o arredondamento. */
    template <int R, int C>
    using Mat = std::array<std::array<double, (size_t) R>, (size_t) C>;

    template <int P, int S, int U, int O>
    struct Matrices
    {
        Mat<P, U> Pu {}; Mat<P, S> Ps {}; Mat<P, P> K {};
        Mat<S, U> Xu {}; Mat<S, S> Xs {}; Mat<S, P> Xk {};
        Mat<O, U> Ou {}; Mat<O, S> Os {}; Mat<O, P> Ok {};
    };

    /** y += Sign m x, quatro linhas por vez: as somas ficam nos registradores, e o compilador junta as linhas em SIMD. */
    template <int Sign = 1, size_t R, size_t C>
    inline void addProduct (std::array<double, R>& y, const std::array<std::array<double, R>, C>& m, const std::array<double, C>& x) noexcept
    {
        size_t r = 0;
        for (; r + 4 <= R; r += 4)
        {
            double a = 0.0, b = 0.0, c = 0.0, d = 0.0;
            for (size_t k = 0; k < C; ++k)
            {
                const double* col = m[k].data() + r;
                const double v = x[k];
                a += col[0] * v;  b += col[1] * v;  c += col[2] * v;  d += col[3] * v;
            }
            y[r] += Sign * a;  y[r + 1] += Sign * b;  y[r + 2] += Sign * c;  y[r + 3] += Sign * d;
        }
        for (; r < R; ++r)
        {
            double a = 0.0;
            for (size_t k = 0; k < C; ++k) a += m[k][r] * x[k];
            y[r] += Sign * a;
        }
    }

    /** Monta a rede pelos componentes e a compila. N = nós mais as linhas extras do transformador. Nó -1 = terra. Sem alocação: pode rodar com o knob em rampa. */
    template <int N, int P, int S, int U, int O>
    class Network
    {
    public:
        explicit Network (double sampleRate) : twoFs (2.0 * sampleRate) {}   // 0 = corrente contínua: capacitores abertos, indutores em curto

        void conductance (int a, int b, double g) noexcept
        {
            if (a >= 0) nodal[(size_t) a][(size_t) a] += g;
            if (b >= 0) nodal[(size_t) b][(size_t) b] += g;
            if (a >= 0 && b >= 0) { nodal[(size_t) a][(size_t) b] -= g; nodal[(size_t) b][(size_t) a] -= g; }
        }
        void resistor (int a, int b, double r) noexcept    { conductance (a, b, 1.0 / r); }
        void capacitor (int a, int b, double c) noexcept   { reactive (a, b, twoFs > 0.0 ? twoFs * c : 1.0e-21, -1.0); }
        void inductor (int a, int b, double l) noexcept    { reactive (a, b, twoFs > 0.0 ? 1.0 / (twoFs * l) : 1.0e3, 1.0); }
        /** Entrada `u` (V) ligada ao nó por uma condutância; sem ela, fonte ideal (1 ohm: os nós acionados assim não têm outra carga). */
        void source (int a, int u, double g = 1.0) noexcept { nodal[(size_t) a][(size_t) a] += g; drive[(size_t) a][(size_t) u] += g; }
        /** Relação ideal soma (k_n v_n) = `u`, com a corrente do ramo repartida na mesma proporção (enrolamentos no mesmo núcleo). `row` = linha extra. */
        void winding (int row, std::initializer_list<std::pair<int, double>> terms, int u = -1) noexcept
        {
            for (const auto& [n, k] : terms) { nodal[(size_t) row][(size_t) n] += k; nodal[(size_t) n][(size_t) row] += k; }
            if (u >= 0) drive[(size_t) row][(size_t) u] += 1.0;
        }
        /** Porta não linear: a corrente i entra em `a` e sai em `k`. */
        void port (int a, int k) noexcept   { jassert (ports < P); portAt[(size_t) ports++] = { a, k }; }
        void output (int a) noexcept        { jassert (outs < O); outAt[(size_t) outs++] = a; }

        void compile (Matrices<P, S, U, O>& r) noexcept
        {
            jassert (ports == P && outs == O && states == S);
            invert();
            // Tensão entre dois nós em função das entradas, dos estados (fontes de corrente x em cada capacitor ou indutor) e das correntes das portas
            const auto pick = [this] (int a, int k, int row) { return (a >= 0 ? inv[(size_t) a][(size_t) row] : 0.0) - (k >= 0 ? inv[(size_t) k][(size_t) row] : 0.0); };
            const auto fill = [&] (int row, int a, int k, auto& du, auto& ds, auto& dp)
            {
                const auto at = (size_t) row;
                for (int u = 0; u < U; ++u)
                {
                    double s = 0.0;
                    for (int n = 0; n < N; ++n) s += pick (a, k, n) * drive[(size_t) n][(size_t) u];
                    du[(size_t) u][at] = s;
                }
                for (int j = 0; j < S; ++j)
                {
                    const auto& e = stateAt[(size_t) j];
                    ds[(size_t) j][at] = -e.sign * ((e.a >= 0 ? pick (a, k, e.a) : 0.0) - (e.b >= 0 ? pick (a, k, e.b) : 0.0));
                }
                for (int j = 0; j < P; ++j)
                {
                    const auto [pa, pk] = portAt[(size_t) j];
                    dp[(size_t) j][at] = (pa >= 0 ? pick (a, k, pa) : 0.0) - (pk >= 0 ? pick (a, k, pk) : 0.0);
                }
            };
            for (int j = 0; j < P; ++j) fill (j, portAt[(size_t) j].first, portAt[(size_t) j].second, r.Pu, r.Ps, r.K);
            for (int j = 0; j < O; ++j) fill (j, outAt[(size_t) j], -1, r.Ou, r.Os, r.Ok);
            for (int j = 0; j < S; ++j)
            {   // trapézio: i = g v + sinal x, e x' = 2 g v + sinal x
                const auto& e = stateAt[(size_t) j];
                fill (j, e.a, e.b, r.Xu, r.Xs, r.Xk);
                const auto scale = [&] (auto& matrix) { for (auto& column : matrix) column[(size_t) j] *= 2.0 * e.g; };
                scale (r.Xu);
                scale (r.Xs);
                scale (r.Xk);
                r.Xs[(size_t) j][(size_t) j] += e.sign;
            }
        }

        /** Só com a rede em corrente contínua: a tensão em cada capacitor e a corrente em cada indutor. */
        std::array<double, (size_t) S> restValues (const std::array<double, (size_t) U>& u, const std::array<double, (size_t) P>& i) const noexcept
        {
            std::array<double, (size_t) N> rhs {}, v {};
            for (size_t n = 0; n < (size_t) N; ++n)
                for (size_t k = 0; k < (size_t) U; ++k) rhs[n] += drive[n][k] * u[k];
            for (size_t j = 0; j < (size_t) P; ++j)
            {
                if (portAt[j].first >= 0)  rhs[(size_t) portAt[j].first]  -= i[j];
                if (portAt[j].second >= 0) rhs[(size_t) portAt[j].second] += i[j];
            }
            for (size_t r = 0; r < (size_t) N; ++r)
                for (size_t c = 0; c < (size_t) N; ++c) v[r] += inv[r][c] * rhs[c];
            std::array<double, (size_t) S> out {};
            for (size_t j = 0; j < (size_t) S; ++j)
            {
                out[j] = (stateAt[j].a >= 0 ? v[(size_t) stateAt[j].a] : 0.0) - (stateAt[j].b >= 0 ? v[(size_t) stateAt[j].b] : 0.0);
                if (stateAt[j].sign > 0.0) out[j] *= stateAt[j].g;
            }
            return out;
        }

        /** O estado de repouso nesta taxa, a partir de `restValues`: no capacitor a corrente é zero (x = g v); no indutor, a tensão (x = i). */
        void charge (const std::array<double, (size_t) S>& rest, std::array<double, (size_t) S>& x) const noexcept
        {
            for (size_t j = 0; j < (size_t) S; ++j) x[j] = rest[j] * (stateAt[j].sign < 0.0 ? stateAt[j].g : 1.0);
        }

    private:
        struct State { int a, b; double g, sign; };   // sign: -1 capacitor, +1 indutor

        void reactive (int a, int k, double g, double sign) noexcept
        {
            jassert (states < S);
            conductance (a, k, g);
            stateAt[(size_t) states++] = { a, k, g, sign };
        }

        void invert() noexcept   // Gauss-Jordan com pivô parcial
        {
            auto a = nodal;
            for (size_t r = 0; r < (size_t) N; ++r) { inv[r].fill (0.0); inv[r][r] = 1.0; }
            for (size_t c = 0; c < (size_t) N; ++c)
            {
                size_t piv = c;
                for (size_t r = c + 1; r < (size_t) N; ++r)
                    if (std::abs (a[r][c]) > std::abs (a[piv][c])) piv = r;
                std::swap (a[c], a[piv]);
                std::swap (inv[c], inv[piv]);
                const double f = 1.0 / a[c][c];
                for (auto& v : a[c]) v *= f;
                for (auto& v : inv[c]) v *= f;
                for (size_t r = 0; r < (size_t) N; ++r)
                    if (const double k = a[r][c]; r != c && k != 0.0)
                        for (size_t j = 0; j < (size_t) N; ++j) { a[r][j] -= k * a[c][j]; inv[r][j] -= k * inv[c][j]; }
            }
        }

        double twoFs;
        std::array<std::array<double, (size_t) N>, (size_t) N> nodal {}, inv {};
        std::array<std::array<double, (size_t) U>, (size_t) N> drive {};
        std::array<State, (size_t) S> stateAt {};
        std::array<std::pair<int, int>, (size_t) P> portAt {};
        std::array<int, (size_t) O> outAt {};
        int states = 0, ports = 0, outs = 0;
    };

    /** Um knob dentro de uma rede grande: ela é compilada uma vez com o knob como última porta, e aqui a porta é fechada com a condutância `g` (atualização de posto 1).
        Custa uns mil produtos, contra dezenas de milhares de compilar a rede de novo a cada amostra da rampa. */
    template <int P, int S, int U, int O>
    inline void closePort (const Matrices<P + 1, S, U, O>& a, double g, Matrices<P, S, U, O>& r) noexcept
    {
        constexpr auto q = (size_t) P;
        const double h = g / (1.0 + g * a.K[q][q]);          // corrente da porta por volt que ela teria aberta
        const auto close = [h] (const auto& m, const auto& seen, const auto& push, auto& out)
        {
            for (size_t c = 0; c < out.size(); ++c)
                for (size_t n = 0; n < out[c].size(); ++n) out[c][n] = m[c][n] - push[n] * h * seen[c][q];
        };
        close (a.Pu, a.Pu, a.K[q], r.Pu);    close (a.Ps, a.Ps, a.K[q], r.Ps);    close (a.K, a.K, a.K[q], r.K);
        close (a.Xu, a.Pu, a.Xk[q], r.Xu);   close (a.Xs, a.Ps, a.Xk[q], r.Xs);   close (a.Xk, a.K, a.Xk[q], r.Xk);
        close (a.Ou, a.Pu, a.Ok[q], r.Ou);   close (a.Os, a.Ps, a.Ok[q], r.Os);   close (a.Ok, a.K, a.Ok[q], r.Ok);
    }

    /** Derivadas das correntes pelas tensões das portas, que vêm aos pares (grade, placa): di[2k] só depende de p[2k]; di[2k+1], das duas. Uma porta ímpar no fim é só uma grade. */
    template <int P>
    struct Slopes { std::array<double, (size_t) P> own {}, cross {}; };   // cross[2k+1] = d i[2k+1] / d p[2k]

    // Um passo da eliminação e um da volta, com os limites dos laços em tempo de compilação: o compilador desenrola tudo (3x mais rápido que com limites variáveis)
    template <size_t C, size_t N>
    inline void eliminateColumn (std::array<std::array<double, N>, N>& J, std::array<double, N>& f) noexcept
    {
        const double inv = 1.0 / J[C][C];
        std::array<double, N> k;
        for (size_t r = C + 1; r < N; ++r) k[r] = J[C][r] * inv;
        for (size_t j = C + 1; j < N; ++j)
        {
            const double v = J[j][C];
            for (size_t r = C + 1; r < N; ++r) J[j][r] -= k[r] * v;
        }
        const double v = f[C];
        for (size_t r = C + 1; r < N; ++r) f[r] -= k[r] * v;
        J[C][C] = inv;
    }
    template <size_t C, size_t N>
    inline void substituteColumn (const std::array<std::array<double, N>, N>& J, std::array<double, N>& f) noexcept
    {
        const double v = f[C] *= J[C][C];
        for (size_t r = 0; r < C; ++r) f[r] -= J[C][r] * v;
    }
    /** Resolve J x = f (J por coluna); x sai em f. */
    template <size_t N, size_t... C>
    inline void eliminate (std::array<std::array<double, N>, N>& J, std::array<double, N>& f, std::index_sequence<C...>) noexcept
    {
        (eliminateColumn<C> (J, f), ...);
        (substituteColumn<N - 1 - C> (J, f), ...);
    }

    inline constexpr int maxIterations = 48;

    /** A grade que começa a conduzir anda no máximo 1 V por volta: cortada, a reta tangente a mandaria dezenas de volts acima (o limite de junção do SPICE). */
    inline double limitGrid (double next, double from) noexcept { return std::min (next, std::max (from, 0.0) + 1.0); }
    /** A placa que cai para o joelho perto de zero chega nele aos poucos: na parte plana da curva a reta tangente passaria centenas de volts abaixo. */
    inline double limitPlate (double next, double from) noexcept { return from > 20.0 ? std::max (next, 0.2 * from) : next; }
    inline constexpr double tolerance = 3.0e-3;   // V; o erro que sobra é do tamanho do passo ao quadrado

    /** Acha p em p + K i (p) = p0, partindo de `p`. `devices (p, i, slopes)` dá as correntes. Devolve i na raiz. Newton puro; se não fechou em 20 voltas é porque pula de um
        lado para o outro de um joelho (a potência cortando), e daí em diante o passo encolhe. As portas pares são grades. */
    template <int P, class Devices>
    std::array<double, (size_t) P> solve (std::array<double, (size_t) P>& p, const std::array<double, (size_t) P>& p0, const Mat<P, P>& K, Devices&& devices, int limit = maxIterations) noexcept
    {
        constexpr auto n = (size_t) P;
        std::array<double, n> i, f;
        Slopes<P> d;
        double largest = 0.0, scale = 1.0;
        int it = 0;
        do
        {
            devices (p, i, d);
            for (size_t r = 0; r < n; ++r) f[r] = p[r] - p0[r];
            addProduct (f, K, i);
            Mat<P, P> J;                                     // por coluna
            for (size_t c = 0; c < n; c += 2)
            {
                const bool pair = c + 1 < n;
                for (size_t r = 0; r < n; ++r) J[c][r] = K[c][r] * d.own[c];
                if (pair)
                    for (size_t r = 0; r < n; ++r)
                    {
                        J[c][r] += K[c + 1][r] * d.cross[c + 1];
                        J[c + 1][r] = K[c + 1][r] * d.own[c + 1];
                    }
            }
            for (size_t c = 0; c < n; ++c) J[c][c] += 1.0;
            // Eliminação sem pivô: K é a matriz de resistências de uma rede passiva e as condutâncias são positivas, então os pivôs ficam positivos (medido: 0,98 ou mais com até 30 V na entrada)
            eliminate (J, f, std::make_index_sequence<n>());
            if (++it >= 20 && it % 8 == 4) scale *= 0.5;
            largest = 0.0;
            for (size_t r = 0; r < n; ++r)
            {
                largest = std::max (largest, std::abs (f[r]));
                const double next = p[r] - scale * f[r];
                p[r] = r % 2 == 0 ? limitGrid (next, p[r]) : limitPlate (next, p[r]);
            }
        }
        while (it < limit && largest > tolerance);
        TBX_TUBE_ITERATIONS (it, largest > tolerance);
        if (largest <= tolerance)   // as correntes no último passo saem da reta tangente: o erro é do tamanho do passo ao quadrado
            for (size_t c = 0; c < n; ++c)
                i[c] -= d.own[c] * f[c] + (c % 2 == 1 ? d.cross[c] * f[c - 1] : 0.0);
        return i;
    }

    /** Partida do Newton: continua a reta das duas últimas amostras. */
    template <size_t P>
    inline void predict (std::array<double, P>& p, std::array<double, P>& before) noexcept
    {
        for (size_t i = 0; i < P; ++i)
        {
            const double next = 2.0 * p[i] - before[i];
            before[i] = p[i];
            p[i] = i % 2 == 0 ? limitGrid (next, p[i]) : limitPlate (next, p[i]);
        }
    }

    // Resolve as portas de uma rede e devolve as correntes; `x` e `o` saem prontos
    template <int P, int S, int U, int O, class Devices>
    std::array<double, (size_t) P> step (const Matrices<P, S, U, O>& n, const std::array<double, (size_t) U>& u, std::array<double, (size_t) S>& x,
                                         std::array<double, (size_t) P>& p, std::array<double, (size_t) O>& o, Devices&& devices, int limit = maxIterations) noexcept
    {
        std::array<double, (size_t) P> p0 {};
        addProduct (p0, n.Pu, u);
        addProduct (p0, n.Ps, x);
        const auto i = solve<P> (p, p0, n.K, devices, limit);
        o = {};
        addProduct (o, n.Ou, u);
        addProduct (o, n.Os, x);
        addProduct<-1> (o, n.Ok, i);
        std::array<double, (size_t) S> next {};
        addProduct (next, n.Xu, u);
        addProduct (next, n.Xs, x);
        addProduct<-1> (next, n.Xk, i);
        x = next;
        return i;
    }

    template <size_t P>
    inline void triode (const Triode& t, const GridDiode& grid, size_t at, const std::array<double, P>& p, std::array<double, P>& i, Slopes<(int) P>& d) noexcept
    {
        const auto o = t (p[at], p[at + 1], grid);
        i[at] = o.ig;      d.own[at] = o.gg;
        i[at + 1] = o.ip;  d.own[at + 1] = o.gp;  d.cross[at + 1] = o.gm;
    }

    /** Um pentodo nas portas `at` (grade) e `at + 1` (placa). A tela tem o resistor `r` em série, sem capacitor: com a grade positiva a corrente dela puxa a própria tensão com
        ganho perto de 1, então ela é resolvida junto (com uma amostra de atraso, o laço oscilava). `vb` = a fonte da tela e `vs` = a tela, medidas do catodo. */
    template <size_t P>
    inline void pentode (const Pentode& t, const GridDiode& grid, size_t at, double vb, double r, double& vs, double& is,
                         const std::array<double, P>& p, std::array<double, P>& i, Slopes<(int) P>& d) noexcept
    {
        i[at] = grid (p[at], d.own[at]);
        const bool below = p[at + 1] < 0.0;
        const double invMuA = below ? 0.0 : t.invMuA, drive = p[at] + p[at + 1] * invMuA;
        double dPlate, dScreen, slope = 0.0, ic = 0.0, h = 0.0;
        const double plate = t.plate (p[at + 1], dPlate), rs = r * t.screen (p[at + 1], dScreen);
        for (int k = 0; k < 8; ++k)          // Vs = vb - r Ic (Vs / mu + ...): crescente e convexa, o Newton não escapa; quase sempre uma volta basta
        {
            ic = t.space (vs / t.mu + drive, slope);
            h = rs * slope / t.mu;
            const double e = (vs - vb + rs * ic) / (1.0 + h);
            vs -= e;
            ic -= slope / t.mu * e;
            if (std::abs (e) < 1.0e-4) break;
        }
        const double byGrid = slope / (1.0 + h), byPlate = byGrid * (invMuA - r * ic * dScreen / t.mu);   // com a tela acompanhando
        i[at + 1] = ic * plate + (below ? Pentode::clampG * p[at + 1] : 0.0);
        d.cross[at + 1] = byGrid * plate;
        d.own[at + 1] = ic * dPlate + byPlate * plate + (below ? Pentode::clampG : 0.0);
        is = ic * rs / r;
    }
}
