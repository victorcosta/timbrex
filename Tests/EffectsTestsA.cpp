// Testes dos efeitos do M4 (TBX-402 Compressor, TBX-403 EQ paramétrico).
// Rodar: cmake -B build -DTIMBREX_BUILD_TESTS=ON && cmake --build build --target TimbrexEffectsTestsA && ctest --test-dir build

#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>

#include "AllocCounter.h"
#include "TimeLimit.h"
#include "BigBubbleMuffSpice.h"
#include "DriveSpice.h"
#include "Text.h"
#include "dsp/AmpEq.h"
#include "dsp/BBDrive.h"
#include "dsp/BigFuzz.h"
#include "dsp/Boost.h"
#include "dsp/Centauro.h"
#include "dsp/Compressor.h"
#include "dsp/CutFilter.h"
#include "dsp/GreenDrive.h"
#include "dsp/ODC.h"
#include "dsp/OutputLimiter.h"
#include "dsp/ParametricEq.h"
#include "dsp/Rato.h"
#include "dsp/Cruncher.h"
#include "dsp/YellowDist.h"

#include <cmath>
#include <complex>
#include <functional>
#include <iomanip>
#include <limits>
#include <tuple>
#include <vector>

namespace
{
    double sr = 48000.0;   // as rodadas a 44,1/96 kHz trocam e restauram
    constexpr int blockSize = 128;
    constexpr double pi = juce::MathConstants<double>::pi;

    int failures = 0;

    void check (bool condition, const juce::String& what)
    {
        std::cout << (condition ? "  ok    " : "  FALHA ") << what.toRawUTF8() << std::endl;
        if (! condition)
            ++failures;
    }

    using Signal = std::vector<float>;

    Signal sine (double freq, double amp, int n)
    {
        Signal x ((size_t) n);
        for (int i = 0; i < n; ++i)
            x[(size_t) i] = (float) (amp * std::sin (2.0 * pi * freq * i / sr));
        return x;
    }

    Signal impulse (int n)
    {
        Signal x ((size_t) n, 0.0f);
        x[0] = 1.0f;
        return x;
    }

    Signal noise (int n, float amp)
    {
        juce::Random rng (1234);
        Signal x ((size_t) n);
        for (auto& s : x)
            s = amp * (rng.nextFloat() * 2.0f - 1.0f);
        return x;
    }

    bool finiteAndBounded (const Signal& v, float limit = 1000.0f)
    {
        for (auto s : v)
            if (! std::isfinite (s) || std::abs (s) > limit)
                return false;
        return true;
    }

    double rms (const Signal& v, size_t from, size_t count)
    {
        double acc = 0.0;
        for (size_t i = from; i < from + count; ++i)
            acc += (double) v[i] * v[i];
        return std::sqrt (acc / (double) count);
    }

    // Amplitude da componente em `freq` (correlação direta; use janelas com ciclos inteiros).
    double amplitudeAt (const Signal& v, size_t from, size_t count, double freq)
    {
        double re = 0.0, im = 0.0;
        for (size_t i = 0; i < count; ++i)
        {
            const double ph = 2.0 * pi * freq * (double) i / sr;
            re += v[from + i] * std::cos (ph);
            im -= v[from + i] * std::sin (ph);
        }
        return 2.0 * std::sqrt (re * re + im * im) / (double) count;
    }

    float maxStep (const Signal& v, size_t from, size_t to)
    {
        float m = 0.0f;
        for (size_t i = from + 1; i < to; ++i)
            m = juce::jmax (m, std::abs (v[i] - v[i - 1]));
        return m;
    }

    double toDb (double ratio) { return 20.0 * std::log10 (juce::jmax (ratio, 1.0e-12)); }

    // Processa em blocos de 128, estéreo (canal 1 = cópia do 0). `beforeBlock(i)` mexe nos parâmetros.
    struct Result { Signal left, right; };

    template <typename Fx>
    Result run (Fx& fx, const Signal& in, const std::function<void (int)>& beforeBlock = {})
    {
        juce::ScopedNoDenormals noDenormals;   // como o processBlock real
        Result out;
        out.left.reserve (in.size());
        out.right.reserve (in.size());
        juce::AudioBuffer<float> buf (2, blockSize);
        for (size_t pos = 0; pos < in.size(); pos += blockSize)
        {
            const int n = (int) juce::jmin ((size_t) blockSize, in.size() - pos);
            if (beforeBlock)
                beforeBlock ((int) (pos / blockSize));
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < n; ++i)
                    buf.setSample (ch, i, in[pos + (size_t) i]);
            juce::dsp::AudioBlock<float> block (buf);
            auto sub = block.getSubBlock (0, (size_t) n);
            juce::dsp::ProcessContextReplacing<float> ctx (sub);
            fx.process (ctx);
            for (int i = 0; i < n; ++i)
            {
                out.left.push_back (buf.getSample (0, i));
                out.right.push_back (buf.getSample (1, i));
            }
        }
        return out;
    }

    // Tempo médio por bloco de 128 amostras estéreo, na taxa `sr`. `limit` = fração do bloco.
    template <typename Fx>
    void reportCpu (const char* name, Fx& fx, double limit = 0.10)
    {
        juce::ScopedNoDenormals noDenormals;
        juce::AudioBuffer<float> buf (2, blockSize);
        const auto src = noise (blockSize, 0.5f);
        auto fill = [&]
        {
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < blockSize; ++i)
                    buf.setSample (ch, i, src[(size_t) i]);
        };
        juce::dsp::AudioBlock<float> block (buf);
        juce::dsp::ProcessContextReplacing<float> ctx (block);

        for (int i = 0; i < 2000; ++i) { fill(); fx.process (ctx); }
        constexpr int iterations = 20000;
        double total = 0.0;
        for (int i = 0; i < iterations; ++i)
        {
            fill();
            const auto t0 = juce::Time::getHighResolutionTicks();
            fx.process (ctx);
            total += (double) (juce::Time::getHighResolutionTicks() - t0);
        }
        const double us = juce::Time::highResolutionTicksToSeconds ((juce::int64) total) * 1.0e6 / iterations;
        const double budgetUs = blockSize / sr * 1.0e6;
        std::cout << "  CPU " << name << ": " << std::fixed << std::setprecision (2) << us << " us/bloco de 128 a " << sr / 1000.0 << " kHz ("
                  << std::setprecision (2) << 100.0 * us / budgetUs << " % do orçamento do bloco)" << std::endl;
        check (withinTime (us < budgetUs * limit), juce::String (name) + ": CPU abaixo de " + juce::String (juce::roundToInt (limit * 100.0)) + " % do bloco");
    }

    // Maior salto entre amostras ao mudar um parâmetro no meio do sinal, contra o do regime
    // (parâmetro parado no valor antes e no valor depois da mudança).
    template <typename Fx>
    void checkNoClick (const juce::String& what, Fx& fx, const Signal& in,
                       const std::function<void()>& setBefore, const std::function<void()>& setAfter,
                       float tolerance = 1.5f)
    {
        constexpr int changeBlock = 60;
        const size_t changeAt = (size_t) changeBlock * blockSize;
        const size_t tail = in.size();

        setBefore();
        fx.prepare ({ sr, (juce::uint32) blockSize, 2 });
        const auto a = run (fx, in).left;

        setAfter();
        fx.prepare ({ sr, (juce::uint32) blockSize, 2 });
        const auto b = run (fx, in).left;

        setBefore();
        fx.prepare ({ sr, (juce::uint32) blockSize, 2 });
        const auto c = run (fx, in, [&] (int blk) { if (blk == changeBlock) setAfter(); }).left;

        const float regime = juce::jmax (maxStep (a, changeAt - 4000, changeAt), maxStep (b, tail - 4000, tail));
        const float event = maxStep (c, changeAt - 128, tail);
        std::cout << std::fixed << std::setprecision (4) << "    salto " << what << ": regime " << regime << ", durante a mudança " << event << std::endl;
        check (event <= regime * tolerance + 1.0e-4f, what + ": sem estalo ao mexer no parâmetro"_u);
    }

    float thdRatio (const Signal& y, double f0)
    {
        const size_t n = (size_t) std::lround (0.1 * sr), from = y.size() - n;
        const double fund = amplitudeAt (y, from, n, f0);
        double harm = 0.0;
        for (int h = 2; h <= 5; ++h)
        {
            const double a = amplitudeAt (y, from, n, f0 * h);
            harm += a * a;
        }
        return (float) (std::sqrt (harm) / fund);
    }

    // Energia fora dos harmônicos verdadeiros, relativa à fundamental (dB). Janela de 4800 amostras = grade de 10 Hz.
    // `limitHz` > 0 só conta até essa frequência (a faixa audível), deixando de fora o que dobra perto do Nyquist.
    double aliasingDb (const Signal& y, double f0, double limitHz = 0.0)
    {
        constexpr int n = 4800;
        const size_t from = y.size() - n;
        const int f0bin = (int) std::lround (f0 / (sr / n));
        std::vector<double> cosT ((size_t) n), sinT ((size_t) n);
        for (int m = 0; m < n; ++m) { cosT[(size_t) m] = std::cos (2.0 * pi * m / n); sinT[(size_t) m] = std::sin (2.0 * pi * m / n); }

        double fund = 0.0, alias = 0.0;
        const int kMax = limitHz > 0.0 ? juce::jmin (n / 2 - 1, (int) std::lround (limitHz / (sr / n))) : n / 2 - 1;
        for (int k = 1; k <= kMax; ++k)
        {
            double re = 0.0, im = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const size_t idx = (size_t) (((long long) k * i) % n);
                re += y[from + (size_t) i] * cosT[idx];
                im -= y[from + (size_t) i] * sinT[idx];
            }
            const double p = (re * re + im * im) * 4.0 / ((double) n * n);   // amplitude²
            if (k == f0bin)               fund = p;
            else if (k % f0bin != 0)      alias += p;
        }
        return 10.0 * std::log10 (alias / fund);
    }

    // ------------------------------------------------------------- Compressor

    void configureComp (Compressor& c, float thr, float ratio, float atk, float rel, float makeup, float mix)
    {
        c.setThresholdDb (thr);
        c.setRatio (ratio);
        c.setAttackMs (atk);
        c.setReleaseMs (rel);
        c.setMakeupDb (makeup);
        c.setMix (mix);
    }

    // Ganho medido em janelas de 1 ms (1 ciclo de 1 kHz): saída / entrada, em dB.
    double windowGainDb (const Signal& out, const Signal& in, size_t from)
    {
        return toDb (rms (out, from, 48) / rms (in, from, 48));
    }

    void testCompressor()
    {
        std::cout << "Compressor" << std::endl;
        Compressor c;

        // Impulso e seno
        configureComp (c, -20.0f, 4.0f, 5.0f, 100.0f, 0.0f, 1.0f);
        c.prepare ({ sr, (juce::uint32) blockSize, 2 });
        check (finiteAndBounded (run (c, impulse (2048)).left), "impulso: saída finita"_u);
        const auto r = run (c, sine (440.0, 0.5, 9600));
        check (finiteAndBounded (r.left) && rms (r.left, 4800, 4800) > 0.01, "seno: saída finita e audível"_u);
        check (r.left == r.right, "canais iguais com entrada igual");

        // 0 dBFS e parâmetros extremos
        bool ok = true;
        for (float thr : { -100.0f, -60.0f, 0.0f, 10.0f })
            for (float ratio : { 0.0f, 1.0f, 20.0f, 1.0e6f })
                for (float atk : { 0.0f, 0.1f, 100.0f, 1.0e5f })
                    for (float rel : { 0.0f, 10.0f, 1000.0f, 1.0e6f })
                    {
                        configureComp (c, thr, ratio, atk, rel, 24.0f, 1.0f);
                        c.prepare ({ sr, (juce::uint32) blockSize, 2 });
                        ok = ok && finiteAndBounded (run (c, sine (997.0, 1.0, 2400)).left, 20.0f)
                                && finiteAndBounded (run (c, impulse (512)).left, 20.0f)
                                && finiteAndBounded (run (c, noise (2400, 1.0f)).left, 20.0f);
                    }
        check (ok, "0 dBFS (seno, impulso, ruído) com parâmetros extremos: sem NaN/Inf"_u);

        // Redução de ganho em regime: seno 1 kHz de -6,02 dBFS, limiar -26 dB, razão 4:1 -> 15 dB.
        {
            configureComp (c, -26.0f, 4.0f, 5.0f, 200.0f, 0.0f, 1.0f);
            c.prepare ({ sr, (juce::uint32) blockSize, 2 });
            const auto in = sine (1000.0, 0.5, 48000);
            const auto out = run (c, in).left;
            const double gr = -toDb (rms (out, 38400, 9600) / rms (in, 38400, 9600));
            const double expected = (1.0 - 1.0 / 4.0) * (20.0 * std::log10 (0.5) + 26.0);
            std::cout << "    redução em regime: " << std::fixed << std::setprecision (2) << gr << " dB (esperado " << expected << " dB)" << std::endl;
            check (std::abs (gr - expected) < 0.5, "redução em regime = (1 - 1/ratio) * (nível - limiar), +-0,5 dB"_u);

            // Abaixo do limiar: sem redução.
            configureComp (c, -20.0f, 4.0f, 5.0f, 200.0f, 0.0f, 1.0f);
            c.prepare ({ sr, (juce::uint32) blockSize, 2 });
            const auto quiet = sine (1000.0, 0.05, 24000);
            const auto outQ = run (c, quiet).left;
            check (std::abs (toDb (rms (outQ, 14400, 9600) / rms (quiet, 14400, 9600))) < 0.1, "abaixo do limiar o ganho é 0 dB"_u);
        }

        // Ataque e release: tempo até 63 % da redução final (degrau de nível).
        auto attackTime63 = [&] (float attackMs)
        {
            configureComp (c, -30.0f, 8.0f, attackMs, 400.0f, 0.0f, 1.0f);
            c.prepare ({ sr, (juce::uint32) blockSize, 2 });
            Signal in = sine (1000.0, 0.01, 4800);              // silêncio relativo (abaixo do limiar)
            const auto loud = sine (1000.0, 0.7, 48000);
            in.insert (in.end(), loud.begin(), loud.end());
            const auto out = run (c, in).left;
            const double finalGr = -windowGainDb (out, in, in.size() - 4800);
            for (size_t i = 4800; i < in.size() - 48; i += 48)
                if (-windowGainDb (out, in, i) >= 0.632 * finalGr)
                    return (double) (i - 4800) / sr * 1000.0;
            return -1.0;
        };
        auto releaseTime63 = [&] (float releaseMs)
        {
            configureComp (c, -30.0f, 8.0f, 1.0f, releaseMs, 0.0f, 1.0f);
            c.prepare ({ sr, (juce::uint32) blockSize, 2 });
            Signal in = sine (1000.0, 0.7, 48000);
            const double grStart = 0.0;
            (void) grStart;
            const auto quiet = sine (1000.0, 0.01, 96000);       // abaixo do limiar: ganho alvo 0 dB
            in.insert (in.end(), quiet.begin(), quiet.end());
            const auto out = run (c, in).left;
            const double initialGr = -windowGainDb (out, in, 48000 - 4800);
            for (size_t i = 48000; i < in.size() - 48; i += 48)
                if (-windowGainDb (out, in, i) <= 0.368 * initialGr)
                    return (double) (i - 48000) / sr * 1000.0;
            return -1.0;
        };
        const double a1 = attackTime63 (2.0f), a2 = attackTime63 (20.0f);
        const double r1 = releaseTime63 (50.0f), r2 = releaseTime63 (400.0f);
        std::cout << "    tempo até 63 %: ataque 2 ms -> " << std::setprecision (1) << a1 << " ms, ataque 20 ms -> " << a2
                  << " ms; release 50 ms -> " << r1 << " ms, release 400 ms -> " << r2 << " ms" << std::endl;
        check (a1 >= 0 && a2 > a1 * 3.0, "ataque curto reduz o ganho bem antes do ataque longo");
        check (a1 < 6.0 && a2 > 12.0 && a2 < 30.0, "ataque: tempo até 63 % na ordem da constante configurada"_u);
        check (r1 >= 0 && r2 > r1 * 3.0, "release curto recupera o ganho bem antes do release longo");
        check (r1 > 20.0 && r1 < 120.0 && r2 > 300.0 && r2 < 600.0, "release: tempo até 63 % na ordem da constante configurada"_u);

        // Mix 0 = seco (idêntico bit a bit); mix 0,5 fica entre seco e comprimido.
        {
            const auto in = noise (9600, 0.8f);
            configureComp (c, -30.0f, 8.0f, 1.0f, 100.0f, 6.0f, 0.0f);
            c.prepare ({ sr, (juce::uint32) blockSize, 2 });
            check (run (c, in).left == in, "mix 0 = sinal seco, idêntico"_u);

            configureComp (c, -30.0f, 8.0f, 1.0f, 100.0f, 0.0f, 1.0f);
            c.prepare ({ sr, (juce::uint32) blockSize, 2 });
            const auto wet = run (c, in).left;
            configureComp (c, -30.0f, 8.0f, 1.0f, 100.0f, 0.0f, 0.5f);
            c.prepare ({ sr, (juce::uint32) blockSize, 2 });
            const auto half = run (c, in).left;
            bool middle = true;
            for (size_t i = 0; i < in.size(); ++i)
                middle = middle && std::abs (half[i] - 0.5f * (in[i] + wet[i])) < 1.0e-5f;
            check (middle, "mix 0,5 = média entre seco e comprimido"_u);
        }

        // Sem estalo
        const auto in = sine (200.0, 0.5, 128 * 130);
        checkNoClick ("limiar -10 -> -40 dB", c, in, [&] { configureComp (c, -10.0f, 4.0f, 5.0f, 100.0f, 0.0f, 1.0f); },
                                                     [&] { configureComp (c, -40.0f, 4.0f, 5.0f, 100.0f, 0.0f, 1.0f); });
        checkNoClick ("ratio 1 -> 20", c, in, [&] { configureComp (c, -30.0f, 1.0f, 5.0f, 100.0f, 0.0f, 1.0f); },
                                              [&] { configureComp (c, -30.0f, 20.0f, 5.0f, 100.0f, 0.0f, 1.0f); });
        checkNoClick ("mix 1 -> 0", c, in, [&] { configureComp (c, -30.0f, 8.0f, 5.0f, 100.0f, 0.0f, 1.0f); },
                                           [&] { configureComp (c, -30.0f, 8.0f, 5.0f, 100.0f, 0.0f, 0.0f); });
        checkNoClick ("makeup 0 -> 12 dB", c, in, [&] { configureComp (c, -30.0f, 4.0f, 5.0f, 100.0f, 0.0f, 1.0f); },
                                                  [&] { configureComp (c, -30.0f, 4.0f, 5.0f, 100.0f, 12.0f, 1.0f); });

        configureComp (c, -30.0f, 4.0f, 5.0f, 100.0f, 6.0f, 1.0f);
        c.prepare ({ sr, (juce::uint32) blockSize, 2 });
        reportCpu ("Compressor", c);
    }

    // -------------------------------------------------------------------- EQ

    void flatEq (ParametricEq& eq)
    {
        const float f[5] = { 100.0f, 400.0f, 1000.0f, 2500.0f, 6000.0f };
        for (int i = 0; i < 5; ++i)
            eq.setBand (i, f[i], 0.0f, 0.7071f);
        eq.setLowCutHz (20.0f);
        eq.setHighCutHz (20000.0f);
    }

    // Resposta em dB na frequência `freq` (seno de 0,1 de amplitude; janela de 0,2 s com ciclos inteiros).
    double responseDb (ParametricEq& eq, double freq)
    {
        eq.prepare ({ sr, (juce::uint32) blockSize, 2 });
        const size_t count = (size_t) std::lround (0.2 * sr), from = (size_t) std::lround (0.4 * sr);
        const auto in = sine (freq, 0.1, (int) (from + count));
        const auto out = run (eq, in).left;
        return toDb (amplitudeAt (out, from, count, freq) / amplitudeAt (in, from, count, freq));
    }

    void testEq()
    {
        std::cout << "EQ paramétrico" << std::endl;
        ParametricEq eq;

        // Impulso: finito e a cauda morre.
        flatEq (eq);
        eq.setBand (0, 120.0f, 9.0f, 0.7f);
        eq.setBand (2, 1000.0f, -12.0f, 3.0f);
        eq.setBand (4, 5000.0f, 6.0f, 0.7f);
        eq.setLowCutHz (80.0f);
        eq.setHighCutHz (8000.0f);
        eq.prepare ({ sr, (juce::uint32) blockSize, 2 });
        const auto imp = run (eq, impulse (48000)).left;
        check (finiteAndBounded (imp), "impulso: saída finita"_u);
        check (rms (imp, 40000, 8000) < 1.0e-6, "impulso: a cauda decai");
        const auto r = run (eq, sine (440.0, 0.5, 9600));
        check (finiteAndBounded (r.left) && rms (r.left, 4800, 4800) > 0.05, "seno: saída finita e audível"_u);
        check (r.left == r.right, "canais iguais com entrada igual");

        // 0 dBFS e parâmetros extremos
        bool ok = true;
        for (float f : { 0.0f, 20.0f, 1000.0f, 20000.0f, 1.0e6f })
            for (float g : { -100.0f, -18.0f, 18.0f, 100.0f })
                for (float q : { 0.0f, 0.1f, 10.0f, 1000.0f })
                {
                    for (int b = 0; b < 5; ++b)
                        eq.setBand (b, f, g, q);
                    eq.setLowCutHz (f > 500.0f ? 500.0f : f);
                    eq.setHighCutHz (f < 2000.0f ? 2000.0f : f);
                    eq.prepare ({ sr, (juce::uint32) blockSize, 2 });
                    ok = ok && finiteAndBounded (run (eq, sine (997.0, 1.0, 4800)).left, 1.0e4f)
                            && finiteAndBounded (run (eq, impulse (1024)).left, 1.0e4f)
                            && finiteAndBounded (run (eq, noise (4800, 1.0f)).left, 1.0e4f);
                }
        check (ok, "0 dBFS (seno, impulso, ruído) com parâmetros extremos: sem NaN/Inf"_u);

        // Resposta medida x ganho configurado (relativa à resposta com tudo em 0 dB, que inclui os cortes nas pontas).
        struct Probe { int band; float fc; float gainDb; float q; double measureHz; juce::String what; };
        const Probe probes[] = {
            { 0, 500.0f,  6.0f, 0.7071f,    50.0, "banda 1 (low shelf) +6 dB, plato a 50 Hz" },
            { 0, 500.0f, -9.0f, 0.7071f,    50.0, "banda 1 (low shelf) -9 dB, plato a 50 Hz" },
            { 1, 400.0f,  6.0f, 1.0f,      400.0, "banda 2 (peaking) +6 dB no centro" },
            { 1, 400.0f, -9.0f, 2.0f,      400.0, "banda 2 (peaking) -9 dB no centro, Q 2" },
            { 2, 1000.0f, 12.0f, 4.0f,    1000.0, "banda 3 (peaking) +12 dB no centro, Q 4" },
            { 2, 1000.0f, -15.0f, 0.5f,   1000.0, "banda 3 (peaking) -15 dB no centro, Q 0,5" },
            { 3, 2500.0f, 6.0f, 1.0f,     2500.0, "banda 4 (peaking) +6 dB no centro" },
            { 4, 2000.0f, 6.0f, 0.7071f, 12000.0, "banda 5 (high shelf) +6 dB, plato a 12 kHz" },
            { 4, 2000.0f, -9.0f, 0.7071f, 12000.0, "banda 5 (high shelf) -9 dB, plato a 12 kHz" },
        };
        for (const auto& p : probes)
        {
            flatEq (eq);
            const double base = responseDb (eq, p.measureHz);
            eq.setBand (p.band, p.fc, p.gainDb, p.q);
            const double gain = responseDb (eq, p.measureHz) - base;
            std::cout << "    " << p.what.toRawUTF8() << ": medido " << std::fixed << std::setprecision (2) << gain << " dB" << std::endl;
            check (std::abs (gain - p.gainDb) < 0.5, p.what + ": ganho medido = configurado +-0,5 dB");
        }

        // Todas as bandas em 0 dB: resposta plana no meio da faixa.
        flatEq (eq);
        check (std::abs (responseDb (eq, 1000.0)) < 0.05, "tudo em 0 dB: resposta plana a 1 kHz");

        // Low cut e high cut
        flatEq (eq);
        const double base50 = responseDb (eq, 50.0), base1k = responseDb (eq, 1000.0), base8k = responseDb (eq, 8000.0);
        flatEq (eq);
        eq.setLowCutHz (200.0f);
        const double lc50 = responseDb (eq, 50.0) - base50, lc1k = responseDb (eq, 1000.0) - base1k;
        flatEq (eq);
        eq.setHighCutHz (2000.0f);
        const double hc8k = responseDb (eq, 8000.0) - base8k, hc1k = responseDb (eq, 1000.0) - base1k;
        std::cout << "    low cut 200 Hz: " << std::setprecision (1) << lc50 << " dB a 50 Hz, " << lc1k << " dB a 1 kHz; "
                  << "high cut 2 kHz: " << hc8k << " dB a 8 kHz, " << hc1k << " dB a 1 kHz" << std::endl;
        check (lc50 < -15.0, "low cut 200 Hz atenua 50 Hz em mais de 15 dB");
        check (std::abs (lc1k) < 0.5, "low cut 200 Hz deixa 1 kHz intacto");
        check (hc8k < -15.0, "high cut 2 kHz atenua 8 kHz em mais de 15 dB");
        check (std::abs (hc1k) < 0.5, "high cut 2 kHz deixa 1 kHz quase intacto (+-0,5 dB)");

        // Sem estalo
        const auto in = sine (300.0, 0.3, 128 * 130);
        checkNoClick ("banda 3: 0 -> +15 dB", eq, in, [&] { flatEq (eq); },
                                                      [&] { flatEq (eq); eq.setBand (2, 1000.0f, 15.0f, 2.0f); });
        // seno agudo: o pico passando pelos 300 Hz mudaria o nível de forma legítima
        checkNoClick ("banda 2: frequência 200 -> 1500 Hz (+12 dB)"_u, eq, sine (4000.0, 0.3, 128 * 130),
                      [&] { flatEq (eq); eq.setBand (1, 200.0f, 12.0f, 2.0f); },
                      [&] { flatEq (eq); eq.setBand (1, 1500.0f, 12.0f, 2.0f); });
        checkNoClick ("banda 1: low shelf 0 -> -18 dB", eq, in, [&] { flatEq (eq); },
                                                                 [&] { flatEq (eq); eq.setBand (0, 400.0f, -18.0f, 0.7071f); });
        checkNoClick ("low cut 20 -> 150 Hz", eq, in, [&] { flatEq (eq); },
                                                      [&] { flatEq (eq); eq.setLowCutHz (150.0f); });
        checkNoClick ("high cut 20 kHz -> 1 kHz", eq, in, [&] { flatEq (eq); },
                                                          [&] { flatEq (eq); eq.setHighCutHz (2000.0f); });

        flatEq (eq);
        eq.setBand (1, 400.0f, 4.0f, 1.0f);
        eq.setBand (3, 2500.0f, -3.0f, 1.0f);
        eq.setLowCutHz (80.0f);
        eq.setHighCutHz (8000.0f);
        eq.prepare ({ sr, (juce::uint32) blockSize, 2 });
        reportCpu ("EQ (5 bandas + 2 cortes)", eq);
    }

    // ------------------------------------------------- outras taxas e blocos grandes

    void testSampleRate (double rate)
    {
        sr = rate;
        std::cout << "Taxa de amostragem " << (int) rate << " Hz" << std::endl;
        const juce::String tag = " (" + juce::String ((int) rate) + " Hz)";
        const int win = (int) std::lround (0.1 * sr);
        const juce::dsp::ProcessSpec spec { sr, (juce::uint32) blockSize, 2 };

        // Compressor: redução em regime
        Compressor c;
        configureComp (c, -26.0f, 4.0f, 5.0f, 200.0f, 0.0f, 1.0f);
        c.prepare (spec);
        const auto cin = sine (1000.0, 0.5, (int) std::lround (1.0 * sr));
        const auto cout = run (c, cin).left;
        const size_t cFrom = (size_t) std::lround (0.8 * sr), cCount = (size_t) std::lround (0.2 * sr);
        const double gr = -toDb (rms (cout, cFrom, cCount) / rms (cin, cFrom, cCount));
        std::cout << "    Compressor: redução em regime " << std::fixed << std::setprecision (2) << gr << " dB (esperado 14,98)" << std::endl;
        check (std::abs (gr - 14.98) < 0.5, "Compressor: redução em regime +-0,5 dB"_u + tag);
        check (finiteAndBounded (run (c, sine (997.0, 1.0, win)).left, 20.0f), "Compressor: 0 dBFS finito"_u + tag);

        // EQ: ganho no centro, cortes
        ParametricEq eq;
        flatEq (eq);
        const double base1k = responseDb (eq, 1000.0), base50 = responseDb (eq, 50.0), base8k = responseDb (eq, 8000.0);
        eq.setBand (2, 1000.0f, 6.0f, 1.0f);
        const double peak = responseDb (eq, 1000.0) - base1k;
        flatEq (eq);
        eq.setLowCutHz (200.0f);
        const double lc = responseDb (eq, 50.0) - base50;
        flatEq (eq);
        eq.setHighCutHz (2000.0f);
        const double hc = responseDb (eq, 8000.0) - base8k;
        std::cout << "    EQ: pico +6 dB medido " << std::setprecision (2) << peak << " dB; low cut a 50 Hz " << lc << " dB; high cut a 8 kHz " << hc << " dB" << std::endl;
        check (std::abs (peak - 6.0) < 0.5, "EQ: ganho medido = configurado +-0,5 dB"_u + tag);
        check (lc < -15.0 && hc < -15.0, "EQ: low cut e high cut atenuam"_u + tag);
        flatEq (eq);
        for (int b = 0; b < 5; ++b)
            eq.setBand (b, 20000.0f, 18.0f, 10.0f);
        eq.setHighCutHz (20000.0f);
        eq.prepare (spec);
        check (finiteAndBounded (run (eq, sine (997.0, 1.0, win)).left, 1.0e4f), "EQ: 0 dBFS com parâmetros extremos finito"_u + tag);

        sr = 48000.0;
    }

    // Green Drive (TS9 modelado do circuito, TBX-712) ---------------------------------------------
    void testGreenDrive()
    {
        std::cout << "Green Drive (TS9)" << std::endl;
        GreenDrive g;
        auto setup = [&] (float drive, float tone, float level)
        {
            g.setDrive (drive); g.setTone (tone); g.setLevel (level);
            g.prepare ({ sr, (juce::uint32) blockSize, 2 });
        };
        auto gainDb = [&] (double f, float drive, float tone, float level = 1.0f)
        {
            setup (drive, tone, level);
            const double amp = 1.0e-4;   // 0,1 mV: diodos parados (pequeno sinal)
            const auto y = run (g, sine (f, amp, (int) sr)).left;
            const size_t count = (size_t) std::lround (std::floor (0.4 * f) / f * sr);   // ciclos inteiros
            return toDb (amplitudeAt (y, y.size() - count, count, f) / amp);
        };

        // 1. Pequeno sinal = a fórmula do circuito (entrada, clipping, tone e level)
        double worst = 0.0;
        for (const auto& [drive, tone] : { std::pair { 0.0f, 0.5f }, { 0.5f, 0.5f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.5f, 1.0f } })
            for (double f : { 40.0, 100.0, 300.0, 720.0, 1500.0, 3000.0, 6000.0 })
            {
                const double want = toDb (std::abs (GreenDrive::linearResponse (f, drive, tone, 1.0f)));
                const double err = std::abs (gainDb (f, drive, tone) - want);
                if (err > worst) worst = err;
                if (err > 0.5) std::cout << "    drive " << drive << " tone " << tone << " " << f << " Hz: " << gainDb (f, drive, tone) << " dB, fórmula " << want << std::endl;
            }
        check (worst < 0.5, "pequeno sinal igual à fórmula do esquema (5 ajustes x 7 frequências, erro máx. "_u + juce::String (worst, 2) + " dB)");

        // 2. O que define o TS: corte dos graves antes do clipping (720 Hz) e ganho de 12 a 107 (Keen)
        const double low = gainDb (100.0, 1.0f, 0.5f), mid = gainDb (1000.0, 1.0f, 0.5f);
        check (mid - low > 10.0, "drive no máximo: 1 kHz "_u + juce::String (mid - low, 1) + " dB acima de 100 Hz (mid hump)");
        const double g12 = std::abs (GreenDrive::linearResponse (2000.0, 0.0f, 1.0f, 1.0f) / GreenDrive::linearResponse (2000.0, 1.0f, 1.0f, 1.0f));
        check (std::abs (toDb (1.0 / g12) - toDb (107.0 / 12.0)) < 2.0, "drive 0 -> 1 em 2 kHz: "_u + juce::String (toDb (1.0 / g12), 1)
                                                                          + " dB (ganho 12 -> 107 = 19 dB, menos o 51 pF)");
        check (gainDb (4000.0, 0.5f, 0.0f) < gainDb (4000.0, 0.5f, 0.5f) && gainDb (4000.0, 0.5f, 0.5f) < gainDb (4000.0, 0.5f, 1.0f),
               "tone 0 -> 0,5 -> 1: 4 kHz sobe"_u);

        // 3. Clipping simétrico (2 diodos iguais): harmônicos ímpares, quase nenhum par
        setup (1.0f, 0.5f, 1.0f);
        auto hot = run (g, sine (200.0, 0.25, (int) sr)).left;
        const size_t n = (size_t) (0.5 * sr), from = hot.size() - n;
        const double h1 = amplitudeAt (hot, from, n, 200.0), h2 = amplitudeAt (hot, from, n, 400.0), h3 = amplitudeAt (hot, from, n, 600.0);
        check (toDb (h2 / h1) < -40.0 && toDb (h3 / h1) > -30.0, "seno de 0,25 V no drive máximo: 2º harmônico "_u + juce::String (toDb (h2 / h1), 1)
                                                                    + " dB, 3º "_u + juce::String (toDb (h3 / h1), 1) + " dB (simétrico)"_u);
        float peak = 0.0f;
        for (size_t i = from; i < hot.size(); ++i) peak = juce::jmax (peak, std::abs (hot[i]));
        check (peak > 0.3f && peak < 1.2f, "saída presa pelos diodos (~0,6 V acima da entrada): pico "_u + juce::String (peak, 2) + " V");

        // 4. Mais drive, mais distorção
        float last = -1.0f;
        bool rising = true;
        for (float drive : { 0.0f, 0.5f, 1.0f })
        {
            setup (drive, 0.5f, 1.0f);
            const float thd = thdRatio (run (g, sine (300.0, 0.05, (int) sr)).left, 300.0);
            rising = rising && thd > last;
            last = thd;
        }
        check (rising, "THD sobe com o drive (0, 0,5, 1) num seno de 50 mV"_u);

        // 5. Level: pot linear (meio = -6 dB) e 0 = mudo
        const double l1 = gainDb (1000.0, 0.5f, 0.5f, 1.0f), lh = gainDb (1000.0, 0.5f, 0.5f, 0.5f);
        check (std::abs ((l1 - lh) - 6.02) < 0.1, "level 0,5: "_u + juce::String (lh - l1, 2) + " dB do level 1 (pot B, linear)");
        setup (1.0f, 0.5f, 0.0f);
        check (rms (run (g, sine (300.0, 0.2, 9600)).left, 4800, 4800) < 1.0e-6, "level 0: mudo"_u);

        // 6. Robustez, latência, estalo e CPU
        bool ok = true;
        for (float drive : { 0.0f, 1.0f })
            for (float tone : { 0.0f, 1.0f })
            {
                setup (drive, tone, 1.0f);
                ok = ok && finiteAndBounded (run (g, sine (997.0, 10.0, 4800)).left, 5.0f)
                        && finiteAndBounded (run (g, noise (4800, 1.0f)).left, 5.0f)
                        && finiteAndBounded (run (g, impulse (1024)).left, 5.0f);
            }
        check (ok, "seno de 10 V, ruído e impulso nos extremos: sem NaN/Inf, preso pela alimentação do op-amp"_u);
        setup (0.5f, 0.5f, 1.0f);
        const auto dc = run (g, Signal ((size_t) sr, 0.5f)).left;
        check (std::abs (dc.back()) < 1.0e-3f, "DC na entrada não passa (acoplamentos): "_u + juce::String (dc.back(), 5));
        check (g.getLatencySamples() > 0, "oversampling informa latência: "_u + juce::String (g.getLatencySamples()) + " amostras");
        const auto guitarish = sine (220.0, 0.02, 24000);
        checkNoClick ("Green Drive: drive 0 -> 1", g, guitarish, [&] { g.setDrive (0.0f); g.setTone (0.5f); g.setLevel (1.0f); }, [&] { g.setDrive (1.0f); });
        checkNoClick ("Green Drive: tone 0 -> 1", g, guitarish, [&] { g.setDrive (0.5f); g.setTone (0.0f); g.setLevel (1.0f); }, [&] { g.setTone (1.0f); });
        // 7. Estéreo: L = R calcula um canal e copia; canais diferentes saem iguais a processar cada um sozinho,
        //    e a troca mono -> estéreo -> mono não deixa rastro (o estado do canal 2 acompanha)
        auto runStereo = [&] (const Signal& l, const Signal& r)
        {
            juce::ScopedNoDenormals noDenormals;
            Result out;
            juce::AudioBuffer<float> buf (2, blockSize);
            for (size_t pos = 0; pos < l.size(); pos += blockSize)
            {
                const int len = (int) juce::jmin ((size_t) blockSize, l.size() - pos);
                for (int i = 0; i < len; ++i) { buf.setSample (0, i, l[pos + (size_t) i]); buf.setSample (1, i, r[pos + (size_t) i]); }
                juce::dsp::AudioBlock<float> block (buf);
                auto sub = block.getSubBlock (0, (size_t) len);
                juce::dsp::ProcessContextReplacing<float> ctx (sub);
                g.process (ctx);
                for (int i = 0; i < len; ++i) { out.left.push_back (buf.getSample (0, i)); out.right.push_back (buf.getSample (1, i)); }
            }
            return out;
        };
        const int half = (int) sr / 2;
        const auto sl = sine (220.0, 0.1, 3 * half), sOther = sine (330.0, 0.05, 3 * half);
        Signal sr2 (sl);   // R = L, depois diferente no meio, depois igual de novo
        std::copy (sOther.begin() + half, sOther.begin() + 2 * half, sr2.begin() + half);
        setup (1.0f, 0.5f, 1.0f);
        const auto st = runStereo (sl, sr2);
        setup (1.0f, 0.5f, 1.0f);
        const auto monoL = run (g, sl).left;
        setup (1.0f, 0.5f, 1.0f);
        const auto monoR = run (g, sr2).left;
        float errL = 0.0f, errR = 0.0f;
        for (size_t i = 0; i < sl.size(); ++i)
        {
            errL = juce::jmax (errL, std::abs (st.left[i] - monoL[i]));
            errR = juce::jmax (errR, std::abs (st.right[i] - monoR[i]));
        }
        check (errL < 1.0e-5f && errR < 1.0e-5f, "estéreo: L e R (mono, depois diferentes, depois iguais) = cada um sozinho (erro "_u
                                                       + juce::String (juce::jmax (errL, errR), 7) + ")");

        setup (1.0f, 0.5f, 1.0f);
        reportCpu ("Green Drive (L = R)", g);
        setup (1.0f, 1.0f, 1.0f);
        const double alias = aliasingDb (run (g, sine (2000.0, 0.25, 24000)).left, 2000.0);
        check (alias < -50.0, "seno de 2 kHz no drive máximo: aliasing "_u + juce::String (alias, 1) + " dB (oversampling 4x)");
    }

    // ---------------------------------------------------------------- BB Drive, Centauro e ODC (TBX-712)
    using Cx = std::complex<double>;

    // Fundamental de y (módulo e fase) numa janela de ciclos inteiros, para um seno de entrada de amplitude `amp`: H = Y / (-j amp)
    Cx gainAt (const Signal& y, double f, double amp)
    {
        const size_t count = (size_t) std::lround (std::floor (0.4 * f) / f * sr), from = y.size() - count;
        Cx acc;
        for (size_t i = 0; i < count; ++i)
            acc += (double) y[from + i] * std::polar (1.0, -2.0 * pi * f * (double) (from + i) / sr);
        return 2.0 * acc / (double) count / Cx (0.0, -amp);
    }

    // Ganho de pequeno sinal (0,1 mV: os diodos e MOSFETs ficam parados) em dB; `fx` já preparado com os knobs
    template <typename Fx>
    double smallSignalDb (Fx& fx, double f, double amp = 1.0e-4)
    {
        return toDb (std::abs (gainAt (run (fx, sine (f, amp, (int) sr)).left, f, amp)));
    }

    // Erro máximo de pequeno sinal contra a fórmula, até 6 kHz e em 10 / 16 kHz. Perto do Nyquist do domínio sobreamostrado a bilinear
    // entorta o eixo de frequência (sem prewarp), e num filtro íngreme (tone no mínimo) isso vira décimos de dB: tolerância maior lá.
    struct SmallSignalError
    {
        static constexpr double lowLimit = 0.5, highLimit = 1.0;
        double low = 0.0, high = 0.0;
        void add (double f, double err) { double& w = f > 8000.0 ? high : low; w = juce::jmax (w, err); }
        bool ok (double scale = 1.0) const { return low < lowLimit * scale && high < highLimit * scale; }
        juce::String text() const { return juce::String (low, 2) + " dB até 6 kHz e "_u + juce::String (high, 2) + " dB em 10 e 16 kHz"; }
    };

    // Pico (V) e harmônicos de um seno de amplitude `amp` em f0, depois de 1 s (regime)
    struct Hot { float peakPos, peakNeg; double h1, h2, h3; };
    template <typename Fx>
    Hot hotSine (Fx& fx, double f0, double amp)
    {
        const auto y = run (fx, sine (f0, amp, (int) sr)).left;
        const size_t n = (size_t) std::lround (std::floor (0.5 * f0) / f0 * sr), from = y.size() - n;
        Hot h { 0.0f, 0.0f, amplitudeAt (y, from, n, f0), amplitudeAt (y, from, n, 2.0 * f0), amplitudeAt (y, from, n, 3.0 * f0) };
        for (size_t i = from; i < y.size(); ++i) { h.peakPos = juce::jmax (h.peakPos, y[i]); h.peakNeg = juce::jmax (h.peakNeg, -y[i]); }
        return h;
    }

    // L e R diferentes saem iguais a processar cada um sozinho; a troca mono -> estéreo -> mono não deixa rastro
    template <typename Fx>
    void checkStereo (const juce::String& name, Fx& fx, const std::function<void()>& setup)
    {
        auto runStereo = [&] (const Signal& l, const Signal& r)
        {
            juce::ScopedNoDenormals noDenormals;
            Result out;
            juce::AudioBuffer<float> buf (2, blockSize);
            for (size_t pos = 0; pos < l.size(); pos += blockSize)
            {
                const int len = (int) juce::jmin ((size_t) blockSize, l.size() - pos);
                for (int i = 0; i < len; ++i) { buf.setSample (0, i, l[pos + (size_t) i]); buf.setSample (1, i, r[pos + (size_t) i]); }
                juce::dsp::AudioBlock<float> block (buf);
                auto sub = block.getSubBlock (0, (size_t) len);
                juce::dsp::ProcessContextReplacing<float> ctx (sub);
                fx.process (ctx);
                for (int i = 0; i < len; ++i) { out.left.push_back (buf.getSample (0, i)); out.right.push_back (buf.getSample (1, i)); }
            }
            return out;
        };
        const int half = (int) sr / 2;
        const auto sl = sine (220.0, 0.1, 3 * half), sOther = sine (330.0, 0.05, 3 * half);
        Signal sr2 (sl);   // R = L, depois diferente no meio, depois igual de novo
        std::copy (sOther.begin() + half, sOther.begin() + 2 * half, sr2.begin() + half);
        setup();
        const auto st = runStereo (sl, sr2);
        setup();
        const auto monoL = run (fx, sl).left;
        setup();
        const auto monoR = run (fx, sr2).left;
        float errL = 0.0f, errR = 0.0f;
        for (size_t i = 0; i < sl.size(); ++i)
        {
            errL = juce::jmax (errL, std::abs (st.left[i] - monoL[i]));
            errR = juce::jmax (errR, std::abs (st.right[i] - monoR[i]));
        }
        check (errL < 1.0e-5f && errR < 1.0e-5f, name + ": estéreo: L e R (iguais, diferentes, iguais) = cada um sozinho (erro "_u + juce::String (juce::jmax (errL, errR), 7) + ")");
    }

    // Nenhuma alocação no process, nem ao mexer nos knobs (`wiggle (k)` mexe nos setters, dentro da janela contada)
    template <typename Fx>
    void checkNoAllocations (const juce::String& name, Fx& fx, const std::function<void (int)>& wiggle)
    {
        juce::ScopedNoDenormals noDenormals;
        juce::AudioBuffer<float> buf (2, blockSize);
        juce::dsp::AudioBlock<float> block (buf);
        juce::dsp::ProcessContextReplacing<float> ctx (block);
        const auto src = noise (blockSize, 0.5f);
        AllocCounter::allocs = 0;
        for (int k = 0; k < 600; ++k)
        {
            for (int i = 0; i < blockSize; ++i) { buf.setSample (0, i, src[(size_t) i]); buf.setSample (1, i, k % 3 == 0 ? src[(size_t) i] : -src[(size_t) i]); }
            AllocCounter::active = true;
            wiggle (k);
            fx.process (ctx);
            AllocCounter::active = false;
        }
        check (AllocCounter::allocs.load() == 0, name + ": 0 alocações no process, com L = R, L diferente de R e mexendo nos knobs ("_u + juce::String (AllocCounter::allocs.load()) + ")");
    }

    // CPU com L e R diferentes (depois de um efeito estéreo, o caso mais caro); o L = R vem do reportCpu
    template <typename Fx>
    void reportCpuStereo (const juce::String& name, Fx& fx, double limit = 0.15)
    {
        juce::ScopedNoDenormals noDenormals;
        juce::AudioBuffer<float> buf (2, blockSize);
        const auto src = noise (blockSize, 0.5f);
        juce::dsp::AudioBlock<float> block (buf);
        juce::dsp::ProcessContextReplacing<float> ctx (block);
        auto fill = [&] { for (int i = 0; i < blockSize; ++i) { buf.setSample (0, i, src[(size_t) i]); buf.setSample (1, i, src[(size_t) (blockSize - 1 - i)]); } };
        for (int i = 0; i < 2000; ++i) { fill(); fx.process (ctx); }
        constexpr int iterations = 20000;
        double total = 0.0;
        for (int i = 0; i < iterations; ++i)
        {
            fill();
            const auto t0 = juce::Time::getHighResolutionTicks();
            fx.process (ctx);
            total += (double) (juce::Time::getHighResolutionTicks() - t0);
        }
        const double us = juce::Time::highResolutionTicksToSeconds ((juce::int64) total) * 1.0e6 / iterations, budgetUs = blockSize / sr * 1.0e6;
        std::cout << "  CPU " << name.toRawUTF8() << " (L e R diferentes, " << sr / 1000.0 << " kHz): " << std::fixed << std::setprecision (2) << us << " us/bloco ("
                  << 100.0 * us / budgetUs << " % do orçamento do bloco)" << std::endl;
        check (withinTime (us < budgetUs * limit), name + ": CPU com L e R diferentes abaixo de " + juce::String (juce::roundToInt (limit * 100.0)) + " % do bloco");
    }

    // CPU com os knobs sempre em rampa e L e R diferentes (o pior caso: os coeficientes são recalculados a cada amostra do host
    // e os dois canais rodam)
    template <typename Fx>
    void reportCpuMoving (const juce::String& name, Fx& fx, const std::function<void (int)>& wiggle, double limit = 0.15)
    {
        juce::ScopedNoDenormals noDenormals;
        juce::AudioBuffer<float> buf (2, blockSize);
        const auto src = noise (blockSize, 0.5f);
        juce::dsp::AudioBlock<float> block (buf);
        juce::dsp::ProcessContextReplacing<float> ctx (block);
        auto fill = [&] { for (int i = 0; i < blockSize; ++i) { buf.setSample (0, i, src[(size_t) i]); buf.setSample (1, i, src[(size_t) (blockSize - 1 - i)]); } };
        for (int i = 0; i < 2000; ++i) { fill(); wiggle (i); fx.process (ctx); }
        constexpr int iterations = 10000;
        double total = 0.0;
        for (int i = 0; i < iterations; ++i)
        {
            fill();
            wiggle (i);
            const auto t0 = juce::Time::getHighResolutionTicks();
            fx.process (ctx);
            total += (double) (juce::Time::getHighResolutionTicks() - t0);
        }
        const double us = juce::Time::highResolutionTicksToSeconds ((juce::int64) total) * 1.0e6 / iterations, budgetUs = blockSize / sr * 1.0e6;
        std::cout << "  CPU " << name.toRawUTF8() << " (knobs em rampa, L e R diferentes, " << sr / 1000.0 << " kHz): " << std::fixed << std::setprecision (2) << us << " us/bloco ("
                  << 100.0 * us / budgetUs << " % do orçamento do bloco)" << std::endl;
        check (withinTime (us < budgetUs * limit), name + ": CPU com os knobs em rampa abaixo de " + juce::String (juce::roundToInt (limit * 100.0)) + " % do bloco");
    }

    // Seno de 10 V, ruído e impulso: finito e preso pela alimentação (`limit` em V)
    template <typename Fx>
    bool survives (Fx& fx, float limit)
    {
        return finiteAndBounded (run (fx, sine (997.0, 10.0, 4800)).left, limit) && finiteAndBounded (run (fx, noise (4800, 1.0f)).left, limit)
            && finiteAndBounded (run (fx, impulse (1024)).left, limit);
    }

    // Aliasing de um seno de 0,25 V com os knobs no máximo (o pior caso), a 3 fundamentais que não dividem a taxa (os harmônicos
    // dobrados não caem em cima dos harmônicos): 1,23 kHz (nota aguda realista), 2,21 e 3,31 kHz (extremo). Janela de 3 s para assentar.
    template <typename Fx>
    std::array<double, 3> measureAliasing (Fx& fx, const std::function<void()>& setup, double limitHz)
    {
        std::array<double, 3> a {};
        int i = 0;
        for (const double nominal : { 1230.0, 2210.0, 3310.0 })
        {
            const double bin = sr / 4800.0, f0 = std::round (nominal / bin) * bin;   // na grade da janela do aliasingDb (a 48 kHz já é)
            setup();
            a[(size_t) i++] = aliasingDb (run (fx, sine (f0, 0.25, (int) (3.0 * sr))).left, f0, limitHz);
        }
        return a;
    }

    template <typename Fx>
    void checkAliasing (const juce::String& name, Fx& fx, const std::function<void()>& setup, int factor, double slackDb = 0.0, double limitHz = 0.0)
    {
        const auto a = measureAliasing (fx, setup, limitHz);
        check (a[0] < -50.0 + slackDb && a[1] < -40.0 + slackDb && a[2] < -35.0 + slackDb, name + ": aliasing com o ganho no máximo e 0,25 V: 1,23 kHz "_u + juce::String (a[0], 1) + " dB, 2,21 kHz "
                                                            + juce::String (a[1], 1) + " dB, 3,31 kHz " + juce::String (a[2], 1) + " dB (oversampling " + juce::String (factor) + "x)" + (limitHz > 0.0 ? ", até "_u + juce::String (limitHz / 1000.0, 0) + " kHz" : juce::String())
                                                            + (slackDb > 0.0 ? ", folga de " + juce::String (slackDb, 0) + " dB" : juce::String()));
    }

    // Limites próprios, em dB, para 1,23 / 2,21 / 3,31 kHz (cada um 2 dB acima do medido, ver o Cruncher): a folga uniforme dos limites padrão deixava passar uma regressão de ~10 dB
    // nas frequências em que o resultado não é o pior caso.
    template <typename Fx>
    void checkAliasingLimits (const juce::String& name, Fx& fx, const std::function<void()>& setup, int factor, const std::array<double, 3>& limits, double limitHz)
    {
        const auto a = measureAliasing (fx, setup, limitHz);
        check (a[0] < limits[0] && a[1] < limits[1] && a[2] < limits[2],
               name + ": aliasing com o ganho no máximo e 0,25 V: 1,23 kHz "_u + juce::String (a[0], 1) + " dB (limite " + juce::String (limits[0], 1) + "), 2,21 kHz " + juce::String (a[1], 1) + " dB (" + juce::String (limits[1], 1)
                   + "), 3,31 kHz " + juce::String (a[2], 1) + " dB (" + juce::String (limits[2], 1) + ") (oversampling " + juce::String (factor) + "x), até "_u + juce::String (limitHz / 1000.0, 0) + " kHz");
    }

    // Mexer num knob não pode deixar transitório além do que o próprio ganho em movimento faz. Referência quase estática: um seno
    // de pequeno sinal (linear, sem clipe) cuja amplitude e fase seguem a resposta do circuito no valor do knob a cada amostra
    // (a rampa de 50 ms é linear no knob). O desvio máximo, em janelas de um período, relativo ao nível local da referência,
    // mede o transitório dos estados: o ganho que sobe monotonicamente não gera desvio, estado mal convertido gera.
    // `response (g)` = resposta complexa do circuito em f com o knob em g; `setKnob (g)` põe o knob; a fase absoluta (latência do
    // oversampling) sai da rodada em regime no valor final.
    template <typename Fx>
    double quasiStaticDeviation (Fx& fx, const std::function<void (double)>& setKnob, double from, double to,
                                 const std::function<Cx (double)>& response, double f, double amp)
    {
        constexpr int changeBlock = 60, rampSamples = 2400;
        const size_t changeAt = (size_t) changeBlock * blockSize, total = changeAt + rampSamples + 4000;
        const auto in = sine (f, amp, (int) total);

        setKnob (to);
        fx.prepare ({ sr, (juce::uint32) blockSize, 2 });
        const auto settled = run (fx, sine (f, amp, (int) sr)).left;
        const double phase0 = std::arg (gainAt (settled, f, amp)) - std::arg (response (to));

        setKnob (from);
        fx.prepare ({ sr, (juce::uint32) blockSize, 2 });
        const auto y = run (fx, in, [&] (int blk) { if (blk == changeBlock) setKnob (to); }).left;

        const size_t win = (size_t) std::lround (sr / f);
        double worst = 0.0;
        for (size_t start = changeAt - 2 * win; start + win <= total; start += win / 2)
        {
            double dev = 0.0, refPower = 0.0;
            for (size_t i = start; i < start + win; ++i)
            {
                const double g = from + (to - from) * juce::jlimit (0.0, 1.0, ((double) i - (double) changeAt) / rampSamples);
                const Cx h = response (g);
                const double ref = amp * std::abs (h) * std::sin (2.0 * pi * f * (double) i / sr + std::arg (h) + phase0), d = y[i] - ref;
                dev += d * d;
                refPower += ref * ref;
            }
            worst = juce::jmax (worst, std::sqrt (dev / juce::jmax (refPower, 1.0e-30)));
        }
        return worst;
    }


    template <typename Fx>
    void checkQuasiStatic (const juce::String& what, Fx& fx, const std::function<void (double)>& setKnob, double from, double to,
                           const std::function<Cx (double)>& response, double amp, double limit)
    {
        const double dev = quasiStaticDeviation (fx, setKnob, from, to, response, 220.0, amp);
        std::cout << std::fixed << std::setprecision (4) << "    desvio da referência quase estática, " << what << ": " << dev << std::endl;
        check (dev < limit, what + ": transitório do knob dentro do limite ("_u + juce::String (dev, 3) + " < " + juce::String (limit, 3) + ")");
    }

    // Latência informada = atraso real: o pico do impulso (com o circuito aberto: ganho mínimo e tone no máximo, para o atraso do
    // próprio circuito ser pequeno) cai na latência do oversampling, +-2 amostras, como no Green Drive
    template <typename Fx>
    void checkLatency (const juce::String& name, Fx& fx, int slack = 2)
    {
        const auto imp = run (fx, impulse (2048)).left;
        size_t peakAt = 0;
        for (size_t i = 0; i < imp.size(); ++i)
            if (std::abs (imp[i]) > std::abs (imp[peakAt])) peakAt = i;
        check (fx.getLatencySamples() > 0 && std::abs ((int) peakAt - fx.getLatencySamples()) <= slack,
               name + ": pico do impulso em "_u + juce::String ((int) peakAt) + ", latência informada "_u + juce::String (fx.getLatencySamples()) + " (+-" + juce::String (slack) + ")");
    }

    // Latência medida pela fase de um seno de pequeno sinal em `f` (baixa) contra a resposta do circuito (`response`, que não tem atraso): o que sobra é o atraso
    // puro do oversampling, em amostras e com fração. Vale para o pedal com a mesma `response` que `smallSignalDb` compara (fx já preparado).
    template <typename Fx>
    double measuredLatency (Fx& fx, double f, double amp, Cx response)
    {
        const double dphi = std::arg (gainAt (run (fx, sine (f, amp, (int) sr)).left, f, amp) / response);   // = -2 pi f latência / taxa (módulo 2 pi)
        return -dphi * sr / (2.0 * pi * f);
    }

    // NaN e Inf na entrada, e NaN num knob (o host pode mandar): a saída fica finita e, depois, volta ao que seria sem a falha
    template <typename Fx>
    void checkNonFinite (const juce::String& name, Fx& fx, const std::function<void()>& setup, const std::function<void (float)>& setKnob, float goodKnob, float quietLimit = 1.0e-4f)
    {
        const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
        const auto clean = sine (220.0, 0.05, 2 * (int) sr);
        auto dirty = clean;
        for (size_t i = 1000; i < 1300; ++i)
            dirty[i] = i % 3 == 0 ? nan : i % 3 == 1 ? inf : -inf;
        setup();
        const auto ref = run (fx, clean).left;
        setup();
        const auto input = run (fx, dirty).left;

        setup();
        run (fx, sine (220.0, 0.05, 4800));
        setKnob (nan);
        const auto knob = run (fx, sine (220.0, 0.05, 4800)).left;
        setKnob (goodKnob);
        const auto quiet = run (fx, Signal ((size_t) sr / 4, 0.0f)).left;   // silêncio logo depois: o estado de recuperação tem de ser o de repouso do pedal
        const auto after = run (fx, clean).left;

        auto tailError = [&] (const Signal& y) { float e = 0.0f; for (size_t i = y.size() - 4800; i < y.size(); ++i) e = juce::jmax (e, std::abs (y[i] - ref[i])); return e; };
        float peak = 0.0f;
        for (size_t i = ref.size() - 4800; i < ref.size(); ++i) peak = juce::jmax (peak, std::abs (ref[i]));
        const float inErr = tailError (input), knobErr = tailError (after);
        // O transitório de depois do NaN no knob (não só a cauda): o estado de recuperação é o de repouso do pedal, então o silêncio de entrada dá silêncio de saída
        // assim que o knob termina a rampa de 50 ms (contada aqui até 70 ms). Um estado zerado, em pedal cujo repouso não é zero (o booster do Yellow a 62 dB de
        // ganho), recarregaria os capacitores por ~100 ms e daria um estouro.
        float quietPeak = 0.0f;
        for (size_t i = (size_t) (0.07 * sr); i < quiet.size(); ++i) quietPeak = juce::jmax (quietPeak, std::abs (quiet[i]));
        check (finiteAndBounded (input, 1000.0f) && finiteAndBounded (knob, 1000.0f) && inErr < 0.01f * peak && knobErr < 0.01f * peak && quietPeak < quietLimit,
               name + ": NaN/Inf na entrada e NaN no knob: saída finita e recupera (erro depois "_u + juce::String (inErr / peak, 5) + " e " + juce::String (knobErr / peak, 5)
                    + " do pico; silêncio de entrada depois do knob NaN: saída até "_u + juce::String (quietPeak, 7) + " V)");
    }

    // BB Drive (Marshall Bluesbreaker modelado do circuito, TBX-712) ---------------------------------
    void testBBDrive()
    {
        std::cout << "BB Drive (Bluesbreaker)" << std::endl;
        BBDrive p;
        auto setup = [&] (float gain, float tone, float volume)
        {
            p.setGain (gain); p.setTone (tone); p.setVolume (volume);
            p.prepare ({ sr, (juce::uint32) blockSize, 2 });
        };

        // 1. Pequeno sinal = a fórmula do circuito (entrada, 2 estágios, filtro de 6,8 k, tone e volume)
        SmallSignalError worst;
        for (const auto& [gain, tone] : { std::pair { 0.0f, 0.5f }, { 0.5f, 0.5f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.5f, 1.0f } })
            for (double f : { 40.0, 100.0, 300.0, 720.0, 1500.0, 3000.0, 6000.0, 10000.0, 16000.0 })
            {
                setup (gain, tone, 1.0f);
                const double got = smallSignalDb (p, f), want = toDb (std::abs (BBDrive::linearResponse (f, gain, tone, 1.0f)));
                worst.add (f, std::abs (got - want));
                if (std::abs (got - want) > 0.5) std::cout << "    gain " << gain << " tone " << tone << " " << f << " Hz: " << got << " dB, fórmula " << want << std::endl;
            }
        check (worst.ok(), "pequeno sinal igual à fórmula do esquema (5 ajustes x 9 frequências até 16 kHz, erro máx. "_u + worst.text() + ")");

        // 2. O que define o BB: o estágio 1 só dá ganho nos agudos (sem graves), e o Gain mexe nos dois estágios (1 x 2 a 22 x 22)
        setup (1.0f, 1.0f, 1.0f);
        const double hi = smallSignalDb (p, 3000.0), lo = smallSignalDb (p, 100.0);
        check (hi - lo > 12.0, "gain no máximo: 3 kHz "_u + juce::String (hi - lo, 1) + " dB acima de 100 Hz (estágio 1 sem ganho nos graves)"_u);
        setup (0.0f, 1.0f, 1.0f);
        const double minGain = smallSignalDb (p, 1500.0);
        setup (1.0f, 1.0f, 1.0f);
        const double maxGain = smallSignalDb (p, 1500.0);
        std::cout << "    1,5 kHz: gain 0 = " << minGain << " dB, gain 1 = " << maxGain << " dB" << std::endl;
        check (maxGain - minGain > 30.0 && maxGain - minGain < 50.0, "gain 0 -> 1 em 1,5 kHz: "_u + juce::String (maxGain - minGain, 1) + " dB (estágio 2 de 2 a 22 e o estágio 1 de 1 a ~18)"_u);
        setup (0.5f, 0.0f, 1.0f);
        const double dark = smallSignalDb (p, 4000.0);
        setup (0.5f, 1.0f, 1.0f);
        const double bright = smallSignalDb (p, 4000.0);
        check (bright - dark > 4.0, "tone 0 -> 1: 4 kHz sobe "_u + juce::String (bright - dark, 1) + " dB");
        setup (0.5f, 0.5f, 1.0f);
        const double v1 = smallSignalDb (p, 1000.0);
        setup (0.5f, 0.5f, 0.5f);
        const double vh = smallSignalDb (p, 1000.0);
        check (std::abs ((vh - v1) + 20.0) < 0.1, "volume 0,5: "_u + juce::String (vh - v1, 2) + " dB (pot A: 10 % no meio do curso)");
        setup (0.5f, 0.5f, 0.0f);
        check (rms (run (p, sine (300.0, 0.2, 9600)).left, 4800, 4800) < 1.0e-6, "volume 0: mudo"_u);

        // 3. Clipagem: diodos em série (limiar ~1,2 V) na realimentação do estágio 2, simétrica, e só com muito gain
        setup (1.0f, 1.0f, 1.0f);
        const auto hot = hotSine (p, 200.0, 0.25);
        std::cout << "    200 Hz, 0,25 V, gain máx.: pico +" << hot.peakPos << " / -" << hot.peakNeg << " V, 2º " << toDb (hot.h2 / hot.h1) << " dB, 3º " << toDb (hot.h3 / hot.h1) << " dB" << std::endl;
        check (toDb (hot.h2 / hot.h1) < -40.0 && toDb (hot.h3 / hot.h1) > -35.0, "seno de 0,25 V no gain máximo: 2º harmônico "_u + juce::String (toDb (hot.h2 / hot.h1), 1)
                                                                        + " dB, 3º "_u + juce::String (toDb (hot.h3 / hot.h1), 1) + " dB (simétrico)"_u);
        check (hot.peakPos > 0.8f && hot.peakPos < 3.6f && std::abs (hot.peakPos - hot.peakNeg) < 0.05f * hot.peakPos,
               "saída presa pelos diodos (1,2 V + 6,8 k): pico "_u + juce::String (hot.peakPos, 2) + " V");
        float last = -1.0f;
        bool rising = true;
        for (float gain : { 0.0f, 0.5f, 1.0f })
        {
            setup (gain, 1.0f, 1.0f);
            const float thd = thdRatio (run (p, sine (300.0, 0.05, (int) sr)).left, 300.0);
            rising = rising && thd > last;
            last = thd;
        }
        check (rising, "THD sobe com o gain (0, 0,5, 1) num seno de 50 mV"_u);

        // 4. Robustez, DC, latência e estalo
        bool ok = true;
        for (float gain : { 0.0f, 1.0f })
            for (float tone : { 0.0f, 1.0f })
            {
                setup (gain, tone, 1.0f);
                ok = ok && survives (p, 5.0f);
            }
        check (ok, "seno de 10 V, ruído e impulso nos extremos: sem NaN/Inf, preso pela alimentação do op-amp"_u);
        setup (0.5f, 0.5f, 1.0f);
        const auto dc = run (p, Signal ((size_t) sr, 0.5f)).left;
        check (std::abs (dc.back()) < 1.0e-3f, "DC na entrada não passa (acoplamentos): "_u + juce::String (dc.back(), 5));
        check (p.getLatencySamples() > 0, "oversampling informa latência: "_u + juce::String (p.getLatencySamples()) + " amostras");
        const auto guitarish = sine (220.0, 0.02, 24000);
        checkNoClick ("BB Drive: gain 0 -> 1", p, guitarish, [&] { p.setGain (0.0f); p.setTone (0.5f); p.setVolume (1.0f); }, [&] { p.setGain (1.0f); });
        checkNoClick ("BB Drive: tone 0 -> 1", p, guitarish, [&] { p.setGain (0.5f); p.setTone (0.0f); p.setVolume (1.0f); }, [&] { p.setTone (1.0f); });
        checkNoClick ("BB Drive: volume 0,3 -> 1", p, guitarish, [&] { p.setGain (0.5f); p.setTone (0.5f); p.setVolume (0.3f); }, [&] { p.setVolume (1.0f); });
        for (const auto& [from, to] : { std::pair { 0.0, 1.0 }, { 1.0, 0.0 } })
        {
            const auto what = juce::String (from, 0) + " -> " + juce::String (to, 0);
            checkQuasiStatic ("BB Drive gain "_u + what, p, [&] (double g) { p.setGain ((float) g); p.setTone (0.5f); p.setVolume (1.0f); }, from, to,
                              [] (double g) { return BBDrive::linearResponse (220.0, (float) g, 0.5f, 1.0f); }, 1.0e-4, 0.25);   // o resto é o atraso real do circuito
            checkQuasiStatic ("BB Drive tone "_u + what, p, [&] (double t) { p.setGain (0.5f); p.setTone ((float) t); p.setVolume (1.0f); }, from, to,
                              [] (double t) { return BBDrive::linearResponse (220.0, 0.5f, (float) t, 1.0f); }, 1.0e-4, 0.02);   // tone é rápido: quase estático
        }
        setup (0.0f, 1.0f, 1.0f);
        checkLatency ("BB Drive", p);
        checkNonFinite ("BB Drive", p, [&] { setup (0.5f, 0.5f, 1.0f); }, [&] (float k) { p.setGain (k); }, 0.5f);

        // 5. Estéreo, alocação, CPU, aliasing
        checkStereo ("BB Drive", p, [&] { setup (1.0f, 0.5f, 1.0f); });
        setup (0.5f, 0.5f, 0.5f);
        checkNoAllocations ("BB Drive", p, [&] (int k) { p.setGain ((float) (k % 11) / 10.0f); p.setTone ((float) (k % 7) / 6.0f); p.setVolume ((float) (k % 5) / 4.0f); });
        setup (1.0f, 1.0f, 1.0f);
        reportCpu ("BB Drive (L = R)", p);
        setup (1.0f, 1.0f, 1.0f);
        reportCpuStereo ("BB Drive", p);
        setup (0.5f, 0.5f, 0.5f);
        reportCpuMoving ("BB Drive", p, [&] (int k) { const float v = k % 2 == 0 ? 0.2f : 0.8f; p.setGain (v); p.setTone (v); p.setVolume (v); });
        std::cout << "    memória: " << sizeof (BBDrive) << " bytes por instância no objeto, fora os buffers do oversampling (~ " << (1 << bbDriveOsOrder) * 4 * 2 * 3 / 2
                  << " bytes por amostra do bloco máximo)" << std::endl;
        checkAliasing ("BB Drive", p, [&] { setup (1.0f, 1.0f, 1.0f); }, 1 << bbDriveOsOrder);
    }

    // Centauro (Klon Centaur modelado do circuito, TBX-712) -----------------------------------------
    void testCentauro()
    {
        std::cout << "Centauro (Klon Centaur)" << std::endl;
        Centauro p;
        auto setup = [&] (float gain, float treble, float output)
        {
            p.setGain (gain); p.setTreble (treble); p.setOutput (output);
            p.prepare ({ sr, (juce::uint32) blockSize, 2 });
        };

        // 1. Pequeno sinal = a fórmula do circuito (buffer, 3 caminhos, soma, treble e output)
        SmallSignalError worst;
        for (const auto& [gain, treble] : { std::pair { 0.0f, 0.5f }, { 0.5f, 0.5f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.5f, 1.0f } })
            for (double f : { 40.0, 100.0, 300.0, 720.0, 1500.0, 3000.0, 6000.0, 10000.0, 16000.0 })
            {
                setup (gain, treble, 1.0f);
                const double got = smallSignalDb (p, f, 3.0e-5), want = toDb (std::abs (Centauro::linearResponse (f, gain, treble, 1.0f)));
                worst.add (f, std::abs (got - want));
                if (std::abs (got - want) > 0.5) std::cout << "    gain " << gain << " treble " << treble << " " << f << " Hz: " << got << " dB, fórmula " << want << std::endl;
            }
        check (worst.ok(), "pequeno sinal igual à fórmula do esquema (5 ajustes x 9 frequências até 16 kHz, erro máx. "_u + worst.text() + ")");

        // 2. O que define o Klon: o caminho limpo soma com o clipado. Com sinal alto o clipado satura e o limpo continua linear.
        //    Tira-se da saída o limpo (pela fórmula) e sobra o que o clipe deixou passar.
        constexpr double f1k = 1000.0;
        const Cx clean = Centauro::cleanResponse (f1k, 0.5f, 0.5f, 1.0f);
        double clip[3] {};
        int idx = 0;
        for (const double amp : { 0.5, 1.0, 2.0 })
        {
            setup (0.5f, 0.5f, 1.0f);
            clip[idx++] = std::abs (gainAt (run (p, sine (f1k, amp, (int) sr)).left, f1k, amp) - clean) * amp;
        }
        std::cout << "    1 kHz, gain 0,5: parte clipada (V) com 0,5 / 1 / 2 V na entrada = " << clip[0] << " / " << clip[1] << " / " << clip[2]
                  << "; limpo (pela fórmula) = " << std::abs (clean) << " x a entrada" << std::endl;
        check (clip[2] < 1.6 * clip[0] && clip[2] > clip[0], "sinal 4x maior: a parte clipada cresce só "_u + juce::String (clip[2] / clip[0], 2) + "x (satura), a limpa 4x (soma limpo + clipado)");
        setup (0.5f, 0.5f, 1.0f);
        const double small = std::abs (Centauro::linearResponse (f1k, 0.5f, 0.5f, 1.0f)), big = std::abs (gainAt (run (p, sine (f1k, 2.0, (int) sr)).left, f1k, 2.0));
        check (big < 0.3 * small, "ganho cai de "_u + juce::String (toDb (small), 1) + " dB (pequeno sinal) para " + juce::String (toDb (big), 1) + " dB com 2 V: o clipe comprime, o limpo fica");
        setup (0.5f, 0.0f, 1.0f);
        const double t0 = smallSignalDb (p, 5000.0, 3.0e-5), l0 = smallSignalDb (p, 100.0, 3.0e-5);
        setup (0.5f, 1.0f, 1.0f);
        const double t1 = smallSignalDb (p, 5000.0, 3.0e-5), l1 = smallSignalDb (p, 100.0, 3.0e-5);
        check (t1 - t0 > 20.0 && std::abs (l1 - l0) < 1.0, "treble 0 -> 1: 5 kHz sobe "_u + juce::String (t1 - t0, 1) + " dB, 100 Hz muda " + juce::String (l1 - l0, 2) + " dB (shelving de 408 Hz)");
        setup (0.0f, 0.5f, 1.0f);
        const double g0 = smallSignalDb (p, 1000.0, 3.0e-5);
        setup (1.0f, 0.5f, 1.0f);
        const double g1 = smallSignalDb (p, 1000.0, 3.0e-5);
        check (g1 - g0 > 20.0 && g1 - g0 < 40.0, "gain 0 -> 1 em 1 kHz: "_u + juce::String (g0, 1) + " -> " + juce::String (g1, 1) + " dB (+" + juce::String (g1 - g0, 1) + ")");
        setup (0.5f, 0.5f, 0.5f);
        const double o5 = smallSignalDb (p, 1000.0, 3.0e-5);
        setup (0.5f, 0.5f, 1.0f);
        const double o1 = smallSignalDb (p, 1000.0, 3.0e-5);
        setup (0.5f, 0.5f, 0.0f);
        check (std::abs (o5 - o1 + 6.2) < 0.2 && rms (run (p, sine (300.0, 0.2, 9600)).left, 4800, 4800) < 1.0e-6,
              "output 0,5: "_u + juce::String (o5 - o1, 1) + " dB do máximo (pot linear, com a carga); output 0: mudo"_u);
        setup (0.0f, 0.5f, 1.0f);   // o Klon no Gain mínimo é um boost limpo: o op-amp do clipe fica mudo
        const float cleanThd = thdRatio (run (p, sine (300.0, 0.25, (int) sr)).left, 300.0);
        check (cleanThd < 1.0e-3f, "gain 0: sem distorção com 0,25 V (THD "_u + juce::String (100.0f * cleanThd, 3) + " %)");

        // 3. Clipagem dos diodos de germânio (simétrica) e o limite da alimentação da soma (+-12 V)
        setup (1.0f, 0.5f, 1.0f);
        const auto hot = hotSine (p, 200.0, 0.25);
        std::cout << "    200 Hz, 0,25 V, gain máx.: pico +" << hot.peakPos << " / -" << hot.peakNeg << " V, 2º " << toDb (hot.h2 / hot.h1) << " dB, 3º " << toDb (hot.h3 / hot.h1) << " dB" << std::endl;
        check (toDb (hot.h2 / hot.h1) < -40.0 && toDb (hot.h3 / hot.h1) > -35.0, "seno de 0,25 V no gain máximo: 2º harmônico "_u + juce::String (toDb (hot.h2 / hot.h1), 1)
                                                                        + " dB, 3º "_u + juce::String (toDb (hot.h3 / hot.h1), 1) + " dB (simétrico)"_u);
        check (hot.peakPos > 1.0f && hot.peakPos < 12.5f, "pico de saída "_u + juce::String (hot.peakPos, 2) + " V, dentro da alimentação de +18 / -9 V"_u);
        float last = -1.0f;
        bool rising = true;
        for (float gain : { 0.0f, 0.5f, 1.0f })
        {
            setup (gain, 0.5f, 1.0f);
            const float thd = thdRatio (run (p, sine (300.0, 0.05, (int) sr)).left, 300.0);
            rising = rising && thd > last;
            last = thd;
        }
        check (rising, "THD sobe com o gain (0, 0,5, 1) num seno de 50 mV"_u);

        // 4. Robustez, DC, latência e estalo
        bool ok = true;
        for (float gain : { 0.0f, 1.0f })
            for (float treble : { 0.0f, 1.0f })
            {
                setup (gain, treble, 1.0f);
                ok = ok && survives (p, 20.0f);   // +-12 V da alimentação e a ondulação dos filtros (ruído branco de 1 V com o Treble no máximo: 16,8 V)
            }
        check (ok, "seno de 10 V, ruído e impulso nos extremos: sem NaN/Inf, preso pela alimentação (até 20 V com a ondulação dos filtros)"_u);
        setup (0.5f, 0.5f, 1.0f);
        const auto dc = run (p, Signal ((size_t) sr, 0.5f)).left;
        check (std::abs (dc.back()) < 1.0e-3f, "DC na entrada não passa (acoplamentos): "_u + juce::String (dc.back(), 5));
        check (p.getLatencySamples() > 0, "oversampling informa latência: "_u + juce::String (p.getLatencySamples()) + " amostras");
        const auto guitarish = sine (220.0, 0.02, 24000);
        checkNoClick ("Centauro: gain 0 -> 1", p, guitarish, [&] { p.setGain (0.0f); p.setTreble (0.5f); p.setOutput (0.5f); }, [&] { p.setGain (1.0f); });
        checkNoClick ("Centauro: treble 0 -> 1", p, guitarish, [&] { p.setGain (0.5f); p.setTreble (0.0f); p.setOutput (0.5f); }, [&] { p.setTreble (1.0f); });
        checkNoClick ("Centauro: output 0,3 -> 1", p, guitarish, [&] { p.setGain (0.5f); p.setTreble (0.5f); p.setOutput (0.3f); }, [&] { p.setOutput (1.0f); });
        // Gain: o ganho do circuito muda 30 dB em 50 ms e o circuito tem constantes de tempo de ms, então parte do desvio é real (com a
        // rampa 10x mais lenta o desvio cai a 1/5); a forma direta II transposta dava 0,41 / 1,32 e a direta I dá 0,29 / 0,51
        for (const auto& [from, to, limit] : { std::tuple { 0.0, 1.0, 0.6 }, { 1.0, 0.0, 0.8 } })
        {
            const auto what = juce::String (from, 0) + " -> " + juce::String (to, 0);
            checkQuasiStatic ("Centauro gain "_u + what, p, [&] (double g) { p.setGain ((float) g); p.setTreble (0.5f); p.setOutput (0.5f); }, from, to,
                              [] (double g) { return Centauro::linearResponse (220.0, (float) g, 0.5f, 0.5f); }, 3.0e-5, limit);
            checkQuasiStatic ("Centauro treble "_u + what, p, [&] (double t) { p.setGain (0.5f); p.setTreble ((float) t); p.setOutput (0.5f); }, from, to,
                              [] (double t) { return Centauro::linearResponse (220.0, 0.5f, (float) t, 0.5f); }, 3.0e-5, 0.01);   // forma direta II transposta: 0,03
        }
        setup (0.0f, 1.0f, 1.0f);
        checkLatency ("Centauro", p);
        checkNonFinite ("Centauro", p, [&] { setup (0.5f, 0.5f, 0.5f); }, [&] (float k) { p.setGain (k); }, 0.5f);

        // 5. Estéreo, alocação, CPU, aliasing
        checkStereo ("Centauro", p, [&] { setup (1.0f, 0.5f, 0.5f); });
        setup (0.5f, 0.5f, 0.5f);
        checkNoAllocations ("Centauro", p, [&] (int k) { p.setGain ((float) (k % 11) / 10.0f); p.setTreble ((float) (k % 7) / 6.0f); p.setOutput ((float) (k % 5) / 4.0f); });
        setup (1.0f, 1.0f, 0.5f);
        reportCpu ("Centauro (L = R)", p);
        setup (1.0f, 1.0f, 0.5f);
        reportCpuStereo ("Centauro", p);
        setup (0.5f, 0.5f, 0.5f);
        reportCpuMoving ("Centauro", p, [&] (int k) { const float v = k % 2 == 0 ? 0.2f : 0.8f; p.setGain (v); p.setTreble (v); p.setOutput (v); });
        std::cout << "    memória: " << sizeof (Centauro) << " bytes por instância no objeto, fora os buffers do oversampling (~ " << (1 << centauroOsOrder) * 4 * 2 * 3 / 2
                  << " bytes por amostra do bloco máximo)" << std::endl;
        checkAliasing ("Centauro", p, [&] { setup (1.0f, 1.0f, 0.5f); }, 1 << centauroOsOrder);
    }

    // ODC (Fulltone OCD modelado do circuito, TBX-712) ---------------------------------------------
    void testODC()
    {
        std::cout << "ODC (Fulltone OCD)" << std::endl;
        ODC p;
        auto setup = [&] (float drive, float tone, float volume, bool hp = true)
        {
            p.setDrive (drive); p.setTone (tone); p.setVolume (volume); p.setHighPeak (hp);
            p.prepare ({ sr, (juce::uint32) blockSize, 2 });
        };

        // 1. Pequeno sinal = a fórmula do circuito (os dois op-amps, o filtro do clipe, a chave HP/LP, o tone e o volume)
        SmallSignalError worst;
        struct Setting { float drive, tone; bool hp; };
        for (const auto& c : { Setting { 0.0f, 0.5f, true }, { 0.5f, 0.5f, true }, { 1.0f, 0.0f, false }, { 1.0f, 1.0f, true }, { 0.5f, 1.0f, false } })
            for (double f : { 40.0, 100.0, 300.0, 720.0, 1500.0, 3000.0, 6000.0, 10000.0, 16000.0 })
            {
                setup (c.drive, c.tone, 1.0f, c.hp);
                const double got = smallSignalDb (p, f, 5.0e-5), want = toDb (std::abs (ODC::linearResponse (f, c.drive, c.tone, 1.0f, c.hp)));
                worst.add (f, std::abs (got - want));
                if (std::abs (got - want) > 0.5) std::cout << "    drive " << c.drive << " tone " << c.tone << (c.hp ? " HP " : " LP ") << f << " Hz: " << got << " dB, fórmula " << want << std::endl;
            }
        check (worst.ok(), "pequeno sinal igual à fórmula do esquema (5 ajustes x 9 frequências até 16 kHz, erro máx. "_u + worst.text() + ")");

        // 2. O que define o OCD: mid hump do op-amp 1, chave HP/LP, clipe assimétrico por MOSFET
        setup (1.0f, 1.0f, 1.0f);
        double peakDb = -200.0, peakHz = 0.0;
        for (const double f : { 100.0, 200.0, 300.0, 500.0, 700.0, 1000.0, 1500.0, 2000.0, 4000.0, 8000.0 })
            if (const double g = smallSignalDb (p, f, 5.0e-5); g > peakDb) { peakDb = g; peakHz = f; }
        check (peakHz >= 300.0 && peakHz <= 1500.0, "drive e tone no máximo: o ganho máximo ("_u + juce::String (peakDb, 1) + " dB) fica em " + juce::String (peakHz, 0) + " Hz (mid hump, não nos graves nem nos agudos)"_u);
        setup (0.0f, 0.5f, 1.0f);
        const double dMin = smallSignalDb (p, 1000.0, 5.0e-5);
        setup (1.0f, 0.5f, 1.0f);
        const double dMax = smallSignalDb (p, 1000.0, 5.0e-5);
        check (dMax - dMin > 20.0 && dMax - dMin < 45.0, "drive 0 -> 1 em 1 kHz: +"_u + juce::String (dMax - dMin, 1) + " dB");
        setup (0.5f, 0.5f, 1.0f, true);
        const double hp1k = smallSignalDb (p, 1000.0, 5.0e-5), hp4k = smallSignalDb (p, 4000.0, 5.0e-5);
        setup (0.5f, 0.5f, 1.0f, false);
        const double lp1k = smallSignalDb (p, 1000.0, 5.0e-5), lp4k = smallSignalDb (p, 4000.0, 5.0e-5);
        check (hp1k - lp1k > 3.0 && (hp4k - lp4k) > (hp1k - lp1k) - 0.1, "HP x LP: HP "_u + juce::String (hp1k - lp1k, 1) + " dB mais alto em 1 kHz e " + juce::String (hp4k - lp4k, 1) + " dB em 4 kHz");
        setup (0.5f, 0.0f, 1.0f);
        const double tone0 = smallSignalDb (p, 3000.0, 5.0e-5);
        setup (0.5f, 1.0f, 1.0f);
        const double tone1 = smallSignalDb (p, 3000.0, 5.0e-5);
        check (tone1 - tone0 > 10.0, "tone 0 -> 1: 3 kHz sobe "_u + juce::String (tone1 - tone0, 1) + " dB");
        setup (0.5f, 0.5f, 0.5f);
        const double vh = smallSignalDb (p, 1000.0, 5.0e-5);
        setup (0.5f, 0.5f, 1.0f);
        const double v1 = smallSignalDb (p, 1000.0, 5.0e-5);
        setup (0.5f, 0.5f, 0.0f);
        check (std::abs ((vh - v1) + 20.0) < 0.1 && rms (run (p, sine (300.0, 0.2, 9600)).left, 4800, 4800) < 1.0e-6,
              "volume 0,5: "_u + juce::String (vh - v1, 2) + " dB (pot A: 10 % no meio do curso); volume 0: mudo");

        // 3. Clipagem por MOSFET: assimétrica (diodo do corpo para cima, canal para baixo), com 2º harmônico
        setup (1.0f, 0.5f, 1.0f);
        const auto hot = hotSine (p, 200.0, 0.25);
        std::cout << "    200 Hz, 0,25 V, drive máx.: pico +" << hot.peakPos << " / -" << hot.peakNeg << " V, 2º " << toDb (hot.h2 / hot.h1) << " dB, 3º " << toDb (hot.h3 / hot.h1) << " dB" << std::endl;
        check (toDb (hot.h2 / hot.h1) > -50.0 && toDb (hot.h3 / hot.h1) > -35.0, "seno de 0,25 V no drive máximo: 2º harmônico "_u + juce::String (toDb (hot.h2 / hot.h1), 1)
                                                                        + " dB, 3º "_u + juce::String (toDb (hot.h3 / hot.h1), 1) + " dB (assimétrico; os simétricos ficam abaixo de -140 dB)"_u);
        check (toDb (hot.h2 / hot.h1) > -40.0 && std::abs (hot.peakPos - hot.peakNeg) > 0.03f * juce::jmax (hot.peakPos, hot.peakNeg) && juce::jmax (hot.peakPos, hot.peakNeg) < 8.0f,
               "picos +"_u + juce::String (hot.peakPos, 2) + " / -" + juce::String (hot.peakNeg, 2) + " V: diferentes, dentro da alimentação"_u);
        float last = -1.0f;
        bool rising = true;
        for (float drive : { 0.0f, 0.5f, 1.0f })
        {
            setup (drive, 0.5f, 1.0f);
            const float thd = thdRatio (run (p, sine (300.0, 0.05, (int) sr)).left, 300.0);
            rising = rising && thd > last;
            last = thd;
        }
        check (rising, "THD sobe com o drive (0, 0,5, 1) num seno de 50 mV"_u);

        // 4. Robustez, DC, latência e estalo (inclusive na chave HP/LP)
        bool ok = true;
        for (float drive : { 0.0f, 1.0f })
            for (float tone : { 0.0f, 1.0f })
            {
                setup (drive, tone, 1.0f);
                ok = ok && survives (p, 6.0f);
            }
        check (ok, "seno de 10 V, ruído e impulso nos extremos: sem NaN/Inf, preso pela alimentação do op-amp"_u);
        setup (0.5f, 0.5f, 1.0f);
        const auto dc = run (p, Signal ((size_t) sr, 0.5f)).left;
        check (std::abs (dc.back()) < 1.0e-3f, "DC na entrada não passa (acoplamentos): "_u + juce::String (dc.back(), 5));
        check (p.getLatencySamples() > 0, "oversampling informa latência: "_u + juce::String (p.getLatencySamples()) + " amostras");
        const auto guitarish = sine (220.0, 0.02, 24000);
        checkNoClick ("ODC: drive 0 -> 1", p, guitarish, [&] { p.setDrive (0.0f); p.setTone (0.5f); p.setVolume (1.0f); p.setHighPeak (true); }, [&] { p.setDrive (1.0f); });
        checkNoClick ("ODC: tone 0 -> 1", p, guitarish, [&] { p.setDrive (0.5f); p.setTone (0.0f); p.setVolume (1.0f); p.setHighPeak (true); }, [&] { p.setTone (1.0f); });
        checkNoClick ("ODC: volume 0,3 -> 1", p, guitarish, [&] { p.setDrive (0.5f); p.setTone (0.5f); p.setVolume (0.3f); p.setHighPeak (true); }, [&] { p.setVolume (1.0f); });
        checkNoClick ("ODC: chave HP -> LP", p, guitarish, [&] { p.setDrive (0.5f); p.setTone (0.5f); p.setVolume (1.0f); p.setHighPeak (true); }, [&] { p.setHighPeak (false); });
        checkNoClick ("ODC: chave LP -> HP", p, guitarish, [&] { p.setDrive (0.5f); p.setTone (0.5f); p.setVolume (1.0f); p.setHighPeak (false); }, [&] { p.setHighPeak (true); });
        for (const auto& [from, to] : { std::pair { 0.0, 1.0 }, { 1.0, 0.0 } })
        {
            const auto what = juce::String (from, 0) + " -> " + juce::String (to, 0);
            checkQuasiStatic ("ODC drive "_u + what, p, [&] (double d) { p.setDrive ((float) d); p.setTone (0.5f); p.setVolume (1.0f); p.setHighPeak (true); }, from, to,
                              [] (double d) { return ODC::linearResponse (220.0, (float) d, 0.5f, 1.0f, true); }, 5.0e-5, 0.15);
            checkQuasiStatic ("ODC tone "_u + what, p, [&] (double t) { p.setDrive (0.5f); p.setTone ((float) t); p.setVolume (1.0f); p.setHighPeak (true); }, from, to,
                              [] (double t) { return ODC::linearResponse (220.0, 0.5f, (float) t, 1.0f, true); }, 5.0e-5, 0.03);
        }
        setup (0.0f, 1.0f, 1.0f);
        checkLatency ("ODC", p);
        checkNonFinite ("ODC", p, [&] { setup (0.5f, 0.5f, 1.0f); }, [&] (float k) { p.setDrive (k); }, 0.5f);

        // 5. Estéreo, alocação, CPU, aliasing
        checkStereo ("ODC", p, [&] { setup (1.0f, 0.5f, 1.0f); });
        setup (0.5f, 0.5f, 0.5f);
        checkNoAllocations ("ODC", p, [&] (int k) { p.setDrive ((float) (k % 11) / 10.0f); p.setTone ((float) (k % 7) / 6.0f); p.setVolume ((float) (k % 5) / 4.0f); p.setHighPeak (k % 13 < 6); });
        setup (1.0f, 1.0f, 0.5f);
        reportCpu ("ODC (L = R)", p);
        setup (1.0f, 1.0f, 0.5f);
        reportCpuStereo ("ODC", p);
        setup (0.5f, 0.5f, 0.5f);
        reportCpuMoving ("ODC", p, [&] (int k) { const float v = k % 2 == 0 ? 0.2f : 0.8f; p.setDrive (v); p.setTone (v); p.setVolume (v); p.setHighPeak (k % 4 < 2); });
        std::cout << "    memória: " << sizeof (ODC) << " bytes por instância no objeto, fora os buffers do oversampling (~ " << (1 << odcOsOrder) * 4 * 2 * 3 / 2
                  << " bytes por amostra do bloco máximo)" << std::endl;
        // Medido a 48 kHz, até 20 kHz: -60,3 / -48,5 / -43,5 dB (e abaixo de -75 dB em 110, 220 e 440 Hz). Com o 1 nF da v1.4 no clipe (eram 10 nF) as bordas são mais rápidas.
        checkAliasingLimits ("ODC", p, [&] { setup (1.0f, 1.0f, 0.5f); }, 1 << odcOsOrder, { -58.0, -46.5, -41.5 }, 20000.0);
    }


    // Rato (Pro Co RAT e RAT 2 modelados do circuito, TBX-717) --------------------------------------
    void testRato()
    {
        std::cout << "Rato (Pro Co RAT e RAT 2)" << std::endl;
        using Mode = Rato::Mode;
        Rato p;
        auto setup = [&] (float distortion, float filter, float volume, Mode m = Mode::vintage)
        {
            p.setDistortion (distortion); p.setFilter (filter); p.setVolume (volume); p.setMode (m);
            p.prepare ({ sr, (juce::uint32) blockSize, 2 });
        };
        const Mode modes[] = { Mode::vintage, Mode::modern };
        const auto name = [] (Mode m) { return m == Mode::vintage ? "Vintage" : "Modern"; };
        constexpr double amp = 1.0e-5;   // pequeno sinal: com o ganho de até 56 dB o nó dos diodos fica em ~10 mV

        // 1. Pequeno sinal = a fórmula do circuito (entrada, op-amp com o GBW, diodos parados, Filter com a carga do gate, seguidor e volume)
        for (const auto m : modes)
        {
            SmallSignalError worst;
            for (const auto& [distortion, filter] : { std::pair { 0.0f, 0.5f }, { 0.5f, 0.5f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.5f, 1.0f } })
                for (double f : { 40.0, 100.0, 300.0, 720.0, 1500.0, 3000.0, 6000.0, 10000.0, 16000.0 })
                {
                    setup (distortion, filter, 1.0f, m);
                    const double got = smallSignalDb (p, f, amp), want = toDb (std::abs (Rato::linearResponse (f, distortion, filter, 1.0f, m)));
                    worst.add (f, std::abs (got - want));
                    if (std::abs (got - want) > 0.5) std::cout << "    " << name (m) << " distortion " << distortion << " filter " << filter << " " << f << " Hz: " << got << " dB, fórmula " << want << std::endl;
                }
            check (worst.ok(), juce::String (name (m)) + ": pequeno sinal igual à fórmula do esquema (5 ajustes x 9 frequências até 16 kHz, erro máx. "_u + worst.text() + ")");
        }

        // 2. O estágio do op-amp, pela fórmula: o ganho de 45 dB que o roteiro cita é a assíntota da perna de 560 Ω (a partir de 60 Hz); a perna de
        //    47 Ω + 2,2 µF (0,5 a 1,5 kHz) soma ganho por cima, e o GBW é o que segura o resto.
        {
            auto db = [] (double f, double gbw) { return toDb (std::abs (Rato::ampGain (f, 1.0f, gbw))); };
            std::cout << "    Distortion máx., ganho do estágio (dB), ideal / LM308 / OP07:";
            for (const double f : { 20.0, 60.0, 200.0, 500.0, 1500.0, 5000.0, 10000.0, 16000.0 })
                std::cout << "  " << f << " Hz " << std::setprecision (1) << std::fixed << db (f, 0.0) << " / " << db (f, Rato::opAmp (Mode::vintage).gbwHz) << " / " << db (f, Rato::opAmp (Mode::modern).gbwHz) << ";";
            std::cout << std::endl;
            const double g60 = db (60.0, 0.0), g1k5 = db (1500.0, 0.0), g5k = db (5000.0, 0.0);
            const double lm5k = db (5000.0, Rato::opAmp (Mode::vintage).gbwHz), lm100 = db (100.0, Rato::opAmp (Mode::vintage).gbwHz), id100 = db (100.0, 0.0);
            check (g60 > 44.0 && g60 < 47.0, "Distortion máx., 60 Hz: ganho do estágio "_u + juce::String (g60, 1) + " dB (a assíntota de 1 + 100 k / 560 = 45,1 dB)"_u);
            check (g1k5 > 62.0 && g5k > 66.0 && g5k < 67.5, "acima de 1,5 kHz o ganho ideal passa de 62 dB e chega a "_u + juce::String (g5k, 1) + " dB em 5 kHz (1 + 100 k / (47 || 560) = 67,3 dB; os 100 pF já tiram 2 dB em 16 kHz)"_u);
            check (std::abs (lm100 - id100) < 0.5 && lm100 - db (5000.0, 0.0) < -5.0 && lm5k < db (5000.0, 0.0),
                   "o GBW do LM308 não mexe nos 100 Hz ("_u + juce::String (lm100 - id100, 2) + " dB) e tira "_u + juce::String (db (5000.0, 0.0) - lm5k, 1) + " dB de 5 kHz");
        }

        // 3. Filter: a análise dá -3 dB em 475 Hz (1,5 k + 100 k com 3,3 nF) e 32 kHz (1,5 k). Com os diodos parados o circuito completo tem mais 1 k em
        //    série (o R6) e o 1 M do gate de carga: o corte vai a ~540 Hz no máximo (519 Hz pela conta de 102,5 k || 1 M, mais ~0,1 dB que os acoplamentos já tiram em 100 Hz) e a ~19 kHz no mínimo. Com os diodos
        //    conduzindo o nó fica preso e o R6 sai do caminho (aí vale a conta de 32 kHz). O -3 dB é medido no DSP, contra o nível em 100 Hz (ou 1 kHz).
        {
            auto minus3dB = [&] (double refHz, double lo, double hi)
            {
                const double ref = smallSignalDb (p, refHz, amp);
                for (int i = 0; i < 14; ++i)
                {
                    const double mid = std::sqrt (lo * hi);
                    (smallSignalDb (p, mid, amp) > ref - 3.0 ? lo : hi) = mid;
                }
                return std::sqrt (lo * hi);
            };
            setup (0.0f, 1.0f, 1.0f);
            const double fcMax = minus3dB (100.0, 200.0, 2000.0);
            setup (0.0f, 0.0f, 1.0f);
            const double fcMin = minus3dB (1000.0, 5000.0, 40000.0);
            std::cout << "    Filter: -3 dB em " << juce::String (fcMax, 0) << " Hz (máx.) e " << juce::String (fcMin, 0) << " Hz (mín.), com os diodos parados" << std::endl;
            check (std::abs (fcMax - 542.0) < 15.0, "Filter no máximo: -3 dB em "_u + juce::String (fcMax, 0) + " Hz (542 Hz pela fórmula do circuito completo, contra o nível em 100 Hz; 475 Hz na conta simples de 1,5 k + 100 k)"_u);
            check (std::abs (fcMin - 19300.0) < 1500.0, "Filter no mínimo: -3 dB em "_u + juce::String (fcMin, 0) + " Hz (~19 kHz com o R6; ~32 kHz com os diodos conduzindo)");
        }

        // 4. Clipe: 2 diodos antiparalelos ao terra. Medido na saída com Filter 0 e Volume 1 (seguidor de 0,972): o patamar do quase-quadrado fica em
        //    ~+-0,6 V; o pico (que o teste também imprime) tem o Gibbs do filtro de decimação do oversampling por cima, de ~10 %.
        for (const auto m : modes)
        {
            setup (1.0f, 0.0f, 1.0f, m);
            const auto y = run (p, sine (200.0, 0.25, (int) sr)).left;
            std::vector<float> pos, neg;
            for (size_t i = y.size() / 2; i < y.size(); ++i) { if (y[i] > 0.3f) pos.push_back (y[i]); if (y[i] < -0.3f) neg.push_back (-y[i]); }
            std::nth_element (pos.begin(), pos.begin() + (long) pos.size() / 2, pos.end());
            std::nth_element (neg.begin(), neg.begin() + (long) neg.size() / 2, neg.end());
            const float platPos = pos[pos.size() / 2], platNeg = neg[neg.size() / 2];
            setup (1.0f, 0.0f, 1.0f, m);
            const auto hot = hotSine (p, 200.0, 0.25);
            std::cout << "    " << name (m) << ", 200 Hz, 0,25 V, Distortion máx.: patamar +" << platPos << " / -" << platNeg << " V, pico +" << hot.peakPos << " / -" << hot.peakNeg << " V, 2º "
                      << toDb (hot.h2 / hot.h1) << " dB, 3º " << toDb (hot.h3 / hot.h1) << " dB" << std::endl;
            check (platPos > 0.5f && platPos < 0.7f && platNeg > 0.5f && platNeg < 0.7f && toDb (hot.h3 / hot.h1) > -20.0,
                   juce::String (name (m)) + ": patamar depois dos diodos +"_u + juce::String (platPos, 3) + " / -" + juce::String (platNeg, 3) + " V (~0,6 V), 3º harmônico "_u + juce::String (toDb (hot.h3 / hot.h1), 1) + " dB");
            float last = -1.0f;
            bool rising = true;
            for (float distortion : { 0.0f, 0.5f, 1.0f })
            {
                setup (distortion, 0.0f, 1.0f, m);
                const float thd = thdRatio (run (p, sine (300.0, 0.05, (int) sr)).left, 300.0);
                rising = rising && thd > last;
                last = thd;
            }
            check (rising, juce::String (name (m)) + ": THD sobe com o Distortion (0, 0,5, 1) num seno de 50 mV"_u);
        }

        // 5. Op-amp: o slew nunca passa o do componente e a excursão fica nos trilhos (sondas internas, o op-amp antes dos diodos)
        for (const auto m : modes)
        {
            const auto& amps = Rato::opAmp (m);
            double worstSlew = 0.0, hi = 0.0, lo = 0.0;
            const Signal hots[] = { sine (1000.0, 1.0, (int) sr), sine (5000.0, 0.5, (int) sr), sine (10000.0, 10.0, (int) sr), noise ((int) sr, 1.0f), impulse (4800) };
            for (const auto& in : hots)
            {
                setup (1.0f, 0.0f, 1.0f, m);
                p.resetProbe();
                run (p, in);
                const auto pr = p.getProbe();
                worstSlew = juce::jmax (worstSlew, pr.maxSlewVps); hi = juce::jmax (hi, pr.maxOut); lo = juce::jmin (lo, pr.minOut);
            }
            std::cout << "    " << name (m) << " (" << amps.name << "): slew máx. observado " << juce::String (worstSlew / 1.0e6, 4) << " V/us (do componente " << juce::String (amps.slewVps / 1.0e6, 2) << "), excursão +"
                      << juce::String (hi, 3) << " / " << juce::String (lo, 3) << " V (trilhos +" << juce::String (amps.railHi, 2) << " / " << juce::String (amps.railLo, 2) << ")" << std::endl;
            check (worstSlew <= amps.slewVps * 1.000001 && worstSlew > 0.9 * amps.slewVps,
                   juce::String (name (m)) + ": o slew do op-amp nunca passa os "_u + juce::String (amps.slewVps / 1.0e6, 2) + " V/us (máx. "_u + juce::String (worstSlew / 1.0e6, 3) + ") e o limite é atingido"_u);
            check (hi <= amps.railHi + 1.0e-9 && lo >= amps.railLo - 1.0e-9 && hi > 0.98 * amps.railHi && lo < 0.98 * amps.railLo,
                   juce::String (name (m)) + ": a saída do op-amp chega aos trilhos (+"_u + juce::String (hi, 2) + " / " + juce::String (lo, 2) + " V) e não passa deles"_u);
        }

        // 6. Vintage x Modern, como saiu da medida (nada foi ajustado para aumentar ou diminuir a diferença)
        {
            for (const auto m : modes)
            {
                const auto& o = Rato::opAmp (m);
                std::cout << "    " << name (m) << " = " << o.name << ": GBW " << juce::String (o.gbwHz / 1.0e6, 2) << " MHz, slew " << juce::String (o.slewVps / 1.0e6, 2) << " V/us, trilhos +"
                          << juce::String (o.railHi, 2) << " / " << juce::String (o.railLo, 2) << " V" << std::endl;
            }

            // 6a. resposta de pequeno sinal (Filter 0): Modern menos Vintage, em dB
            double worstDiff = 0.0, worstFormula = 0.0;
            for (const float distortion : { 0.5f, 1.0f })
            {
                std::cout << "    resposta, Modern - Vintage (dB), Distortion " << distortion << ":";
                for (const double f : { 100.0, 500.0, 1500.0, 3000.0, 5000.0, 10000.0, 16000.0 })
                {
                    setup (distortion, 0.0f, 1.0f, Mode::vintage);
                    const double v = smallSignalDb (p, f, amp);
                    setup (distortion, 0.0f, 1.0f, Mode::modern);
                    const double d = smallSignalDb (p, f, amp) - v;
                    const double want = toDb (std::abs (Rato::linearResponse (f, distortion, 0.0f, 1.0f, Mode::modern))) - toDb (std::abs (Rato::linearResponse (f, distortion, 0.0f, 1.0f, Mode::vintage)));
                    worstFormula = juce::jmax (worstFormula, std::abs (d - want));
                    worstDiff = juce::jmax (worstDiff, std::abs (d));
                    std::cout << "  " << f << " Hz " << std::setprecision (2) << std::fixed << d;
                }
                std::cout << std::endl;
            }
            // O limite vem da física: o GBW do OP07 (0,6 MHz) contra o do LM308 (1 MHz) tira até ~4,9 dB do agudo com o ganho no máximo (a fórmula dá o mesmo);
            // 6 dB é a folga sobre isso. Se o modelo ou os dados do op-amp mudarem e a diferença passar disso, o teste avisa.
            check (worstFormula < 0.3, "a diferença de resposta entre os modos segue a da fórmula (erro máx. "_u + juce::String (worstFormula, 2) + " dB)");
            check (worstDiff < 6.0, "resposta de pequeno sinal: Modern e Vintage diferem no máximo "_u + juce::String (worstDiff, 2) + " dB (limite 6 dB, até 16 kHz)"_u);
            double satLevel = 0.0, satHarm = 0.0, satPlateau = 0.0;
            int satCases = 0;

            // 6b. nível e harmônicos (dB em relação à fundamental) de um seno, nos dois modos, do quase limpo ao saturado (Filter no meio)
            std::cout << "    seno: Distortion, frequência, entrada: nível Modern - Vintage; 2º e 3º harmônicos Vintage / Modern; patamar (mediana de |y| acima de 0,3 V) Vintage / Modern" << std::endl;
            for (const float distortion : { 0.5f, 1.0f })
                for (const double f0 : { 200.0, 1300.0, 3000.0 })
                    for (const double a : { 0.005, 0.05, 0.25 })
                    {
                        auto measure = [&] (Mode m, double& level, double& h2, double& h3, double& plateau)
                        {
                            setup (distortion, 0.5f, 1.0f, m);
                            const auto y = run (p, sine (f0, a, (int) sr)).left;
                            const size_t n = (size_t) std::lround (std::floor (0.5 * f0) / f0 * sr), from = y.size() - n;
                            const double h1 = amplitudeAt (y, from, n, f0);
                            level = toDb (h1); h2 = toDb (amplitudeAt (y, from, n, 2.0 * f0) / h1); h3 = toDb (amplitudeAt (y, from, n, 3.0 * f0) / h1);
                            std::vector<float> top;
                            for (size_t i = from; i < y.size(); ++i) if (std::abs (y[i]) > 0.3f) top.push_back (std::abs (y[i]));
                            plateau = 0.0;
                            if (! top.empty()) { std::nth_element (top.begin(), top.begin() + (long) top.size() / 2, top.end()); plateau = top[top.size() / 2]; }
                        };
                        double lv, v2, v3, vp, lm, m2, m3, mp;
                        measure (Mode::vintage, lv, v2, v3, vp);
                        measure (Mode::modern, lm, m2, m3, mp);
                        if (vp > 0.5 && mp > 0.5)   // saturado nos dois (patamar dos diodos): o que sobra da diferença é nível e harmônicos
                        {
                            ++satCases;
                            satLevel = juce::jmax (satLevel, std::abs (lm - lv));
                            satHarm = std::max ({ satHarm, std::abs (v3 - m3), std::abs (juce::jmax (v2, -60.0) - juce::jmax (m2, -60.0)) });   // abaixo de -60 dB o 2º harmônico é ruído de medida
                            satPlateau = juce::jmax (satPlateau, std::abs (vp - mp));
                        }
                        std::cout << std::setprecision (2) << std::fixed << "      d " << distortion << ", " << f0 << " Hz, " << a * 1000.0 << " mV: nível " << lm - lv << " dB; 2º "
                                  << juce::jmax (v2, -120.0) << " / " << juce::jmax (m2, -120.0) << ", 3º " << v3 << " / " << m3 << "; patamar " << vp << " / " << mp << " V" << std::endl;
                    }

            check (satCases > 0 && satLevel < 1.0 && satHarm < 1.0 && satPlateau < 0.1,
                   "saturado ("_u + juce::String (satCases) + " casos): Modern e Vintage diferem no máximo "_u + juce::String (satLevel, 2) + " dB de nível e "_u + juce::String (satHarm, 2)
                       + " dB de harmônico, e "_u + juce::String (satPlateau, 3) + " V no patamar (limites 1 dB, 1 dB, 0,1 V)");

            // 6c. envelope: nível da fundamental (dB) em função do nível de entrada, e o tempo de subida de um tom de 440 Hz
            double worstRise = 0.0;
            for (const float distortion : { 0.5f, 1.0f })
            {
                std::cout << "    envelope, Distortion " << distortion << ", 220 Hz, saída (dBV) Vintage / Modern por entrada:";
                for (const double a : { 0.003, 0.01, 0.03, 0.1, 0.3 })
                {
                    setup (distortion, 0.5f, 1.0f, Mode::vintage);
                    const double v = toDb (hotSine (p, 220.0, a).h1);
                    setup (distortion, 0.5f, 1.0f, Mode::modern);
                    const double d = toDb (hotSine (p, 220.0, a).h1);
                    std::cout << "  " << a * 1000.0 << " mV " << std::setprecision (1) << std::fixed << v << " / " << d;
                }
                std::cout << std::endl;
                double rise[2] {};
                for (const auto m : modes)
                {
                    setup (distortion, 0.5f, 1.0f, m);
                    Signal burst ((size_t) (sr / 2), 0.0f);
                    const auto tone = sine (440.0, 0.1, (int) (sr / 4));
                    std::copy (tone.begin(), tone.end(), burst.begin() + (long) (sr / 8));
                    const auto y = run (p, burst).left;
                    double env = 0.0, peak = 0.0;
                    std::vector<double> e (y.size());
                    for (size_t i = 0; i < y.size(); ++i) { env += (std::abs (y[i]) - env) * 0.01; e[i] = env; peak = juce::jmax (peak, env); }
                    size_t at = (size_t) (sr / 8);
                    while (at < e.size() && e[at] < 0.9 * peak) ++at;
                    rise[m == Mode::modern] = (double) (at - (size_t) (sr / 8)) / sr * 1000.0;
                }
                std::cout << "      subida a 90 % de um tom de 440 Hz e 0,1 V: Vintage " << std::setprecision (2) << rise[0] << " ms, Modern " << rise[1] << " ms" << std::endl;
                worstRise = juce::jmax (worstRise, std::abs (rise[1] - rise[0]));
            }
            check (worstRise < 0.5, "tempo de subida do tom de 440 Hz: Modern e Vintage diferem no máximo "_u + juce::String (worstRise, 2) + " ms (limite 0,5 ms; slew 0,25 contra 0,3 V/us)");
        }

        // 7. Robustez, DC, latência e estalo (inclusive na chave Vintage / Modern)
        bool ok = true;
        for (const auto m : modes)
            for (float distortion : { 0.0f, 1.0f })
                for (float filter : { 0.0f, 1.0f })
                {
                    setup (distortion, filter, 1.0f, m);
                    ok = ok && survives (p, 3.0f);
                }
        check (ok, "seno de 10 V, ruído e impulso nos extremos, nos dois modos: sem NaN/Inf, preso pelos diodos e pelo op-amp"_u);
        setup (0.5f, 0.5f, 1.0f);
        const auto dc = run (p, Signal ((size_t) sr, 0.5f)).left;
        check (std::abs (dc.back()) < 1.0e-3f, "DC na entrada não passa (acoplamentos): "_u + juce::String (dc.back(), 5));
        check (p.getLatencySamples() > 0, "oversampling informa latência: "_u + juce::String (p.getLatencySamples()) + " amostras");
        const auto guitarish = sine (220.0, 0.02, 24000), hotSignal = sine (220.0, 0.25, 24000);
        checkNoClick ("Rato: distortion 0 -> 1", p, guitarish, [&] { setup (0.0f, 0.5f, 1.0f); }, [&] { p.setDistortion (1.0f); });
        checkNoClick ("Rato: filter 0 -> 1", p, hotSignal, [&] { setup (0.5f, 0.0f, 1.0f); }, [&] { p.setFilter (1.0f); });
        checkNoClick ("Rato: volume 0,3 -> 1", p, hotSignal, [&] { setup (0.5f, 0.5f, 0.3f); }, [&] { p.setVolume (1.0f); });
        for (const auto& [from, to] : { std::pair { Mode::vintage, Mode::modern }, { Mode::modern, Mode::vintage } })
        {
            const juce::String label = juce::String ("Rato: ") + name (from) + " -> " + name (to);
            checkNoClick (label + " (sinal fraco)", p, guitarish, [&] { setup (1.0f, 0.5f, 1.0f, from); }, [&] { p.setMode (to); });
            checkNoClick (label + " (sinal quente)", p, hotSignal, [&] { setup (1.0f, 0.5f, 1.0f, from); }, [&] { p.setMode (to); });

            // depois da rampa a saída é a do modo fixo no modo novo (o op-amp não guarda nada do modo de partida). O circuito tem um estado
            // lento (os acoplamentos de 7 Hz com o clipe: a diferença cai a 0,3x a cada 83 ms), então a rodada é de 2 s.
            const auto longSignal = sine (220.0, 0.25, 96000);
            auto render = [&] (Mode start, bool switchAtBlock60)
            {
                setup (1.0f, 0.5f, 1.0f, start);
                return run (p, longSignal, [&] (int blk) { if (switchAtBlock60 && blk == 60) p.setMode (to); }).left;
            };
            const auto fixedTo = render (to, false), moving = render (from, true);
            float tailErr = 0.0f;
            for (size_t i = moving.size() - 4000; i < moving.size(); ++i) tailErr = juce::jmax (tailErr, std::abs (moving[i] - fixedTo[i]));
            check (tailErr < 1.0e-4f, label + ": termina igual ao modo fixo (erro "_u + juce::String (tailErr, 7) + ")");
        }
        // Distortion e Filter: o transitório do knob contra a referência quase estática (o ganho do estágio sobe até 56 dB em 50 ms)
        for (const auto m : modes)
            for (const auto& [from, to] : { std::pair { 0.0, 1.0 }, { 1.0, 0.0 } })
            {
                const auto what = juce::String (name (m)) + " " + juce::String (from, 0) + " -> " + juce::String (to, 0);
                checkQuasiStatic ("Rato distortion "_u + what, p, [&] (double d) { p.setDistortion ((float) d); p.setFilter (0.5f); p.setVolume (1.0f); p.setMode (m); }, from, to,
                                  [m] (double d) { return Rato::linearResponse (220.0, (float) d, 0.5f, 1.0f, m); }, amp, 0.6);
                checkQuasiStatic ("Rato filter "_u + what, p, [&] (double f) { p.setDistortion (0.5f); p.setFilter ((float) f); p.setVolume (1.0f); p.setMode (m); }, from, to,
                                  [m] (double f) { return Rato::linearResponse (220.0, 0.5f, (float) f, 1.0f, m); }, amp, 0.05);
            }
        setup (0.0f, 0.0f, 1.0f);
        checkLatency ("Rato", p);
        checkNonFinite ("Rato", p, [&] { setup (0.5f, 0.5f, 1.0f); }, [&] (float k) { p.setDistortion (k); }, 0.5f);
        checkNonFinite ("Rato (Filter)", p, [&] { setup (0.5f, 0.5f, 1.0f); }, [&] (float k) { p.setFilter (k); }, 0.5f);
        checkNonFinite ("Rato (Volume)", p, [&] { setup (0.5f, 0.5f, 1.0f); }, [&] (float k) { p.setVolume (k); }, 1.0f);

        // 8. Estéreo, alocação, CPU, aliasing
        checkStereo ("Rato", p, [&] { setup (1.0f, 0.5f, 1.0f); });
        setup (0.5f, 0.5f, 0.5f);
        checkNoAllocations ("Rato", p, [&] (int k) { p.setDistortion ((float) (k % 11) / 10.0f); p.setFilter ((float) (k % 7) / 6.0f); p.setVolume ((float) (k % 5) / 4.0f);
                                                      p.setMode (k % 13 < 6 ? Mode::modern : Mode::vintage); });
        for (const auto m : modes)
        {
            setup (1.0f, 0.0f, 0.5f, m);
            reportCpu ((juce::String ("Rato ") + name (m) + " (L = R)").toRawUTF8(), p);
        }
        setup (1.0f, 0.0f, 0.5f);
        reportCpuStereo ("Rato", p);
        setup (0.5f, 0.5f, 0.5f);
        reportCpuMoving ("Rato", p, [&] (int k) { const float v = k % 2 == 0 ? 0.2f : 0.8f; p.setDistortion (v); p.setFilter (v); p.setVolume (v); p.setMode (k % 4 < 2 ? Mode::modern : Mode::vintage); });
        std::cout << "    memória: " << sizeof (Rato) << " bytes por instância no objeto, fora os buffers do oversampling (~ " << (1 << ratoOsOrder) * 4 * 2 * 3 / 2
                  << " bytes por amostra do bloco máximo)" << std::endl;
        // Até 20 kHz (a faixa audível): um clipe quase quadrado tem o 11º harmônico de 2,21 kHz em 24,3 kHz, logo acima do Nyquist, e a banda de transição
        // do filtro do oversampling deixa parte dele passar e dobrar em 23,7 kHz (-31 dB no LM308), que nenhum fator de oversampling resolve (8x dá o mesmo).
        for (const auto m : modes)
        {
            checkAliasing (juce::String ("Rato ") + name (m), p, [&] { setup (1.0f, 0.0f, 0.5f, m); }, 1 << ratoOsOrder, 0.0, 20000.0);
            std::cout << "    aliasing até o Nyquist (inclui o que dobra perto de 24 kHz):";
            for (const double nominal : { 1230.0, 2210.0, 3310.0 })
            {
                setup (1.0f, 0.0f, 0.5f, m);
                std::cout << "  " << nominal << " Hz " << std::setprecision (1) << std::fixed << aliasingDb (run (p, sine (nominal, 0.25, (int) (3.0 * sr))).left, nominal) << " dB;";
            }
            std::cout << std::endl;
        }
    }

    // Yellow Distortion (Boss DS-1 e DS-1W modelados do circuito, TBX-716) --------------------------------------
    void testYellow()
    {
        std::cout << "Yellow Distortion (Boss DS-1 e DS-1W)" << std::endl;
        using Mode = YellowDist::Mode;
        YellowDist p;
        auto setup = [&] (float distortion, float tone, float level, Mode m = Mode::standard)
        {
            p.setDistortion (distortion); p.setTone (tone); p.setLevel (level); p.setMode (m);
            p.prepare ({ sr, (juce::uint32) blockSize, 2 });
        };
        const Mode modes[] = { Mode::standard, Mode::custom };
        const auto name = [] (Mode m) { return m == Mode::standard ? "Standard" : "Custom"; };
        constexpr double amp = 1.0e-6;   // pequeno sinal: com 62 dB de ganho o nó dos diodos fica em ~1 mV

        // 0. O resolvedor de diodos em cadeia (1 par, sem resistor) resolve a mesma equação do `solveDiodeNode` do Centauro e do Rato
        {
            double worst = 0.0;
            for (const double vin : { -3.0, -0.8, -0.2, -0.01, 0.0, 0.005, 0.3, 0.7, 2.0, 9.0 })
                for (const double h1 : { -0.5, 0.0, 0.4 })
                {
                    const double g1 = 1.0 / 2300.0, g2 = 1.0 / 3000.0, h2 = 0.05;
                    double i = 0.0;
                    const double vChain = analog::solveDiodeChain (vin, h1, g1, h2, g2, analog::silicon1N4148, 1.0, 0.0, i);
                    const double vNode = analog::solveDiodeNode (vin, h1, g1, h2, g2, analog::silicon1N4148, 0.0);
                    worst = juce::jmax (worst, std::abs (vChain - vNode));
                }
            check (worst < 1.0e-7, "solveDiodeChain (1 par, sem resistor) = solveDiodeNode (erro máx. "_u + juce::String (worst, 10) + " V)");
        }

        // 1. Pequeno sinal = a fórmula do circuito (booster no ponto de repouso, op-amp com o GBW, diodos parados, tone + Level), nos dois modos
        for (const auto m : modes)
        {
            SmallSignalError worst;
            for (const float distortion : { 0.0f, 0.5f, 1.0f })
                for (const float tone : { 0.0f, 0.5f, 1.0f })
                    for (double f : { 100.0, 200.0, 500.0, 1000.0, 2000.0, 4000.0, 6000.0, 10000.0, 16000.0 })
                    {
                        setup (distortion, tone, 1.0f, m);
                        const double got = smallSignalDb (p, f, amp), want = toDb (std::abs (YellowDist::linearResponse (f, distortion, tone, 1.0f, m)));
                        worst.add (f, std::abs (got - want));
                        if (std::abs (got - want) > 0.1) std::cout << "    " << name (m) << " distortion " << distortion << " tone " << tone << " " << f << " Hz: " << got << " dB, fórmula " << want << std::endl;
                    }
            check (worst.ok(), juce::String (name (m)) + ": pequeno sinal igual à fórmula do esquema (Distortion e Tone em 0, 0,5 e 1 x 9 frequências até 16 kHz, erro máx. "_u + worst.text() + ")");
        }
        {   // 1b. Level (carga do Custom) e frequências baixas
            SmallSignalError worst;
            for (const auto m : modes)
                for (const float level : { 0.2f, 0.7f })
                    for (double f : { 20.0, 40.0, 72.0, 150.0, 800.0, 3000.0 })
                    {
                        setup (0.7f, 0.4f, level, m);
                        worst.add (f, std::abs (smallSignalDb (p, f, amp) - toDb (std::abs (YellowDist::linearResponse (f, 0.7f, 0.4f, level, m)))));
                    }
            check (worst.ok(), "Level 0,2 e 0,7 e frequências baixas (20 a 150 Hz), nos dois modos: igual à fórmula (erro máx. "_u + worst.text() + ")");
        }

        // 2. Os estágios, pela fórmula: booster (ponto de repouso, ganho de ~35 dB), op-amp (0 a 27 dB, corte do ganho em 72 Hz) e tone (vale de médios)
        {
            const auto bias = YellowDist::boosterBias();
            std::cout << "    booster: repouso base " << juce::String (bias.b, 3) << " V, coletor " << juce::String (bias.c, 3) << " V, emissor " << juce::String (bias.e, 4)
                      << " V (corrente " << juce::String ((9.0 - bias.c) / 10.0, 3) << " mA)" << std::endl;
            check (std::abs (bias.c - 4.63) < 0.1, "booster: coletor em repouso "_u + juce::String (bias.c, 2) + " V (o ngspice dá 4,63 V com BF 200; o texto do ElectroSmash cita ~5,8 V, ver YellowDist.cpp)"_u);

            const double gb1k = toDb (std::abs (YellowDist::boosterResponse (1000.0))), gb3k = toDb (std::abs (YellowDist::boosterResponse (3300.0))), gb10k = toDb (std::abs (YellowDist::boosterResponse (10000.0)));
            const double gb100 = toDb (std::abs (YellowDist::boosterResponse (100.0)));
            std::cout << "    booster, pequeno sinal: 100 Hz " << juce::String (gb100, 1) << " dB, 1 kHz " << juce::String (gb1k, 1) << ", 3,3 kHz " << juce::String (gb3k, 1) << ", 10 kHz " << juce::String (gb10k, 1)
                      << " dB (o ElectroSmash: 35 dB acima de 3,3 kHz, e os graves cortados)" << std::endl;
            check (std::abs (gb3k - 35.0) < 1.5 && gb100 < gb3k - 10.0, "booster: ganho de "_u + juce::String (gb3k, 1) + " dB acima de 3,3 kHz e "_u + juce::String (gb100, 1) + " dB em 100 Hz (o corte dos graves)");

            const double plat = toDb (std::abs (YellowDist::ampGain (1000.0, 1.0f, Mode::standard, 0.0))), at72 = toDb (std::abs (YellowDist::ampGain (72.0, 1.0f, Mode::standard, 0.0)));
            const double gmin = toDb (std::abs (YellowDist::ampGain (1000.0, 0.0f, Mode::standard, 0.0))), gmid = toDb (std::abs (YellowDist::ampGain (1000.0, 0.5f, Mode::standard, 0.0)));
            std::cout << "    op-amp (ideal): Distortion 0 " << juce::String (gmin, 2) << " dB, 0,5 " << juce::String (gmid, 2) << " dB, 1 " << juce::String (plat, 2) << " dB; a 72 Hz no máximo "
                      << juce::String (at72 - plat, 2) << " dB do patamar" << std::endl;
            check (std::abs (gmin) < 0.1 && std::abs (plat - 26.96) < 0.15, "op-amp: ganho de 0 dB a "_u + juce::String (plat, 1) + " dB (1 + 100 k / 4,7 k)");
            check (std::abs (at72 - plat + 3.0) < 0.2, "op-amp: com o Distortion no máximo o ganho está 3 dB abaixo do patamar em 72 Hz ("_u + juce::String (at72 - plat, 2) + " dB; 1 / (2 pi 0,47 µF 4,7 k))"_u);
            const double min3 = toDb (std::abs (YellowDist::ampGain (72.0, 0.0f, Mode::standard, 0.0))) - gmin;
            check (std::abs (min3) < 0.1, "op-amp: com o Distortion no mínimo o ganho é 1 em 72 Hz também ("_u + juce::String (min3, 2) + " dB)");
        }
        {   // O C28 de 1 µF do traçado do DS-1W não é modelado (o modelo usa o C8 de 0,47 µF do DS-1, nos dois modos): o efeito que isso deixa de fora, pela mesma fórmula do
            // ganho (Distortion no máximo: 1 + 100 k / (4,7 k + 1 / sC)), conferida contra o `ampGain` com 0,47 µF
            const auto gainDb = [] (double f, double c) { return toDb (std::abs (1.0 + 100.0e3 / (4.7e3 + 1.0 / (Cx (0.0, 2.0 * pi * f) * c)))); };
            const double plateau = toDb (1.0 + 100.0e3 / 4.7e3);
            const auto corner = [&] (double c) { double lo = 5.0, hi = 500.0; for (int k = 0; k < 60; ++k) { const double mid = std::sqrt (lo * hi); (gainDb (mid, c) - plateau < -3.0103 ? lo : hi) = mid; } return lo; };
            const double f047 = corner (0.47e-6), f1 = corner (1.0e-6), ref72 = toDb (std::abs (YellowDist::ampGain (72.0, 1.0f, Mode::standard, 0.0)));
            std::cout << "    C28 1 µF (traçado do DS-1W) não modelado: corte de -3 dB com o Distortion no máximo " << juce::String (f047, 1) << " -> " << juce::String (f1, 1) << " Hz; ganho a mais de 1 µF: ";
            for (const double f : { 40.0, 72.0, 100.0, 200.0 })
                std::cout << f << " Hz +" << juce::String (gainDb (f, 1.0e-6) - gainDb (f, 0.47e-6), 1) << " dB; ";
            std::cout << std::endl;
            check (std::abs (gainDb (72.0, 0.47e-6) - ref72) < 0.01 && std::abs (f047 - 72.0) < 0.5 && std::abs (f1 - 33.9) < 0.5,
                   "C28 de 1 µF (não modelado): o corte do ganho com o Distortion no máximo iria de "_u + juce::String (f047, 1) + " Hz para " + juce::String (f1, 1) + " Hz");
        }
        {   // O vale do tone: a fórmula do esquema (Level 1, com a carga do buffer) dá ~680 Hz no Standard, não os 500 Hz do texto do ElectroSmash (a média geométrica
            // dos dois cantos, 234 e 1063 Hz) e sim o vale da simulação dele (~700 Hz). A profundidade (-14,8 dB no nível absoluto) bate com a do roadmap (-14,5 dB).
            // Contra a simulação do tone stack do próprio dylan159 (LTspice, tone no meio): Standard -6,7 dB nos graves, vale de -14,5 dB em ~700 Hz e -9,5 dB nos agudos;
            // Custom (com a carga R71): -8 dB, vale raso de -11 dB em ~900 Hz e -10,5 dB nos agudos (lidos do gráfico, +-0,5 dB).
            struct Ref { Mode m; double lf, valley, hf, fLo, fHi; };
            for (const Ref r : { Ref { Mode::standard, -6.7, -14.5, -9.5, 600.0, 800.0 }, Ref { Mode::custom, -8.0, -11.0, -10.5, 800.0, 1100.0 } })
            {
                double fMin = 0.0, vMin = 1.0e9;
                for (double f = 150.0; f < 3000.0; f *= 1.01)
                {
                    const double v = std::abs (YellowDist::toneResponse (f, 0.5f, 1.0f, r.m));
                    if (v < vMin) { vMin = v; fMin = f; }
                }
                const double lf = toDb (std::abs (YellowDist::toneResponse (50.0, 0.5f, 1.0f, r.m))), hf = toDb (std::abs (YellowDist::toneResponse (8000.0, 0.5f, 1.0f, r.m)));
                std::cout << "    tone no meio, " << name (r.m) << " (nó dos diodos -> saída, Level 1): graves " << juce::String (lf, 1) << " dB, vale em " << juce::String (fMin, 0) << " Hz com "
                          << juce::String (toDb (vMin), 1) << " dB, agudos " << juce::String (hf, 1) << " dB (simulação do esquema: " << r.lf << " / " << r.valley << " / " << r.hf << ")" << std::endl;
                check (fMin > r.fLo && fMin < r.fHi, juce::String (name (r.m)) + ": vale de médios em "_u + juce::String (fMin, 0) + " Hz (a simulação do traçado dá "_u + juce::String ((r.fLo + r.fHi) / 2.0, 0) + " Hz; o texto do ElectroSmash, 500 Hz)");
                check (std::abs (lf - r.lf) < 1.5 && std::abs (toDb (vMin) - r.valley) < 1.5 && std::abs (hf - r.hf) < 1.5, juce::String (name (r.m)) + ": tone no meio igual ao da simulação do esquema (graves, vale e agudos a 1,5 dB)"_u);
            }
            const auto depth = [] (Mode m)
            {
                double vMin = 1.0e9;
                for (double f = 150.0; f < 3000.0; f *= 1.01) vMin = std::min (vMin, std::abs (YellowDist::toneResponse (f, 0.5f, 1.0f, m)));
                return toDb (vMin) - toDb (std::abs (YellowDist::toneResponse (8000.0, 0.5f, 1.0f, m)));
            };
            const double ds = depth (Mode::standard), dc = depth (Mode::custom);
            check (dc > ds, "o vale do Custom é mais raso que o do Standard (contra os agudos: "_u + juce::String (ds, 1) + " x " + juce::String (dc, 1) + " dB)");
        }

        // 3. Booster assimétrico, clipe simétrico, op-amp nos trilhos (sondas internas)
        {
            setup (0.0f, 0.5f, 1.0f);
            p.resetProbe();
            run (p, sine (1000.0, 0.3, (int) sr));
            const auto pr = p.getProbe();
            std::cout << "    booster, seno de 0,3 V a 1 kHz: saída (entrada + do op-amp) +" << juce::String (pr.plusMax, 3) << " / " << juce::String (pr.plusMin, 3) << " V" << std::endl;
            check (std::abs (pr.plusMax + pr.plusMin) > 0.1 * (pr.plusMax - pr.plusMin), "booster: satura de forma assimétrica (+"_u + juce::String (pr.plusMax, 2) + " / " + juce::String (pr.plusMin, 2) + " V)");
        }
        double nodePeak[2] {};
        for (const auto m : modes)
        {
            double worstAsym = 0.0, hiOp = 0.0, loOp = 0.0;
            for (const double f0 : { 100.0, 220.0, 1000.0, 3000.0 })
            {
                setup (1.0f, 0.5f, 1.0f, m);
                p.resetProbe();
                run (p, sine (f0, 0.25, (int) sr));
                const auto pr = p.getProbe();
                worstAsym = juce::jmax (worstAsym, std::abs (pr.nodeMax + pr.nodeMin) / (pr.nodeMax - pr.nodeMin));
                hiOp = juce::jmax (hiOp, pr.opMax); loOp = juce::jmin (loOp, pr.opMin);
                if (f0 == 220.0) nodePeak[m == Mode::custom] = pr.nodeMax;
                if (f0 == 220.0) std::cout << "    " << name (m) << ", 220 Hz, 0,25 V, Distortion máx.: nó dos diodos +" << juce::String (pr.nodeMax, 3) << " / " << juce::String (pr.nodeMin, 3)
                                            << " V, op-amp +" << juce::String (pr.opMax, 2) << " / " << juce::String (pr.opMin, 2) << " V" << std::endl;
            }
            // Standard: o par de diodos prende o nó (+-0,6 V). Custom: com o resistor de 470 ohm o nó acompanha a fonte acima do limiar, e a fonte (booster
            // assimétrico, trilhos do op-amp, duty cycle) não é simétrica: a cadeia em si é ímpar (testada abaixo), a diferença vem do sinal.
            check (m == Mode::standard ? (worstAsym < 0.03 && nodePeak[0] > 0.55 && nodePeak[0] < 0.7) : (worstAsym < 0.12 && nodePeak[1] > 1.2),
                   juce::String (name (m)) + ": clipe simétrico no nó dos diodos (assimetria máx. "_u + juce::String (100.0 * worstAsym, 2) + " %, 100 Hz a 3 kHz)");
            check (hiOp <= 3.0 + 1.0e-9 && loOp >= -4.4 - 1.0e-9 && hiOp > 2.95 && loOp < -4.3, juce::String (name (m)) + ": a saída do op-amp chega aos trilhos (+"_u + juce::String (hiOp, 2) + " / " + juce::String (loOp, 2) + " V) e não passa deles"_u);
        }
        {
            const double ratio = nodePeak[1] / nodePeak[0];
            std::cout << "    Custom / Standard no nó dos diodos: " << juce::String (ratio, 3) << "x" << std::endl;
            check (ratio > 1.9 && ratio < 3.2, "Custom: o pico no nó dos diodos é "_u + juce::String (ratio, 2) + "x o do Standard (2 pares em série e 470 ohm: 2x o limiar mais a queda no resistor)"_u);
            double oddErr = 0.0;   // a cadeia é uma função ímpar da entrada
            for (const double pairs : { 1.0, 1.5, 2.0 })
                for (const double vin : { 0.05, 0.4, 1.3, 4.0 })
                {
                    double i1 = 0.0, i2 = 0.0;
                    const double vp = analog::solveDiodeChain (vin, 0.0, 1.0 / 2000.0, 0.0, 1.0 / 5000.0, analog::silicon1N4148, pairs, 235.0 * (pairs - 1.0) * 2.0, i1);
                    const double vn = analog::solveDiodeChain (-vin, 0.0, 1.0 / 2000.0, 0.0, 1.0 / 5000.0, analog::silicon1N4148, pairs, 235.0 * (pairs - 1.0) * 2.0, i2);
                    oddErr = juce::jmax (oddErr, std::abs (vp + vn), std::abs (i1 + i2) * 2000.0);
                }
            check (oddErr < 1.0e-9, "a cadeia de diodos é ímpar: v(-x) = -v(x) (erro máx. "_u + juce::String (oddErr, 12) + " V)");
        }

        // 4. Custom x Standard na saída (como saiu da medida: nada foi ajustado para aumentar ou diminuir a diferença)
        {
            std::cout << "    Custom / Standard na saída (Distortion máx., Tone 0,5, Level 1), seno 220 Hz: pico de saída, nível da fundamental e 2º / 3º harmônicos (dB re a fundamental):" << std::endl;
            for (const double a : { 0.01, 0.05, 0.25 })
            {
                Hot hs, hc;
                setup (1.0f, 0.5f, 1.0f, Mode::standard); hs = hotSine (p, 220.0, a);
                setup (1.0f, 0.5f, 1.0f, Mode::custom);   hc = hotSine (p, 220.0, a);
                std::cout << std::fixed << std::setprecision (2) << "      " << a * 1000.0 << " mV: pico " << juce::jmax (hs.peakPos, hs.peakNeg) << " / " << juce::jmax (hc.peakPos, hc.peakNeg) << " V (x"
                          << juce::jmax (hc.peakPos, hc.peakNeg) / juce::jmax (hs.peakPos, hs.peakNeg) << "), fundamental " << toDb (hs.h1) << " / " << toDb (hc.h1) << " dBV, 2º "
                          << toDb (hs.h2 / hs.h1) << " / " << toDb (hc.h2 / hc.h1) << ", 3º " << toDb (hs.h3 / hs.h1) << " / " << toDb (hc.h3 / hc.h1) << std::endl;
            }
            Hot hs, hc;
            setup (1.0f, 0.5f, 1.0f, Mode::standard); hs = hotSine (p, 220.0, 0.25);
            setup (1.0f, 0.5f, 1.0f, Mode::custom);   hc = hotSine (p, 220.0, 0.25);
            const double outRatio = (double) juce::jmax (hc.peakPos, hc.peakNeg) / (double) juce::jmax (hs.peakPos, hs.peakNeg);
            check (outRatio > 1.8 && outRatio < 2.8, "Custom: o pico na saída é "_u + juce::String (outRatio, 2) + "x o do Standard (seno de 0,25 V a 220 Hz, Distortion máx.; ~2x)"_u);
            std::cout << "    resposta de pequeno sinal, Custom - Standard (dB), Distortion 0,5 / 1, Tone 0,5, Level 1:";
            for (const double f : { 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
                std::cout << "  " << f << " Hz " << std::setprecision (1) << std::fixed
                          << toDb (std::abs (YellowDist::linearResponse (f, 0.5f, 0.5f, 1.0f, Mode::custom) / YellowDist::linearResponse (f, 0.5f, 0.5f, 1.0f, Mode::standard))) << " / "
                          << toDb (std::abs (YellowDist::linearResponse (f, 1.0f, 0.5f, 1.0f, Mode::custom) / YellowDist::linearResponse (f, 1.0f, 0.5f, 1.0f, Mode::standard)));
            std::cout << std::endl;
            check (true, "diferença entre os modos medida e impressa acima"_u);
        }

        // 5. Robustez, DC, latência e estalo (inclusive na chave Standard / Custom)
        bool ok = true;
        for (const auto m : modes)
            for (float distortion : { 0.0f, 1.0f })
                for (float tone : { 0.0f, 1.0f })
                {
                    setup (distortion, tone, 1.0f, m);
                    ok = ok && survives (p, 5.0f);
                }
        check (ok, "seno de 10 V, ruído e impulso nos extremos, nos dois modos: sem NaN/Inf, preso pelos diodos e pelo op-amp"_u);
        setup (0.5f, 0.5f, 1.0f);
        const auto dc = run (p, Signal ((size_t) sr, 0.5f)).left;
        check (std::abs (dc.back()) < 1.0e-3f, "DC na entrada não passa (acoplamentos): "_u + juce::String (dc.back(), 5));
        check (p.getLatencySamples() > 0, "oversampling informa latência: "_u + juce::String (p.getLatencySamples()) + " amostras");
        {   // o estado de repouso: depois do prepare o primeiro bloco já sai limpo (sem o transitório de ~100 ms de carga dos capacitores)
            setup (1.0f, 0.5f, 1.0f);
            const auto quiet = run (p, Signal ((size_t) sr / 10, 0.0f)).left;
            float peak = 0.0f;
            for (const float v : quiet) peak = juce::jmax (peak, std::abs (v));
            check (peak < 1.0e-5f, "silêncio na entrada logo depois do prepare: saída "_u + juce::String (peak, 8) + " (o booster começa no ponto de repouso)"_u);
        }
        const auto guitarish = sine (220.0, 0.02, 24000), hotSignal = sine (220.0, 0.25, 24000);
        checkNoClick ("Yellow: distortion 0 -> 1", p, guitarish, [&] { setup (0.0f, 0.5f, 1.0f); }, [&] { p.setDistortion (1.0f); });
        checkNoClick ("Yellow: distortion 1 -> 0", p, guitarish, [&] { setup (1.0f, 0.5f, 1.0f); }, [&] { p.setDistortion (0.0f); });
        checkNoClick ("Yellow: tone 0 -> 1", p, hotSignal, [&] { setup (0.5f, 0.0f, 1.0f); }, [&] { p.setTone (1.0f); });
        checkNoClick ("Yellow: level 0,3 -> 1", p, hotSignal, [&] { setup (0.5f, 0.5f, 0.3f); }, [&] { p.setLevel (1.0f); });
        for (const auto& [from, to] : { std::pair { Mode::standard, Mode::custom }, { Mode::custom, Mode::standard } })
        {
            const juce::String label = juce::String ("Yellow: ") + name (from) + " -> " + name (to);
            checkNoClick (label + " (sinal fraco)", p, guitarish, [&] { setup (1.0f, 0.5f, 1.0f, from); }, [&] { p.setMode (to); });
            checkNoClick (label + " (sinal quente)", p, hotSignal, [&] { setup (1.0f, 0.5f, 1.0f, from); }, [&] { p.setMode (to); });

            // depois da rampa a saída é a do modo fixo no modo novo (nada do modo de partida fica nos estados). Há estados lentos (os acoplamentos de
            // 0,47 µF do booster e do clipe), então a rodada é de 2 s e a comparação só na cauda.
            const auto longSignal = sine (220.0, 0.25, 96000);
            auto render = [&] (Mode start, bool switchAtBlock60)
            {
                setup (1.0f, 0.5f, 1.0f, start);
                return run (p, longSignal, [&] (int blk) { if (switchAtBlock60 && blk == 60) p.setMode (to); }).left;
            };
            const auto fixedTo = render (to, false), moving = render (from, true);
            float tailErr = 0.0f, tailPeak = 0.0f;
            for (size_t i = moving.size() - 4000; i < moving.size(); ++i) { tailErr = juce::jmax (tailErr, std::abs (moving[i] - fixedTo[i])); tailPeak = juce::jmax (tailPeak, std::abs (fixedTo[i])); }
            check (tailErr < 0.01f * tailPeak, label + ": termina igual ao modo fixo (erro "_u + juce::String (tailErr, 7) + ", " + juce::String (100.0f * tailErr / tailPeak, 3) + " % do pico)");
        }
        // Distortion e Tone: o transitório do knob contra a referência quase estática (a realimentação do op-amp guarda a tensão dos capacitores: só as resistências
        // mudam. Como filtro de coeficientes variáveis (forma direta I) o Distortion de 1 para 0 dava 0,62 e um estalo de 2,4x o regime; assim fica em 0,17)
        for (const auto m : modes)
            for (const auto& [from, to] : { std::pair { 0.0, 1.0 }, { 1.0, 0.0 } })
            {
                const auto what = juce::String (name (m)) + " " + juce::String (from, 0) + " -> " + juce::String (to, 0);
                checkQuasiStatic ("Yellow distortion "_u + what, p, [&] (double d) { p.setDistortion ((float) d); p.setTone (0.5f); p.setLevel (1.0f); p.setMode (m); }, from, to,
                                  [m] (double d) { return YellowDist::linearResponse (220.0, (float) d, 0.5f, 1.0f, m); }, amp, 0.3);
                checkQuasiStatic ("Yellow tone "_u + what, p, [&] (double t) { p.setDistortion (0.5f); p.setTone ((float) t); p.setLevel (1.0f); p.setMode (m); }, from, to,
                                  [m] (double t) { return YellowDist::linearResponse (220.0, 0.5f, (float) t, 1.0f, m); }, amp, 0.05);
            }
        setup (0.0f, 1.0f, 1.0f);
        {   // latência real pela fase em baixa frequência contra a fórmula do circuito (o pico do impulso, com o passa-baixas fixo de 7,2 kHz e o passa-altas do booster, anda ~3 amostras)
            double worst = 0.0;
            for (const auto m : modes)
                for (const double f : { 150.0, 300.0, 600.0 })
                {
                    setup (0.0f, 1.0f, 1.0f, m);
                    worst = juce::jmax (worst, std::abs (measuredLatency (p, f, amp, YellowDist::linearResponse (f, 0.0f, 1.0f, 1.0f, m)) - (double) p.getLatencySamples()));
                }
            check (p.getLatencySamples() > 0 && worst < 0.1, "Yellow Distortion: latência medida pela fase (150 a 600 Hz, nos dois modos) = a informada, "_u + juce::String (p.getLatencySamples()) + " amostras (diferença máx. "_u + juce::String (worst, 3) + ")");
        }
        checkNonFinite ("Yellow Distortion", p, [&] { setup (0.5f, 0.5f, 1.0f); }, [&] (float k) { p.setDistortion (k); }, 0.5f);
        checkNonFinite ("Yellow Distortion (Tone, Distortion no máximo)"_u, p, [&] { setup (1.0f, 0.5f, 1.0f); }, [&] (float k) { p.setTone (k); }, 0.5f);   // 62 dB de ganho: o transitório do estado zerado é audível
        checkNonFinite ("Yellow Distortion (Level)", p, [&] { setup (0.5f, 0.5f, 1.0f); }, [&] (float k) { p.setLevel (k); }, 1.0f);

        // 6. Estéreo, alocação, CPU, aliasing
        checkStereo ("Yellow Distortion", p, [&] { setup (1.0f, 0.5f, 1.0f); });
        setup (0.5f, 0.5f, 0.5f);
        checkNoAllocations ("Yellow Distortion", p, [&] (int k) { p.setDistortion ((float) (k % 11) / 10.0f); p.setTone ((float) (k % 7) / 6.0f); p.setLevel ((float) (k % 5) / 4.0f);
                                                                    p.setMode (k % 13 < 6 ? Mode::custom : Mode::standard); });
        for (const auto m : modes)
        {
            setup (1.0f, 0.5f, 0.5f, m);
            reportCpu ((juce::String ("Yellow Distortion ") + name (m) + " (L = R)").toRawUTF8(), p);
        }
        setup (1.0f, 0.5f, 0.5f);
        reportCpuStereo ("Yellow Distortion", p);
        setup (0.5f, 0.5f, 0.5f);
        reportCpuMoving ("Yellow Distortion", p, [&] (int k) { const float v = k % 2 == 0 ? 0.2f : 0.8f; p.setDistortion (v); p.setTone (v); p.setLevel (v); p.setMode (k % 4 < 2 ? Mode::custom : Mode::standard); });
        std::cout << "    memória: " << sizeof (YellowDist) << " bytes por instância no objeto, fora os buffers do oversampling (~ " << (1 << yellowOsOrder) * 4 * 2 * 3 / 2
                  << " bytes por amostra do bloco máximo)" << std::endl;
        // Aliasing, Distortion no máximo e Tone no máximo (o pior caso: só o passa-altas, que deixa passar o que dobra). A 4x o clipe tem a borda do slew do
        // op-amp (~2 µs) e o espectro cai só 6 dB/oitava até ~130 kHz: o que passa de 96 kHz (o Nyquist do 4x) dobra para a banda, em -43 / -35 / -30 dB
        // (1,23 / 2,21 / 3,31 kHz). Medido a 8x (yellowOsOrder = 3): -58 / -51 / -44 dB, por +76 % de CPU (212 / 186 us por bloco a 48 kHz contra 120 / 103) e, no pior caso
        // (L e R diferentes, a 192 kHz), 55 % do bloco contra 33 %, que passa do limite de 50 % dos testes. Ficou 4x, com limites próprios (medido + 2 dB); as
        // notas reais ficam melhores (1,23 kHz: -43 dB; 440 Hz: -48 dB; 220 Hz: -60 dB; 110 Hz: -72 dB, no Standard com o Tone no máximo e o booster com betaF 200).
        for (const auto m : modes)
        {
            // Medido (48 kHz): Standard -42,6 / -35,5 / -30,4, Custom -41,0 / -33,3 / -29,4 (o booster com os 3 dB de graves de volta empurra mais o clipe); limites = medido + 2 dB
            checkAliasingLimits (juce::String ("Yellow ") + name (m), p, [&] { setup (1.0f, 1.0f, 0.5f, m); }, 1 << yellowOsOrder,
                                 m == Mode::standard ? std::array<double, 3> { -40.5, -33.5, -28.0 } : std::array<double, 3> { -39.0, -31.0, -27.0 }, 20000.0);
            for (const float tk : { 0.0f, 0.5f })
            {
                std::cout << "    aliasing até 20 kHz, Tone " << tk << ":";
                for (const double nominal : { 1230.0, 2210.0, 3310.0 })
                {
                    setup (1.0f, tk, 0.5f, m);
                    std::cout << "  " << nominal << " Hz " << std::setprecision (1) << std::fixed << aliasingDb (run (p, sine (nominal, 0.25, (int) (3.0 * sr))).left, nominal, 20000.0) << " dB;";
                }
                std::cout << std::endl;
            }
            std::cout << "    aliasing até 20 kHz, Tone 1, notas graves:";
            double lowest = -200.0;
            for (const double nominal : { 110.0, 220.0, 440.0 })
            {
                setup (1.0f, 1.0f, 0.5f, m);
                const double a = aliasingDb (run (p, sine (nominal, 0.25, (int) (3.0 * sr))).left, nominal, 20000.0);
                lowest = juce::jmax (lowest, a);
                std::cout << "  " << nominal << " Hz " << std::setprecision (1) << std::fixed << a << " dB;";
            }
            std::cout << std::endl;
            check (lowest < -46.0, juce::String (name (m)) + ": aliasing nas notas graves (110, 220 e 440 Hz) abaixo de -46 dB ("_u + juce::String (lowest, 1) + " dB no pior)");
            std::cout << "    aliasing até o Nyquist (inclui o que dobra perto de 24 kHz):";
            for (const double nominal : { 1230.0, 2210.0, 3310.0 })
            {
                setup (1.0f, 1.0f, 0.5f, m);
                std::cout << "  " << nominal << " Hz " << std::setprecision (1) << std::fixed << aliasingDb (run (p, sine (nominal, 0.25, (int) (3.0 * sr))).left, nominal) << " dB;";
            }
            std::cout << std::endl;
        }
    }

    // Cruncher (Crunch Box / JHS AT modelados do circuito, TBX-718) -------------------------------------------------------------------
    void testCruncher()
    {
        std::cout << "Cruncher (Crunch Box / JHS AT, chave Headroom)" << std::endl;
        using H = Cruncher::Headroom;
        Cruncher p;
        auto setup = [&] (float drive, float eq, float air, float volume = 1.0f, H h = Cruncher::Headroom::w50)
        {
            p.setDrive (drive); p.setEq (eq); p.setAir (air); p.setVolume (volume); p.setHeadroom (h);
            p.prepare ({ sr, (juce::uint32) blockSize, 2 });
        };
        const H heads[] = { H::w25, H::w50, H::w100 };
        const auto name = [] (H h) { return h == H::w25 ? "25W" : h == H::w50 ? "50W" : "100W"; };
        constexpr double amp = 1.0e-6;   // pequeno sinal: com 80 dB de ganho o nó do clipe fica em ~10 mV

        // 0. Os diodos novos do código comum (PedalBase.h): BAT41 pela folha (0,40 V a 1 mA, máximo 0,45), LED vermelho na faixa do vermelho (1,63 a 2,03 V a 20 mA)
        {
            const auto vAt = [] (const analog::Diode& d, double i) { return d.nVt * std::log (i / d.Is); };
            const double b1 = vAt (analog::schottkyBAT41, 1.0e-3), b5 = vAt (analog::schottkyBAT41, 5.0e-3), l1 = vAt (analog::redLed, 1.0e-3), l4 = vAt (analog::redLed, 4.0e-3), l20 = vAt (analog::redLed, 20.0e-3);
            std::cout << "    BAT41: " << juce::String (b1, 3) << " V a 1 mA, " << juce::String (b5, 3) << " V a 5 mA; LED vermelho: " << juce::String (l1, 3) << " V a 1 mA, " << juce::String (l4, 3)
                      << " V a 4 mA, " << juce::String (l20, 3) << " V a 20 mA" << std::endl;
            check (std::abs (b1 - 0.40) < 0.01 && b1 < 0.45 && l1 > 1.63 && l1 < 1.75 && l20 > 1.63 && l20 < 2.03, "diodos: BAT41 0,40 V a 1 mA (máx. 0,45 da folha); LED vermelho 1,7 V a 1 mA e dentro de 1,63 a 2,03 V a 20 mA"_u);
            bool rising = true;
            double last = -1.0;
            for (const double m : { 0.0, 0.5, 1.0, 1.5, 2.0 })
            {
                const double knee = vAt (Cruncher::diode (m), 1.0e-3);
                rising = rising && knee > last;
                last = knee;
            }
            check (rising && last > 3.5, "a posição da chave anda o joelho do diodo de forma contínua e crescente (BAT41 < LED < sem diodos; sem diodos passa de 3,5 V a 1 mA)"_u);
        }

        // 1. Pequeno sinal = a fórmula do circuito (entrada, os dois op-amps com o GBW, diodo parado, EQ + Air com a carga do Volume)
        {
            SmallSignalError worst;
            for (const float drive : { 0.0f, 0.5f, 1.0f })
                for (const float eq : { 0.0f, 0.5f, 1.0f })
                    for (const float air : { 0.0f, 0.5f, 1.0f })
                        for (double f : { 40.0, 100.0, 300.0, 720.0, 1500.0, 3000.0, 6000.0, 10000.0, 16000.0 })
                        {
                            setup (drive, eq, air);
                            const double got = smallSignalDb (p, f, amp), want = toDb (std::abs (Cruncher::linearResponse (f, drive, eq, air, 1.0f, H::w50)));
                            worst.add (f, std::abs (got - want));
                            if (std::abs (got - want) > 0.3) std::cout << "    drive " << drive << " eq " << eq << " air " << air << " " << f << " Hz: " << got << " dB, fórmula " << want << std::endl;
                        }
            check (worst.ok(), "pequeno sinal igual à fórmula do esquema (Drive, EQ e Air em 0, 0,5 e 1 x 9 frequências até 16 kHz, erro máx. "_u + worst.text() + ")");
        }
        {   // as três posições da chave (a condutância do par parado entra na fórmula) e o Volume (curva A)
            SmallSignalError worst;
            for (const auto h : heads)
                for (const float volume : { 0.3f, 1.0f })
                    for (double f : { 50.0, 200.0, 800.0, 2500.0, 8000.0 })
                    {
                        setup (0.7f, 0.4f, 0.6f, volume, h);
                        worst.add (f, std::abs (smallSignalDb (p, f, amp) - toDb (std::abs (Cruncher::linearResponse (f, 0.7f, 0.4f, 0.6f, volume, h)))));
                    }
            check (worst.ok(), "pequeno sinal igual à fórmula nas três posições da chave e com Volume 0,3 e 1 (erro máx. "_u + worst.text() + ")");
        }

        // 2. Os estágios, pela fórmula e no DSP (sondas internas)
        {
            const auto db = [] (const Cx& v) { return toDb (std::abs (v)); };
            const double hf0 = db (Cruncher::stage1Gain (3000.0, 0.0f, 0.0)), hfMid = db (Cruncher::stage1Gain (3000.0, 0.5f, 0.0)), hf1 = db (Cruncher::stage1Gain (3000.0, 1.0f, 0.0));
            const double plateau = toDb (1.0 + 101.0e3 / 1.0e3), at723 = db (Cruncher::stage1Gain (723.0, 1.0f, 0.0));
            std::cout << "    estágio 1 (ideal) a 3 kHz: Drive 0 " << juce::String (hf0, 2) << " dB, 0,5 " << juce::String (hfMid, 2) << " dB, 1 " << juce::String (hf1, 2) << " dB; a 723 Hz no máximo "
                      << juce::String (at723 - plateau, 2) << " dB do patamar de " << juce::String (plateau, 1) << " dB" << std::endl;
            check (std::abs (hf0 - toDb (2.0)) < 0.2 && std::abs (hfMid - toDb (52.0)) < 0.5 && std::abs (hf1 - plateau) < 0.5,
                   "estágio 1: ganho de 2 (6,0 dB) a 102 (40,2 dB) acima de 723 Hz: 1 + (1 k + Drive) / 1 k ("_u + juce::String (hf0, 1) + " / " + juce::String (hfMid, 1) + " / " + juce::String (hf1, 1) + " dB a 3 kHz)");
            check (std::abs (at723 - plateau + 3.1) < 0.6, "estágio 1: o canto do ganho (1 k + 220 nF) está em 723 Hz: "_u + juce::String (at723 - plateau, 2) + " dB do patamar (~-3 dB)");
            double peak = 0.0, fPeak = 0.0;
            for (double f = 20.0; f < 20000.0; f *= 1.01)
                if (const double g = std::abs (Cruncher::stage2Gain (f, 1.0f, 0.0)); g > peak) { peak = g; fPeak = f; }
            const double g500 = std::abs (Cruncher::stage2Gain (500.0, 1.0f, 0.0)), low500 = std::abs (Cruncher::stage2Gain (500.0, 0.0f, 0.0)), want500 = 100.0 / std::sqrt (1.0 + std::pow (159.155 / 500.0, 2.0)) / std::sqrt (1.0 + std::pow (500.0 / 1591.55, 2.0));
            std::cout << "    estágio 2 (ideal): pico " << juce::String (toDb (peak), 2) << " dB em " << juce::String (fPeak, 0) << " Hz; a 500 Hz " << juce::String (toDb (g500), 2) << " dB" << std::endl;
            check (peak > 70.0 && peak < 100.0 && std::abs (toDb (g500) - toDb (want500)) < 0.05,
                   "estágio 2 com o Drive no máximo: ganho 100 (1 M / 10 k) com o passa-altas de 159 Hz (100 nF) e o passa-baixas de 1,59 kHz (100 pF): pico "_u + juce::String (toDb (peak), 1) + " dB em " + juce::String (fPeak, 0) + " Hz");

            check (std::abs (toDb (low500) - toDb (1.0e6 / 110.0e3 / std::sqrt (1.0 + std::pow (14.47 / 500.0, 2.0)) / std::sqrt (1.0 + std::pow (500.0 / 1591.55, 2.0)))) < 0.05,
                   "estágio 2 com o Drive no mínimo: ganho 9 (o pot inteiro em série com os 10 k), "_u + juce::String (toDb (low500), 1) + " dB a 500 Hz");

            // no DSP: a amplitude da saída de cada op-amp (sondas) contra a fórmula, com 10 uV na entrada
            double worstS1 = 0.0, worstS2 = 0.0;
            for (const float drive : { 0.0f, 0.5f, 1.0f })
                for (const double f : { 400.0, 1000.0, 3000.0 })
                {
                    setup (drive, 0.5f, 0.5f);
                    run (p, sine (f, 1.0e-5, (int) (sr / 2)));
                    p.resetProbe();
                    run (p, sine (f, 1.0e-5, (int) (sr / 10)));
                    const auto pr = p.getProbe();
                    const double gbw = Cruncher::opAmp().gbwHz;
                    const double want1 = 1.0e-5 * std::abs (Cruncher::inputResponse (f) * Cruncher::stage1Gain (f, drive, gbw));
                    const double want2 = want1 * std::abs (Cruncher::stage2Gain (f, drive, gbw));
                    worstS1 = juce::jmax (worstS1, std::abs (toDb (0.5 * (pr.s1Max - pr.s1Min) / want1)));
                    worstS2 = juce::jmax (worstS2, std::abs (toDb (0.5 * (pr.s2Max - pr.s2Min) / want2)));
                }
            check (worstS1 < 0.2 && worstS2 < 0.2, "as saídas dos dois op-amps no DSP (sondas) batem com os ganhos dos estágios pela fórmula (erro máx. "_u + juce::String (worstS1, 3) + " e " + juce::String (worstS2, 3) + " dB)");
        }
        {   // EQ e Air (do nó do clipe ao cursor do Air, com a carga do Volume). A análise dá 723 Hz (10 k + 22 nF) e 289 Hz (25 k + 22 nF) sem carga; no circuito completo o Volume (100 k) e o
            // 22 nF do Air (ligado por 25 k mesmo com o Air no máximo) puxam os cantos para baixo: 25 k || 100 k com 22 nF dá 362 Hz no Air mínimo.
            const auto db = [] (double f, float eq, float air) { return toDb (std::abs (Cruncher::toneResponse (f, eq, air))); };
            const auto corner = [&] (float eq, float air)   // -3 dB contra o nível a 20 Hz
            {
                const double ref = db (20.0, eq, air);
                double lo = 20.0, hi = 400000.0;
                for (int i = 0; i < 50; ++i) { const double mid = std::sqrt (lo * hi); (db (mid, eq, air) > ref - 3.0103 ? lo : hi) = mid; }
                return lo;
            };
            const double fcEq0 = corner (0.0f, 1.0f), fcEq5 = corner (0.5f, 1.0f), fcEq1 = corner (1.0f, 1.0f), fcAir0 = corner (1.0f, 0.0f), fcBoth = corner (0.0f, 0.0f);
            std::cout << "    do nó do clipe ao Volume, -3 dB: EQ 0 / 0,5 / 1 (Air 1): " << juce::String (fcEq0, 0) << " / " << juce::String (fcEq5, 0) << " / " << juce::String (fcEq1, 0) << " Hz; Air 0 (EQ 1): "
                      << juce::String (fcAir0, 0) << " Hz; EQ 0 e Air 0: " << juce::String (fcBoth, 0) << " Hz" << std::endl;
            check (fcEq0 > 300.0 && fcEq0 < 723.0 && fcEq5 > fcEq0 * 3.0 && fcEq1 > 20000.0 && std::abs (fcAir0 - 362.0) < 15.0 && fcBoth < fcAir0 && fcBoth < fcEq0,
                   "EQ e Air: cantos de -3 dB "_u + juce::String (fcEq0, 0) + " Hz (EQ mínimo; 723 Hz sem a carga do Air) a "_u + juce::String (fcEq1, 0) + " Hz (máximo); Air mínimo "_u + juce::String (fcAir0, 0) + " Hz (362 Hz com a carga do Volume; 289 Hz sem ela)");
        }

        // 3. Clipe: patamar na posição da chave. Pico do nó (sonda) com Drive no máximo; os três têm de sair distintos e na ordem BAT41 < LED < sem diodos
        double nodePeak[3] {}, outPeak[3] {};
        {
            std::cout << "    seno de 220 Hz, 0,25 V, Drive máx., EQ 0,5, Air 1, Volume 1: pico no nó do clipe e na saída (V), nível da fundamental (dBV) e 2º / 3º harmônicos (dB re a fundamental)" << std::endl;
            int k = 0;
            for (const auto h : heads)
            {
                setup (1.0f, 0.5f, 1.0f, 1.0f, h);
                p.resetProbe();
                const auto hot = hotSine (p, 220.0, 0.25);
                const auto pr = p.getProbe();
                nodePeak[k] = juce::jmax (pr.nodeMax, -pr.nodeMin);
                outPeak[k] = juce::jmax (hot.peakPos, hot.peakNeg);
                std::cout << std::fixed << std::setprecision (3) << "      " << name (h) << ": nó +" << pr.nodeMax << " / " << pr.nodeMin << ", saída +" << hot.peakPos << " / -" << hot.peakNeg << ", fundamental "
                          << std::setprecision (2) << toDb (hot.h1) << " dBV, 2º " << toDb (hot.h2 / hot.h1) << ", 3º " << toDb (hot.h3 / hot.h1) << std::endl;
                ++k;
            }
            check (nodePeak[0] > 0.35 && nodePeak[0] < 0.6 && nodePeak[1] > 1.5 && nodePeak[1] < 2.0 && nodePeak[2] > 2.3 && nodePeak[2] <= 2.85 + 1.0e-9,
                   "pico no nó do clipe: BAT41 "_u + juce::String (nodePeak[0], 2) + " V (~0,45), LED " + juce::String (nodePeak[1], 2) + " V (~1,75), sem diodos " + juce::String (nodePeak[2], 2) + " V (o trilho do op-amp, 2,85)");
            check (nodePeak[0] < nodePeak[1] && nodePeak[1] < nodePeak[2] && outPeak[0] < outPeak[1] && outPeak[1] < outPeak[2],
                   "Headroom: picos distintos e na ordem esperada, no nó e na saída (25 W < 50 W < 100 W: "_u + juce::String (outPeak[0], 2) + " < " + juce::String (outPeak[1], 2) + " < " + juce::String (outPeak[2], 2) + " V)");

            // o mesmo com sinais mais fracos (nível de entrada de guitarra): com 80 dB de ganho só o Drive no mínimo ou perto dele deixa o 5 mV sem saturar os op-amps
            for (const float drive : { 0.0f, 0.2f })
            {
                std::cout << "    Drive " << drive << ", EQ 0,5, Air 1: fundamental (dBV) e 3º harmônico (dB re a fundamental) por entrada, 25W / 50W / 100W:" << std::endl;
                for (const double a : { 0.001, 0.005, 0.02 })
                {
                    std::cout << "      " << a * 1000.0 << " mV:";
                    for (const auto h : heads)
                    {
                        setup (drive, 0.5f, 1.0f, 1.0f, h);
                        const auto hot = hotSine (p, 220.0, a);
                        std::cout << std::fixed << std::setprecision (1) << "  " << name (h) << " " << toDb (hot.h1) << " / " << toDb (hot.h3 / hot.h1);
                    }
                    std::cout << std::endl;
                }
            }
            // pelas três posições o clipe é ímpar (diodo antiparalelo): quase simétrico
            double worstAsym = 0.0;
            for (const auto h : { H::w25, H::w50 })
            {
                setup (1.0f, 0.5f, 1.0f, 1.0f, h);
                p.resetProbe();
                run (p, sine (1000.0, 0.25, (int) sr));
                const auto pr = p.getProbe();
                worstAsym = juce::jmax (worstAsym, std::abs (pr.nodeMax + pr.nodeMin) / (pr.nodeMax - pr.nodeMin));
            }
            check (worstAsym < 0.05, "clipe simétrico no nó (BAT41 e LED, 1 kHz: assimetria "_u + juce::String (100.0 * worstAsym, 2) + " %)");
        }

        // O Drive vai do limpo à saturação ao longo do curso (ele age nos dois estágios): com 50 mV o mínimo é limpo no LED
        {
            double thd[4] {};
            int k = 0;
            for (const float d : { 0.0f, 0.25f, 0.5f, 1.0f })
            {
                setup (d, 0.5f, 0.5f);
                thd[k++] = 100.0 * thdRatio (run (p, sine (220.0, 0.05, (int) sr)).left, 220.0);
            }
            check (thd[0] < 1.0 && thd[1] > 5.0 && thd[2] > thd[1] && thd[3] > thd[2], "Drive 0 / 0,25 / 0,5 / 1 com 50 mV: THD "_u + juce::String (thd[0], 1) + " / " + juce::String (thd[1], 1) + " / " + juce::String (thd[2], 1) + " / " + juce::String (thd[3], 1) + " %");
        }

        // 4. Op-amps: o slew nunca passa o do componente e a excursão fica nos trilhos
        {
            const auto& o = Cruncher::opAmp();
            double worstSlew = 0.0, hi1 = 0.0, lo1 = 0.0, hi2 = 0.0, lo2 = 0.0;
            const Signal hots[] = { sine (1000.0, 1.0, (int) sr), sine (5000.0, 0.5, (int) sr), sine (10000.0, 10.0, (int) sr), noise ((int) sr, 1.0f), impulse (4800) };
            for (const auto& in : hots)
            {
                setup (1.0f, 1.0f, 1.0f, 1.0f, H::w100);
                p.resetProbe();
                run (p, in);
                const auto pr = p.getProbe();
                worstSlew = juce::jmax (worstSlew, pr.maxSlewVps); hi1 = juce::jmax (hi1, pr.s1Max); lo1 = juce::jmin (lo1, pr.s1Min); hi2 = juce::jmax (hi2, pr.s2Max); lo2 = juce::jmin (lo2, pr.s2Min);
            }
            std::cout << "    LM833: slew máx. observado " << juce::String (worstSlew / 1.0e6, 3) << " V/us (do componente " << juce::String (o.slewVps / 1.0e6, 1) << "), excursão do estágio 1 +"
                      << juce::String (hi1, 3) << " / " << juce::String (lo1, 3) << " V, do estágio 2 +" << juce::String (hi2, 3) << " / " << juce::String (lo2, 3) << " V (trilhos +" << o.railHi << " / " << o.railLo << ")" << std::endl;
            // A 4x (192 kHz) uma amostra dura 5,2 us: a 7 V/us o op-amp percorreria 36 V por amostra, mais que os 5,7 V entre os trilhos, então o limite de slew do LM833 não chega a agir (a banda
            // vem do GBW e a borda do clipe é de uma amostra). Isto é o que se mede: o maior passo observado é a excursão inteira entre os trilhos numa amostra (a borda é de uma amostra) e fica
            // bem abaixo do slew; subir o oversampling ou baixar o slew do componente até ele passar a limitar (passo de 1,1 V/us contra 7) faria o teste falhar.
            const double railStep = (o.railHi - o.railLo) * sr * (1 << cruncherOsOrder);
            check (worstSlew > 0.9 * railStep && worstSlew < 0.25 * o.slewVps,
                   "o slew do LM833 ("_u + juce::String (o.slewVps / 1.0e6, 1) + " V/us) não limita a "_u + juce::String (1 << cruncherOsOrder) + "x: o maior passo observado, " + juce::String (worstSlew / 1.0e6, 3) + " V/us, é a excursão entre os trilhos numa amostra ("_u
                       + juce::String (railStep / 1.0e6, 3) + ") e fica abaixo de um quarto do slew");
            check (hi1 <= o.railHi + 1.0e-9 && lo1 >= o.railLo - 1.0e-9 && hi2 <= o.railHi + 1.0e-9 && lo2 >= o.railLo - 1.0e-9 && hi1 > 0.98 * o.railHi && lo1 < 0.98 * o.railLo && hi2 > 0.98 * o.railHi && lo2 < 0.98 * o.railLo,
                   "a saída dos dois op-amps chega aos trilhos e não passa deles (estágio 1 +"_u + juce::String (hi1, 2) + " / " + juce::String (lo1, 2) + " V, estágio 2 +"_u + juce::String (hi2, 2) + " / " + juce::String (lo2, 2) + " V)");
            // com o Drive no máximo e uma guitarra de 100 mV o estágio 1 já satura (ganho de 102 x 0,1 V = 10 V): os dois op-amps clipam
            setup (1.0f, 0.5f, 0.5f);
            p.resetProbe();
            run (p, sine (220.0, 0.1, (int) (sr / 2)));
            const auto pr = p.getProbe();
            check (pr.s1Max > 0.98 * o.railHi && pr.s2Max > 0.98 * o.railHi, "Drive no máximo e 100 mV: os dois op-amps saturam (estágio 1 +"_u + juce::String (pr.s1Max, 2) + " V, estágio 2 +"_u + juce::String (pr.s2Max, 2) + " V)");
        }

        // 5. Robustez, DC, latência e estalo (inclusive na chave Headroom)
        bool ok = true;
        for (const auto h : heads)
            for (float drive : { 0.0f, 1.0f })
                for (float eq : { 0.0f, 1.0f })
                    for (float air : { 0.0f, 1.0f })
                    {
                        setup (drive, eq, air, 1.0f, h);
                        ok = ok && survives (p, 6.0f);   // 6 V: a excursão dos op-amps (5,7 V pico a pico) com o C7 carregado pelo duty cycle (sem diodos nada o descarrega além da carga)
                    }
        check (ok, "seno de 10 V, ruído e impulso nos extremos, nas três posições: sem NaN/Inf, preso pelos op-amps e pelo diodo"_u);
        {
            bool finite = true;
            for (const auto h : heads)
            {
                setup (1.0f, 1.0f, 1.0f, 1.0f, h);
                finite = finite && finiteAndBounded (run (p, sine (997.0, 2.0, 9600)).left, 6.0f) && finiteAndBounded (run (p, sine (30.0, 2.0, 9600)).left, 6.0f)
                         && finiteAndBounded (run (p, noise (9600, 2.0f)).left, 6.0f) && finiteAndBounded (run (p, sine (9000.0, 2.0, 9600)).left, 6.0f);
            }
            check (finite, "Drive no máximo e 2 V na entrada (seno de 30 Hz, 997 Hz e 9 kHz, e ruído), nas três posições: sem NaN/Inf"_u);
        }
        setup (0.5f, 0.5f, 0.5f);
        const auto dc = run (p, Signal ((size_t) sr * 3, 0.5f)).left;   // o degrau de 0,5 V satura os dois op-amps e carrega o C7 (2,2 µF, tau ~0,2 s): 3 s para assentar
        check (std::abs (dc.back()) < 1.0e-3f, "DC na entrada não passa (acoplamentos): "_u + juce::String (dc.back(), 5));
        check (p.getLatencySamples() > 0, "oversampling informa latência: "_u + juce::String (p.getLatencySamples()) + " amostras");
        {
            setup (1.0f, 0.5f, 1.0f);
            const auto quiet = run (p, Signal ((size_t) sr / 10, 0.0f)).left;
            float peak = 0.0f;
            for (const float v : quiet) peak = juce::jmax (peak, std::abs (v));
            check (peak == 0.0f, "silêncio na entrada logo depois do prepare: saída "_u + juce::String (peak, 8) + " (todos os capacitores começam descarregados, que é o repouso do circuito)"_u);
        }
        const auto guitarish = sine (220.0, 0.02, 24000), hotSignal = sine (220.0, 0.25, 24000);
        checkNoClick ("Cruncher: drive 0 -> 1", p, guitarish, [&] { setup (0.0f, 0.5f, 0.5f); }, [&] { p.setDrive (1.0f); });
        checkNoClick ("Cruncher: drive 1 -> 0", p, guitarish, [&] { setup (1.0f, 0.5f, 0.5f); }, [&] { p.setDrive (0.0f); });
        checkNoClick ("Cruncher: eq 0 -> 1", p, hotSignal, [&] { setup (0.5f, 0.0f, 0.5f); }, [&] { p.setEq (1.0f); });
        checkNoClick ("Cruncher: air 0 -> 1", p, hotSignal, [&] { setup (0.5f, 0.5f, 0.0f); }, [&] { p.setAir (1.0f); });
        checkNoClick ("Cruncher: volume 0,3 -> 1", p, hotSignal, [&] { setup (0.5f, 0.5f, 0.5f, 0.3f); }, [&] { p.setVolume (1.0f); });
        for (const auto from : heads)
            for (const auto to : heads)
            {
                if (from == to) continue;
                const juce::String label = juce::String ("Cruncher: ") + name (from) + " -> " + name (to);
                checkNoClick (label + " (sinal fraco)", p, guitarish, [&] { setup (1.0f, 0.5f, 1.0f, 1.0f, from); }, [&] { p.setHeadroom (to); });
                checkNoClick (label + " (sinal quente)", p, hotSignal, [&] { setup (1.0f, 0.5f, 1.0f, 1.0f, from); }, [&] { p.setHeadroom (to); });

                // depois da rampa a saída é a do modo fixo no modo novo (nada do modo de partida fica nos estados). O estado lento é o C7 (2,2 µF contra o clipe e o EQ), então a rodada
                // é de 2 s e a comparação só na cauda.
                const auto longSignal = sine (220.0, 0.25, 96000);
                auto render = [&] (H start, bool switchAtBlock60)
                {
                    setup (1.0f, 0.5f, 1.0f, 1.0f, start);
                    return run (p, longSignal, [&] (int blk) { if (switchAtBlock60 && blk == 60) p.setHeadroom (to); }).left;
                };
                const auto fixedTo = render (to, false), moving = render (from, true);
                float tailErr = 0.0f, tailPeak = 0.0f;
                for (size_t i = moving.size() - 4000; i < moving.size(); ++i) { tailErr = juce::jmax (tailErr, std::abs (moving[i] - fixedTo[i])); tailPeak = juce::jmax (tailPeak, std::abs (fixedTo[i])); }
                check (tailErr < 0.01f * tailPeak, label + ": termina igual ao modo fixo (erro "_u + juce::String (tailErr, 7) + ", " + juce::String (100.0f * tailErr / tailPeak, 3) + " % do pico)");
            }
        // Drive, EQ e Air: o transitório do knob contra a referência quase estática (a realimentação do estágio 1 guarda a tensão dos capacitores: só as resistências mudam)
        for (const auto& [from, to] : { std::pair { 0.0, 1.0 }, { 1.0, 0.0 } })
        {
            const auto what = juce::String (from, 0) + " -> " + juce::String (to, 0);
            checkQuasiStatic ("Cruncher drive "_u + what, p, [&] (double d) { p.setDrive ((float) d); p.setEq (0.5f); p.setAir (0.5f); p.setVolume (1.0f); p.setHeadroom (H::w50); }, from, to,
                              [] (double d) { return Cruncher::linearResponse (220.0, (float) d, 0.5f, 0.5f, 1.0f, H::w50); }, amp, 0.3);
            checkQuasiStatic ("Cruncher eq "_u + what, p, [&] (double e) { p.setDrive (0.5f); p.setEq ((float) e); p.setAir (0.5f); p.setVolume (1.0f); p.setHeadroom (H::w50); }, from, to,
                              [] (double e) { return Cruncher::linearResponse (220.0, 0.5f, (float) e, 0.5f, 1.0f, H::w50); }, amp, 0.05);
            checkQuasiStatic ("Cruncher air "_u + what, p, [&] (double a) { p.setDrive (0.5f); p.setEq (0.5f); p.setAir ((float) a); p.setVolume (1.0f); p.setHeadroom (H::w50); }, from, to,
                              [] (double a) { return Cruncher::linearResponse (220.0, 0.5f, 0.5f, (float) a, 1.0f, H::w50); }, amp, 0.05);
        }
        {   // latência real pela fase em baixa frequência contra a fórmula do circuito
            double worst = 0.0;
            for (const auto h : heads)
                for (const double f : { 150.0, 300.0, 600.0 })
                {
                    setup (0.0f, 1.0f, 1.0f, 1.0f, h);
                    worst = juce::jmax (worst, std::abs (measuredLatency (p, f, amp, Cruncher::linearResponse (f, 0.0f, 1.0f, 1.0f, 1.0f, h)) - (double) p.getLatencySamples()));
                }
            check (p.getLatencySamples() > 0 && worst < 0.1, "Cruncher: latência medida pela fase (150 a 600 Hz, nas três posições) = a informada, "_u + juce::String (p.getLatencySamples()) + " amostras (diferença máx. "_u + juce::String (worst, 3) + ")");
        }
        checkNonFinite ("Cruncher", p, [&] { setup (0.5f, 0.5f, 0.5f); }, [&] (float k) { p.setDrive (k); }, 0.5f);
        checkNonFinite ("Cruncher (EQ, Drive no máximo)"_u, p, [&] { setup (1.0f, 0.5f, 0.5f); }, [&] (float k) { p.setEq (k); }, 0.5f);
        checkNonFinite ("Cruncher (Air)", p, [&] { setup (0.5f, 0.5f, 0.5f); }, [&] (float k) { p.setAir (k); }, 0.5f);
        checkNonFinite ("Cruncher (Volume)", p, [&] { setup (0.5f, 0.5f, 0.5f); }, [&] (float k) { p.setVolume (k); }, 1.0f);

        // 6. Estéreo, alocação, CPU, aliasing
        checkStereo ("Cruncher", p, [&] { setup (1.0f, 0.5f, 1.0f); });
        setup (0.5f, 0.5f, 0.5f);
        checkNoAllocations ("Cruncher", p, [&] (int k) { p.setDrive ((float) (k % 11) / 10.0f); p.setEq ((float) (k % 7) / 6.0f); p.setAir ((float) (k % 5) / 4.0f); p.setVolume ((float) (k % 3) / 2.0f);
                                                           p.setHeadroom (heads[(size_t) (k / 5) % 3]); });
        for (const auto h : heads)
        {
            setup (1.0f, 1.0f, 1.0f, 0.5f, h);
            reportCpu ((juce::String ("Cruncher ") + name (h) + " (L = R)").toRawUTF8(), p);
        }
        setup (1.0f, 1.0f, 1.0f, 0.5f);
        reportCpuStereo ("Cruncher", p);
        setup (0.5f, 0.5f, 0.5f);
        reportCpuMoving ("Cruncher", p, [&] (int k) { const float v = k % 2 == 0 ? 0.2f : 0.8f; p.setDrive (v); p.setEq (v); p.setAir (v); p.setVolume (v); p.setHeadroom (heads[(size_t) (k / 2) % 3]); });
        std::cout << "    memória: " << sizeof (Cruncher) << " bytes por instância no objeto, fora os buffers do oversampling (~ " << (1 << cruncherOsOrder) * 4 * 2 * 3 / 2
                  << " bytes por amostra do bloco máximo)" << std::endl;
        // Aliasing, Drive, EQ e Air no máximo (o pior caso: nada filtra o que dobra), nas três posições. A 4x o clipe dos op-amps é quase quadrado (a borda cabe numa amostra do domínio
        // sobreamostrado, ver o slew acima) e o espectro cai só 6 dB/oitava: o que passa de 96 kHz (o Nyquist do 4x) dobra para a banda. Medido (EQ e Air no máximo, 0,25 V, seno puro,
        // 1,23 / 2,21 / 3,31 kHz, até 20 kHz, 4x): 25 W -39 / -40 / -34 dB, 50 W -42 / -46 / -37, 100 W -42 / -47 / -43; a 8x (cruncherOsOrder = 3): 25 W -63 / -54 / -43, 50 W -58 / -54 / -49,
        // 100 W -60 / -54 / -51, por +76 % de CPU (196 / 190 / 128 us por bloco a 48 kHz contra 111 / 103 / 74) e, no pior caso (L e R diferentes, a 192 kHz), 55 % do bloco contra 31 %, que
        // passa do limite de 50 % dos testes; a 2x: -27 / -23 / -20 dB e 3 dB de erro de pequeno sinal em 16 kHz (a bilinear a 96 kHz). Ficou 4x como o Yellow Distortion (mesma
        // medida, mesma conclusão): as notas reais ficam bem melhores (110 / 220 / 440 Hz: -69 a -76 / -55 a -66 / -51 dB). Os limites são por frequência e por posição da chave, cada um 2 dB
        // acima do medido (arredondado para cima em 0,5 dB), para uma regressão de poucos dB aparecer em qualquer das 9 células (a folga única de 11 dB, da pior célula, deixava passar ~10 dB nas outras).
        // Medido a 48 kHz (1,23 / 2,21 / 3,31 kHz): 25 W -39,3 / -39,7 / -34,1; 50 W -41,8 / -45,7 / -37,1; 100 W -41,8 / -46,7 / -43,2. Notas graves, o pior de 110 / 220 / 440 Hz (sempre 440 Hz): -50,9 / -50,8 / -50,8.
        const std::array<std::array<double, 3>, 3> limits { { { -37.0, -37.5, -32.0 }, { -39.5, -43.5, -35.0 }, { -39.5, -44.5, -41.0 } } };   // [chave][1,23 / 2,21 / 3,31 kHz]
        for (const auto h : heads)
        {
            checkAliasingLimits (juce::String ("Cruncher ") + name (h), p, [&] { setup (1.0f, 1.0f, 1.0f, 0.5f, h); }, 1 << cruncherOsOrder, limits[(size_t) h], 20000.0);
            for (const float eqk : { 0.5f, 1.0f })
            {
                std::cout << "    aliasing até 20 kHz, " << name (h) << ", EQ " << eqk << ":";
                for (const double nominal : { 1230.0, 2210.0, 3310.0 })
                {
                    setup (1.0f, eqk, 1.0f, 0.5f, h);
                    std::cout << "  " << nominal << " Hz " << std::setprecision (1) << std::fixed << aliasingDb (run (p, sine (nominal, 0.25, (int) (3.0 * sr))).left, nominal, 20000.0) << " dB;";
                }
                std::cout << std::endl;
            }
            std::cout << "    aliasing até 20 kHz, " << name (h) << ", EQ 1, notas graves:";
            double lowest = -200.0;
            for (const double nominal : { 110.0, 220.0, 440.0 })
            {
                setup (1.0f, 1.0f, 1.0f, 0.5f, h);
                const double a = aliasingDb (run (p, sine (nominal, 0.25, (int) (3.0 * sr))).left, nominal, 20000.0);
                lowest = juce::jmax (lowest, a);
                std::cout << "  " << nominal << " Hz " << std::setprecision (1) << std::fixed << a << " dB;";
            }
            std::cout << std::endl;
            check (lowest < -48.5, juce::String (name (h)) + ": aliasing nas notas graves (110, 220 e 440 Hz) abaixo de -48,5 dB ("_u + juce::String (lowest, 1) + " dB no pior)");
        }
    }

    // Big Fuzz (Big Muff Pi modelado do circuito, TBX-719) ---------------------------------------------------------------------------------
    // Pior bloco na taxa `rate` com blocos de `n` amostras, L e R diferentes e os knobs e a chave mexendo (o caso mais caro): média, p99 e máximo em us.
    template <typename Fx>
    std::array<double, 3> worstBlockOnce (Fx& fx, double rate, int n, const std::function<void (int)>& wiggle)
    {
        juce::ScopedNoDenormals noDenormals;
        juce::AudioBuffer<float> buf (2, n);
        juce::dsp::AudioBlock<float> block (buf);
        juce::dsp::ProcessContextReplacing<float> ctx (block);
        fx.prepare ({ rate, (juce::uint32) n, 2 });
        const int blocks = (int) (4.0 * rate / n);   // 4 s de áudio
        std::vector<double> t;
        t.reserve ((size_t) blocks);
        juce::Random rng (7);
        for (int k = 0; k < blocks; ++k)
        {
            for (int i = 0; i < n; ++i)
            {
                const double ph = 2.0 * pi * 196.0 * (double) (k * n + i) / rate;
                buf.setSample (0, i, (float) (0.3 * std::sin (ph)));
                buf.setSample (1, i, (float) (0.3 * std::sin (1.5 * ph) + 0.01 * (rng.nextFloat() - 0.5f)));
            }
            wiggle (k);
            const auto t0 = juce::Time::getHighResolutionTicks();
            fx.process (ctx);
            if (k >= blocks / 8) t.push_back (juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1.0e6);
        }
        double mean = 0.0;
        for (const double v : t) mean += v;
        mean /= (double) t.size();
        std::sort (t.begin(), t.end());
        return { mean, t[(size_t) (0.99 * (double) (t.size() - 1))], t.back() };
    }

    // Tempo de relógio: outro processo só deixa a medida mais lenta. Se o p99 passar de 50 % do prazo, mede de novo (até 3 vezes) e
    // fica a rodada de menor p99; uma regressão de verdade falha nas três.
    template <typename Fx>
    std::array<double, 3> worstBlockUs (Fx& fx, double rate, int n, const std::function<void (int)>& wiggle)
    {
        const double deadline = (double) n / rate * 1.0e6;
        auto best = worstBlockOnce (fx, rate, n, wiggle);
        for (int attempt = 1; attempt < 3 && best[1] >= 0.5 * deadline; ++attempt)
            if (const auto again = worstBlockOnce (fx, rate, n, wiggle); again[1] < best[1])
                best = again;
        return best;
    }

    void testBigFuzz()
    {
        std::cout << "Big Fuzz (Big Muff Pi: Triangle, Ram's Head e Russian)" << std::endl;
        using V = BigFuzz::Version;
        BigFuzz p;
        auto setup = [&] (float sustain, float tone, float volume, V v = BigFuzz::Version::russian)
        {
            p.setSustain (sustain); p.setTone (tone); p.setVolume (volume); p.setVersion (v);
            p.prepare ({ sr, (juce::uint32) blockSize, 2 });
        };
        const V versions[] = { V::triangle, V::ramsHead, V::russian };
        const auto name = [] (V v) { return v == V::triangle ? "Triangle" : v == V::ramsHead ? "Ram's Head" : "Russian"; };
        constexpr double amp = 1.0e-7;   // pequeno sinal: com até ~70 dB de ganho o nó dos diodos fica abaixo de 1 mV
        const auto db = [] (Cx v) { return toDb (std::abs (v)); };
        {   // custo do prepare (só registrado): o primeiro do processo e a média de 20 seguidos
            const auto t0 = juce::Time::getHighResolutionTicks();
            setup (0.5f, 0.5f, 1.0f);
            const auto t1 = juce::Time::getHighResolutionTicks();
            for (int k = 0; k < 20; ++k) setup (0.5f, 0.5f, 1.0f);
            const auto t2 = juce::Time::getHighResolutionTicks();
            std::cout << "    prepare: o primeiro " << juce::String (juce::Time::highResolutionTicksToSeconds (t1 - t0) * 1.0e3, 2) << " ms, os seguintes "
                      << juce::String (juce::Time::highResolutionTicksToSeconds (t2 - t1) * 1.0e3 / 20.0, 2) << " ms" << std::endl;
        }

        // 0. Regressão da tabela de componentes: trava os valores que distinguem as três versões nos lidos dos esquemas do Kit Rae (a conferência contra os esquemas é a
        //    leitura registrada em BigFuzz.cpp; este teste só pega uma edição acidental da tabela, não prova a leitura)
        {
            const auto& t = BigFuzz::parts (V::triangle);
            const auto& r = BigFuzz::parts (V::ramsHead);
            const auto& u = BigFuzz::parts (V::russian);
            check (t.R22 == 82.0 && t.R21 == 150.0 && t.R10 == 82.0 && t.R13 == 22.0e3 && t.R11 == 22.0e3 && t.R14 == 82.0e3 && t.R9 == 390.0e3 && t.C10 == 560.0e-12 && t.C6 == 0.05e-6
                       && t.R5 == 39.0e3 && t.R8 == 39.0e3 && t.C9 == 0.004e-6 && t.R23 == 820.0 && t.R19 == 8.2e3 && t.R7 == 390.0e3 && t.R6 == 12.0e3,
                   "regressão: Triangle = Kit Rae \"V1 Triangle 72#2\": emissores 82 / 150 / 82 ohm, coletores 22 k / 12 k / 22 k, 390 k e 560 pF, clipe de 0,05 µF, tone 39 k / 39 k"_u);
            check (r.R22 == 100.0 && r.R21 == 100.0 && r.R10 == 100.0 && r.R13 == 12.0e3 && r.R11 == 12.0e3 && r.C10 == 470.0e-12 && r.C6 == 0.1e-6 && r.R5 == 33.0e3 && r.R8 == 33.0e3
                       && r.R23 == 560.0 && r.R19 == 8.2e3 && r.R7 == 470.0e3 && r.R6 == 12.0e3,
                   "regressão: Ram's Head = Kit Rae \"V2 Violet 1st Version 1973 #4\": emissores de 100 ohm, coletores de 12 k, 470 pF, clipe de 0,1 µF, tone 33 k / 33 k, R23 560 ohm"_u);
            check (u.R22 == 390.0 && u.R21 == 390.0 && u.R10 == 390.0 && u.R13 == 12.0e3 && u.C10 == 470.0e-12 && u.C6 == 0.047e-6 && u.R5 == 22.0e3 && u.R8 == 20.0e3 && u.C9 == 0.0039e-6
                       && u.R23 == 1.0e3 && u.R19 == 10.0e3 && u.R2 == 39.0e3 && u.R6 == 10.0e3 && u.R4 == 2.7e3,
                   "regressão: Russian = Kit Rae \"V7C / V8 Bubble Font\" (= netlist do Big-Bubble-Muff): emissores de 390 ohm, 470 pF, clipe de 0,047 µF, tone 22 k / 3,9 nF e 20 k / 10 nF, R4 2,7 k"_u);
        }
        {   // A tabela de repouso ao longo da chave (257 posições, calculada offline por Newton): o resíduo de Kirchhoff de cada estágio em cada entrada
            const double r = BigFuzz::restResidual();
            check (r < 1.0e-12, "tabela de repouso: o Newton offline convergiu nas 257 posições da chave (maior resíduo de Kirchhoff "_u + juce::String (r) + " A, contra correntes de ~1 mA)");
        }

        // 1. Referência de ouro (Russian): o ngspice-47 rodando o mesmo netlist com o mesmo subconjunto de modelos (dados do Big-Bubble-Muff-VST3, MIT, com a licença em
        //    BigBubbleMuffSpice.h). Ponto de repouso nó a nó, a resposta AC (entrada -> saída, Volume no máximo) e a forma de onda com sinal grande.
        {
            const auto x = BigFuzz::bias (V::russian);
            double worst = 0.0;
            for (size_t k = 0; k < 14; ++k) worst = juce::jmax (worst, std::abs (x[k] - bigBubbleMuff::op[k]));
            check (worst < 1.0e-3, "Russian: ponto de repouso igual ao do ngspice nos 14 nós (erro máx. "_u + juce::String (worst * 1.0e3, 4) + " mV)");
            double worstAc = 0.0;
            for (const auto& a : bigBubbleMuff::ac) worstAc = juce::jmax (worstAc, std::abs (db (BigFuzz::linearResponse (a.hz, a.sus, a.tone, 1.0f, V::russian)) - a.db));
            check (worstAc < 0.05, "Russian: a fórmula de pequeno sinal = a análise AC do ngspice (17 pontos, 50 Hz a 10 kHz, Sustain e Tone de 0 a 1; erro máx. "_u + juce::String (worstAc, 4) + " dB)");

            // Forma de onda (o que escolheu o modelo nodal): o circuito do DSP direto na taxa sobreamostrada (prepare a 48 kHz = 192 kHz, a grade do ngspice), sem os filtros
            // do oversampling, desde o repouso, contra o último período de cada transitório. Erro = RMS da diferença / RMS da referência nos 48 pontos.
            // Limites: o medido + ~3 dB. Medido no trecho: 1 kHz (Sustain 0,75; 10 mV / 0,1 V / 1 V) -64,9 / -59,1 / -44,1 dB; 100 Hz (0,1 V; Sustain 0 / 0,5 / 1)
            // -100,4 / -99,9 / -101,4 dB. Nos arquivos inteiros (desde t = 0, com a carga dos capacitores; medido na implementação e de novo na revisão, fora do teste):
            // -66,0 / -49,5 / -43,6 e -100,2 / -96,8 / -89,8 dB.
            const double tranLimit[6] = { -62.0, -56.0, -41.0, -97.0, -97.0, -98.0 };
            std::cout << "    Russian contra o ngspice, forma de onda (último período, 48 pontos), erro em dB:";
            bool tranOk = true;
            for (size_t r = 0; r < std::size (bigBubbleMuff::tran); ++r)
            {
                const auto& t = bigBubbleMuff::tran[r];
                p.setSustain (t.sus); p.setTone (0.5f); p.setVolume (1.0f); p.setVersion (V::russian);
                p.prepare ({ bigBubbleMuff::tranRate / 4.0, (juce::uint32) blockSize, 2 });
                const int n = t.first + 47 * t.step + 1;
                std::vector<double> in ((size_t) n), out ((size_t) n);
                for (int k = 0; k < n; ++k) in[(size_t) k] = t.amp * std::sin (2.0 * pi * t.hz * (double) k / bigBubbleMuff::tranRate);
                p.runCircuit (in.data(), out.data(), n);
                double e2 = 0.0, r2 = 0.0;
                for (size_t j = 0; j < 48; ++j)
                {
                    const double d = out[(size_t) (t.first + (int) j * t.step)] - t.out[j];
                    e2 += d * d;
                    r2 += t.out[j] * t.out[j];
                }
                const double err = 10.0 * std::log10 (e2 / r2);
                tranOk = tranOk && err < tranLimit[r];
                std::cout << "  " << juce::String (t.hz, 0) << " Hz " << juce::String (t.amp, 2) << " V Sustain " << juce::String (t.sus, 2) << ": " << juce::String (err, 1) << ";";
            }
            std::cout << std::endl;
            check (tranOk, "Russian: forma de onda igual à do ngspice, cada uma até ~3 dB acima do medido (6 transitórios: 1 kHz de 10 mV a 1 V e 100 Hz com o Sustain de 0 a 1)"_u);
        }

        // 2. Pequeno sinal do DSP = a fórmula do esquema, nas três versões
        for (const auto v : versions)
        {
            SmallSignalError worst;
            for (const float sustain : { 0.0f, 0.5f, 1.0f })
                for (const float tone : { 0.0f, 0.5f, 1.0f })
                    for (double f : { 40.0, 100.0, 300.0, 1000.0, 2000.0, 4000.0, 6000.0, 10000.0, 16000.0 })
                    {
                        setup (sustain, tone, 1.0f, v);
                        const double got = smallSignalDb (p, f, amp), want = db (BigFuzz::linearResponse (f, sustain, tone, 1.0f, v));
                        worst.add (f, std::abs (got - want));
                        if (std::abs (got - want) > 0.3) std::cout << "    " << name (v) << " sustain " << sustain << " tone " << tone << " " << f << " Hz: " << got << " dB, fórmula " << want << std::endl;
                    }
            // 1.1: em x86 (Windows e Linux) o erro é um pouco maior que no Apple Silicon, 1,02 dB contra 0,80 em 10 e 16 kHz
            check (worst.ok (1.1), juce::String (name (v)) + ": pequeno sinal igual à fórmula do esquema (Sustain e Tone em 0, 0,5 e 1 x 9 frequências até 16 kHz, erro máx. "_u + worst.text() + ")");
        }
        {   // Volume (com a carga de 1 MΩ)
            SmallSignalError worst;
            for (const float volume : { 0.2f, 0.7f })
                for (double f : { 60.0, 500.0, 3000.0 })
                {
                    setup (0.6f, 0.4f, volume, V::russian);
                    worst.add (f, std::abs (smallSignalDb (p, f, amp) - db (BigFuzz::linearResponse (f, 0.6f, 0.4f, volume, V::russian))));
                }
            check (worst.ok(), "Volume 0,2 e 0,7: igual à fórmula (erro máx. "_u + worst.text() + ")");
        }

        // 3. Cada estágio: polarização e ganho. Coletores no DSP (sondas) contra os nós da fórmula, com 10 uV na entrada (Sustain e Tone no meio)
        for (const auto v : versions)
        {
            const auto x = BigFuzz::bias (v);
            bool biasOk = true;
            std::cout << "    " << name (v) << ", repouso (b / c / e, V):";
            for (const size_t b : { (size_t) 0, (size_t) 3, (size_t) 7, (size_t) 11 })
            {
                std::cout << "  Q" << (b == 0 ? 4 : b == 3 ? 3 : b == 7 ? 2 : 1) << " " << juce::String (x[b], 3) << " / " << juce::String (x[b + 1], 2) << " / " << juce::String (x[b + 2], 3);
                const double vbe = x[b] - x[b + 2], vce = x[b + 1] - x[b + 2];
                biasOk = biasOk && vbe > 0.55 && vbe < 0.72 && vce > 1.5 && x[b + 1] < 8.0;   // ativo direto, com folga para o sinal
            }
            std::cout << std::endl;
            check (biasOk, juce::String (name (v)) + ": os quatro transistores polarizados na região ativa (Vbe 0,55 a 0,72 V, Vce > 1,5 V, coletor abaixo de 8 V)"_u);

            const auto gains = [&] (double f)
            {
                const auto n = BigFuzz::smallSignal (f, 0.5f, 0.5f, 1.0f, v);
                return std::array<double, 4> { db (n[BigFuzz::c4]), db (n[BigFuzz::c3] / n[BigFuzz::n5]), db (n[BigFuzz::c2] / n[BigFuzz::c3]), db (n[BigFuzz::c1] / n[BigFuzz::b1]) };
            };
            const auto g1k = gains (1000.0), g300 = gains (300.0);
            std::cout << "    " << name (v) << ", ganho de cada estágio pela fórmula (300 Hz / 1 kHz, dB): entrada " << juce::String (g300[0], 1) << " / " << juce::String (g1k[0], 1) << ", clipe 1 "
                      << juce::String (g300[1], 1) << " / " << juce::String (g1k[1], 1) << ", clipe 2 " << juce::String (g300[2], 1) << " / " << juce::String (g1k[2], 1) << ", saída "
                      << juce::String (g300[3], 1) << " / " << juce::String (g1k[3], 1) << std::endl;

            double worst = 0.0;
            for (const double f : { 300.0, 1000.0, 3000.0 })
            {
                setup (0.5f, 0.5f, 1.0f, v);
                run (p, sine (f, 1.0e-5, (int) (sr / 2)));
                p.resetProbe();
                run (p, sine (f, 1.0e-5, (int) (sr / 10)));
                const auto pr = p.getProbe();
                const auto n = BigFuzz::smallSignal (f, 0.5f, 0.5f, 1.0f, v);
                const BigFuzz::Node nodes[4] = { BigFuzz::c4, BigFuzz::c3, BigFuzz::c2, BigFuzz::c1 };
                for (size_t k = 0; k < 4; ++k)
                    worst = juce::jmax (worst, std::abs (toDb (0.5 * (pr.cMax[k] - pr.cMin[k]) / (1.0e-5 * std::abs (n[(size_t) nodes[k]])))));
            }
            check (worst < 0.2, juce::String (name (v)) + ": a amplitude no coletor de cada transistor (sondas do DSP) = a da fórmula, 300 Hz a 3 kHz (erro máx. "_u + juce::String (worst, 3) + " dB)");
        }
        {   // o tone (do coletor do Q2 ao cursor, com a carga do C3 e do Q1): o vale de médios com o Tone no meio
            double fValley[3] {}, depth[3] {};
            for (const auto v : versions)
            {
                const auto ratio = [&] (double f) { const auto n = BigFuzz::smallSignal (f, 0.5f, 0.5f, 1.0f, v); return db (n[BigFuzz::t2] / n[BigFuzz::c2]); };
                double vMin = 1.0e9, fMin = 0.0;
                for (double f = 100.0; f < 10000.0; f *= 1.01)
                    if (const double r = ratio (f); r < vMin) { vMin = r; fMin = f; }
                fValley[(size_t) v] = fMin;
                depth[(size_t) v] = 0.5 * (ratio (100.0) + ratio (8000.0)) - vMin;
                std::cout << "    tone no meio, " << name (v) << ": vale em " << juce::String (fMin, 0) << " Hz, " << juce::String (vMin, 1) << " dB (100 Hz " << juce::String (ratio (100.0), 1)
                          << " dB, 8 kHz " << juce::String (ratio (8000.0), 1) << " dB; o vale fica " << juce::String (depth[(size_t) v], 1) << " dB abaixo da média dos extremos)" << std::endl;
            }
            // "Perto de 1 kHz" é o V3 do ElectroSmash (39 k / 10 nF e 4 nF / 22 k). Nas três versões daqui, pela fórmula (que bate com o AC do ngspice no Russian, acima), carregado pelo C3 e
            // pelo Q1: Triangle ~820 Hz, Ram's Head ~950 Hz, Russian ~1,4 kHz (os cantos do Russian, 796 Hz e 1,85 kHz, ficam mais altos que os do V3).
            check (fValley[0] > 700.0 && fValley[2] < 1600.0 && fValley[0] < fValley[1] && fValley[1] < fValley[2],
                   "vale do tone perto de 1 kHz e caindo com os resistores maiores do tone (Triangle 39 k, Ram's Head 33 k, Russian 20 k / 22 k): "_u + juce::String (fValley[0], 0) + " < " + juce::String (fValley[1], 0) + " < " + juce::String (fValley[2], 0) + " Hz");
            check (depth[0] > 3.0 && depth[1] > 3.0 && depth[2] > 3.0, "as três versões têm o vale de médios (scoop) com o Tone no meio"_u);
        }

        // 4. Clipes: a tensão nos diodos (d - c) de cada estágio prende em ~+-0,6 V, simétrica
        for (const auto v : versions)
        {
            double worstAsym = 0.0, lo = 1.0e9, hi = 0.0;
            for (const double f0 : { 110.0, 440.0, 1500.0 })
            {
                setup (1.0f, 0.5f, 1.0f, v);
                p.resetProbe();
                run (p, sine (f0, 0.25, (int) sr));
                const auto pr = p.getProbe();
                for (const auto& [mx, mn] : { std::pair { pr.clip3Max, pr.clip3Min }, { pr.clip2Max, pr.clip2Min } })
                {
                    worstAsym = juce::jmax (worstAsym, std::abs (mx + mn) / (mx - mn));
                    lo = juce::jmin (lo, mx, -mn);
                    hi = juce::jmax (hi, mx, -mn);
                }
                if (f0 == 440.0) std::cout << "    " << name (v) << ", 440 Hz, 0,25 V, Sustain máx.: diodos do clipe 1 +" << juce::String (pr.clip3Max, 3) << " / " << juce::String (pr.clip3Min, 3)
                                           << " V, do clipe 2 +" << juce::String (pr.clip2Max, 3) << " / " << juce::String (pr.clip2Min, 3) << " V" << std::endl;
            }
            // O "~0,6 V" é o joelho do 1N914 a ~1 mA (0,58 V pelo modelo). Aqui o C6 / C7 em série limita a corrente nos diodos a ~10 a 200 µA, então o pico fica em 0,44 a 0,54 V (0,25 a 1 V na
            // entrada); o coletor vai bem além (+-0,5 a +-4 V a 110 Hz: a reatância do C6 soma à queda nos diodos), o que o netlist dá também no ngspice.
            check (lo > 0.4 && hi < 0.65 && worstAsym < 0.05, juce::String (name (v)) + ": picos nos diodos dos dois clipes entre "_u + juce::String (lo, 2) + " e " + juce::String (hi, 2)
                                                             + " V (1N914, 10 a 200 µA pelo C6 / C7), simétricos (assimetria máx. "_u + juce::String (100.0 * worstAsym, 1) + " %)");
        }

        // 5. As três versões medidas (como saíram dos componentes; nada foi ajustado): ganho, graves e scoop
        {
            std::cout << "    pequeno sinal, Sustain máx., Tone 0,5, Volume 1 (dB): 100 Hz / 500 Hz / 1 kHz / 3 kHz" << std::endl;
            double g1k[3] {};
            for (const auto v : versions)
            {
                const auto at = [&] (double f) { return db (BigFuzz::linearResponse (f, 1.0f, 0.5f, 1.0f, v)); };
                g1k[(size_t) v] = at (1000.0);
                std::cout << "      " << name (v) << ": " << juce::String (at (100.0), 1) << " / " << juce::String (at (500.0), 1) << " / " << juce::String (at (1000.0), 1) << " / " << juce::String (at (3000.0), 1) << std::endl;
            }
            std::cout << "    seno de 220 Hz, Sustain máx., Tone 0,5, Volume 1: fundamental (dBV), 3º e 5º harmônicos (dB re a fundamental), por entrada (Triangle / Ram's Head / Russian)" << std::endl;
            for (const double a : { 0.003, 0.03, 0.3 })
            {
                std::cout << "      " << a * 1000.0 << " mV:";
                for (const auto v : versions)
                {
                    setup (1.0f, 0.5f, 1.0f, v);
                    const auto y = run (p, sine (220.0, a, (int) sr)).left;
                    const size_t n = (size_t) std::lround (std::floor (0.5 * 220.0) / 220.0 * sr), from = y.size() - n;
                    const double h1 = amplitudeAt (y, from, n, 220.0), h3 = amplitudeAt (y, from, n, 660.0), h5 = amplitudeAt (y, from, n, 1100.0);
                    std::cout << "  " << std::fixed << std::setprecision (1) << toDb (h1) << " / " << toDb (h3 / h1) << " / " << toDb (h5 / h1);
                }
                std::cout << std::endl;
            }
            check (g1k[0] > g1k[2] + 6.0 && g1k[1] > g1k[2] + 6.0, "Triangle e Ram's Head (emissores de 82 a 150 ohm) têm mais ganho que o Russian (390 ohm): "_u + juce::String (g1k[0], 1) + " / " + juce::String (g1k[1], 1) + " / " + juce::String (g1k[2], 1) + " dB a 1 kHz");
        }

        // 6. Robustez, DC, silêncio, latência e estalo (inclusive na chave)
        bool ok = true;
        for (const auto v : versions)
            for (float sustain : { 0.0f, 1.0f })
                for (float tone : { 0.0f, 1.0f })
                {
                    setup (sustain, tone, 1.0f, v);
                    ok = ok && survives (p, 9.0f);
                }
        check (ok, "seno de 10 V, ruído e impulso nos extremos, nas três versões: sem NaN/Inf, preso pela alimentação"_u);
        setup (0.5f, 0.5f, 1.0f);
        const auto dc = run (p, Signal ((size_t) sr, 0.5f)).left;
        check (std::abs (dc.back()) < 1.0e-3f, "DC na entrada não passa (acoplamentos): "_u + juce::String (dc.back(), 5));
        for (const auto v : versions)
        {
            setup (1.0f, 0.5f, 1.0f, v);
            const auto quiet = run (p, Signal ((size_t) sr / 2, 0.0f)).left;
            float peak = 0.0f;
            for (const float y : quiet) peak = juce::jmax (peak, std::abs (y));
            check (peak < 1.0e-6f, juce::String (name (v)) + ": silêncio logo depois do prepare: saída "_u + juce::String (peak, 9) + " (o circuito começa no ponto de repouso)"_u);
        }
        const auto guitarish = sine (220.0, 0.02, 24000), hotSignal = sine (220.0, 0.25, 24000);
        checkNoClick ("Big Fuzz: sustain 0 -> 1", p, guitarish, [&] { setup (0.0f, 0.5f, 1.0f); }, [&] { p.setSustain (1.0f); });
        checkNoClick ("Big Fuzz: sustain 1 -> 0", p, guitarish, [&] { setup (1.0f, 0.5f, 1.0f); }, [&] { p.setSustain (0.0f); });
        checkNoClick ("Big Fuzz: tone 0 -> 1", p, hotSignal, [&] { setup (0.5f, 0.0f, 1.0f); }, [&] { p.setTone (1.0f); });
        checkNoClick ("Big Fuzz: volume 0,3 -> 1", p, hotSignal, [&] { setup (0.5f, 0.5f, 0.3f); }, [&] { p.setVolume (1.0f); });
        for (const auto from : versions)
            for (const auto to : versions)
            {
                if (from == to) continue;
                const juce::String label = juce::String ("Big Fuzz: ") + name (from) + " -> " + name (to);
                checkNoClick (label + " (sinal fraco)", p, guitarish, [&] { setup (0.7f, 0.5f, 1.0f, from); }, [&] { p.setVersion (to); });
                checkNoClick (label + " (sinal quente)", p, hotSignal, [&] { setup (0.7f, 0.5f, 1.0f, from); }, [&] { p.setVersion (to); });
                // depois da rampa a saída é a da versão fixa (o ponto de repouso muda com a versão e os acoplamentos recarregam: 2 s, comparação só na cauda)
                const auto longSignal = sine (220.0, 0.25, 96000);
                auto render = [&] (V start, bool switchAtBlock60)
                {
                    setup (0.7f, 0.5f, 1.0f, start);
                    return run (p, longSignal, [&] (int blk) { if (switchAtBlock60 && blk == 60) p.setVersion (to); }).left;
                };
                const auto fixedTo = render (to, false), moving = render (from, true);
                float tailErr = 0.0f, tailPeak = 0.0f;
                for (size_t i = moving.size() - 4000; i < moving.size(); ++i) { tailErr = juce::jmax (tailErr, std::abs (moving[i] - fixedTo[i])); tailPeak = juce::jmax (tailPeak, std::abs (fixedTo[i])); }
                check (tailErr < 0.01f * tailPeak, label + ": termina igual à versão fixa (erro "_u + juce::String (tailErr, 7) + ", " + juce::String (100.0f * tailErr / tailPeak, 3) + " % do pico)");
            }
        // Sustain e Tone: o transitório do knob contra a referência quase estática (os pots mudam só resistências; os capacitores seguem carregados, e o degrau CC do Tone é
        // rebalanceado, ver BigFuzz.cpp). O Sustain vai de 0,1 (-20 dB) e não de 0: no zero só sobra o R23 (1 k de 101 k, -40 dB) e o desvio relativo mede o resto de um sinal
        // de 0,1 uV. Medido sem o rebalanceamento: Tone 0 -> 1 dava um estouro de 9e4 vezes o sinal de 0,1 uV.
        for (const auto& [from, to] : { std::pair { 0.0, 1.0 }, { 1.0, 0.0 } })
        {
            const auto what = juce::String (from, 0) + " -> " + juce::String (to, 0);
            const double sFrom = juce::jmax (0.1, from), sTo = juce::jmax (0.1, to);
            checkQuasiStatic ("Big Fuzz sustain "_u + juce::String (sFrom, 1) + " -> " + juce::String (sTo, 1), p,
                              [&] (double d) { p.setSustain ((float) d); p.setTone (0.5f); p.setVolume (1.0f); p.setVersion (V::russian); }, sFrom, sTo,
                              [] (double d) { return BigFuzz::linearResponse (220.0, (float) d, 0.5f, 1.0f, V::russian); }, amp, 0.3);
            checkQuasiStatic ("Big Fuzz tone "_u + what, p, [&] (double t) { p.setSustain (0.5f); p.setTone ((float) t); p.setVolume (1.0f); p.setVersion (V::russian); }, from, to,
                              [] (double t) { return BigFuzz::linearResponse (220.0, 0.5f, (float) t, 1.0f, V::russian); }, amp, 0.05);
        }
        {   // A chave e o Tone com a guitarra parada (silêncio na entrada): o rebalanceamento das cargas tira o degrau CC
            float worst = 0.0f;
            for (const auto& [from, to] : { std::pair { V::triangle, V::russian }, { V::russian, V::ramsHead }, { V::ramsHead, V::triangle } })
            {
                setup (1.0f, 0.0f, 1.0f, from);
                const auto y = run (p, Signal ((size_t) sr / 2, 0.0f), [&] (int blk) { if (blk == 20) { p.setVersion (to); p.setTone (1.0f); } }).left;
                for (const float q : y) worst = juce::jmax (worst, std::abs (q));
            }
            // medido: 4 mV de pico (o resto da interpolação do repouso a 1/128 de versão; sem o rebalanceamento, 1,1 V)
            check (worst < 0.01f, "silêncio na entrada, trocando a versão e girando o Tone de 0 a 1 juntos: saída até "_u + juce::String (worst, 6) + " V (sem tranco; sem o rebalanceamento seria ~1 V)");
        }
        {   // latência real pela fase em baixa frequência contra a fórmula do circuito
            double worst = 0.0;
            for (const auto v : versions)
                for (const double f : { 150.0, 300.0, 600.0 })
                {
                    setup (0.0f, 1.0f, 1.0f, v);
                    worst = juce::jmax (worst, std::abs (measuredLatency (p, f, amp, BigFuzz::linearResponse (f, 0.0f, 1.0f, 1.0f, v)) - (double) p.getLatencySamples()));
                }
            check (p.getLatencySamples() > 0 && worst < 0.1, "Big Fuzz: latência medida pela fase (150 a 600 Hz, nas três versões) = a informada, "_u + juce::String (p.getLatencySamples()) + " amostras (diferença máx. "_u + juce::String (worst, 3) + ")");
        }
        checkNonFinite ("Big Fuzz", p, [&] { setup (0.5f, 0.5f, 1.0f); }, [&] (float k) { p.setSustain (k); }, 0.5f);
        checkNonFinite ("Big Fuzz (Tone, Sustain no máximo)"_u, p, [&] { setup (1.0f, 0.5f, 1.0f); }, [&] (float k) { p.setTone (k); }, 0.5f);
        checkNonFinite ("Big Fuzz (Volume)", p, [&] { setup (0.5f, 0.5f, 1.0f); }, [&] (float k) { p.setVolume (k); }, 1.0f);

        // 7. Falha numérica forçada (só no build de teste): NaN no estado e o Newton com 1 iteração. A saída fica finita e volta ao repouso (os capacitores recarregam com o sinal,
        //    como o pedal ligando): sem estalo na falha, o nível volta em poucos ms e a forma de onda volta à de referência (o modo mais lento é a carga dos capacitores dos clipes,
        //    C6 / C7, que só descarregam pelos diodos: ~1 s com o Sustain no máximo, o mesmo tempo do pedal ligando).
        for (const auto v : versions)
        {
            const auto clean = sine (220.0, 0.1, 3 * (int) sr);
            setup (1.0f, 0.5f, 1.0f, v);
            const auto ref = run (p, clean).left;
            setup (1.0f, 0.5f, 1.0f, v);
            const size_t at = 40 * blockSize;
            const auto y = run (p, clean, [&] (int blk) { if (blk == 40) p.poisonNext = true; }).left;
            float peak = 0.0f;
            for (const float r : ref) peak = juce::jmax (peak, std::abs (r));
            const float regime = maxStep (ref, at - 4000, at + 4000), jump = maxStep (y, at - 128, at + 2 * blockSize);
            const size_t win = (size_t) (0.01 * sr);   // nível (RMS) em janelas de 10 ms
            size_t levelBack = at;
            for (size_t i = at; i + win <= y.size(); i += win)
                if (std::abs (toDb (rms (y, i, win) / rms (ref, i, win))) > 1.0) levelBack = i + win;
            const double levelMs = 1000.0 * (double) (levelBack - at) / sr;
            float tailErr = 0.0f;
            for (size_t i = y.size() - 4800; i < y.size(); ++i) tailErr = juce::jmax (tailErr, std::abs (y[i] - ref[i]));
            check (finiteAndBounded (y, 9.0f) && jump <= 1.5f * regime && levelMs < 50.0 && tailErr < 0.01f * peak,
                   juce::String (name (v)) + ": NaN forçado no estado: saída finita, sem estalo (maior salto "_u + juce::String (jump, 3) + " V, regime " + juce::String (regime, 3) + "), nível de volta a 1 dB em "_u
                       + juce::String (levelMs, 0) + " ms e a forma de onda igual à de referência depois de 3 s (erro "_u + juce::String (tailErr / peak, 5) + " do pico)");

            setup (1.0f, 0.5f, 1.0f, v);
            analog::exhausted.reset();
            p.testMaxIterations = 1;
            const auto capped = run (p, sine (220.0, 0.3, (int) sr / 4)).left;
            p.testMaxIterations = 0;
            const long forced = analog::exhausted.fuzz.count.load();
            const auto back = run (p, clean).left;
            float backErr = 0.0f;
            for (size_t i = back.size() - 4800; i < back.size(); ++i) backErr = juce::jmax (backErr, std::abs (back[i] - ref[i]));
            check (forced > 0 && finiteAndBounded (capped, 9.0f) && backErr < 0.01f * peak,
                   juce::String (name (v)) + ": Newton limitado a 1 iteração ("_u + juce::String (forced) + " amostras sem convergir): saída finita com a melhor estimativa e, de volta ao limite normal, igual à referência (erro "_u
                       + juce::String (backErr / peak, 5) + " do pico)");
        }

        // 8. Estéreo, alocação, CPU, aliasing
        checkStereo ("Big Fuzz", p, [&] { setup (1.0f, 0.5f, 1.0f); });
        setup (0.5f, 0.5f, 0.5f);
        checkNoAllocations ("Big Fuzz", p, [&] (int k) { p.setSustain ((float) (k % 11) / 10.0f); p.setTone ((float) (k % 7) / 6.0f); p.setVolume ((float) (k % 5) / 4.0f);
                                                         p.setVersion (versions[(size_t) (k / 5) % 3]); });
        for (const auto v : versions)
        {
            setup (1.0f, 0.5f, 0.5f, v);
            reportCpu ((juce::String ("Big Fuzz ") + name (v) + " (L = R)").toRawUTF8(), p);
        }
        setup (1.0f, 0.5f, 0.5f);
        reportCpuStereo ("Big Fuzz", p);
        setup (0.5f, 0.5f, 0.5f);
        reportCpuMoving ("Big Fuzz", p, [&] (int k) { const float v = k % 2 == 0 ? 0.2f : 0.8f; p.setSustain (v); p.setTone (v); p.setVolume (v); p.setVersion (versions[(size_t) (k / 2) % 3]); });
        {   // pior bloco de 32 amostras a 48 kHz (as outras taxas no testPedalSampleRates)
            const auto w = worstBlockUs (p, sr, 32, [&] (int k) { const float v = k % 2 == 0 ? 0.3f : 0.9f; p.setSustain (v); p.setTone (v); p.setVolume (0.5f); p.setVersion (versions[(size_t) (k / 50) % 3]); });
            const double deadline = 32.0 / sr * 1.0e6;
            std::cout << "  CPU Big Fuzz, blocos de 32 a " << sr / 1000.0 << " kHz (prazo " << juce::String (deadline, 0) << " us; L e R diferentes, knobs e chave mexendo): média " << juce::String (w[0], 1) << " us ("
                      << juce::String (100.0 * w[0] / deadline, 1) << " %), p99 " << juce::String (w[1], 1) << " us (" << juce::String (100.0 * w[1] / deadline, 1) << " %), pior " << juce::String (w[2], 1) << " us ("
                      << juce::String (100.0 * w[2] / deadline, 1) << " %)" << std::endl;
            check (withinTime (w[1] < 0.5 * deadline), "Big Fuzz: p99 do bloco de 32 amostras abaixo de 50 % do prazo a 48 kHz"_u);
        }
        std::cout << "    memória: " << sizeof (BigFuzz) << " bytes por instância no objeto, fora os buffers do oversampling (~ " << (1 << bigFuzzOsOrder) * 4 * 2 * 3 / 2 << " bytes por amostra do bloco máximo)" << std::endl;
        // Aliasing, Sustain no máximo e Tone no máximo (o mais brilhante), Volume 0,5, seno de 0,25 V, até 20 kHz. Medido (BigFuzz.h, bigFuzzOsOrder), 1,23 / 2,21 / 3,31 kHz e o pior de 110 / 220 / 440 Hz:
        //   2x: Triangle -39 / -36 / -36 (notas -75), Ram's Head -35 / -41 / -37 (notas -39: 440 Hz), Russian -40 / -39 / -38 (notas -72); e 3,4 dB de erro de pequeno sinal em 10 e 16 kHz.
        //   4x: Triangle -57 / -52 / -54 (notas -110), Ram's Head -64 / -57 / -56 (notas -72), Russian -75 / -72 / -66 (notas -119); 0,8 dB em 10 e 16 kHz.
        //   8x: Triangle -74 / -67 / -65, Ram's Head -89 / -83 / -82, Russian -106 / -102 / -98; 0,2 dB; e o dobro da CPU do 4x (192 kHz, L e R diferentes: 34 % do bloco contra 18 %).
        // Ficou 4x: o 2x reprova nas notas reais; os capacitores Miller (470 / 560 pF) já filtram os harmônicos do clipe, e a 4x o aliasing fica abaixo do do Yellow e do Cruncher.
        // Os limites são o medido + 2 dB (em 0,5 dB), como no Cruncher, para uma regressão aparecer em qualquer célula.
        const std::array<std::array<double, 3>, 3> limits { { { -54.5, -49.5, -51.5 }, { -62.0, -55.0, -53.5 }, { -73.0, -70.0, -64.0 } } };   // [versão][1,23 / 2,21 / 3,31 kHz]
        for (const auto v : versions)
        {
            checkAliasingLimits (juce::String ("Big Fuzz ") + name (v), p, [&] { setup (1.0f, 1.0f, 0.5f, v); }, 1 << bigFuzzOsOrder, limits[(size_t) v], 20000.0);
            std::cout << "    aliasing até 20 kHz, " << name (v) << ", Tone 1, notas graves:";
            double lowest = -200.0;
            for (const double nominal : { 110.0, 220.0, 440.0 })
            {
                setup (1.0f, 1.0f, 0.5f, v);
                const double a = aliasingDb (run (p, sine (nominal, 0.25, (int) (3.0 * sr))).left, nominal, 20000.0);
                lowest = juce::jmax (lowest, a);
                std::cout << "  " << nominal << " Hz " << std::setprecision (1) << std::fixed << a << " dB;";
            }
            std::cout << std::endl;
            check (lowest < -65.0, juce::String (name (v)) + ": aliasing nas notas graves (110, 220 e 440 Hz) abaixo de -65 dB ("_u + juce::String (lowest, 1) + " dB no pior)");
        }
    }

    // ---------------------------------------------------------------- Boost (MXR Micro Amp: op-amp limpo, 0 a 26 dB; TBX-720)
    void testBoost()
    {
        std::cout << "Boost (MXR Micro Amp)" << std::endl;
        Boost p;
        auto setup = [&] (float db) { p.setGainDb (db); p.prepare ({ sr, (juce::uint32) blockSize, 2 }); };
        constexpr double amp = 1.0e-4;   // pequeno sinal: com 26 dB a saída tem 2 mV, longe dos trilhos
        const double railOut = Boost::opAmp().railHi * 10.0e3 / (470.0 + 10.0e3);   // o teto da saída pelo divisor de 470 / 10 k

        // 1. Pequeno sinal = a fórmula do circuito (entrada, op-amp com o GBW e a realimentação com o C3, divisor e acoplamento de saída)
        {
            SmallSignalError worst;
            for (const float g : { 0.0f, 3.0f, 6.0f, 12.0f, 20.0f, 26.0f })
                for (const double f : { 10.0, 20.0, 40.0, 100.0, 300.0, 720.0, 1500.0, 3000.0, 6000.0, 10000.0, 16000.0 })
                {
                    setup (g);
                    const double got = smallSignalDb (p, f, amp), want = toDb (std::abs (Boost::linearResponse (f, g)));
                    worst.add (f, std::abs (got - want));
                    if (std::abs (got - want) > 0.3) std::cout << "    " << g << " dB, " << f << " Hz: " << got << " dB, fórmula " << want << std::endl;
                }
            check (worst.ok(), "pequeno sinal igual à fórmula do esquema (6 ganhos x 11 frequências de 10 Hz a 16 kHz, erro máx. "_u + worst.text() + ")");
        }

        // 2. O ganho medido é o do controle (1 kHz, DSP contra o valor do knob), e os números do ElectroSmash batem com o mapa knob -> pot
        {
            double worst = 0.0;
            std::cout << "    ganho medido a 1 kHz (dB), por knob:";
            for (float g = 0.0f; g <= 26.0f; g += 2.0f)
            {
                setup (g);
                const double got = smallSignalDb (p, 1000.0, amp);
                worst = juce::jmax (worst, std::abs (got - g));
                std::cout << "  " << g << " -> " << std::setprecision (3) << std::fixed << got << ";";
            }
            std::cout << std::endl;
            check (worst < 0.03, "ganho medido a 1 kHz igual ao do knob em 14 posições de 0 a 26 dB (erro máx. "_u + juce::String (worst, 3) + " dB)");

            const double r5At05 = Boost::gainResistance (0.5), r5Max = Boost::gainResistance (26.0), r5Min = Boost::gainResistance (0.0);
            const double stageMax = 1.0 + 56.0e3 / 2.7e3, divider = 10.0e3 / (470.0 + 10.0e3);
            std::cout << "    pot de ganho: 0 dB " << juce::String (r5Min / 1000.0, 0) << " k, +0,5 dB " << juce::String (r5At05 / 1000.0, 1) << " k, +26 dB " << juce::String (r5Max, 0) << " ohm; ganho máx. com o pot em 0: "
                      << juce::String (toDb (stageMax * divider), 2) << " dB" << std::endl;
            check (std::abs (r5At05 - 500.0e3) < 0.05 * 500.0e3 && r5Max < 200.0 && std::abs (toDb (stageMax * divider) - 26.0) < 0.5,
                   "o mapa dB -> pot reproduz o circuito: +0,5 dB com o pot de 500 k (o mínimo do pedal), +26 dB perto de 0 ohm (21,7 x 0,955 = 26,3 dB)"_u);
        }

        // 3. Sem coloração em 0 dB (resposta plana pelo DSP, de 40 Hz a 16 kHz) e a resposta nos extremos
        {
            double lo = 1.0e9, hi = -1.0e9;
            setup (0.0f);
            for (const double f : { 40.0, 100.0, 300.0, 1000.0, 3000.0, 6000.0, 10000.0, 16000.0 })
            {
                const double d = smallSignalDb (p, f, amp);
                lo = juce::jmin (lo, d); hi = juce::jmax (hi, d);
            }
            check (lo > -0.1 && hi < 0.1, "0 dB: resposta plana de 40 Hz a 16 kHz, de "_u + juce::String (lo, 3) + " a " + juce::String (hi, 3) + " dB");
            std::cout << "    +26 dB, resposta pela fórmula (dB, relativa a 1 kHz):";
            const double ref = toDb (std::abs (Boost::linearResponse (1000.0, 26.0f)));
            for (const double f : { 20.0, 100.0, 5000.0, 10000.0, 16000.0, 20000.0 })
                std::cout << "  " << f << " Hz " << std::setprecision (2) << std::fixed << toDb (std::abs (Boost::linearResponse (f, 26.0f))) - ref << ";";
            std::cout << std::endl;
        }

        // 4. Headroom e saturação: THD (2º a 5º harmônico) de um seno de 1 kHz em função do nível de entrada, em cada ganho. O op-amp (TL061 a 9 V, +-3 V) é limpo até o trilho
        //    e satura duro depois dele (sem diodos, sem tone); o teto da saída é o trilho vezes o divisor de saída.
        {
            auto measure = [&] (float g, double a, float& peak)
            {
                setup (g);
                const auto y = run (p, sine (1000.0, a, (int) sr)).left;
                peak = 0.0f;
                for (size_t i = y.size() - 4800; i < y.size(); ++i) peak = juce::jmax (peak, std::abs (y[i]));
                return (double) thdRatio (y, 1000.0);
            };
            std::cout << "    THD (%) / pico de saída (V) de um seno de 1 kHz, por ganho (linhas) e amplitude de entrada (colunas):" << std::endl;
            std::cout << "      ganho \\ entrada (V):";
            for (const double a : { 0.01, 0.05, 0.1, 0.25, 0.5, 1.0, 2.0, 4.0 }) std::cout << std::setw (14) << a;
            std::cout << std::endl;
            for (const float g : { 0.0f, 6.0f, 12.0f, 20.0f, 26.0f })
            {
                std::cout << "      " << std::setw (4) << g << " dB:         ";
                for (const double a : { 0.01, 0.05, 0.1, 0.25, 0.5, 1.0, 2.0, 4.0 })
                {
                    float peak;
                    const double thd = measure (g, a, peak);
                    std::cout << std::setw (7) << std::setprecision (3) << std::fixed << thd * 100.0 << "/" << std::setw (5) << std::setprecision (2) << peak;
                }
                std::cout << std::endl;
            }
            float pk;
            check (measure (0.0f, 1.0, pk) < 0.001 && measure (0.0f, 2.0, pk) < 0.001, "0 dB: limpo (THD < 0,1 %) com 1 V e 2 V de entrada (folga até o trilho de "_u + juce::String (railOut, 2) + " V)");
            check (measure (12.0f, 0.5, pk) < 0.001 && measure (20.0f, 0.1, pk) < 0.001 && measure (26.0f, 0.1, pk) < 0.001, "12 dB com 0,5 V, 20 dB e 26 dB com 0,1 V: ainda limpos (a saída fica abaixo do trilho)"_u);
            bool ok = true;
            for (const float g : { 6.0f, 12.0f, 20.0f, 26.0f })
            {
                // amplitude de entrada em que o THD chega a 1 %, por bisseção (em escala log)
                double lo = 1.0e-3, hi = 50.0;
                for (int i = 0; i < 14; ++i)
                {
                    const double mid = std::sqrt (lo * hi);
                    float q;
                    (measure (g, mid, q) < 0.01 ? lo : hi) = mid;
                }
                const double outAtOnset = lo * std::pow (10.0, (double) g / 20.0);
                std::cout << "    " << g << " dB: THD de 1 % com " << juce::String (lo, 3) << " V na entrada, " << juce::String (outAtOnset, 2) << " V na saída (trilho de saída " << juce::String (railOut, 2) << " V)" << std::endl;
                ok = ok && outAtOnset > 0.9 * railOut && outAtOnset < 1.2 * railOut;
            }
            check (ok, "o THD de 1 % começa quando a saída chega perto do trilho (0,9 a 1,2 x "_u + juce::String (railOut, 2) + " V), em 6, 12, 20 e 26 dB");
            float peak;
            const double thdHot = measure (26.0f, 0.5, peak);
            check (thdHot > 0.1 && peak > 0.97 * railOut && peak < 1.12 * railOut, "26 dB com 0,5 V: saturado (THD "_u + juce::String (thdHot * 100.0, 1) + " %), pico de saída "_u + juce::String (peak, 3) + " V preso no trilho");
            p.resetProbe();
            setup (26.0f);
            p.resetProbe();
            run (p, sine (1000.0, 1.0, (int) sr));
            const auto pr = p.getProbe();
            std::cout << "    excursão do op-amp com 26 dB e 1 V: +" << juce::String (pr.maxOut, 3) << " / " << juce::String (pr.minOut, 3) << " V (trilhos +"
                      << juce::String (Boost::opAmp().railHi, 2) << " / " << juce::String (Boost::opAmp().railLo, 2) << ")" << std::endl;
            check (pr.maxOut <= Boost::opAmp().railHi + 1.0e-9 && pr.minOut >= Boost::opAmp().railLo - 1.0e-9 && pr.maxOut > 0.98 * Boost::opAmp().railHi && pr.minOut < 0.98 * Boost::opAmp().railLo,
                   "a saída do op-amp chega aos trilhos e não passa deles"_u);
        }

        // 5. Robustez, DC, latência, estalo
        bool ok = true;
        for (const float g : { 0.0f, 26.0f })
        {
            setup (g);
            std::cout << "    " << g << " dB, pico de saída (V) com seno de 10 V / ruído de 1 V / impulso de 1 V:";
            for (const auto& y : { run (p, sine (997.0, 10.0, 4800)).left, run (p, noise (4800, 1.0f)).left, run (p, impulse (1024)).left })
            {
                float peak = 0.0f;
                for (const float v : y) peak = juce::jmax (peak, std::abs (v));
                std::cout << "  " << peak;
            }
            std::cout << " (trilho de saída " << railOut << ")" << std::endl;
            setup (g);
            ok = ok && survives (p, 8.5f);   // ruído com o op-amp preso vira quase binário (+-3 V) e o filtro de decimação o limita em banda: o pico passa do trilho (~2,6x)
        }
        check (ok, "seno de 10 V, ruído e impulso em 0 e 26 dB: sem NaN/Inf, preso pelo op-amp"_u);
        setup (20.0f);
        const auto dc = run (p, Signal ((size_t) (10.0 * sr), 0.5f)).left;   // o acoplamento de entrada (0,1 uF / 10 M) tem constante de tempo de 1 s
        check (std::abs (dc.back()) < 1.0e-3f, "DC na entrada não passa (acoplamentos, depois de 10 s): "_u + juce::String (dc.back(), 5));
        std::cout << "    latência informada: " << p.getLatencySamples() << " amostras (oversampling " << (1 << boostOsOrder) << "x)" << std::endl;
        {
            double worstLat = 0.0;
            for (const float g : { 0.0f, 12.0f, 26.0f })
                for (const double f : { 150.0, 300.0, 600.0 })
                {
                    setup (g);
                    worstLat = juce::jmax (worstLat, std::abs (measuredLatency (p, f, amp, Boost::linearResponse (f, g)) - (double) p.getLatencySamples()));
                }
            check (worstLat < 0.1, "latência medida pela fase (150 a 600 Hz, 0, 12 e 26 dB) = a informada, "_u + juce::String (p.getLatencySamples()) + " amostras (diferença máx. "_u + juce::String (worstLat, 3) + ")");
        }
        const auto guitarish = sine (220.0, 0.02, 24000), hotSignal = sine (220.0, 0.25, 24000);
        checkNoClick ("Boost: gain 0 -> 26 dB (sinal fraco)", p, guitarish, [&] { setup (0.0f); }, [&] { p.setGainDb (26.0f); });
        checkNoClick ("Boost: gain 26 -> 0 dB (sinal fraco)", p, guitarish, [&] { setup (26.0f); }, [&] { p.setGainDb (0.0f); });
        checkNoClick ("Boost: gain 0 -> 26 dB (sinal quente, no trilho)", p, hotSignal, [&] { setup (0.0f); }, [&] { p.setGainDb (26.0f); });
        checkNoClick ("Boost: gain 26 -> 6 dB (sinal quente, no trilho)", p, hotSignal, [&] { setup (26.0f); }, [&] { p.setGainDb (6.0f); });
        for (const auto& [from, to] : { std::pair { 0.0, 26.0 }, { 26.0, 0.0 }, { 6.0, 20.0 } })
            checkQuasiStatic ("Boost gain "_u + juce::String (from, 0) + " -> " + juce::String (to, 0) + " dB", p, [&] (double g) { p.setGainDb ((float) g); }, from, to,
                              [] (double g) { return Boost::linearResponse (220.0, (float) g); }, amp, 0.1);
        {   // NaN/Inf no knob: `setGainDb` ignora (nem muda o alvo), então o `setKnob (NaN)` do `checkNonFinite` não exercita o DSP; o que vale é a saída seguir igual à de quem não recebeu NaN.
            // O silêncio depois do seno (a cauda do acoplamento de entrada, de 1 s, e do C3, de até 5 s) é o de uma corrida sem NaN, não um limite fixo.
            setup (12.0f);
            run (p, sine (220.0, 0.05, 4800));
            const auto clean = run (p, sine (220.0, 0.05, 4800)).left;
            const auto tail = run (p, Signal ((size_t) sr / 4, 0.0f)).left;
            float tailPeak = 0.0f;
            for (size_t i = (size_t) (0.07 * sr); i < tail.size(); ++i) tailPeak = juce::jmax (tailPeak, std::abs (tail[i]));
            setup (12.0f);
            run (p, sine (220.0, 0.05, 4800));
            p.setGainDb (std::numeric_limits<float>::quiet_NaN());
            p.setGainDb (std::numeric_limits<float>::infinity());
            const auto ignored = run (p, sine (220.0, 0.05, 4800)).left;
            float diff = 0.0f;
            for (size_t i = 0; i < clean.size(); ++i) diff = juce::jmax (diff, std::abs (ignored[i] - clean[i]));
            check (diff == 0.0f, "Boost: NaN/Inf em setGainDb são ignorados (a saída é igual à de quem não recebeu, diferença "_u + juce::String (diff, 7) + ")");
            checkNonFinite ("Boost", p, [&] { setup (12.0f); }, [&] (float k) { p.setGainDb (k); }, 12.0f, tailPeak * 1.01f + 1.0e-7f);
        }

        // 6. Estéreo, alocação, CPU, aliasing
        checkStereo ("Boost", p, [&] { setup (26.0f); });
        setup (12.0f);
        checkNoAllocations ("Boost", p, [&] (int k) { p.setGainDb ((float) (k % 27)); });
        for (const float g : { 0.0f, 26.0f })
        {
            setup (g);
            reportCpu ((juce::String ("Boost ") + juce::String (g, 0) + " dB (L = R)").toRawUTF8(), p);
        }
        setup (26.0f);
        reportCpuStereo ("Boost", p);
        setup (12.0f);
        reportCpuMoving ("Boost", p, [&] (int k) { p.setGainDb (k % 2 == 0 ? 2.0f : 24.0f); });
        std::cout << "    memória: " << sizeof (Boost) << " bytes por instância no objeto, fora os buffers do oversampling (~ " << (1 << boostOsOrder) * 4 * 2 * 3 / 2 << " bytes por amostra do bloco máximo)" << std::endl;
        std::cout << "    aliasing (dB, 1,23 / 2,21 / 3,31 kHz, 0,25 V, até 20 kHz), oversampling " << (1 << boostOsOrder) << "x:";
        for (const float g : { 12.0f, 20.0f, 26.0f })
        {
            const auto a = measureAliasing (p, [&] { setup (g); }, 20000.0);
            std::cout << "  " << g << " dB: " << std::setprecision (1) << std::fixed << a[0] << " / " << a[1] << " / " << a[2] << ";";
        }
        std::cout << std::endl;
        // Limites = o medido + 2 dB (em 0,5 dB), como no Cruncher e no Big Fuzz. Medido a 48 kHz, 4x (1,23 / 2,21 / 3,31 kHz): -74,8 / -66,3 / -63,0 dB; 2x: -61,5 / -55,0 / -48,9; 1x: -47,8 / -41,5 / -35,7.
        checkAliasingLimits ("Boost", p, [&] { setup (26.0f); }, 1 << boostOsOrder, { -72.5, -64.0, -61.0 }, 20000.0);
        {   // pior bloco de 32 amostras (o prazo mais curto de cada taxa no ADR-008), L e R diferentes, o ganho mexendo a cada bloco
            const auto w = worstBlockUs (p, sr, 32, [&] (int k) { p.setGainDb (k % 2 == 0 ? 3.0f : 24.0f); });
            const double deadline = 32.0 / sr * 1.0e6;
            std::cout << "  CPU Boost, blocos de 32 a " << sr / 1000.0 << " kHz (prazo " << juce::String (deadline, 0) << " us; L e R diferentes, ganho mexendo): média " << juce::String (w[0], 1) << " us ("
                      << juce::String (100.0 * w[0] / deadline, 1) << " %), p99 " << juce::String (w[1], 1) << " us (" << juce::String (100.0 * w[1] / deadline, 1) << " %), pior " << juce::String (w[2], 1) << " us ("
                      << juce::String (100.0 * w[2] / deadline, 1) << " %)" << std::endl;
            check (withinTime (w[1] < 0.5 * deadline), "Boost: p99 do bloco de 32 amostras abaixo de 50 % do prazo a "_u + juce::String (sr / 1000.0, 1) + " kHz");
        }

        // 7. Caso de produto: o Boost em 0 dB DEPOIS de um pedal quente. Ele é um estágio de 9 V, como o pedal real: corta em +-2,87 V na saída (o trilho de +-3 V vezes o divisor).
        //    Só mede e imprime, para o usuário decidir (o comportamento não muda): o pico que chega, o pico que sai, quanto o Boost corta e o THD que ele acrescenta. Seno de 220 Hz.
        {
            auto tailPeakOf = [] (const Signal& y) { float pk = 0.0f; for (size_t i = y.size() - 4800; i < y.size(); ++i) pk = juce::jmax (pk, std::abs (y[i])); return pk; };
            Centauro cen;
            YellowDist yel;
            std::cout << "    Boost em 0 dB depois de um pedal quente (seno de 220 Hz; o Boost corta a saída em +-" << std::setprecision (2) << std::fixed << railOut << " V):" << std::endl;
            bool finite = true;
            for (const double a : { 0.1, 0.25, 0.5 })
                for (const int which : { 0, 1 })
                {
                    if (which == 0) { cen.setGain (1.0f); cen.setTreble (0.5f); cen.setOutput (1.0f); cen.prepare ({ sr, (juce::uint32) blockSize, 2 }); }
                    else            { yel.setDistortion (1.0f); yel.setTone (0.5f); yel.setLevel (1.0f); yel.setMode (YellowDist::Mode::standard); yel.prepare ({ sr, (juce::uint32) blockSize, 2 }); }
                    const auto in = sine (220.0, a, (int) sr);
                    const auto hot = which == 0 ? run (cen, in).left : run (yel, in).left;
                    setup (0.0f);
                    const auto out = run (p, hot).left;
                    const float pkIn = tailPeakOf (hot), pkOut = tailPeakOf (out);
                    size_t clipped = 0;
                    for (size_t i = out.size() - 4800; i < out.size(); ++i) clipped += std::abs (out[i]) > 0.98 * railOut;
                    finite = finite && finiteAndBounded (out, 1000.0f);
                    std::cout << "      " << (which == 0 ? "Centauro (Gain 1, Output 1)" : "Yellow Distortion (Distortion 1, Level 1)") << ", entrada " << std::setprecision (2) << a << " V: pico que chega ao Boost "
                              << std::setprecision (2) << pkIn << " V, sai " << pkOut << " V (" << std::setprecision (1) << toDb ((double) pkOut / juce::jmax (1.0e-9, (double) pkIn)) << " dB), "
                              << std::setprecision (0) << 100.0 * (double) clipped / 4800.0 << " % das amostras presas no teto, THD de saída " << std::setprecision (1) << 100.0 * thdRatio (out, 220.0) << " % (entrada do Boost "
                              << 100.0 * thdRatio (hot, 220.0) << " %)" << std::endl;
                }
            check (finite, "Boost em 0 dB depois de Centauro e Yellow Distortion quentes: saída finita"_u);
        }
    }

    // ---------------------------------------------------------------- Green Drive: chave TS9 / TS808 (TBX-714)
    // A diferença entre os modos vem do buffer de saída (Keen): no modelo, só o divisor 100 Ω / 10k (808) contra 470 Ω / 100k (TS9).
    void testGreenDriveMode()
    {
        std::cout << "Green Drive: chave TS9 / TS808 (TBX-714)" << std::endl;
        using Mode = GreenDrive::Mode;
        GreenDrive g;
        auto setup = [&] (Mode m, float drive, float tone, float level)
        {
            g.setDrive (drive); g.setTone (tone); g.setLevel (level); g.setMode (m);
            g.prepare ({ sr, (juce::uint32) blockSize, 2 });
        };
        const Mode modes[] = { Mode::ts9, Mode::ts808 };
        const auto name = [] (Mode m) { return m == Mode::ts9 ? "TS9" : "TS808"; };

        // 1. TS9 (o padrão) = o som de antes da chave. Referência: saída da versão sem a chave (seno de 220 Hz + ruído, drive 0,7,
        //    tone 0,6, level 0,8), capturada antes da mudança (a tolerância cobre só a diferença de libm entre plataformas).
        //    Na máquina de desenvolvimento a saída inteira tem o mesmo hash bit a bit (conferido na entrega).
        {
            auto in = sine (220.0, 0.15, 4800);
            const auto nz = noise (4800, 0.05f);
            for (size_t i = 0; i < in.size(); ++i) in[i] += nz[i];
            GreenDrive plain;   // sem setMode
            plain.setDrive (0.7f); plain.setTone (0.6f); plain.setLevel (0.8f);
            plain.prepare ({ sr, (juce::uint32) blockSize, 2 });
            const auto y = run (plain, in).left;
            const std::pair<size_t, float> golden[] = { { 2000, 0.311667740f }, { 2311, -0.263299227f }, { 2622, 0.202109769f }, { 2933, -0.162517354f },
                                                        { 3244, -0.065573409f }, { 3555, 0.185127407f }, { 3866, -0.300041080f }, { 4177, 0.277077079f } };
            float worstGolden = 0.0f;
            for (const auto& [i, v] : golden) worstGolden = juce::jmax (worstGolden, std::abs (y[i] - v));
            check (worstGolden < 1.0e-6f && std::abs (rms (y, 0, y.size()) - 0.207338905) < 1.0e-6,
                   "TS9 por padrão = saída de antes da chave (8 amostras e RMS; erro máx. "_u + juce::String (worstGolden, 9) + ")");

            g.setDrive (0.7f); g.setTone (0.6f); g.setLevel (0.8f); g.setMode (Mode::ts9);
            g.prepare ({ sr, (juce::uint32) blockSize, 2 });
            const auto explicitTs9 = run (g, in).left;
            check (explicitTs9 == y, "setMode (TS9) explícito = sem chamar setMode, bit a bit"_u);
        }

        // 2. Pequeno sinal de cada modo = a fórmula do esquema (com o divisor do modo)
        for (const auto m : modes)
        {
            double worst = 0.0;
            for (const auto& [drive, tone] : { std::pair { 0.0f, 0.5f }, { 0.5f, 0.5f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.5f, 1.0f } })
                for (double f : { 40.0, 100.0, 300.0, 720.0, 1500.0, 3000.0, 6000.0 })
                {
                    setup (m, drive, tone, 1.0f);
                    const double got = smallSignalDb (g, f), want = toDb (std::abs (GreenDrive::linearResponse (f, drive, tone, 1.0f, m)));
                    worst = juce::jmax (worst, std::abs (got - want));
                    if (std::abs (got - want) > 0.1) std::cout << "    " << name (m) << " drive " << drive << " tone " << tone << " " << f << " Hz: " << got << " dB, fórmula " << want << std::endl;
                }
            check (worst < 0.5, juce::String (name (m)) + ": pequeno sinal igual à fórmula do esquema (5 ajustes x 7 frequências, erro máx. "_u + juce::String (worst, 2) + " dB)");
        }

        // 3. A diferença medida entre os modos. Resposta (pequeno sinal), nível, harmônicos e picos de um sinal quente.
        const double expectedDb = toDb (0.990099 / 0.995322);   // Keen: divisor 100 Ω / 10k contra 470 Ω / 100k
        double dMin = 1.0e9, dMax = -1.0e9;
        for (double f : { 40.0, 100.0, 300.0, 720.0, 1500.0, 3000.0, 6000.0, 10000.0 })
        {
            setup (Mode::ts9, 0.5f, 0.5f, 1.0f);
            const double a = smallSignalDb (g, f);
            setup (Mode::ts808, 0.5f, 0.5f, 1.0f);
            const double d = smallSignalDb (g, f) - a;
            dMin = juce::jmin (dMin, d); dMax = juce::jmax (dMax, d);
        }
        std::cout << "    resposta, TS808 menos TS9 (40 Hz a 10 kHz, drive e tone 0,5): " << std::fixed << std::setprecision (4) << dMin << " a " << dMax << " dB (esperado " << expectedDb << " dB, o divisor do buffer)" << std::endl;
        check (std::abs (dMin - expectedDb) < 0.01 && std::abs (dMax - expectedDb) < 0.01 && dMax - dMin < 0.01,
               "resposta: o TS808 fica "_u + juce::String (-dMax, 3) + " dB abaixo do TS9, plano em frequência (sem diferença de timbre no modelo)"_u);

        setup (Mode::ts9, 1.0f, 0.5f, 1.0f);
        const auto h9 = hotSine (g, 200.0, 0.25);
        setup (Mode::ts808, 1.0f, 0.5f, 1.0f);
        const auto h8 = hotSine (g, 200.0, 0.25);
        const double dLevel = toDb (h8.h1 / h9.h1), dH2 = toDb (h8.h2 / h8.h1) - toDb (h9.h2 / h9.h1), dH3 = toDb (h8.h3 / h8.h1) - toDb (h9.h3 / h9.h1);
        std::cout << "    seno de 0,25 V a 200 Hz, drive máx.: TS9 pico +" << h9.peakPos << " / -" << h9.peakNeg << " V, TS808 +" << h8.peakPos << " / -" << h8.peakNeg
                  << " V; nível " << dLevel << " dB; 2º harmônico " << dH2 << " dB e 3º " << dH3 << " dB relativos à fundamental" << std::endl;
        check (std::abs (dLevel - expectedDb) < 0.01 && std::abs (dH2) < 0.001 && std::abs (dH3) < 0.001,
               "sinal quente: nível "_u + juce::String (dLevel, 3) + " dB e harmônicos iguais (o divisor vem depois do clipping, só escala)"_u);
        check (std::abs (toDb (h8.peakPos / h9.peakPos) - expectedDb) < 0.01 && std::abs (toDb (h8.peakNeg / h9.peakNeg) - expectedDb) < 0.01,
               "picos dos dois lados escalam igual: o modelo não tem assimetria entre os modos (ver o que ficou fora em GreenDrive.cpp)"_u);

        // 4. Troca de modo sem estalo: a rampa de 50 ms leva a saída do TS9 à do TS808 (e de volta), sem salto
        const auto guitarish = sine (220.0, 0.02, 24000), hotSignal = sine (220.0, 0.25, 24000);
        for (const auto& [from, to] : { std::pair { Mode::ts9, Mode::ts808 }, { Mode::ts808, Mode::ts9 } })
        {
            const juce::String label = juce::String ("Green Drive: ") + name (from) + " -> " + name (to);
            checkNoClick (label + " (sinal fraco)", g, guitarish, [&] { g.setDrive (0.5f); g.setTone (0.5f); g.setLevel (1.0f); g.setMode (from); }, [&] { g.setMode (to); });
            checkNoClick (label + " (sinal quente)", g, hotSignal, [&] { g.setDrive (1.0f); g.setTone (0.5f); g.setLevel (1.0f); g.setMode (from); }, [&] { g.setMode (to); });

            // o ganho (saída trocando / saída fixa no modo de partida) muda de 1 para o ganho do modo novo, em rampa, e termina igual à saída fixa no modo novo
            auto render = [&] (Mode start, bool switchAtBlock60)
            {
                setup (start, 1.0f, 0.5f, 1.0f);
                return run (g, hotSignal, [&] (int blk) { if (switchAtBlock60 && blk == 60) g.setMode (to); }).left;
            };
            const auto fixedFrom = render (from, false), fixedTo = render (to, false), moving = render (from, true);
            // `gain` = saída trocando / saída fixa no modo de partida (só onde a saída é grande, para não dividir ruído); o maior degrau
            // entre amostras vizinhas é o do fim da rampa do SmoothedValue (float: ~4e-5, o erro acumulado dela), contra ~5e-3 de um salto direto
            double rampStep = 0.0, tailErr = 0.0, lastGain = 0.0;
            long lastIdx = -1;
            for (size_t i = 60 * blockSize - 64; i < moving.size(); ++i)
            {
                if (i + 4000 >= moving.size())
                    tailErr = juce::jmax (tailErr, (double) std::abs (moving[i] - fixedTo[i]));
                if (std::abs (fixedFrom[i]) < 0.2f) continue;
                const double gain = (double) moving[i] / fixedFrom[i];
                if (lastIdx >= 0 && (long) i - lastIdx <= 4) rampStep = juce::jmax (rampStep, std::abs (gain - lastGain));
                lastIdx = (long) i; lastGain = gain;
            }
            std::cout << std::scientific << std::setprecision (2) << "    " << name (from) << " -> " << name (to) << ": maior degrau do ganho entre amostras vizinhas " << rampStep
                      << " (um salto direto daria " << std::abs (1.0 - std::pow (10.0, expectedDb / 20.0)) << "), erro final contra o modo fixo " << tailErr << std::fixed << std::endl;
            check (rampStep < 2.0e-4 && tailErr < 1.0e-6, label + ": o ganho muda em rampa e termina igual ao modo fixo"_u);
        }

        // 5. Latência inalterada pela chave, estéreo, robustez, alocação e CPU nos dois modos
        for (const auto m : modes)
        {
            setup (m, 1.0f, 0.5f, 1.0f);
            check (g.getLatencySamples() == 6, juce::String (name (m)) + ": latência 6 amostras, como antes da chave ("_u + juce::String (g.getLatencySamples()) + ")");
            bool ok = true;
            for (float drive : { 0.0f, 1.0f })
                for (float tone : { 0.0f, 1.0f })
                {
                    setup (m, drive, tone, 1.0f);
                    ok = ok && survives (g, 5.0f);
                }
            check (ok, juce::String (name (m)) + ": seno de 10 V, ruído e impulso nos extremos: sem NaN/Inf"_u);
            checkStereo (juce::String ("Green Drive ") + name (m), g, [&] { setup (m, 1.0f, 0.5f, 1.0f); });
        }
        setup (Mode::ts808, 0.5f, 0.5f, 0.5f);
        checkNoAllocations ("Green Drive", g, [&] (int k) { g.setDrive ((float) (k % 11) / 10.0f); g.setTone ((float) (k % 7) / 6.0f); g.setLevel ((float) (k % 5) / 4.0f);
                                                              g.setMode (k % 13 < 6 ? Mode::ts808 : Mode::ts9); });
        setup (Mode::ts808, 1.0f, 0.5f, 1.0f);
        reportCpu ("Green Drive TS808 (L = R)", g);
        setup (Mode::ts9, 1.0f, 0.5f, 1.0f);
        reportCpu ("Green Drive TS9 (L = R)", g);
    }

    // Os três pedais em outras taxas (44,1 / 96 / 192 kHz): pequeno sinal = fórmula, estável com 10 V, aliasing (44,1 kHz) e CPU (192 kHz).
    // Newton dos pedais modelados do circuito (revisão do TBX-717): os resolvedores devolvem uma estimativa finita e limitada se esgotam as iterações, mas
    // isso só é rede de segurança. Aqui se conta quantas vezes cada um esgotou (contadores de PedalBase.h, só neste build de teste) com seno de 10 V, ruído de
    // 1, 10 e 100 V e impulso, nos extremos dos knobs, nos dois modos e com a chave em movimento. O op-amp (Newton com bisseção de segurança) e a cadeia de diodos
    // do Yellow têm 40 iterações; o nó de diodos do Centauro, do Rato e do Cruncher, 32 (era 24); o Newton 3x3 do booster do Yellow, 40 (com o limite de junção). L = R (o `run` copia
    // o canal), então cada amostra é resolvida uma vez.
    struct NewtonCounts
    {
        struct Tally { long n = 0, bad = 0; };   // esgotadas, e dessas as com o último passo acima de 1e-6 (a estimativa não chegou na raiz)
        Tally opAmp, node, chain, booster, fuzz;
        long samples = 0;
        int maxNodeIterations = 0;   // o maior número de iterações do nó de diodos numa amostra (24 = esgotou)
        void take (long processed)   // soma o que os contadores têm e zera
        {
            maxNodeIterations = juce::jmax (maxNodeIterations, analog::exhausted.nodeMaxIterations.load());
            const auto add = [] (Tally& t, const analog::Exhausted::Counter& c) { t.n += c.count.load(); t.bad += c.bad.load(); };
            add (opAmp, analog::exhausted.opAmp); add (node, analog::exhausted.diodeNode); add (chain, analog::exhausted.diodeChain); add (booster, analog::exhausted.booster);
            add (fuzz, analog::exhausted.fuzz);
            samples += processed;
            analog::exhausted.reset();
        }
        double percent (long n) const { return 100.0 * (double) n / (double) juce::jmax (1L, samples); }
        juce::String text (const Tally& t) const { return juce::String (t.n) + " (" + juce::String (t.bad) + " sem chegar na raiz, " + juce::String (percent (t.bad), 2) + " %)"; }
    };

    // `hot`: o seno de 0,25 V (guitarra quente); `over`: o resto (seno de 10 V a 1 e 10 kHz, ruído de 1 e 10 V, impulso). Amostras na taxa sobreamostrada (4x).
    template <typename Fx>
    void stressSignals (Fx& fx, NewtonCounts& hot, NewtonCounts& over)
    {
        const auto go = [&] (const Signal& in, NewtonCounts& into) { analog::exhausted.reset(); run (fx, in); into.take ((long) in.size() * 4); };
        go (sine (220.0, 0.25, (int) (sr / 8)), hot);
        go (sine (997.0, 10.0, (int) (sr / 8)), over);
        go (sine (10000.0, 10.0, (int) (sr / 8)), over);
        go (noise ((int) (sr / 8), 1.0f), over);
        go (noise ((int) (sr / 8), 10.0f), over);
        go (noise ((int) (sr / 8), 100.0f), over);   // muito além do que o buffer de entrada do pedal real dá (+-4,5 V): o booster tem de achar a raiz mesmo assim
        go (impulse (4096), over);
    }

    void testNewtonConvergence (double rate)
    {
        const double oldSr = sr;
        sr = rate;
        const auto prepare = [] (auto& fx) { fx.prepare ({ sr, (juce::uint32) blockSize, 2 }); };
        const auto moving = [] (auto& fx, NewtonCounts& into, const std::function<void (int)>& turn)
        {
            analog::exhausted.reset();
            run (fx, sine (997.0, 10.0, (int) (sr / 2)), turn);
            into.take ((long) (sr / 2) * 4);
        };
        const std::pair<float, float> knobs[] = { { 0.0f, 1.0f }, { 0.5f, 0.0f }, { 0.5f, 1.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f } };   // (Distortion ou Gain, Filter/Tone/Treble)
        NewtonCounts boostHot, boostOver, ratoHot, ratoOver, centauroHot, centauroOver, yellowHot, yellowOver, cruncherHot, cruncherOver, odcHot, odcOver, fuzzHot, fuzzOver, fuzzAbsurd;

        Boost bo;   // o op-amp no trilho: ganhos nos extremos, e o ganho em movimento
        for (const float g : { 0.0f, 6.0f, 12.0f, 20.0f, 26.0f })
        {
            bo.setGainDb (g); prepare (bo);
            stressSignals (bo, boostHot, boostOver);
        }
        bo.setGainDb (26.0f); prepare (bo);
        moving (bo, boostOver, [&] (int blk) { bo.setGainDb (blk % 30 < 15 ? 0.0f : 26.0f); });

        Rato rt;
        for (const auto m : { Rato::Mode::vintage, Rato::Mode::modern })
            for (const auto& [distortion, filter] : knobs)
            {
                rt.setDistortion (distortion); rt.setFilter (filter); rt.setVolume (1.0f); rt.setMode (m); prepare (rt);
                stressSignals (rt, ratoHot, ratoOver);
            }
        rt.setDistortion (1.0f); rt.setFilter (0.5f); rt.setMode (Rato::Mode::vintage); prepare (rt);   // chave e Distortion em movimento
        moving (rt, ratoOver, [&] (int blk) { rt.setMode (blk % 40 < 20 ? Rato::Mode::modern : Rato::Mode::vintage); rt.setDistortion (blk % 30 < 15 ? 0.0f : 1.0f); });

        Centauro kl;
        for (const auto& [gain, treble] : knobs)
        {
            kl.setGain (gain); kl.setTreble (treble); kl.setOutput (1.0f); prepare (kl);
            stressSignals (kl, centauroHot, centauroOver);
        }

        YellowDist yd;
        for (const auto m : { YellowDist::Mode::standard, YellowDist::Mode::custom })
            for (const auto& [distortion, tone] : knobs)
            {
                yd.setDistortion (distortion); yd.setTone (tone); yd.setLevel (1.0f); yd.setMode (m); prepare (yd);
                stressSignals (yd, yellowHot, yellowOver);
            }
        yd.setDistortion (1.0f); yd.setTone (0.5f); yd.setMode (YellowDist::Mode::standard); prepare (yd);
        moving (yd, yellowOver, [&] (int blk) { yd.setMode (blk % 40 < 20 ? YellowDist::Mode::custom : YellowDist::Mode::standard); yd.setDistortion (blk % 30 < 15 ? 0.0f : 1.0f); });

        Cruncher cn;
        for (const auto h : { Cruncher::Headroom::w25, Cruncher::Headroom::w50, Cruncher::Headroom::w100 })
            for (const auto& [drive, eq] : knobs)
            {
                cn.setDrive (drive); cn.setEq (eq); cn.setAir (1.0f - eq); cn.setVolume (1.0f); cn.setHeadroom (h); prepare (cn);
                stressSignals (cn, cruncherHot, cruncherOver);
            }
        cn.setDrive (1.0f); cn.setEq (0.5f); cn.setAir (0.5f); cn.setHeadroom (Cruncher::Headroom::w25); prepare (cn);   // chave e Drive em movimento
        moving (cn, cruncherOver, [&] (int blk) { cn.setHeadroom (blk % 60 < 20 ? Cruncher::Headroom::w25 : blk % 60 < 40 ? Cruncher::Headroom::w100 : Cruncher::Headroom::w50); cn.setDrive (blk % 30 < 15 ? 0.0f : 1.0f); });

        // Virada de trilho a trilho no clipe (o pior caso do nó de diodos): onda quadrada de 10 V e de 0,25 V, o Drive no máximo, no LED (50 W) e no BAT41 (25 W).
        for (const auto h : { Cruncher::Headroom::w25, Cruncher::Headroom::w50 })
            for (const double hz : { 50.0, 220.0, 2000.0 })
                for (const float amp : { 10.0f, 0.25f })
                {
                    cn.setDrive (1.0f); cn.setEq (0.5f); cn.setAir (0.5f); cn.setVolume (1.0f); cn.setHeadroom (h); prepare (cn);
                    auto in = sine (hz, 1.0, (int) (sr / 4));
                    for (auto& x : in)
                        x = x >= 0.0f ? amp : -amp;
                    analog::exhausted.reset();
                    run (cn, in);
                    cruncherOver.take ((long) in.size() * 4);
                }

        ODC oc;
        for (const auto& [drive, tone] : knobs)
        {
            oc.setDrive (drive); oc.setTone (tone); oc.setVolume (1.0f); oc.setHighPeak (true); prepare (oc);
            stressSignals (oc, odcHot, odcOver);
        }

        // Big Fuzz: o Newton do circuito inteiro (40 iterações, limite de junção no passo e no chute inicial). Também Volume no máximo e a chave e o Sustain em movimento.
        BigFuzz bf;
        double fuzzIters = 0.0;
        long fuzzSamples = 0;
        int fuzzMax = 0, fuzzAbsurdMax = 0;
        const auto takeFuzz = [&] { fuzzIters += (double) analog::exhausted.fuzzIterations.load(); fuzzSamples += analog::exhausted.fuzzSamples.load(); fuzzMax = juce::jmax (fuzzMax, analog::exhausted.fuzzMaxIterations.load()); };
        for (const auto v : { BigFuzz::Version::triangle, BigFuzz::Version::ramsHead, BigFuzz::Version::russian })
            for (const auto& [sustain, tone] : knobs)
            {
                bf.setSustain (sustain); bf.setTone (tone); bf.setVolume (1.0f); bf.setVersion (v); prepare (bf);
                const auto go = [&] (const Signal& in, NewtonCounts& into) { analog::exhausted.reset(); run (bf, in); takeFuzz(); into.take ((long) in.size() * 4); };
                go (sine (220.0, 0.25, (int) (sr / 8)), fuzzHot);
                go (sine (82.4, 0.5, (int) (sr / 8)), fuzzHot);   // corda solta grave, ataque forte
                go (sine (997.0, 10.0, (int) (sr / 8)), fuzzOver);
                go (sine (10000.0, 10.0, (int) (sr / 8)), fuzzOver);
                go (noise ((int) (sr / 8), 1.0f), fuzzOver);
                go (noise ((int) (sr / 8), 10.0f), fuzzOver);
                go (impulse (4096), fuzzOver);
                const int maxBefore = fuzzMax;
                go (noise ((int) (sr / 8), 100.0f), fuzzAbsurd);   // 40x a alimentação: só registrado
                fuzzAbsurdMax = juce::jmax (fuzzAbsurdMax, fuzzMax);
                fuzzMax = maxBefore;
            }
        bf.setSustain (1.0f); bf.setTone (0.5f); bf.setVersion (BigFuzz::Version::triangle); prepare (bf);
        analog::exhausted.reset();
        run (bf, sine (997.0, 10.0, (int) (sr / 2)), [&] (int blk) { bf.setVersion (blk % 60 < 20 ? BigFuzz::Version::triangle : blk % 60 < 40 ? BigFuzz::Version::russian : BigFuzz::Version::ramsHead);
                                                                   bf.setSustain (blk % 30 < 15 ? 0.0f : 1.0f); });
        takeFuzz();
        fuzzOver.take ((long) (sr / 2) * 4);

        std::cout << "    Newton esgotado a " << rate << " Hz, em amostras sobreamostradas (0,25 V / sobrecarga de 10 V):" << std::endl
                  << "      Boost: op-amp " << boostHot.text (boostHot.opAmp) << " / " << boostOver.text (boostOver.opAmp) << std::endl
                  << "      Rato: op-amp " << ratoHot.text (ratoHot.opAmp) << " / " << ratoOver.text (ratoOver.opAmp) << "; nó de diodos " << ratoHot.node.n << " / " << ratoOver.node.n << std::endl
                  << "      Centauro: nó de diodos " << centauroHot.node.n << " / " << centauroOver.node.n << std::endl
                  << "      Yellow: op-amp " << yellowHot.text (yellowHot.opAmp) << " / " << yellowOver.text (yellowOver.opAmp) << "; cadeia de diodos " << yellowHot.chain.n << " / " << yellowOver.chain.n
                  << "; booster 3x3 " << yellowHot.text (yellowHot.booster) << " / " << yellowOver.text (yellowOver.booster) << std::endl
                  << "      Cruncher: op-amps " << cruncherHot.text (cruncherHot.opAmp) << " / " << cruncherOver.text (cruncherOver.opAmp) << "; nó de diodos " << cruncherHot.node.n << " / " << cruncherOver.node.n
                  << ", máx. de iterações usadas " << juce::jmax (cruncherHot.maxNodeIterations, cruncherOver.maxNodeIterations) << std::endl
                  << "      Big Fuzz: circuito inteiro " << fuzzHot.text (fuzzHot.fuzz) << " / " << fuzzOver.text (fuzzOver.fuzz) << "; iterações por amostra " << juce::String (fuzzIters / (double) juce::jmax (1L, fuzzSamples), 2)
                  << ", máx. " << fuzzMax << " de " << BigFuzz::maxIterations << "; ruído de 100 V (só registrado): " << fuzzAbsurd.text (fuzzAbsurd.fuzz) << ", máx. " << fuzzAbsurdMax << " iterações" << std::endl;
        // Medido (44,1 a 192 kHz) com 12 iterações no op-amp e o passo de 0,15 V no booster: o op-amp do Rato esgotava em 0,09 a 0,15 % das amostras sobreamostradas (na
        // sobrecarga) e o do Yellow em 0,55 a 0,70 % a 0,25 V (44,1 e 48 kHz) e até 7,3 % na sobrecarga, todas sem chegar na raiz (erro de até 0,19 V de pico no ruído de 10 V do
        // Rato): com a tanh saturada o Newton cicla entre a parte plana e a íngreme sem sair do intervalo, e a bisseção que só age quando o passo sai dele não entrava. O booster do
        // Yellow esgotava em 29 a 33 % das amostras na sobrecarga: a caixa de busca (base >= -2 V) ficava menor que a raiz (a base do pedal vai a -2 vezes a amplitude de entrada),
        // e o passo fixo de 0,15 V em b e e não deixava o Newton sair dali nem voltar da exponencial. Hoje: Newton com bisseção de segurança no op-amp e limite de junção (pnjlim)
        // no booster. Todos os contadores têm de dar zero.
        check (ratoHot.node.n + ratoOver.node.n + centauroHot.node.n + centauroOver.node.n + yellowHot.chain.n + yellowOver.chain.n + cruncherHot.node.n + cruncherOver.node.n + odcHot.node.n + odcOver.node.n == 0,
               "Newton do nó de diodos (Rato, Centauro, Cruncher e ODC) e da cadeia de diodos (Yellow): nunca esgota as iterações, com 0,25 V, 10 V, ruído, impulso e a chave em movimento a "_u + juce::String (rate, 0) + " Hz");
        // Iterações usadas no nó dos diodos do Cruncher (LED e BAT41, virada de trilho a trilho, ruído e impulso): medido 21 (44,1 a 96 kHz; 20 a 192 kHz) de 32 permitidas. Com o limite
        // antigo de 24 a folga era de 3 iterações; o teste falha se passar de 24, antes de o limite de 32 voltar a ficar apertado.
        {
            const int maxIters = juce::jmax (cruncherHot.maxNodeIterations, cruncherOver.maxNodeIterations);
            check (maxIters <= 24, "Newton do nó de diodos do Cruncher: máximo de "_u + juce::String (maxIters) + " iterações usadas de 32 permitidas (virada de trilho a trilho no LED e no BAT41) a "_u + juce::String (rate, 0) + " Hz");
        }
        check (ratoHot.opAmp.n + ratoOver.opAmp.n + yellowHot.opAmp.n + yellowOver.opAmp.n + cruncherHot.opAmp.n + cruncherOver.opAmp.n + boostHot.opAmp.n + boostOver.opAmp.n == 0,
               "Newton do op-amp (Rato, Yellow, os dois do Cruncher e Boost): nunca esgota as iterações (0 de "_u + juce::String (ratoHot.samples + ratoOver.samples + yellowHot.samples + yellowOver.samples + cruncherHot.samples + cruncherOver.samples + boostHot.samples + boostOver.samples) + " amostras sobreamostradas) a " + juce::String (rate, 0) + " Hz");
        // Big Fuzz: 0 esgotadas nas quatro taxas com guitarra, 10 V, ruído de até 10 V, impulso e a chave em movimento; máximo medido de ~25 iterações (ruído de 10 V com o Sustain no máximo).
        // Com ruído de 100 V (40x a alimentação, não acontece com guitarra) usa até 40 e esgota em ~1 a 6 amostras em 10^5 (fica a melhor estimativa, finita; o passo final fica abaixo de 0,05 V).
        // O teste falha se o uso normal passar de 30 iterações, antes de o limite de 40 ficar apertado.
        check (fuzzHot.fuzz.n + fuzzOver.fuzz.n == 0 && fuzzMax <= 30,
               "Newton do Big Fuzz (14 incógnitas): nunca esgota as iterações, com guitarra (0,25 e 0,5 V), 10 V, ruído de até 10 V, impulso e a chave em movimento, nas três versões; máximo de "_u + juce::String (fuzzMax)
                   + " de " + juce::String (BigFuzz::maxIterations) + " iterações a "_u + juce::String (rate, 0) + " Hz");
        check (yellowHot.booster.n + yellowOver.booster.n == 0,
               "Newton 3x3 do booster do Yellow: nunca esgota as iterações, com 0,25 V, 10 V, ruído de até 100 V, impulso e a chave em movimento a "_u + juce::String (rate, 0) + " Hz");
        sr = oldSr;
    }

    void testPedalSampleRates (double rate)
    {
        const double oldSr = sr;
        sr = rate;
        std::cout << "BB Drive, Centauro, ODC, Rato, Yellow Distortion, Cruncher, Big Fuzz e Boost a " << rate << " Hz" << std::endl;
        BBDrive bb; Centauro kl; ODC oc; Rato rt; YellowDist yd; Cruncher cr; BigFuzz bf; Boost bo;
        SmallSignalError worstBB, worstKL, worstOC, worstRT[2][2], worstYD[2], worstCR[2], worstBF[3], worstBO[2];   // Boost: [6 ou 26 dB]; Rato: [Distortion 0,7 ou 1][Vintage ou Modern]; Cruncher: [Drive 0,7 ou 1]; Big Fuzz: [versão]
        const BigFuzz::Version fuzzVersions[] = { BigFuzz::Version::triangle, BigFuzz::Version::ramsHead, BigFuzz::Version::russian };
        // 5, 10 e 20 Hz conferem os filtros de ordem alta em double: a 192 kHz o oversampling roda a 768 kHz, com polos de ~1 a 100 Hz.
        // A revisão viu ~1 dB de erro abaixo de 5 Hz no FF2 do Centauro a 192 kHz (fora da faixa audível). Pela cadeia completa isso não
        // aparece: de 1 a 4 Hz o erro ficou abaixo de 0,005 dB (Gain 0, 0,2, 0,5 e 1), na forma direta I e na II transposta.
        for (const double f : { 5.0, 10.0, 20.0, 100.0, 300.0, 1000.0, 3000.0, 6000.0, 10000.0, 16000.0 })
        {
            bb.setGain (0.7f); bb.setTone (0.6f); bb.setVolume (1.0f); bb.prepare ({ sr, (juce::uint32) blockSize, 2 });
            worstBB.add (f, std::abs (smallSignalDb (bb, f) - toDb (std::abs (BBDrive::linearResponse (f, 0.7f, 0.6f, 1.0f)))));
            kl.setGain (0.7f); kl.setTreble (0.6f); kl.setOutput (1.0f); kl.prepare ({ sr, (juce::uint32) blockSize, 2 });
            worstKL.add (f, std::abs (smallSignalDb (kl, f, 3.0e-5) - toDb (std::abs (Centauro::linearResponse (f, 0.7f, 0.6f, 1.0f)))));
            oc.setDrive (0.7f); oc.setTone (0.6f); oc.setVolume (1.0f); oc.setHighPeak (true); oc.prepare ({ sr, (juce::uint32) blockSize, 2 });
            worstOC.add (f, std::abs (smallSignalDb (oc, f, 5.0e-5) - toDb (std::abs (ODC::linearResponse (f, 0.7f, 0.6f, 1.0f, true)))));
            for (const float d : { 0.7f, 1.0f })   // 1,0 = o ganho máximo (56 dB): o op-amp mais perto do limite do GBW
                for (const auto m : { Rato::Mode::vintage, Rato::Mode::modern })
                {
                    rt.setDistortion (d); rt.setFilter (0.6f); rt.setVolume (1.0f); rt.setMode (m); rt.prepare ({ sr, (juce::uint32) blockSize, 2 });
                    worstRT[d == 1.0f][m == Rato::Mode::modern].add (f, std::abs (smallSignalDb (rt, f, 1.0e-5) - toDb (std::abs (Rato::linearResponse (f, d, 0.6f, 1.0f, m)))));
                }
            for (const auto m : { YellowDist::Mode::standard, YellowDist::Mode::custom })
            {
                yd.setDistortion (0.7f); yd.setTone (0.6f); yd.setLevel (1.0f); yd.setMode (m); yd.prepare ({ sr, (juce::uint32) blockSize, 2 });
                worstYD[m == YellowDist::Mode::custom].add (f, std::abs (smallSignalDb (yd, f, 1.0e-6) - toDb (std::abs (YellowDist::linearResponse (f, 0.7f, 0.6f, 1.0f, m)))));
            }
            for (const float d : { 0.7f, 1.0f })   // 1,0 = o ganho máximo (80 dB)
            {
                cr.setDrive (d); cr.setEq (0.6f); cr.setAir (0.6f); cr.setVolume (1.0f); cr.setHeadroom (Cruncher::Headroom::w50); cr.prepare ({ sr, (juce::uint32) blockSize, 2 });
                worstCR[d == 1.0f].add (f, std::abs (smallSignalDb (cr, f, 1.0e-6) - toDb (std::abs (Cruncher::linearResponse (f, d, 0.6f, 0.6f, 1.0f, Cruncher::Headroom::w50)))));
            }
            for (const auto v : fuzzVersions)
            {
                bf.setSustain (0.7f); bf.setTone (0.6f); bf.setVolume (1.0f); bf.setVersion (v); bf.prepare ({ sr, (juce::uint32) blockSize, 2 });
                worstBF[(size_t) v].add (f, std::abs (smallSignalDb (bf, f, 1.0e-7) - toDb (std::abs (BigFuzz::linearResponse (f, 0.7f, 0.6f, 1.0f, v)))));
            }
            for (const float g : { 6.0f, 26.0f })
            {
                bo.setGainDb (g); bo.prepare ({ sr, (juce::uint32) blockSize, 2 });
                worstBO[g == 26.0f].add (f, std::abs (smallSignalDb (bo, f, 1.0e-4) - toDb (std::abs (Boost::linearResponse (f, g)))));
            }
        }
        rt.setMode (Rato::Mode::modern); rt.setDistortion (1.0f); rt.setFilter (0.0f); rt.prepare ({ sr, (juce::uint32) blockSize, 2 });
        bool ydStable = true;
        for (const auto m : { YellowDist::Mode::standard, YellowDist::Mode::custom })
        {
            yd.setMode (m); yd.setDistortion (1.0f); yd.setTone (1.0f); yd.prepare ({ sr, (juce::uint32) blockSize, 2 });
            ydStable = ydStable && survives (yd, 5.0f);
        }
        bool crStable = true;
        for (const auto h : { Cruncher::Headroom::w25, Cruncher::Headroom::w50, Cruncher::Headroom::w100 })
        {
            cr.setHeadroom (h); cr.setDrive (1.0f); cr.setEq (1.0f); cr.setAir (1.0f); cr.setVolume (1.0f); cr.prepare ({ sr, (juce::uint32) blockSize, 2 });
            crStable = crStable && survives (cr, 6.0f);
        }
        bool bfStable = true;
        for (const auto v : fuzzVersions)
        {
            bf.setVersion (v); bf.setSustain (1.0f); bf.setTone (1.0f); bf.setVolume (1.0f); bf.prepare ({ sr, (juce::uint32) blockSize, 2 });
            bfStable = bfStable && survives (bf, 9.0f);
        }
        bool boStable = true;
        for (const float g : { 0.0f, 26.0f })
        {
            bo.setGainDb (g); bo.prepare ({ sr, (juce::uint32) blockSize, 2 });
            boStable = boStable && survives (bo, 8.5f);
        }
        const bool stable = boStable && survives (bb, 5.0f) && survives (kl, 13.0f) && survives (oc, 6.0f) && survives (rt, 3.0f) && ydStable && crStable && bfStable;
        std::cout << "    latência: BB " << bb.getLatencySamples() << ", Centauro " << kl.getLatencySamples() << ", ODC " << oc.getLatencySamples() << ", Rato " << rt.getLatencySamples() << ", Yellow " << yd.getLatencySamples()
                  << ", Cruncher " << cr.getLatencySamples() << ", Big Fuzz " << bf.getLatencySamples() << ", Boost " << bo.getLatencySamples() << " amostras" << std::endl;
        check (worstBB.ok (1.2) && worstKL.ok (1.2) && worstOC.ok (1.2) && worstRT[0][0].ok (1.2) && worstRT[0][1].ok (1.2) && worstRT[1][0].ok (1.2) && worstRT[1][1].ok (1.2) && worstYD[0].ok (1.2) && worstYD[1].ok (1.2)
                   && worstCR[0].ok (1.2) && worstCR[1].ok (1.2) && worstBF[0].ok (1.2) && worstBF[1].ok (1.2) && worstBF[2].ok (1.2) && worstBO[0].ok (1.2) && worstBO[1].ok (1.2),
               "pequeno sinal = fórmula (erro máx. BB "_u + worstBB.text() + "; Centauro " + worstKL.text() + "; ODC " + worstOC.text() + "; Rato Distortion 0,7 Vintage " + worstRT[0][0].text() + ", Modern " + worstRT[0][1].text() + "; Rato Distortion 1 Vintage " + worstRT[1][0].text() + ", Modern " + worstRT[1][1].text() + "; Yellow Standard " + worstYD[0].text() + ", Custom " + worstYD[1].text() + "; Cruncher Drive 0,7 " + worstCR[0].text() + ", Drive 1 " + worstCR[1].text()
                   + "; Big Fuzz Triangle " + worstBF[0].text() + ", Ram's Head " + worstBF[1].text() + ", Russian " + worstBF[2].text() + "; Boost 6 dB " + worstBO[0].text() + ", 26 dB " + worstBO[1].text() + ")");
        check (stable, "10 V, ruído e impulso: finito e preso pela alimentação"_u);

        if (rate < 46000.0)   // o aliasing só era medido a 48 kHz (a 44,1 kHz os harmônicos dobram em outros lugares: folga de 1 dB nos limites; o Centauro dá -49,6 dB a 1,23 kHz)
        {
            checkAliasing ("BB Drive", bb, [&] { bb.setGain (1.0f); bb.setTone (1.0f); bb.setVolume (1.0f); bb.prepare ({ sr, (juce::uint32) blockSize, 2 }); }, 1 << bbDriveOsOrder, 1.0);
            checkAliasing ("Centauro", kl, [&] { kl.setGain (1.0f); kl.setTreble (1.0f); kl.setOutput (0.5f); kl.prepare ({ sr, (juce::uint32) blockSize, 2 }); }, 1 << centauroOsOrder, 1.0);
            checkAliasingLimits ("ODC", oc, [&] { oc.setDrive (1.0f); oc.setTone (1.0f); oc.setVolume (0.5f); oc.setHighPeak (true); oc.prepare ({ sr, (juce::uint32) blockSize, 2 }); }, 1 << odcOsOrder, { -52.5, -45.5, -42.0 }, 20000.0);
            for (const auto m : { Rato::Mode::vintage, Rato::Mode::modern })
                checkAliasing (m == Rato::Mode::vintage ? "Rato Vintage" : "Rato Modern", rt,
                               [&] { rt.setDistortion (1.0f); rt.setFilter (0.0f); rt.setVolume (0.5f); rt.setMode (m); rt.prepare ({ sr, (juce::uint32) blockSize, 2 }); }, 1 << ratoOsOrder, 1.0, 20000.0);
            for (const auto m : { YellowDist::Mode::standard, YellowDist::Mode::custom })
                checkAliasingLimits (m == YellowDist::Mode::standard ? "Yellow Standard" : "Yellow Custom", yd,
                               [&] { yd.setDistortion (1.0f); yd.setTone (1.0f); yd.setLevel (0.5f); yd.setMode (m); yd.prepare ({ sr, (juce::uint32) blockSize, 2 }); }, 1 << yellowOsOrder,
                               m == YellowDist::Mode::standard ? std::array<double, 3> { -38.5, -31.0, -28.5 } : std::array<double, 3> { -38.0, -30.5, -25.0 }, 20000.0);
            // Mesma regra do testCruncher (2 dB acima do medido, em 0,5 dB). Medido a 44,1 kHz (1,23 / 2,21 / 3,31 kHz): 25 W -38,5 / -37,0 / -31,6; 50 W -42,1 / -42,6 / -34,9; 100 W -41,5 / -53,9 / -41,8.
            const std::array<std::array<double, 3>, 3> cruncherLimits { { { -36.5, -35.0, -29.5 }, { -40.0, -40.5, -32.5 }, { -39.5, -51.5, -39.5 } } };   // [chave][1,23 / 2,21 / 3,31 kHz]
            for (const auto h : { Cruncher::Headroom::w25, Cruncher::Headroom::w50, Cruncher::Headroom::w100 })
                checkAliasingLimits (h == Cruncher::Headroom::w25 ? "Cruncher 25W" : h == Cruncher::Headroom::w50 ? "Cruncher 50W" : "Cruncher 100W", cr,
                               [&] { cr.setDrive (1.0f); cr.setEq (1.0f); cr.setAir (1.0f); cr.setVolume (0.5f); cr.setHeadroom (h); cr.prepare ({ sr, (juce::uint32) blockSize, 2 }); }, 1 << cruncherOsOrder, cruncherLimits[(size_t) h], 20000.0);
            // Mesma regra do testBigFuzz (medido + 2 dB, em 0,5 dB). Medido a 44,1 kHz (1,23 / 2,21 / 3,31 kHz): Triangle -54,8 / -50,6 / -55,5; Ram's Head -58,4 / -52,8 / -52,4; Russian -69,6 / -66,5 / -62,5.
            const std::array<std::array<double, 3>, 3> fuzzLimits { { { -52.5, -48.5, -53.5 }, { -56.0, -50.5, -50.0 }, { -67.5, -64.5, -60.5 } } };   // [versão][1,23 / 2,21 / 3,31 kHz]
            for (const auto v : fuzzVersions)
                checkAliasingLimits (v == BigFuzz::Version::triangle ? "Big Fuzz Triangle" : v == BigFuzz::Version::ramsHead ? "Big Fuzz Ram's Head" : "Big Fuzz Russian", bf,
                                     [&] { bf.setSustain (1.0f); bf.setTone (1.0f); bf.setVolume (0.5f); bf.setVersion (v); bf.prepare ({ sr, (juce::uint32) blockSize, 2 }); }, 1 << bigFuzzOsOrder, fuzzLimits[(size_t) v], 20000.0);
            // Mesma regra do testBoost (medido + 2 dB, em 0,5 dB). Medido a 44,1 kHz, 2x, 26 dB e 0,25 V (1,23 / 2,21 / 3,31 kHz): -59,7 / -51,2 / -44,2 dB.
            checkAliasingLimits ("Boost", bo, [&] { bo.setGainDb (26.0f); bo.prepare ({ sr, (juce::uint32) blockSize, 2 }); }, 1 << boostOsOrder, { -57.5, -49.0, -42.0 }, 20000.0);
        }
        if (rate > 190000.0)   // a 192 kHz o bloco de 128 amostras dura 0,67 ms: o pior caso de CPU (L e R diferentes, knobs em rampa), só informativo (< 50 %)
        {
            bb.setGain (1.0f); bb.setTone (1.0f); bb.setVolume (1.0f); bb.prepare ({ sr, (juce::uint32) blockSize, 2 });
            reportCpu ("BB Drive (L = R)", bb, 0.5);
            reportCpuStereo ("BB Drive", bb, 0.5);
            bb.setGain (0.5f); bb.setTone (0.5f); bb.setVolume (0.5f);
            reportCpuMoving ("BB Drive", bb, [&] (int k) { const float v = k % 2 == 0 ? 0.2f : 0.8f; bb.setGain (v); bb.setTone (v); bb.setVolume (v); }, 0.5);
            kl.setGain (1.0f); kl.setTreble (1.0f); kl.setOutput (0.5f); kl.prepare ({ sr, (juce::uint32) blockSize, 2 });
            reportCpu ("Centauro (L = R)", kl, 0.5);
            reportCpuStereo ("Centauro", kl, 0.5);
            kl.setGain (0.5f); kl.setTreble (0.5f); kl.setOutput (0.5f);
            reportCpuMoving ("Centauro", kl, [&] (int k) { const float v = k % 2 == 0 ? 0.2f : 0.8f; kl.setGain (v); kl.setTreble (v); kl.setOutput (v); }, 0.5);
            oc.setDrive (1.0f); oc.setTone (1.0f); oc.setVolume (0.5f); oc.setHighPeak (true); oc.prepare ({ sr, (juce::uint32) blockSize, 2 });
            reportCpu ("ODC (L = R)", oc, 0.5);
            reportCpuStereo ("ODC", oc, 0.5);
            oc.setDrive (0.5f); oc.setTone (0.5f); oc.setVolume (0.5f);
            reportCpuMoving ("ODC", oc, [&] (int k) { const float v = k % 2 == 0 ? 0.2f : 0.8f; oc.setDrive (v); oc.setTone (v); oc.setVolume (v); oc.setHighPeak (k % 4 < 2); }, 0.5);
            rt.setDistortion (1.0f); rt.setFilter (0.0f); rt.setVolume (0.5f); rt.setMode (Rato::Mode::vintage); rt.prepare ({ sr, (juce::uint32) blockSize, 2 });
            reportCpu ("Rato (L = R)", rt, 0.5);
            reportCpuStereo ("Rato", rt, 0.5);
            rt.setDistortion (0.5f); rt.setFilter (0.5f);
            reportCpuMoving ("Rato", rt, [&] (int k) { const float v = k % 2 == 0 ? 0.2f : 0.8f; rt.setDistortion (v); rt.setFilter (v); rt.setVolume (v); rt.setMode (k % 4 < 2 ? Rato::Mode::modern : Rato::Mode::vintage); }, 0.5);
            yd.setDistortion (1.0f); yd.setTone (1.0f); yd.setLevel (0.5f); yd.setMode (YellowDist::Mode::standard); yd.prepare ({ sr, (juce::uint32) blockSize, 2 });
            reportCpu ("Yellow Distortion (L = R)", yd, 0.5);
            reportCpuStereo ("Yellow Distortion", yd, 0.5);
            yd.setDistortion (0.5f); yd.setTone (0.5f);
            reportCpuMoving ("Yellow Distortion", yd, [&] (int k) { const float v = k % 2 == 0 ? 0.2f : 0.8f; yd.setDistortion (v); yd.setTone (v); yd.setLevel (v); yd.setMode (k % 4 < 2 ? YellowDist::Mode::custom : YellowDist::Mode::standard); }, 0.5);
            cr.setDrive (1.0f); cr.setEq (1.0f); cr.setAir (1.0f); cr.setVolume (0.5f); cr.setHeadroom (Cruncher::Headroom::w25); cr.prepare ({ sr, (juce::uint32) blockSize, 2 });
            reportCpu ("Cruncher 25W (L = R)", cr, 0.5);
            reportCpuStereo ("Cruncher", cr, 0.5);
            cr.setDrive (0.5f); cr.setEq (0.5f); cr.setAir (0.5f);
            reportCpuMoving ("Cruncher", cr, [&] (int k) { const float v = k % 2 == 0 ? 0.2f : 0.8f; cr.setDrive (v); cr.setEq (v); cr.setAir (v); cr.setVolume (v);
                                                           cr.setHeadroom (k % 6 < 2 ? Cruncher::Headroom::w25 : k % 6 < 4 ? Cruncher::Headroom::w50 : Cruncher::Headroom::w100); }, 0.5);
            bf.setSustain (1.0f); bf.setTone (1.0f); bf.setVolume (0.5f); bf.setVersion (BigFuzz::Version::triangle); bf.prepare ({ sr, (juce::uint32) blockSize, 2 });
            reportCpu ("Big Fuzz Triangle (L = R)", bf, 0.5);
            reportCpuStereo ("Big Fuzz", bf, 0.5);
            bo.setGainDb (26.0f); bo.prepare ({ sr, (juce::uint32) blockSize, 2 });
            reportCpu ("Boost 26 dB (L = R)", bo, 0.5);
            reportCpuStereo ("Boost", bo, 0.5);
            reportCpuMoving ("Boost", bo, [&] (int k) { bo.setGainDb (k % 2 == 0 ? 2.0f : 24.0f); }, 0.5);
            bf.setSustain (0.5f); bf.setTone (0.5f);
            reportCpuMoving ("Big Fuzz", bf, [&] (int k) { const float v = k % 2 == 0 ? 0.2f : 0.8f; bf.setSustain (v); bf.setTone (v); bf.setVolume (v); bf.setVersion (fuzzVersions[(size_t) (k / 2) % 3]); }, 0.5);
        }
        {   // Boost: pior bloco de 32 amostras nesta taxa, L e R diferentes, o ganho mexendo a cada bloco
            const auto w = worstBlockUs (bo, sr, 32, [&] (int k) { bo.setGainDb (k % 2 == 0 ? 3.0f : 24.0f); });
            const double deadline = 32.0 / sr * 1.0e6;
            std::cout << "  CPU Boost, blocos de 32 a " << sr / 1000.0 << " kHz (prazo " << juce::String (deadline, 0) << " us; L e R diferentes, ganho mexendo): média " << juce::String (w[0], 1) << " us ("
                      << juce::String (100.0 * w[0] / deadline, 1) << " %), p99 " << juce::String (w[1], 1) << " us (" << juce::String (100.0 * w[1] / deadline, 1) << " %), pior " << juce::String (w[2], 1) << " us ("
                      << juce::String (100.0 * w[2] / deadline, 1) << " %)" << std::endl;
            check (withinTime (w[1] < 0.5 * deadline), "Boost: p99 do bloco de 32 amostras abaixo de 50 % do prazo a "_u + juce::String (sr / 1000.0, 1) + " kHz");
        }
        {   // Big Fuzz: pior bloco de 32 amostras nesta taxa (o prazo mais curto de cada taxa no ADR-008), L e R diferentes, knobs e a chave mexendo a cada bloco
            const auto w = worstBlockUs (bf, sr, 32, [&] (int k) { const float v = k % 2 == 0 ? 0.3f : 0.9f; bf.setSustain (v); bf.setTone (v); bf.setVolume (0.5f); bf.setVersion (fuzzVersions[(size_t) (k / 50) % 3]); });
            const double deadline = 32.0 / sr * 1.0e6;
            std::cout << "  CPU Big Fuzz, blocos de 32 a " << sr / 1000.0 << " kHz (prazo " << juce::String (deadline, 0) << " us; L e R diferentes, knobs e chave mexendo): média " << juce::String (w[0], 1) << " us ("
                      << juce::String (100.0 * w[0] / deadline, 1) << " %), p99 " << juce::String (w[1], 1) << " us (" << juce::String (100.0 * w[1] / deadline, 1) << " %), pior " << juce::String (w[2], 1) << " us ("
                      << juce::String (100.0 * w[2] / deadline, 1) << " %)" << std::endl;
            check (withinTime (w[1] < 0.5 * deadline), "Big Fuzz: p99 do bloco de 32 amostras abaixo de 50 % do prazo a "_u + juce::String (sr / 1000.0, 1) + " kHz");
        }
        sr = oldSr;
    }

    // Limitador de saída: teto -1 dBFS, com antecipação (1 ms) ou sem latência; ligado e desligado.
    void testOutputLimiter (double rate)
    {
        const double oldSr = sr;
        sr = rate;
        std::cout << "Limitador de saída a "_u << rate << " Hz" << std::endl;
        using Mode = OutputLimiter::Mode;
        const float ceiling = juce::Decibels::decibelsToGain (OutputLimiter::ceilingDb);
        const int expectedLatency = (int) std::lround (0.001 * rate) - 1;

        auto make = [] (bool on, Mode mode)
        {
            OutputLimiter lim;
            lim.setEnabled (on);
            lim.setMode (mode);
            lim.prepare ({ sr, (juce::uint32) blockSize, 2 });
            return lim;
        };
        auto peak = [] (const Signal& v, size_t from)
        {
            float p = 0.0f;
            for (size_t i = from; i < v.size(); ++i) p = juce::jmax (p, std::abs (v[i]));
            return p;
        };

        // sinal quente: seno a +6 dBFS com estalos de +12 dBFS (ataque de palhetada)
        const int n = (int) sr;
        auto hot = sine (220.0, 2.0, n);
        for (int i = 1000; i < n; i += (int) (sr * 0.1))
            hot[(size_t) i] = 4.0f;

        for (const auto mode : { Mode::lookahead, Mode::instant })
        {
            const juce::String name = mode == Mode::lookahead ? "com antecipação"_u : "sem latência"_u;
            auto lim = make (true, mode);
            check (lim.getLatencySamples() == (mode == Mode::lookahead ? expectedLatency : 0),
                   name + ": latência "_u + juce::String (lim.getLatencySamples()) + " amostras");
            const auto y = run (lim, hot);
            check (finiteAndBounded (y.left) && peak (y.left, 0) <= ceiling * 1.0001f && peak (y.right, 0) <= ceiling * 1.0001f,
                   name + ": seno +6 dBFS com picos +12 dBFS fica no teto (pico " + juce::String (toDb (peak (y.left, 0)), 2) + " dBFS)");

            // abaixo do teto: passa intacto (atrasado pela latência)
            const auto quiet = sine (1000.0, 0.5, n);
            auto clean = make (true, mode);
            const auto q = run (clean, quiet);
            const int d = clean.getLatencySamples();
            float err = 0.0f;
            for (int i = d; i < n; ++i)
                err = juce::jmax (err, std::abs (q.left[(size_t) i] - quiet[(size_t) (i - d)]));
            check (err < 1.0e-6f, name + ": abaixo do teto o sinal passa intacto (erro " + juce::String (err, 8) + ")");

            // depois do estouro o ganho volta: 400 ms depois de um trecho quente, um seno baixo sai inteiro
            auto burst = sine (1000.0, 2.0, (int) (sr * 0.2));
            const auto tail = sine (1000.0, 0.3, (int) (sr * 0.6));
            burst.insert (burst.end(), tail.begin(), tail.end());
            auto rel = make (true, mode);
            const auto r = run (rel, burst);
            const size_t from = (size_t) (sr * 0.6), count = (size_t) (sr * 0.1);
            const double back = amplitudeAt (r.left, from, count, 1000.0) / 0.3;
            check (back > 0.99, name + ": 400 ms depois do estouro o ganho voltou (" + juce::String (back, 4) + ")");
        }

        auto off = make (false, Mode::lookahead);
        check (off.getLatencySamples() == 0, "desligado: latência 0"_u);
        const auto o = run (off, hot);
        bool same = true;
        for (int i = 0; i < n; ++i) same = same && o.left[(size_t) i] == hot[(size_t) i];
        check (same, "desligado: a saída é a entrada, bit a bit (até acima de 0 dBFS)"_u);

        // ligar, desligar e trocar o modo no meio do som: sem estalo (rampa)
        auto sw = make (false, Mode::lookahead);
        const auto steady = sine (700.0, 0.5, n);   // 700 Hz: o atraso de ~1 ms não coincide com um ciclo
        const auto s = run (sw, steady, [&] (int b)
        {
            const int t = b * blockSize;
            if (t == (int) (sr * 0.2)) sw.setEnabled (true);
            if (t == (int) (sr * 0.4)) sw.setMode (Mode::instant);
            if (t == (int) (sr * 0.6)) sw.setMode (Mode::lookahead);
            if (t == (int) (sr * 0.8)) sw.setEnabled (false);
        });
        const float natural = maxStep (steady, 0, steady.size());
        const float worst = maxStep (s.left, 0, s.left.size());
        check (worst < natural * 2.5f, "ligar, desligar e trocar o modo: maior passo "_u + juce::String (worst, 4)
                                          + " (o seno sozinho: " + juce::String (natural, 4) + ")");

        sr = oldSr;
    }

    // ------------------------------------------- TBX-417: EQ do Amp e cortes do Gabinete

    // Adaptador mono -> o `run`/`reportCpu`/`checkNoClick` estéreo: processa o canal 0 e copia no 1 (os blocos são mono).
    template <typename Dsp>
    struct MonoFx
    {
        Dsp& d;
        bool active = true;
        void prepare (const juce::dsp::ProcessSpec& s) { d.prepare (s.sampleRate, active); }
        void process (juce::dsp::ProcessContextReplacing<float>& ctx)
        {
            auto& b = ctx.getOutputBlock();
            d.process (b.getChannelPointer (0), (int) b.getNumSamples(), active);
            b.getSingleChannelBlock (1).copyFrom (b.getSingleChannelBlock (0));
        }
    };

    template <typename Dsp>
    double monoResponseDb (Dsp& d, double freq)
    {
        MonoFx<Dsp> fx { d };
        fx.prepare ({ sr, (juce::uint32) blockSize, 1 });
        const size_t count = (size_t) std::lround (0.2 * sr), from = (size_t) std::lround (0.4 * sr);
        const auto in = sine (freq, 0.1, (int) (from + count));
        const auto out = run (fx, in).left;
        return toDb (amplitudeAt (out, from, count, freq) / amplitudeAt (in, from, count, freq));
    }

    // Saída do `d` (mono) para `in` em blocos de `block` amostras, chamando `beforeBlock(início)` antes de cada um.
    template <typename Dsp>
    Signal runMono (Dsp& d, const Signal& in, int block, const std::function<void (int)>& beforeBlock = {}, bool active = true)
    {
        juce::ScopedNoDenormals noDenormals;
        Signal y = in;
        for (int pos = 0; pos < (int) y.size(); pos += block)
        {
            if (beforeBlock) beforeBlock (pos);
            d.process (y.data() + pos, juce::jmin (block, (int) y.size() - pos), active);
        }
        return y;
    }

    // Comum ao EQ e aos cortes: neutro bit a bit, voltar ao neutro, automação rápida, blocos de 1 a 2048, NaN, alocação, CPU.
    // `neutral()` deixa o DSP neutro; `colour(i)` o tira do neutro (i alterna entre dois ajustes, para a automação rápida).
    template <typename Dsp>
    void checkNeutralAndRobust (const juce::String& name, Dsp& d, const std::function<void()>& neutral, const std::function<void (int)>& colour)
    {
        const auto loud = noise ((int) sr, 1.0f);   // 0 dBFS
        auto bitExact = [] (const Signal& a, const Signal& b, size_t from = 0)
        {
            for (size_t i = from; i < a.size(); ++i)
                if (a[i] != b[i]) return false;
            return true;
        };

        neutral();
        d.prepare (sr, true);
        check (bitExact (runMono (d, loud, blockSize), loud), name + ": neutro, saída = entrada bit a bit (ruído a 0 dBFS)"_u);

        colour (0);
        d.prepare (sr, true);
        check (! bitExact (runMono (d, loud, blockSize), loud), name + ": fora do neutro o som muda");

        // mexe e volta: depois da rampa e da cauda, bit a bit de novo
        {
            colour (0);
            d.prepare (sr, true);
            const auto half = (int) sr / 2;
            const auto y = runMono (d, loud, blockSize, [&] (int pos) { if (pos == half - half % blockSize) neutral(); });
            const size_t settled = (size_t) (half + (int) (0.2 * sr));
            check (bitExact (y, loud, settled), name + ": voltou ao neutro, 200 ms depois a saída = entrada bit a bit"_u);
        }

        // desligado (sem captura/IR): passa intacto mesmo fora do neutro
        colour (0);
        d.prepare (sr, false);
        check (bitExact (runMono (d, loud, blockSize, {}, false), loud), name + ": inativo (sem arquivo), saída = entrada bit a bit"_u);

        // ao ficar ativo, entra pela rampa: sem estalo
        {
            const auto s = sine (300.0, 0.3, (int) sr);
            colour (0);
            d.prepare (sr, true);
            const auto steady = runMono (d, s, blockSize);
            d.prepare (sr, false);
            Signal y = s;
            const int at = 64 * blockSize;
            for (int pos = 0; pos < (int) y.size(); pos += blockSize)
                d.process (y.data() + pos, juce::jmin (blockSize, (int) y.size() - pos), pos >= at);
            const float regime = juce::jmax (maxStep (s, 0, s.size()), maxStep (steady, (size_t) at, steady.size()));
            const float event = maxStep (y, (size_t) at - 1, (size_t) at + 4800);
            check (event <= regime * 1.5f + 1.0e-4f, name + ": ao ficar ativo entra sem estalo (passo " + juce::String (event, 4)
                                                       + ", regime " + juce::String (regime, 4) + ")");
        }

        // automação rápida: alterna entre dois ajustes e o neutro a cada bloco; o passo não passa do regime dos ajustes parados
        {
            const auto s = sine (300.0, 0.3, (int) sr);
            float regime = maxStep (s, 0, s.size());
            for (int i = 0; i < 2; ++i)
            {
                colour (i);
                d.prepare (sr, true);
                const auto y = runMono (d, s, blockSize);
                regime = juce::jmax (regime, maxStep (y, y.size() / 2, y.size()));
            }
            neutral();
            d.prepare (sr, true);
            int k = 0;
            const auto y = runMono (d, s, blockSize, [&] (int) { const int step = k++ % 3; if (step == 2) neutral(); else colour (step); });
            const float event = maxStep (y, 0, y.size());
            check (finiteAndBounded (y, 10.0f) && event <= regime * 1.5f + 1.0e-4f,
                   name + ": automação rápida (troca a cada bloco, passando pelo neutro) sem estalo (passo "_u + juce::String (event, 4)
                       + ", regime " + juce::String (regime, 4) + ")");
        }

        // blocos de 1 a 2048 amostras: mesma saída
        {
            colour (1);
            d.prepare (sr, true);
            const auto ref = runMono (d, loud, blockSize);
            bool same = true;
            for (const int b : { 1, 37, 512, 2048 })
            {
                d.prepare (sr, true);
                same = same && bitExact (runMono (d, loud, b), ref);
            }
            check (same, name + ": blocos de 1, 37, 128, 512 e 2048 amostras dão a mesma saída"_u);

            // também durante a rampa, a cauda e a transição do Off: sai do neutro no começo e volta em 8192 (múltiplo dos blocos)
            auto sequence = [&] (int b)
            {
                neutral();
                d.prepare (sr, true);
                return runMono (d, loud, b, [&] (int pos) { if (pos == 0) colour (0); if (pos == 8192) neutral(); });
            };
            const auto moving = sequence (128);
            float worst = 0.0f;
            for (const int b : { 1, 32, 512, 2048 })
            {
                const auto y = sequence (b);
                for (size_t i = 0; i < y.size(); ++i) worst = juce::jmax (worst, std::abs (y[i] - moving[i]));
            }
            check (worst == 0.0f, name + ": mexendo e voltando ao neutro, blocos de 1, 32, 128, 512 e 2048 dão a mesma saída (diferença máx "_u
                                      + juce::String (worst, 9) + ")");
        }

        // NaN na entrada: o estado se recupera; parâmetros extremos e 0 dBFS: finito e com folga (sem limitador)
        {
            colour (0);
            d.prepare (sr, true);
            auto s = sine (300.0, 0.3, (int) sr / 2);
            s[1000] = std::numeric_limits<float>::quiet_NaN();
            const auto y = runMono (d, s, blockSize);
            check (finiteAndBounded (Signal (y.begin() + 2048, y.end()), 10.0f), name + ": NaN na entrada não contamina o resto (finito a partir do bloco seguinte)"_u);
            check (finiteAndBounded (runMono (d, loud, blockSize), 16.0f), name + ": ruído a 0 dBFS fora do neutro: finito e abaixo de +24 dBFS"_u);
        }

        // nenhuma alocação no process, nem ao mexer e nem ao ligar/desligar
        {
            colour (0);
            d.prepare (sr, true);
            auto y = loud;
            AllocCounter::allocs = 0;
            AllocCounter::active = true;
            for (int pos = 0, k = 0; pos + blockSize <= (int) y.size(); pos += blockSize, ++k)
            {
                if (k % 7 == 0) neutral(); else colour (k % 2);
                d.process (y.data() + pos, blockSize, k % 11 != 0);
            }
            AllocCounter::active = false;
            check (AllocCounter::allocs.load() == 0, name + ": 0 alocações no process ("_u + juce::String (AllocCounter::allocs.load()) + ")");
        }

        if (juce::approximatelyEqual (sr, 48000.0))
        {
            colour (0);
            MonoFx<Dsp> fx { d };
            fx.prepare ({ sr, (juce::uint32) blockSize, 1 });
            reportCpu ((name + " (fora do neutro, mono)").toRawUTF8(), fx);
        }
    }

    void testAmpEq (double rate)
    {
        const double oldSr = sr;
        sr = rate;
        std::cout << "EQ do Amp (TBX-417) a "_u << rate << " Hz" << std::endl;
        AmpEq eq;
        // o 0 dB como o parâmetro entrega (faixa ±12 em passos de 0,1): ~1,8e-7, não 0 exato
        auto flat = [&] { for (int b = 0; b < AmpEq::numBands; ++b) eq.setGainDb (b, 1.78814e-7f); };
        auto only = [&] (int band, float db) { flat(); eq.setGainDb (band, db); };

        for (const float g : { 12.0f, -12.0f })
        {
            const auto label = juce::String (g > 0 ? "+" : "") + juce::String (g, 0) + " dB";
            // peaking: o ganho cheio no centro
            only (AmpEq::middle, g);
            const double mid = monoResponseDb (eq, 650.0);
            check (std::abs (mid - g) < 0.5, "Middle " + label + ": " + juce::String (mid, 2) + " dB a 650 Hz");
            only (AmpEq::treble, g);
            const double tre = monoResponseDb (eq, 2800.0);
            check (std::abs (tre - g) < 0.5, "Treble " + label + ": " + juce::String (tre, 2) + " dB a 2,8 kHz");

            // shelf: na frequência de transição sai a metade do ganho (em dB); o ganho cheio só no platô, longe dela
            only (AmpEq::bass, g);
            const double bassCorner = monoResponseDb (eq, 120.0), bassPlateau = monoResponseDb (eq, 30.0), bassMid = monoResponseDb (eq, 2000.0);
            check (std::abs (bassCorner - g / 2) < 0.3 && std::abs (bassPlateau - g) < 0.5 && std::abs (bassMid) < 0.3,
                   "Bass " + label + ": " + juce::String (bassCorner, 2) + " dB a 120 Hz (metade), " + juce::String (bassPlateau, 2)
                       + " dB a 30 Hz (platô), "_u + juce::String (bassMid, 2) + " dB a 2 kHz");
            only (AmpEq::presence, g);
            const double presCorner = monoResponseDb (eq, 5500.0), presPlateau = monoResponseDb (eq, 16000.0), presLow = monoResponseDb (eq, 300.0);
            check (std::abs (presCorner - g / 2) < 0.3 && std::abs (presPlateau - g) < 0.5 && std::abs (presLow) < 0.3,
                   "Presence " + label + ": " + juce::String (presCorner, 2) + " dB a 5,5 kHz (metade), " + juce::String (presPlateau, 2)
                       + " dB a 16 kHz (platô), "_u + juce::String (presLow, 2) + " dB a 300 Hz");
        }
        only (AmpEq::middle, 40.0f);
        check (std::abs (monoResponseDb (eq, 650.0) - 12.0) < 0.5, "ganho fora da faixa é limitado a +12 dB"_u);

        checkNeutralAndRobust<AmpEq> ("EQ do Amp", eq, flat, [&] (int i)
        {
            eq.setGainDb (AmpEq::bass, i == 0 ? 12.0f : -12.0f);
            eq.setGainDb (AmpEq::middle, i == 0 ? -12.0f : 12.0f);
            eq.setGainDb (AmpEq::treble, i == 0 ? 12.0f : -6.0f);
            eq.setGainDb (AmpEq::presence, i == 0 ? 12.0f : -12.0f);
        });
        sr = oldSr;
    }

    void testCutFilter (double rate)
    {
        const double oldSr = sr;
        sr = rate;
        std::cout << "Low Cut e High Cut do Gabinete (TBX-417) a "_u << rate << " Hz" << std::endl;
        CutFilter low (CutFilter::Type::lowCut), high (CutFilter::Type::highCut);

        low.setCutoffHz (100.0f);
        // janelas de 0,2 s: só frequências com ciclos inteiros (múltiplas de 5 Hz)
        const double at = monoResponseDb (low, 100.0), oct1 = monoResponseDb (low, 50.0), oct2 = monoResponseDb (low, 25.0), pass = monoResponseDb (low, 1000.0);
        check (std::abs (at + 3.0) < 0.3 && std::abs (pass) < 0.2, "Low Cut 100 Hz: " + juce::String (at, 2) + " dB no corte, "
                                                                       + juce::String (pass, 2) + " dB a 1 kHz");
        check (std::abs (oct2 + 24.1) < 1.0 && std::abs ((oct1 - oct2) - 12.0) < 1.0, "Low Cut 100 Hz: "_u + juce::String (oct2, 1)
                   + " dB duas oitavas abaixo, " + juce::String (oct1 - oct2, 1) + " dB/oct (12 dB/oct)");

        high.setCutoffHz (4000.0f);
        const double hAt = monoResponseDb (high, 4000.0), hOct = monoResponseDb (high, 8000.0), hPass = monoResponseDb (high, 300.0);
        check (std::abs (hAt + 3.0) < 0.3 && std::abs (hPass) < 0.2 && hOct < -11.0, "High Cut 4 kHz: " + juce::String (hAt, 2) + " dB no corte, "
                   + juce::String (hOct, 1) + " dB uma oitava acima, " + juce::String (hPass, 2) + " dB a 300 Hz");

        // Off nos extremos; fora da faixa vale o extremo; perto de Nyquist não explode
        low.setCutoffHz (CutFilter::lowCutOffHz);
        check (monoResponseDb (low, 30.0) == 0.0, "Low Cut no mínimo = Off (sem filtro)"_u);
        high.setCutoffHz (CutFilter::highCutOffHz);
        check (monoResponseDb (high, 15000.0) == 0.0, "High Cut no máximo = Off (sem filtro)"_u);
        high.setCutoffHz (19900.0f);
        check (finiteAndBounded (runMono (high, noise ((int) sr / 2, 1.0f), blockSize), 4.0f), "High Cut a 19,9 kHz (acima de 0,45 fs a 44,1 kHz): estável"_u);

        checkNeutralAndRobust<CutFilter> ("Low Cut", low, [&] { low.setCutoffHz (CutFilter::lowCutOffHz); },
                                          [&] (int i) { low.setCutoffHz (i == 0 ? 300.0f : 80.0f); });
        checkNeutralAndRobust<CutFilter> ("High Cut", high, [&] { high.setCutoffHz (CutFilter::highCutOffHz); },
                                          [&] (int i) { high.setCutoffHz (i == 0 ? 1000.0f : 6000.0f); });
        sr = oldSr;
    }

    // Os drives contra o ngspice (Tests/DriveSpice.h, gerado por Tests/spice/drives.py a partir dos ESQUEMAS). Os outros testes de pequeno sinal comparam o DSP com a fórmula do
    // próprio pedal, escrita com a mesma leitura do esquema: um erro de topologia passa neles (foi o caso do Centauro e do BB Drive). Este não. É conformidade com a simulação, não
    // fidelidade confirmada contra um pedal físico.
    template <typename Fx, typename Set>
    void checkSpice (const char* name, const char* pedal, Fx& fx, Set&& set, double tolDb, double offsetDb = 0.0, double tolLevelDb = 0.4,
                     double tolThd = 1.5, bool (*known) (const driveSpice::Point&, double) = nullptr)   // `known`: ajustes com desvio conhecido e documentado, só conferidos contra 2 dB e 5,5 pontos
    {
        double worstSs = 0.0, worstHi = 0.0, worstH1 = 0.0, worstThd = 0.0, worstH2 = 0.0, knownH1 = 0.0, knownThd = 0.0;
        int points = 0;
        for (const auto& pt : driveSpice::points)
        {
            if (juce::String (pt.pedal) != pedal)
                continue;
            ++points;
            const auto where = [&] { return "    " + juce::String (name) + " modo " + juce::String (pt.mode) + " knobs " + juce::String (pt.knobs[0], 2) + "/" + juce::String (pt.knobs[1], 2) + "/" + juce::String (pt.knobs[2], 2)
                                            + "/" + juce::String (pt.knobs[3], 2); };
            const auto restart = [&] { set (fx, pt); fx.prepare ({ sr, (juce::uint32) blockSize, 2 }); };
            for (size_t i = 0; i < std::size (driveSpice::freqs); ++i)
            {
                restart();
                const double f = driveSpice::freqs[i], err = smallSignalDb (fx, f, 1.0e-6) + offsetDb - pt.ssDb[i];
                auto& worst = f > 5000.0 ? worstHi : worstSs;
                worst = juce::jmax (worst, std::abs (err));
                if (std::abs (err) > (f > 5000.0 ? 2.0 : 1.0) * tolDb) std::cout << where() << ", " << f << " Hz: " << juce::String (err, 2) << " dB do ngspice" << std::endl;
            }
            for (size_t a = 0; a < std::size (driveSpice::amps); ++a)
            {
                restart();
                const auto y = run (fx, sine (driveSpice::f0, driveSpice::amps[a], (int) sr)).left;
                const size_t n = (size_t) std::lround (0.1 * sr), from = y.size() - n;
                double harm = 0.0;
                const double h1 = amplitudeAt (y, from, n, driveSpice::f0);
                for (int h = 2; h <= driveSpice::numHarmonics; ++h)
                    harm += std::pow (amplitudeAt (y, from, n, driveSpice::f0 * h), 2.0);
                const auto& want = pt.big[a];
                const double eH1 = toDb (h1 / want.h1) + offsetDb, eThd = 100.0 * (std::sqrt (harm) / h1 - want.thd);   // THD em pontos percentuais
                if (known != nullptr && known (pt, driveSpice::amps[a]))
                {
                    knownH1 = juce::jmax (knownH1, std::abs (eH1));
                    knownThd = juce::jmax (knownThd, std::abs (eThd));
                    continue;
                }
                worstH1 = juce::jmax (worstH1, std::abs (eH1));
                worstThd = juce::jmax (worstThd, std::abs (eThd));
                // 2º harmônico (o clipe assimétrico), em pontos percentuais da fundamental: só pesa quando existe
                worstH2 = juce::jmax (worstH2, 100.0 * std::abs (amplitudeAt (y, from, n, 2.0 * driveSpice::f0) / h1 - want.h2 / want.h1));
                if (std::abs (eH1) > tolLevelDb || std::abs (eThd) > tolThd)
                    std::cout << where() << ", 220 Hz a " << driveSpice::amps[a] << " V: nível " << juce::String (eH1, 2) << " dB, THD " << juce::String (100.0 * std::sqrt (harm) / h1, 1) << " % (ngspice "
                              << juce::String (100.0 * want.thd, 1) << " %)" << std::endl;
            }
        }
        check (points > 0 && worstSs <= tolDb && worstHi <= 2.0 * tolDb, juce::String (name) + ": pequeno sinal igual ao ngspice em "_u + juce::String (points) + " ajustes, 50 Hz a 5 kHz (erro máx. " + juce::String (worstSs, 2)
                                                                             + " dB; 8 kHz " + juce::String (worstHi, 2) + " dB)");
        check (points > 0 && worstH1 <= tolLevelDb && worstThd <= tolThd && worstH2 <= 1.5, juce::String (name) + ": seno de 220 Hz a 50 mV, 0,25 e 0,8 V igual ao ngspice (nível: erro máx. "_u + juce::String (worstH1, 2) + " dB; THD: "
                                                                      + juce::String (worstThd, 2) + " pontos percentuais, só o 2º harmônico " + juce::String (worstH2, 2) + ")");
        if (known != nullptr)
            check (knownH1 > 0.0 && knownH1 < 2.0 && knownThd < 5.5, juce::String (name) + ": desvio conhecido (ver o comentário no teste) de até "_u + juce::String (knownH1, 1) + " dB e " + juce::String (knownThd, 1) + " pontos");
    }

    void testSpiceReferences()
    {
        std::cout << "Drives contra o ngspice (referências dos esquemas)" << std::endl;
        using P = driveSpice::Point;
        GreenDrive gd;   // op-amp ideal no Timbrex, 3 MHz no netlist: com o Drive no máximo sobram 0,7 dB em 5 kHz e 1,1 dB em 8 kHz (nos outros ajustes, menos de 0,3 dB)
        checkSpice ("Green Drive (TS9, TS808)", "green", gd, [] (auto& x, const P& p) { x.setDrive (p.knobs[0]); x.setTone (p.knobs[1]); x.setLevel (p.knobs[2]); x.setMode (p.mode == 1 ? GreenDrive::Mode::ts808 : GreenDrive::Mode::ts9); }, 0.8);
        BBDrive bb;
        checkSpice ("BB Drive", "bb", bb, [] (auto& x, const P& p) { x.setGain (p.knobs[0]); x.setTone (p.knobs[1]); x.setVolume (p.knobs[2]); }, 0.3);
        Centauro kl;   // Conhecido: com o Gain no máximo e 0,8 V o op-amp satura muito; aqui o corte vem depois do ganho linear (`softLimit`), no circuito o laço abre: 1,8 dB e 5 pontos de THD.
                       // Pequeno sinal: op-amp ideal contra 3 MHz (0,7 dB em 5 kHz, só no Gain máximo)
        checkSpice ("Centauro", "centauro", kl, [] (auto& x, const P& p) { x.setGain (p.knobs[0]); x.setTreble (p.knobs[1]); x.setOutput (p.knobs[2]); }, 0.75, 0.0, 0.4, 1.5,
                    [] (const P& p, double amp) { return p.knobs[0] == 1.0f && amp > 0.5; });
        ODC oc;   // op-amp ideal contra 4 MHz: 0,6 dB em 5 kHz só no Drive máximo; com o op-amp 1 muito saturado (0,8 V) a forma da borda difere: até 2,3 pontos de THD
        checkSpice ("ODC (v1.4, HP e LP)", "odc", oc, [] (auto& x, const P& p) { x.setDrive (p.knobs[0]); x.setTone (p.knobs[1]); x.setVolume (p.knobs[2]); x.setHighPeak (p.mode == 0); }, 0.7, 0.0, 0.4, 2.5);
        Rato rt;   // o seguidor de JFET é um ganho fixo no Timbrex (0,972) e um 2N5458 no netlist: 0,4 dB de nível, sem timbre
        checkSpice ("Rato (Vintage, Modern)", "rato", rt, [] (auto& x, const P& p) { x.setDistortion (p.knobs[0]); x.setFilter (p.knobs[1]); x.setVolume (p.knobs[2]); x.setMode (p.mode == 1 ? Rato::Mode::modern : Rato::Mode::vintage); }, 0.3, -0.4);
        YellowDist yd;   // os dois buffers a transistor são unitários no Timbrex: 0,42 dB de nível, sem timbre
        checkSpice ("Yellow Distortion (Standard)", "yellow", yd, [] (auto& x, const P& p) { x.setDistortion (p.knobs[0]); x.setTone (p.knobs[1]); x.setLevel (p.knobs[2]); x.setMode (YellowDist::Mode::standard); }, 0.3, -0.42);
        Cruncher cn;
        checkSpice ("Cruncher (25W, 50W, 100W)", "cruncher", cn, [] (auto& x, const P& p) { x.setDrive (p.knobs[0]); x.setEq (p.knobs[1]); x.setVolume (p.knobs[2]); x.setAir (p.knobs[3]); x.setHeadroom ((Cruncher::Headroom) p.mode); }, 0.3);
        BigFuzz bf;
        checkSpice ("Big Fuzz (Triangle, Ram's Head, Russian)", "bigfuzz", bf, [] (auto& x, const P& p) { x.setSustain (p.knobs[0]); x.setTone (p.knobs[1]); x.setVolume (p.knobs[2]); x.setVersion ((BigFuzz::Version) p.mode); }, 0.3);
        Boost bo;
        checkSpice ("Boost", "boost", bo, [] (auto& x, const P& p) { x.setGainDb (p.knobs[0]); }, 0.3);

        // O booster do Yellow contra uma medida de fora: Yeh, Abel e Smith (DAFx-07, §3.2), 36 dB com dois zeros em CC e polos em 3 e 600 Hz (o gráfico do ElectroSmash passa pelos
        // mesmos pontos: 18,6 dB em 100 Hz e 36 dB no alto).
        double worst = 0.0;
        for (const double f : { 100.0, 200.0, 400.0, 1000.0, 3000.0, 5000.0 })
        {
            const double yeh = 36.0 + toDb (f * f / std::sqrt ((f * f + 9.0) * (f * f + 600.0 * 600.0)));
            worst = juce::jmax (worst, std::abs (toDb (std::abs (YellowDist::boosterResponse (f))) - yeh));
        }
        check (worst < 1.5, "Yellow: booster a até "_u + juce::String (worst, 1) + " dB do modelo publicado por Yeh et al. (100 Hz a 5 kHz)");
    }

    // Quanto um preset antigo muda de nível na mesma posição dos knobs (0,5 / 0,5 / 0,5, seno de 220 Hz a 0,25 V). `before` = medido no código anterior à revisão (2026-12-22, TBX-728),
    // `change` = a diferença documentada. Se o nível mudar de novo, isto falha e a estratégia de presets do ROADMAP precisa ser revista.
    void testLevelChange()
    {
        std::cout << "Nível dos drives corrigidos, antes e depois" << std::endl;
        const auto measure = [] (const char* name, auto& fx, double before, double change)
        {
            fx.prepare ({ sr, (juce::uint32) blockSize, 2 });
            const auto y = run (fx, sine (220.0, 0.25, (int) sr)).left;
            const double now = toDb (rms (y, y.size() - 4800, 4800));
            check (std::abs (now - before - change) < 0.1, juce::String (name) + ": " + juce::String (before, 1) + " -> " + juce::String (now, 1) + " dBV (" + (now > before ? "+" : "") + juce::String (now - before, 1) + " dB)");
        };
        BBDrive bb;   bb.setGain (0.5f); bb.setTone (0.5f); bb.setVolume (0.5f);
        measure ("BB Drive", bb, -25.63, -2.59);
        Centauro kl;  kl.setGain (0.5f); kl.setTreble (0.5f); kl.setOutput (0.5f);
        measure ("Centauro", kl, -18.33, 15.16);
        ODC oc;       oc.setDrive (0.5f); oc.setTone (0.5f); oc.setVolume (0.5f); oc.setHighPeak (true);
        measure ("ODC HP", oc, -15.42, 1.11);
        oc.setHighPeak (false);
        measure ("ODC LP", oc, -20.16, 1.27);
        YellowDist yd; yd.setDistortion (0.5f); yd.setTone (0.5f); yd.setLevel (0.5f); yd.setMode (YellowDist::Mode::standard);
        measure ("Yellow Standard", yd, -21.35, 0.08);
        yd.setMode (YellowDist::Mode::custom);
        measure ("Yellow Custom", yd, -15.63, 0.18);
    }
}

int main (int argc, char** argv)
{
    if (argc > 1 && juce::String (argv[1]) == "--spice")   // só o que compara com o ngspice (rápido, para mexer num pedal)
    {
        testSpiceReferences();
        testLevelChange();
        return failures == 0 ? 0 : 1;
    }
    testSpiceReferences();
    testLevelChange();
    testCompressor();
    testEq();
    testGreenDrive();
    testBBDrive();
    testCentauro();
    testODC();
    testRato();
    testYellow();
    testCruncher();
    testBigFuzz();
    testBoost();
    testGreenDriveMode();
    for (const double rate : { 44100.0, 96000.0, 192000.0 })
        testPedalSampleRates (rate);
    for (const double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
        testNewtonConvergence (rate);
    testSampleRate (44100.0);
    testSampleRate (96000.0);
    for (const double rate : { 44100.0, 48000.0, 192000.0 })
        testOutputLimiter (rate);
    for (const double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        testAmpEq (rate);
        testCutFilter (rate);
    }

    std::cout << (failures == 0 ? "\nTodos os testes passaram." : "\nHá testes falhando.") << std::endl;
    return failures == 0 ? 0 : 1;
}
