#pragma once

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstring>
#include <memory>
#include <type_traits>

/** Peças comuns dos pedais modelados do circuito (BB Drive, Centauro, ODC, Rato, Yellow Distortion, Cruncher e Big Fuzz; TBX-712, TBX-717, TBX-716, TBX-718 e TBX-719).
    O Green Drive (TBX-712, primeira rodada) tem o laço próprio e não usa isto. */
namespace analog
{
    constexpr int maxOrder = 6;

    /** Só no build de teste (TIMBREX_TESTING, nos alvos de teste do CMakeLists.txt): quantas vezes cada Newton esgotou as iterações (`count`), quantas
        delas com o último passo ainda acima de 1e-6 (`bad`: não era só a tolerância apertada de 1e-12, a estimativa não chegou na raiz) e o maior
        último passo (|erro| da última iteração, na unidade do solver). No build de produção a macro some e nada é escrito na thread de áudio. */
#ifdef TIMBREX_TESTING
    struct Exhausted
    {
        struct Counter
        {
            std::atomic<long> count { 0 }, bad { 0 };
            std::atomic<double> worstStep { 0.0 };
            void add (double step) noexcept
            {
                count.fetch_add (1, std::memory_order_relaxed);
                if (! (step <= 1.0e-6)) bad.fetch_add (1, std::memory_order_relaxed);
                for (double w = worstStep.load(); ! (step <= w) && ! worstStep.compare_exchange_weak (w, step);) {}
            }
            void reset() noexcept { count = bad = 0; worstStep = 0.0; }
        };
        Counter opAmp, diodeNode, diodeChain, booster, fuzz;
        std::atomic<int> nodeMaxIterations { 0 };   // maior número de iterações que `solveDiodeNode` usou (`diodeNodeIterations` = esgotou)
        std::atomic<int> fuzzMaxIterations { 0 };   // o mesmo para o Newton do circuito inteiro do Big Fuzz
        std::atomic<long> fuzzIterations { 0 }, fuzzSamples { 0 };   // iterações e amostras do Big Fuzz (a média por amostra)
        static void noteMax (std::atomic<int>& m, int n) noexcept { for (int w = m.load(); n > w && ! m.compare_exchange_weak (w, n);) {} }
        void noteNodeIterations (int n) noexcept { noteMax (nodeMaxIterations, n); }
        void noteFuzzIterations (int n) noexcept
        {
            noteMax (fuzzMaxIterations, n);
            fuzzIterations.fetch_add (n, std::memory_order_relaxed);
            fuzzSamples.fetch_add (1, std::memory_order_relaxed);
        }
        void reset() noexcept { opAmp.reset(); diodeNode.reset(); diodeChain.reset(); booster.reset(); fuzz.reset(); nodeMaxIterations = fuzzMaxIterations = 0; fuzzIterations = fuzzSamples = 0; }
    };
    inline Exhausted exhausted;
  #define TBX_EXHAUSTED(counter, step) analog::exhausted.counter.add (std::abs (step))
  #define TBX_NODE_ITERATIONS(n) analog::exhausted.noteNodeIterations (n)
  #define TBX_FUZZ_ITERATIONS(n) analog::exhausted.noteFuzzIterations (n)
#else
  #define TBX_EXHAUSTED(counter, step) ((void) 0)
  #define TBX_NODE_ITERATIONS(n) ((void) 0)
  #define TBX_FUZZ_ITERATIONS(n) ((void) 0)
#endif

    /** Polinômio em s, c[k] multiplica s^k. */
    struct Poly
    {
        std::array<double, maxOrder + 1> c {};
        Poly (double c0 = 0.0, double c1 = 0.0) { c[0] = c0; c[1] = c1; }
    };

    inline Poly operator+ (Poly a, const Poly& b) { for (size_t k = 0; k < a.c.size(); ++k) a.c[k] += b.c[k]; return a; }
    inline Poly operator* (double k, Poly a)      { for (auto& v : a.c) v *= k; return a; }
    inline Poly operator* (const Poly& a, const Poly& b)
    {
        Poly r;
        for (size_t i = 0; i < a.c.size(); ++i)
            for (size_t j = 0; j < b.c.size(); ++j)
            {
                const double p = a.c[i] * b.c[j];
                if (i + j <= (size_t) maxOrder) r.c[i + j] += p;
                else jassert (p == 0.0);   // grau acima do suportado
            }
        return r;
    }

    /** 1 + s tau: um polo (ou zero) de constante de tempo tau. */
    inline Poly pole (double tau) { return { 1.0, tau }; }

    /** H(s) = n(s) / d(s). */
    struct Tf { Poly n, d; };
    inline Tf operator* (const Tf& a, const Tf& b) { return { a.n * b.n, a.d * b.d }; }

    /** H(s) discretizada pela bilinear (s = K (z-1)/(z+1), K = 2 fs) e rodada em forma direta I, em double.
        Os estados ficam fora (cada canal tem os seus), os coeficientes são compartilhados.
        Forma direta I (estados = entradas e saídas passadas): os coeficientes mudam a cada amostra com o knob em rampa e, na forma direta II
        transposta, o estado depende dos coeficientes antigos e vira transitório (mesmo problema e mesma troca do AmpEq, TBX-417). */
    template <int N>
    struct Iir
    {
        static_assert (N >= 1 && N <= maxOrder);
        struct State { std::array<double, (size_t) N> x {}, y {}; };   // x[0], y[0] = a amostra anterior

        std::array<double, N + 1> b { 1.0 }, a {};   // a[0] = 1 (normalizado)

        void set (const Tf& h, double K) noexcept
        {
            std::array<double, N + 1> bb {}, aa {};
            double kPow = 1.0;
            for (int k = 0; k <= maxOrder; ++k, kPow *= K)
            {
                if (k > N) { jassert (h.n.c[(size_t) k] == 0.0 && h.d.c[(size_t) k] == 0.0); continue; }
                // p(w) = (1 - w)^k (1 + w)^(N-k), w = 1/z
                std::array<double, N + 1> p {};
                p[0] = 1.0;
                int deg = 0;
                for (int i = 0; i < N; ++i, ++deg)
                    for (int j = deg + 1; j >= 1; --j)
                        p[(size_t) j] += (i < k ? -1.0 : 1.0) * p[(size_t) j - 1];
                for (size_t j = 0; j <= (size_t) N; ++j)
                {
                    bb[j] += h.n.c[(size_t) k] * kPow * p[j];
                    aa[j] += h.d.c[(size_t) k] * kPow * p[j];
                }
            }
            const double inv = 1.0 / aa[0];
            for (size_t j = 0; j <= (size_t) N; ++j) { b[j] = bb[j] * inv; a[j] = aa[j] * inv; }
        }

        double process (double x, State& s) const noexcept
        {
            double y = b[0] * x;
            for (size_t i = 0; i < (size_t) N; ++i)
                y += b[i + 1] * s.x[i] - a[i + 1] * s.y[i];
            for (size_t i = (size_t) N - 1; i > 0; --i) { s.x[i] = s.x[i - 1]; s.y[i] = s.y[i - 1]; }
            s.x[0] = x;
            s.y[0] = y;
            return y;
        }

        /** O que o filtro soma à entrada atual (y = b[0] x + history): para quem precisa da saída antes de saber a entrada (laço com
            não linearidade). Depois de achar x e y, `push` guarda o par. */
        double history (const State& s) const noexcept
        {
            double y = 0.0;
            for (size_t i = 0; i < (size_t) N; ++i)
                y += b[i + 1] * s.x[i] - a[i + 1] * s.y[i];
            return y;
        }

        static void push (double x, double y, State& s) noexcept
        {
            for (size_t i = (size_t) N - 1; i > 0; --i) { s.x[i] = s.x[i - 1]; s.y[i] = s.y[i - 1]; }
            s.x[0] = x;
            s.y[0] = y;
        }
    };

    /** Sistema linear complexo (Gauss com pivô), para as fórmulas de pequeno sinal (Yellow Distortion e Big Fuzz). Fora da thread de áudio. */
    template <int N>
    std::array<std::complex<double>, N> solveComplex (std::array<std::array<std::complex<double>, N>, N> a, std::array<std::complex<double>, N> b)
    {
        using C = std::complex<double>;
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

    // Pot A (logarítmico): 10% da resistência no meio do curso (a mesma lei do Green Drive)
    inline double audioTaper (double x) { return (std::pow (81.0, juce::jlimit (0.0, 1.0, x)) - 1.0) / 80.0; }

    /** Diodo (ou par antiparalelo) de Shockley, i = Is (e^(v/nVt) - e^(-v/nVt)), sem a resistência série. `vMax` = o v que o Newton
        não passa (acima dele o diodo já passa dezenas de mA). Cada pedal escolhe o tipo (1N4148, LED vermelho e BAT41 abaixo). */
    struct Diode { double Is, nVt, vMax; };

    /** 1N914 / 1N4148: Is = 2,52 nA e n = 1,752 (modelo SPICE usual, o mesmo do Green Drive e do BB Drive). */
    inline constexpr Diode silicon1N4148 { 2.52e-9, 1.752 * 0.02585, 1.5 };

    /** BAT41 (Schottky, Vishay): VF = 0,40 V típico (0,45 V máximo) a 1 mA, 1,0 V máximo a 200 mA (datasheet, www.vishay.com/docs/85659/bat41.pdf).
        Is e n não estão na folha: CALIBRAÇÃO, n = 1,05 (Schottky típico) e Is = 0,4 nA, que dão 0,400 V a 1 mA e 0,44 V a 5 mA (a corrente de pico do Cruncher).
        Sem a resistência série (alguns ohms; só pesa acima de dezenas de mA). */
    inline constexpr Diode schottkyBAT41 { 4.0e-10, 1.05 * 0.02585, 1.5 };

    /** LED vermelho de 5 mm (o do Cruncher, "Red Diffused" no esquema do Turnabout): CALIBRAÇÃO, sem datasheet do componente. Faixa de VF do vermelho: 1,63 a 2,03 V
        a 20 mA (tabela de cores, en.wikipedia.org/wiki/Light-emitting_diode). n = 2 e Is = 5,2 aA dão 1,70 V a 1 mA, 1,77 V a 4 mA e 1,82 V a 10 mA, o que um LED
        vermelho comum faz. `vMax` = 2,5 V: a ~2,3 mA de pico (2,85 V do trilho do op-amp sobre 470 ohm, menos o LED) o LED fica em ~1,74 V. */
    inline constexpr Diode redLed { 5.2e-18, 2.0 * 0.02585, 2.5 };

    /** Germânio (1N34A): calibração. O ElectroSmash dá VF = 0,35 V; Is = 300 nA e n = 1,3 dão 0,27 V a 1 mA e 0,34 V a 10 mA. */
    inline constexpr Diode germanium1N34A { 300.0e-9, 1.3 * 0.02585, 1.5 };

    /** Limite de iterações do Newton do nó de diodos. Era 24; o Cruncher (LED, virada de trilho a trilho) usa até 21, então subiu para 32 (ver o teste de convergência do Cruncher). */
    inline constexpr int diodeNodeIterations = 32;

    /** Nó com diodos antiparalelos ao terra (o clipe do Centauro e do Rato), com o trapézio dos capacitores já em forma de Norton:
          ramo de entrada  i1 = (vin - v - h1) g1   (R em série com C: g1 = 1 / (R + T/2C), h1 = vC + T/2C iC)
          ramo de carga    i2 = (v - h2) g2
          diodos           id (v)
        Acha v em i1 = i2 + id por Newton, partindo de `v`: no máximo `diodeNodeIterations` (32) iterações, passo limitado a 0,3 V e v preso em +-vMax.
        Sem alocação; se não convergir, devolve a melhor estimativa (sempre finita para entrada finita). */
    inline double solveDiodeNode (double vin, double h1, double g1, double h2, double g2, const Diode& d, double v) noexcept
    {
        double dv = 0.0;
        for (int n = 0; n < diodeNodeIterations; ++n)
        {
            const double e = std::exp (v / d.nVt), en = 1.0 / e;
            const double f = (vin - v - h1) * g1 - (v - h2) * g2 - d.Is * (e - en);
            const double df = -g1 - g2 - d.Is / d.nVt * (e + en);
            dv = juce::jlimit (-0.3, 0.3, f / df);
            v = juce::jlimit (-d.vMax, d.vMax, v - dv);
            if (std::abs (dv) < 1.0e-12)
            {
                TBX_NODE_ITERATIONS (n + 1);
                return v;
            }
        }
        TBX_NODE_ITERATIONS (diodeNodeIterations);
        TBX_EXHAUSTED (diodeNode, dv);
        return v;
    }

    /** Nó de diodos em série (n pares antiparalelos de Shockley mais um resistor, do nó ao terra), com o mesmo Norton dos ramos de
        `solveDiodeNode`: o Yellow Distortion (1 par no Standard; 2 pares e 470 ohm no Custom, `n` e `rSeries` andam juntos na rampa do modo).
        A cadeia não tem i(v) explícito (o resistor fica no meio), então a incógnita é u = asinh (i / 2 Is), a tensão de um par em unidades de
        nVt: i = 2 Is sinh u e v(u) = n nVt u + rSeries i são explícitas e crescentes. Com n = 1 e rSeries = 0 resolve a mesma equação de
        `solveDiodeNode` (o teste do Yellow compara os dois).
        f(u) = iOc - (g1 + g2) v(u) - i(u), com iOc = (vin - h1) g1 + h2 g2, é decrescente e a raiz tem |i| <= |iOc|, então fica em [-U, U],
        U = asinh (|iOc| / 2 Is): Newton protegido por bisseção. O chute inicial é a tensão do nó sem diodos presa em +-0,6 V por par
        (perto da raiz quando conduz, exato quando não): 2 a 4 iterações. Devolve a tensão do nó e a corrente da cadeia em `i`.
        `gChain` (opcional) recebe a condutância di/dv da cadeia na raiz (quem acopla o clipe a outra rede linearizada, como o Yellow no Custom, precisa da inclinação).
        Sem alocação; sempre finita para entrada finita. */
    inline double solveDiodeChain (double vin, double h1, double g1, double h2, double g2, const Diode& d, double n, double rSeries, double& i, double* gChain = nullptr) noexcept
    {
        const double a = n * d.nVt, twoIs = 2.0 * d.Is, gSum = g1 + g2;
        const double iOc = (vin - h1) * g1 + h2 * g2;
        const double uMax = std::asinh (std::abs (iOc) / twoIs) + 1.0e-9;
        double lo = -uMax, hi = uMax;
        double u = juce::jlimit (lo, hi, juce::jlimit (-0.6 / d.nVt, 0.6 / d.nVt, iOc / (gSum * a)));
        double v = 0.0, ch = 1.0, sh = 0.0, step = 0.0;
        int k = 0;
        for (; k < 40; ++k)
        {
            const double e = std::exp (u), ei = 1.0 / e;
            sh = 0.5 * (e - ei);
            ch = 0.5 * (e + ei);
            v = a * u + rSeries * twoIs * sh;
            const double f = iOc - gSum * v - twoIs * sh;
            (f > 0.0 ? lo : hi) = u;
            step = f / (-gSum * (a + rSeries * twoIs * ch) - twoIs * ch);
            const double next = u - step;
            if (std::abs (step) < 1.0e-6)   // Newton é quadrático: o erro depois deste passo é ~step^2 / 2
            {
                u = next;
                break;
            }
            u = (next >= lo && next <= hi) ? next : 0.5 * (lo + hi);
        }
        if (k == 40)
            TBX_EXHAUSTED (diodeChain, step);
        i = twoIs * (sh - ch * step);   // linearizado no último passo
        if (gChain != nullptr)
            *gChain = twoIs * ch / (a + rSeries * twoIs * ch);
        return v - (a + rSeries * twoIs * ch) * step;
    }

    // Integrador do op-amp (polo dominante) com a entrada diferencial em tanh: dv/dt = slew tanh (e / Vlin), com e = V+ - F{v}.
    // Em pequeno sinal é v' = wT e (wT = 2 pi GBW, Vlin = slew / wT); com |e| grande o v anda na taxa máxima do op-amp (o slew).
    // Trapézio: g(v) = v - vPrev - halfT (u (v) + uPrev) = 0, com F{v} = hist + b0 v (b0 > 0: a parte instantânea da realimentação).
    // g é crescente e |u| <= slew, então a raiz fica em [lo, hi]. Newton com salvaguarda (como o `rtsafe` do Numerical Recipes): a cada passo o intervalo
    // encolhe pelo sinal de g, e só vale o passo de Newton se cair dentro dele e reduzir |g| pela metade; senão, bisseção. Com a tanh saturada o Newton
    // puro cicla entre a parte plana e a íngreme sem nunca sair do intervalo (a bisseção por "saiu do intervalo" não age). Para com o passo abaixo de
    // 1e-10 V (a bisseção sozinha leva ~35 iterações de [lo, hi] até aí; 40 de limite). Em regime a raiz sai em 2 a 4.
    // `tLast` (opcional) recebe a tanh da última avaliação (a da raiz, a menos de 1e-10 V): quem precisa da corrente da entrada diferencial depois do passo não recalcula a tanh.
    inline double solveOpAmp (double vPrev, double uPrev, double vPlus, double hist, double b0, double halfT, double slew, double invVlin, double* tLast = nullptr) noexcept
    {
        double lo = vPrev + halfT * (uPrev - slew), hi = vPrev + halfT * (uPrev + slew);
        // Chute inicial: a raiz com a tanh linearizada (v (1 + halfT wT b0) = vPrev + halfT uPrev + halfT wT (V+ - hist)), presa na caixa [lo, hi]. É a raiz quando o op-amp
        // está na região linear e a borda da caixa quando o slew limita: o Newton só confirma (2 a 3 iterações). Com o chute vPrev + 2 halfT uPrev, o op-amp saturado cruzando o
        // zero (clipe forte) cicla entre as partes planas da tanh e a bisseção levava 20 a 35 iterações.
        const double halfTwT = halfT * slew * invVlin;
        double v = juce::jlimit (lo, hi, (vPrev + halfT * uPrev + halfTwT * (vPlus - hist)) / (1.0 + halfTwT * b0)), step = 0.0, gPrev = HUGE_VAL;
        for (int n = 0; n < 40; ++n)
        {
            const double t = std::tanh ((vPlus - hist - b0 * v) * invVlin);
            const double g = v - vPrev - halfT * (slew * t + uPrev);
            (g > 0.0 ? hi : lo) = v;
            step = g / (1.0 + halfT * slew * invVlin * b0 * (1.0 - t * t));
            if (std::abs (step) < 1.0e-10)
            {
                if (tLast != nullptr) *tLast = t;
                return v - step;
            }
            const double next = v - step;
            v = (std::abs (g) <= 0.5 * gPrev && next >= lo && next <= hi) ? next : 0.5 * (lo + hi);
            gPrev = std::abs (g);
        }
        TBX_EXHAUSTED (opAmp, step);
        if (tLast != nullptr) *tLast = std::tanh ((vPlus - hist - b0 * v) * invVlin);
        return v;
    }

    /** Limite do op-amp na alimentação: linear até perto do teto, canto arredondado de 4ª potência (op-amp real
        satura com um joelho curto). shortcut: curva única para os três pedais; trocar por curva medida se o ouvido pedir. */
    inline double softLimit (double x, double limit) noexcept
    {
        const double a = x / limit, a2 = a * a;
        return x / std::sqrt (std::sqrt (1.0 + a2 * a2));
    }
}

/** Laço comum: oversampling, sub-blocos, L = R calculado uma vez, rampa dos knobs.
    `Derived` fornece (todos noexcept, na thread de áudio):
      - `prepareFilters()`: depois de `sampleRate`/`osRate` conhecidos; zera os suavizadores e calcula os filtros fixos;
      - `snap()`: leva os knobs aos alvos, sem rampa, e recalcula os filtros;
      - (opcional) `int orderFor (double taxa) const`: a ordem do oversampling pela taxa do host;
      - (opcional) `Channel restState() const`: o estado de repouso, quando não for zero (a recuperação de NaN e o `snap` partem dele);
      - `bool isMoving()`: algum knob em rampa;
      - `updateFilters (int baseSamples)`: avança os suavizadores e recalcula os filtros da taxa sobreamostrada;
      - `double tickOs (Channel&, double)`: uma amostra na taxa sobreamostrada, do circuito inteiro (também o que vem depois do último
        clipe, que assim vale a fórmula analógica na bilinear a 2 fs x fator e não perde precisão nos agudos). */
template <class Derived, class Channel, int osOrder>
class PedalBase
{
public:
    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate > 0.0 ? spec.sampleRate : 48000.0;
        const int order = self().orderFor (sampleRate);
        factor = 1 << order;
        osRate = sampleRate * factor;
        maxBlock = juce::jmax (1, (int) spec.maximumBlockSize);
        numChannels = juce::jlimit (1, maxChannels, (int) spec.numChannels);

        oversampling = std::make_unique<juce::dsp::Oversampling<float>> (
            (size_t) numChannels, (size_t) order, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
        oversampling->initProcessing ((size_t) maxBlock);
        latency.store ((int) std::lround (oversampling->getLatencyInSamples()));

        self().prepareFilters();
        reset();
    }

    void reset() noexcept
    {
        if (oversampling != nullptr)
            oversampling->reset();
        state.fill ({});
        snapToTargets = true;
    }

    int getLatencySamples() const noexcept { return latency.load(); }

    void process (const juce::dsp::ProcessContextReplacing<float>& context) noexcept
    {
        auto block = context.getOutputBlock();
        jassert ((int) block.getNumChannels() <= numChannels);
        const int channels = juce::jmin ((int) block.getNumChannels(), numChannels);
        const int total = (int) block.getNumSamples();
        if (snapToTargets)
        {   // 1º bloco depois do prepare/reset: os knobs já começam no valor do preset, sem rampa
            self().snap();
            snapToTargets = false;
        }

        for (int pos = 0; pos < total; pos += maxBlock)
        {
            const int n = juce::jmin (maxBlock, total - pos);
            auto sub = block.getSubBlock ((size_t) pos, (size_t) n).getSubsetChannelBlock (0, (size_t) channels);

            for (int ch = 0; ch < channels; ++ch)   // um NaN travaria os estados para sempre
            {
                float* x = sub.getChannelPointer ((size_t) ch);
                for (int i = 0; i < n; ++i)
                    if (! std::isfinite (x[i])) x[i] = 0.0f;
            }

            // L = R (o normal antes do amp: a cadeia é mono até um efeito estéreo): calcula um canal e copia. Só depois que os
            // estados dos dois canais voltam a coincidir; antes disso cada um segue o seu, para não haver salto no canal 2.
            const bool same = channels == 2 && std::equal (sub.getChannelPointer (0), sub.getChannelPointer (0) + n, sub.getChannelPointer (1))
                              && statesConverged();
            const int computed = same ? 1 : channels;

            auto up = oversampling->processSamplesUp (sub);
            const int nOs = n * factor;
            for (int start = 0; start < nOs;)
            {
                const int len = self().isMoving() ? factor : nOs - start;   // knob girando: coeficientes a cada amostra
                self().updateFilters (len / factor);
                for (int ch = 0; ch < computed; ++ch)
                {
                    auto& s = state[(size_t) ch];
                    float* x = up.getChannelPointer ((size_t) ch) + start;
                    bool bad = false;
                    for (int i = 0; i < len; ++i)
                    {
                        x[i] = (float) self().tickOs (s, (double) x[i]);
                        bad = bad || ! std::isfinite (x[i]);
                    }
                    if (bad)   // NaN/Inf interno (knob NaN do host, por exemplo): um estado NaN nunca se recupera sozinho
                    {
                        for (int i = 0; i < len; ++i)
                            if (! std::isfinite (x[i])) x[i] = 0.0f;
                        s = self().restState();
                    }
                }
                start += len;
            }
            if (same)
            {
                std::copy (up.getChannelPointer (0), up.getChannelPointer (0) + nOs, up.getChannelPointer (1));
                state[1] = state[0];
            }
            oversampling->processSamplesDown (sub);
        }
    }

protected:
    static constexpr int maxChannels = 2;

    Derived& self() noexcept { return static_cast<Derived&> (*this); }

    /** Estado de um canal em repouso: é para onde um NaN/Inf interno leva o estado. Zero por padrão; o `Derived` esconde esta função com a sua quando o
        repouso não é zero (o Yellow Distortion: transistor no ponto de operação e capacitores carregados). */
    Channel restState() const noexcept { return {}; }

    /** Ordem do oversampling em cada taxa do host: a mesma em todas, a não ser que o `Derived` esconda esta função com a sua. */
    int orderFor (double) const noexcept { return osOrder; }

    // Os estados são só doubles: considera iguais os que diferem menos que 1e-12 (relativo)
    bool statesConverged() const noexcept
    {
        static_assert (std::is_trivially_copyable_v<Channel> && sizeof (Channel) % sizeof (double) == 0);
        std::array<double, sizeof (Channel) / sizeof (double)> a, b;
        std::memcpy (a.data(), &state[0], sizeof (Channel));
        std::memcpy (b.data(), &state[1], sizeof (Channel));
        for (size_t i = 0; i < a.size(); ++i)
            if (std::abs (a[i] - b[i]) > 1.0e-12 * (1.0 + std::abs (a[i])))
                return false;
        return true;
    }

    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    std::atomic<int> latency { 0 };   // escrito no prepare, lido pelo timer do processor
    int maxBlock = 0, numChannels = 0;
    int factor = 1 << osOrder;
    double sampleRate = 48000.0, osRate = 48000.0 * (1 << osOrder);
    std::array<Channel, maxChannels> state {};
    bool snapToTargets = true;
};
