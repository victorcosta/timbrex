// Testes dos efeitos de modulação do M4: Chorus/Flanger (TBX-404), Phaser (TBX-405),
// Tremolo (TBX-406), Delay (TBX-407), Wah (TBX-410) e Rotary (TBX-414). Mede também a CPU por bloco de 128 amostras a 48 kHz.
// Rodar: cmake --build build --target TimbrexEffectsTestsB && ctest --test-dir build -R EffectsTestsB

#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>

#include "Text.h"
#include "TimeLimit.h"
#include "AllocCounter.h"

#include "dsp/Chorus.h"
#include "dsp/Delay.h"
#include "dsp/DualDelay.h"
#include "dsp/Phaser.h"
#include "dsp/Rotary.h"
#include "dsp/TapTempo.h"
#include "dsp/Tremolo.h"
#include "dsp/Wah.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <vector>

namespace
{
    double sr = 48000.0;   // as rodadas a 44,1 e 96 kHz mudam este valor
    constexpr int blockSize = 128;
    constexpr float pi = juce::MathConstants<float>::pi;

    int failures = 0;

    void check (bool condition, const juce::String& what)
    {
        std::cout << (condition ? "  ok    " : "  FALHA ") << what.toRawUTF8() << std::endl;
        if (! condition)
            ++failures;
    }

    using Signal = std::vector<float>;

    bool finiteAndBounded (const Signal& v, float limit = 1.0e4f)
    {
        for (auto s : v)
            if (! std::isfinite (s) || std::abs (s) > limit)
                return false;
        return true;
    }

    float rms (const Signal& v)
    {
        double acc = 0.0;
        for (auto s : v) acc += (double) s * s;
        return (float) std::sqrt (acc / (double) std::max<size_t> (1, v.size()));
    }

    Signal sine (int n, float freq, float amp)
    {
        Signal x ((size_t) n);
        for (int i = 0; i < n; ++i)
            x[(size_t) i] = amp * std::sin (2.0f * pi * freq * (float) i / (float) sr);
        return x;
    }

    Signal noise (int n, float amp, int seed = 1)
    {
        juce::Random rnd (seed);
        Signal x ((size_t) n);
        for (auto& s : x) s = amp * (rnd.nextFloat() * 2.0f - 1.0f);
        return x;
    }

    Signal squareFullScale (int n)
    {
        Signal x ((size_t) n);
        for (int i = 0; i < n; ++i)
            x[(size_t) i] = ((i / 37) % 2) ? 1.0f : -1.0f;
        return x;
    }

    Signal impulseAt (int total, int pos, float amp = 1.0f)
    {
        Signal x ((size_t) total, 0.0f);
        x[(size_t) pos] = amp;
        return x;
    }

    /** Processa em blocos de 128 amostras, estéreo (os dois canais recebem a mesma entrada).
        Devolve o canal esquerdo; o direito vai em `right`, se pedido. `onBlock` roda antes de cada bloco. */
    template <class Proc>
    Signal render (Proc&& proc, const Signal& in, Signal* right = nullptr, std::function<void (int)> onBlock = {})
    {
        juce::ScopedNoDenormals noDenormals;   // como o processBlock real
        juce::AudioBuffer<float> buf (2, blockSize);
        Signal out (in.size());
        if (right != nullptr)
            right->assign (in.size(), 0.0f);

        int blockIndex = 0;
        for (size_t pos = 0; pos < in.size(); pos += blockSize, ++blockIndex)
        {
            const int n = (int) std::min<size_t> (blockSize, in.size() - pos);
            for (int ch = 0; ch < 2; ++ch)
                std::copy (in.begin() + (long) pos, in.begin() + (long) pos + n, buf.getWritePointer (ch));

            if (onBlock)
                onBlock (blockIndex);

            juce::dsp::AudioBlock<float> ab (buf);
            auto sub = ab.getSubBlock (0, (size_t) n);
            juce::dsp::ProcessContextReplacing<float> ctx (sub);
            proc (ctx);

            std::copy (buf.getReadPointer (0), buf.getReadPointer (0) + n, out.begin() + (long) pos);
            if (right != nullptr)
                std::copy (buf.getReadPointer (1), buf.getReadPointer (1) + n, right->begin() + (long) pos);
        }
        return out;
    }

    int argMax (const Signal& v, int from, int to)
    {
        int best = from;
        for (int i = from; i < to; ++i)
            if (std::abs (v[(size_t) i]) > std::abs (v[(size_t) best]))
                best = i;
        return best;
    }

    /** |FFT| de `h` (zero-completado até 2^order), bins 0..N/2. */
    Signal magnitude (const Signal& h, int order)
    {
        const int n = 1 << order;
        juce::dsp::FFT fft (order);
        Signal d ((size_t) n * 2, 0.0f);
        std::copy (h.begin(), h.begin() + juce::jmin ((int) h.size(), n), d.begin());
        fft.performFrequencyOnlyForwardTransform (d.data());
        d.resize ((size_t) n / 2 + 1);
        return d;
    }

    float binToHz (int bin, int order) { return (float) bin * (float) sr / (float) (1 << order); }
    int hzToBin (float hz, int order)  { return (int) std::lround (hz * (float) (1 << order) / (float) sr); }

    /** Frequência do menor valor do espectro entre lo e hi Hz. */
    float notchHz (const Signal& mag, int order, float lo, float hi)
    {
        int best = hzToBin (lo, order);
        for (int k = hzToBin (lo, order); k <= hzToBin (hi, order); ++k)
            if (mag[(size_t) k] < mag[(size_t) best]) best = k;
        return binToHz (best, order);
    }

    float peakHz (const Signal& mag, int order, float lo, float hi)
    {
        int best = hzToBin (lo, order);
        for (int k = hzToBin (lo, order); k <= hzToBin (hi, order); ++k)
            if (mag[(size_t) k] > mag[(size_t) best]) best = k;
        return binToHz (best, order);
    }

    float maxStep (const Signal& v, size_t from, size_t to)
    {
        float m = 0.0f;
        for (size_t i = std::max<size_t> (from, 1); i < juce::jmin (to, v.size()); ++i)
            m = juce::jmax (m, std::abs (v[i] - v[i - 1]));
        return m;
    }

    /** Frequência (Hz) de um sinal periódico, pelas passagens descendentes por `level`. */
    float crossingFrequency (const Signal& v, float level, size_t from = 0)
    {
        std::vector<size_t> idx;
        for (size_t i = std::max<size_t> (from, 1); i < v.size(); ++i)
            if (v[i - 1] >= level && v[i] < level)
                idx.push_back (i);
        if (idx.size() < 3)
            return 0.0f;
        return (float) (idx.size() - 1) * (float) sr / (float) (idx.back() - idx.front());
    }

    /** Tempo médio por bloco (microssegundos) de 128 amostras estéreo a 48 kHz. */
    template <class Proc>
    double cpuMicrosPerBlock (Proc&& proc)
    {
        juce::ScopedNoDenormals noDenormals;
        juce::AudioBuffer<float> buf (2, blockSize);
        juce::Random rnd (7);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < blockSize; ++i)
                buf.setSample (ch, i, 0.3f * (rnd.nextFloat() * 2.0f - 1.0f));
        juce::dsp::AudioBlock<float> ab (buf);

        float refill[blockSize];
        for (int i = 0; i < blockSize; ++i)
            refill[i] = 0.3f * std::sin (0.05f * (float) i);

        auto run = [&] (bool timed) -> double
        {
            for (int ch = 0; ch < 2; ++ch)   // reabastece a fora do cronômetro: o processamento é no lugar
                std::copy (refill, refill + blockSize, buf.getWritePointer (ch));
            juce::dsp::ProcessContextReplacing<float> ctx (ab);
            const auto t0 = std::chrono::steady_clock::now();
            proc (ctx);
            return timed ? std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - t0).count() : 0.0;
        };

        for (int i = 0; i < 2000; ++i) run (false);

        constexpr int blocks = 20000;
        double total = 0.0;
        for (int i = 0; i < blocks; ++i)
            total += run (true);
        return total / blocks;
    }

    void reportCpu (const juce::String& name, double micros)
    {
        const double budget = 1.0e6 * blockSize / sr;
        std::cout << "  CPU " << name << ": " << juce::String (micros, 2).toRawUTF8() << " us/bloco ("
                  << juce::String (100.0 * micros / budget, 2).toRawUTF8() << "% do orçamento de "_u
                  << juce::String (budget, 0).toRawUTF8() << " us)" << std::endl;
        check (withinTime (micros < 0.10 * budget), juce::String (name) + ": CPU < 10% do orçamento do bloco"_u);
    }

    // Seno de 100 Hz com 0,2 de amplitude: passo natural ~0,0026. Casos de LFO lento usam clickSlow;
    // LFO rápido (10 Hz) com feedback alto ressoa de verdade e tem limite maior.
    constexpr float clickSlow = 0.012f, clickFast = 0.05f;

    struct ClickStep { int block; std::function<void()> apply; float limit; juce::String name; };

    /** Aplica cada mudança no bloco indicado e confere o maior passo de amostra nos 140 blocos seguintes. */
    template <class Proc>
    void clickTest (const juce::String& effect, Proc&& proc, const Signal& in, const std::vector<ClickStep>& steps, float baseLimit = clickSlow, float limitScale = 1.0f)
    {
        baseLimit *= limitScale;
        auto y = render (proc, in, nullptr, [&] (int b) { for (auto& st : steps) if (st.block == b) st.apply(); });
        const float base = maxStep (y, 9600, (size_t) steps.front().block * blockSize);
        check (base < baseLimit, effect + ": sem mexer, passo máx "_u + juce::String (base, 4) + " < " + juce::String (baseLimit, 3));
        for (auto& st : steps)
        {
            const float m = maxStep (y, (size_t) st.block * blockSize, (size_t) (st.block + 140) * blockSize);
            check (m < st.limit * limitScale, effect + ": " + st.name + ": passo máx "_u + juce::String (m, 4) + " < " + juce::String (st.limit * limitScale, 3));
        }
    }

    // Detector de estalo: o próprio detector acusa um degrau de fase.
    void testClickDetectorWorks()
    {
        Signal s = sine (4800, 100.0f, 0.2f);
        for (size_t i = 2460; i < s.size(); ++i) s[i] = -s[i];
        check (maxStep (s, 0, s.size()) > 2.0f * clickSlow, "controle: o detector de estalo enxerga um degrau");
        check (maxStep (s, 0, s.size()) > 2.0f * clickSlow / 0.49f, "controle: o limite escalado do mix 1,0 também enxerga o degrau"_u);
    }

    // ------------------------------------------------------------------------------------
    void testChorus()
    {
        std::cout << "Chorus e flanger" << std::endl;
        const juce::dsp::ProcessSpec spec { sr, (juce::uint32) blockSize, 2 };

        {   // Impulso: atraso fixo de 10 ms (480 amostras), sem modulação
            Chorus fx;
            fx.setMode (Chorus::Mode::chorus);
            fx.setDepth (0.0f); fx.setDelay (10.0f); fx.setMix (1.0f);
            fx.prepare (spec);
            auto y = render ([&] (auto& c) { fx.process (c); }, impulseAt (2400, 0));
            const int p = argMax (y, 0, 2400);
            check (std::abs (p - 480) <= 1, "impulso: atraso de 10 ms em " + juce::String (p) + " amostras (esperado 480)");
            check (std::abs (y[(size_t) p]) > 0.9f, "impulso: pico do atraso ~1");
            check (fx.getLatencySamples() == 0, "latência 0"_u);
        }
        {   // Flanger com feedback: ecos a cada 2 ms, cada um metade do anterior
            Chorus fx;
            fx.setMode (Chorus::Mode::flanger);
            fx.setDepth (0.0f); fx.setDelay (2.0f); fx.setFeedback (0.5f); fx.setMix (1.0f);
            fx.prepare (spec);
            auto y = render ([&] (auto& c) { fx.process (c); }, impulseAt (1200, 0));
            check (std::abs (y[96]) > 0.9f && std::abs (y[192] / y[96] - 0.5f) < 0.03f && std::abs (y[288] / y[192] - 0.5f) < 0.03f,
                   "flanger: ecos a cada 96 amostras, razão = feedback (0,5)"_u);
            {
                Chorus neg;
                neg.setMode (Chorus::Mode::flanger);
                neg.setDepth (0.0f); neg.setDelay (2.0f); neg.setFeedback (-0.5f); neg.setMix (1.0f);
                neg.prepare (spec);
                auto z = render ([&] (auto& c) { neg.process (c); }, impulseAt (1200, 0));
                check (z[192] / z[96] < -0.45f, "flanger: feedback negativo inverte a polaridade dos ecos");
            }
        }
        {   // Atraso modulado: um impulso a cada 50 ms, mede onde cai cada um
            for (auto mode : { Chorus::Mode::chorus, Chorus::Mode::flanger })
            {
                const bool flanger = mode == Chorus::Mode::flanger;
                const float centre = flanger ? 4.0f : 15.0f, depth = flanger ? 2.0f : 3.0f;
                Chorus fx;
                fx.setMode (mode);
                fx.setRate (1.0f); fx.setDepth (depth); fx.setDelay (centre); fx.setFeedback (0.0f); fx.setMix (1.0f);
                fx.prepare (spec);

                constexpr int spacing = 2400, count = 40;
                Signal in ((size_t) spacing * count, 0.0f);
                for (int k = 0; k < count; ++k) in[(size_t) k * spacing] = 1.0f;
                Signal right;
                auto y = render ([&] (auto& c) { fx.process (c); }, in, &right);

                float lo = 1.0e9f, hi = -1.0e9f, sum = 0.0f;
                for (int k = 0; k < count; ++k)
                {
                    const int d = argMax (y, k * spacing, (k + 1) * spacing) - k * spacing;
                    lo = juce::jmin (lo, (float) d); hi = juce::jmax (hi, (float) d); sum += (float) d;
                }
                const float ms = 1000.0f / (float) sr;
                const juce::String tag = flanger ? "flanger" : "chorus";
                check (std::abs (lo * ms - (centre - depth)) < 0.1f && std::abs (hi * ms - (centre + depth)) < 0.1f,
                       tag + ": atraso varre " + juce::String (lo * ms, 2) + " a " + juce::String (hi * ms, 2) + " ms (esperado "
                           + juce::String (centre - depth, 1) + " a " + juce::String (centre + depth, 1) + ")");
                check (std::abs (sum / count * ms - centre) < 0.3f, tag + ": atraso médio ~"_u + juce::String (centre, 0) + " ms");
                check (y != right, tag + ": canais esquerdo e direito defasados (largura estéreo)"_u);
            }
        }
        {   // Seno: sai sinal, finito, sem passar de 0 dBFS com mix 0.5 e sem feedback
            Chorus fx;
            fx.setMode (Chorus::Mode::chorus); fx.setMix (0.5f);
            fx.prepare (spec);
            auto in = sine (48000, 440.0f, 0.5f);
            auto y = render ([&] (auto& c) { fx.process (c); }, in);
            check (finiteAndBounded (y, 1.0f) && rms (y) > 0.2f, "seno: saída finita, com sinal e <= 0 dBFS"_u);
        }
        {   // Extremos com 0 dBFS, trocando parâmetros a cada bloco
            for (auto in : { squareFullScale (96000), noise (96000, 1.0f) })
            {
                Chorus fx;
                fx.prepare (spec);
                juce::Random rnd (3);
                auto y = render ([&] (auto& c) { fx.process (c); }, in, nullptr, [&] (int)
                {
                    fx.setMode (rnd.nextBool() ? Chorus::Mode::flanger : Chorus::Mode::chorus);
                    fx.setRate (rnd.nextBool() ? 10.0f : 0.0f); fx.setDepth (rnd.nextBool() ? 10.0f : 0.0f);
                    fx.setDelay (rnd.nextBool() ? 0.0f : 100.0f); fx.setFeedback (rnd.nextBool() ? 5.0f : -5.0f);
                    fx.setMix (rnd.nextBool() ? 1.0f : 0.0f);
                });
                check (finiteAndBounded (y), "0 dBFS + parâmetros extremos (inclusive fora da faixa): sem NaN/Inf"_u);
            }
        }
        {   // Sem estalo ao mexer nos parâmetros
            Chorus fx;
            fx.setMode (Chorus::Mode::chorus); fx.setRate (0.5f); fx.setDepth (2.0f); fx.setDelay (12.0f); fx.setMix (0.5f);
            fx.prepare (spec);
            clickTest ("chorus/flanger", [&] (auto& c) { fx.process (c); }, sine (96000, 100.0f, 0.2f), {
                { 150, [&] { fx.setRate (0.2f); fx.setDepth (1.0f); fx.setDelay (18.0f); fx.setMix (1.0f); }, clickSlow, "chorus: taxa/profundidade/atraso/mix" },
                { 300, [&] { fx.setMode (Chorus::Mode::flanger); fx.setDepth (2.0f); fx.setDelay (4.0f); fx.setFeedback (0.5f); fx.setMix (0.5f); }, clickSlow, "chorus -> flanger com feedback 0,5" },
                { 450, [&] { fx.setRate (10.0f); fx.setDepth (8.0f); fx.setDelay (3.0f); fx.setFeedback (0.9f); fx.setMix (1.0f); }, clickFast, "flanger rápido, feedback 0,9"_u },
                { 600, [&] { fx.setMode (Chorus::Mode::chorus); fx.setRate (0.3f); fx.setDepth (1.0f); fx.setDelay (15.0f); fx.setMix (0.3f); }, clickSlow, "flanger -> chorus" } });
        }
        {
            Chorus fx;
            fx.setMode (Chorus::Mode::flanger); fx.setRate (1.0f); fx.setDepth (3.0f); fx.setDelay (5.0f); fx.setFeedback (0.5f);
            fx.prepare (spec);
            reportCpu ("flanger (fb 0,5)", cpuMicrosPerBlock ([&] (auto& c) { fx.process (c); }));
            Chorus ch;
            ch.prepare (spec);
            reportCpu ("chorus", cpuMicrosPerBlock ([&] (auto& c) { ch.process (c); }));
        }
    }

    // ------------------------------------------------------------------------------------
    /** Resposta ao impulso de um Phaser novo, em `at` amostras de funcionamento. */
    template <class Setup>
    Signal phaserImpulse (Setup setup, int at, int length)
    {
        Phaser fx;
        setup (fx);
        fx.prepare ({ sr, (juce::uint32) blockSize, 2 });
        auto y = render ([&] (auto& c) { fx.process (c); }, impulseAt (at + length, at));
        return Signal (y.begin() + at, y.end());
    }

    /** Frequência do 1º notch esperada para 4 estágios e frequência central f0 (fase -45 graus por estágio). */
    float expectedNotch (float f0, int k = 0)   // k = 0: ~0,41 f0; k = 1: ~2,41 f0
    {
        const float t0 = std::tan (pi * f0 / (float) sr);
        const float ratio = k == 0 ? std::tan (pi / 8.0f) : std::tan (3.0f * pi / 8.0f);
        return std::atan (ratio * t0) * (float) sr / pi;
    }

    int countNotches (const Signal& mag, float threshold)
    {
        int n = 0;
        for (size_t k = 2; k + 2 < mag.size(); ++k)
            if (mag[k] < threshold && mag[k] <= mag[k - 1] && mag[k] <= mag[k + 1] && mag[k] < mag[k - 2] + 1e-9f)
                ++n;
        return n;
    }

    void testPhaser()
    {
        std::cout << "Phaser" << std::endl;
        const juce::dsp::ProcessSpec spec { sr, (juce::uint32) blockSize, 2 };
        constexpr int order = 13;

        {   // Estático (depth 0): notches nas frequências previstas
            auto h = phaserImpulse ([] (Phaser& p) { p.setDepth (0.0f); p.setCentre (1000.0f); p.setFeedback (0.0f); p.setMix (0.5f); p.setStages (4); }, 4800, 8192);
            auto mag = magnitude (h, order);
            const float n1 = notchHz (mag, order, 150.0f, 1500.0f), n2 = notchHz (mag, order, 1500.0f, 8000.0f);
            check (std::abs (n1 / expectedNotch (1000.0f, 0) - 1.0f) < 0.04f, "4 estágios: 1º notch em "_u + juce::String (n1, 0) + " Hz (previsto " + juce::String (expectedNotch (1000.0f, 0), 0) + ")");
            check (std::abs (n2 / expectedNotch (1000.0f, 1) - 1.0f) < 0.04f, "4 estágios: 2º notch em "_u + juce::String (n2, 0) + " Hz (previsto " + juce::String (expectedNotch (1000.0f, 1), 0) + ")");
            check (mag[(size_t) hzToBin (n1, order)] < 0.05f, "notch profundo (< -26 dB) com mix 0,5");
            check (countNotches (mag, 0.2f) == 2, "4 estágios: 2 notches"_u);
        }
        {
            auto h = phaserImpulse ([] (Phaser& p) { p.setDepth (0.0f); p.setFeedback (0.0f); p.setMix (0.5f); p.setStages (8); }, 4800, 8192);
            check (countNotches (magnitude (h, order), 0.2f) == 4, "8 estágios: 4 notches"_u);
        }
        {   // Notches se movem com o LFO: extremos do ciclo (t = 0,5 s e 1,5 s a 0,5 Hz)
            auto setup = [] (Phaser& p) { p.setRate (0.5f); p.setDepth (0.5f); p.setCentre (800.0f); p.setFeedback (0.0f); p.setMix (0.5f); };
            auto hi = magnitude (phaserImpulse (setup, 24000, 8192), order);
            auto lo = magnitude (phaserImpulse (setup, 72000, 8192), order);
            const float nHi = notchHz (hi, order, 60.0f, 800.0f), nLo = notchHz (lo, order, 60.0f, 800.0f);
            const float eHi = expectedNotch (1600.0f), eLo = expectedNotch (400.0f);
            check (nHi > 2.5f * nLo, "notch se move com o LFO: " + juce::String (nLo, 0) + " Hz -> " + juce::String (nHi, 0) + " Hz");
            check (std::abs (nHi / eHi - 1.0f) < 0.12f && std::abs (nLo / eLo - 1.0f) < 0.12f,
                   "extremos do LFO batem com o previsto (" + juce::String (eLo, 0) + " e " + juce::String (eHi, 0) + " Hz)");
        }
        {   // Feedback aprofunda os picos (ressonância) sem instabilidade
            auto h0 = magnitude (phaserImpulse ([] (Phaser& p) { p.setDepth (0.0f); p.setFeedback (0.0f); p.setMix (0.5f); }, 4800, 8192), order);
            auto h9 = magnitude (phaserImpulse ([] (Phaser& p) { p.setDepth (0.0f); p.setFeedback (0.9f); p.setMix (0.5f); }, 4800, 8192), order);
            check (*std::max_element (h9.begin(), h9.end()) > 2.0f * *std::max_element (h0.begin(), h0.end()), "feedback 0,9 realça picos"_u);
        }
        {   // Seno e impulso: finitos
            Phaser fx;
            fx.prepare (spec);
            auto y = render ([&] (auto& c) { fx.process (c); }, sine (48000, 440.0f, 0.5f));
            check (finiteAndBounded (y, 1.0f) && rms (y) > 0.05f, "seno: saída finita, com sinal (o notch passa perto de 440 Hz) e <= 0 dBFS"_u);
            check (fx.getLatencySamples() == 0, "latência 0"_u);
        }
        {
            for (auto in : { squareFullScale (96000), noise (96000, 1.0f) })
            {
                Phaser fx;
                fx.prepare (spec);
                juce::Random rnd (5);
                auto y = render ([&] (auto& c) { fx.process (c); }, in, nullptr, [&] (int)
                {
                    fx.setRate (rnd.nextBool() ? 10.0f : 0.0f); fx.setDepth (rnd.nextBool() ? 1.0f : 9.0f);
                    fx.setCentre (rnd.nextBool() ? 20.0f : 99999.0f); fx.setFeedback (rnd.nextBool() ? 5.0f : -5.0f);
                    fx.setMix (rnd.nextBool() ? 1.0f : 0.0f); fx.setStages (rnd.nextInt (20) - 3);
                });
                check (finiteAndBounded (y), "0 dBFS + parâmetros extremos (inclusive fora da faixa): sem NaN/Inf"_u);
            }
        }
        {   // Sem estalo ao mexer nos parâmetros
            Phaser fx;
            fx.setRate (0.5f); fx.setDepth (0.5f); fx.setCentre (800.0f); fx.setFeedback (0.3f);
            fx.prepare (spec);
            clickTest ("phaser", [&] (auto& c) { fx.process (c); }, sine (96000, 100.0f, 0.2f), {
                { 150, [&] { fx.setCentre (1500.0f); fx.setDepth (0.3f); fx.setFeedback (0.6f); }, clickSlow, "central/profundidade/feedback" },
                { 300, [&] { fx.setMix (1.0f); fx.setFeedback (-0.6f); }, clickSlow, "mix 1 e feedback negativo" },
                { 450, [&] { fx.setRate (10.0f); fx.setDepth (1.0f); fx.setCentre (4000.0f); fx.setFeedback (0.9f); }, clickFast, "LFO rápido, feedback 0,9"_u },
                { 600, [&] { fx.setRate (0.1f); fx.setDepth (0.0f); fx.setCentre (100.0f); fx.setFeedback (0.0f); fx.setMix (0.2f); }, 0.02f, "volta ao lento (inclui o fim da ressonância de 0,9)"_u } });
        }
        {   // Troca do número de estágios: crossfade, sem salto (seno 300 Hz, passo natural ~0,0027).
            // Referência: o mesmo trecho sem trocar, nos dois números de estágios (a amplitude muda de verdade).
            struct Case { int from, to; };
            auto run = [&] (int from, int to)
            {
                Phaser fx;
                fx.setStages (from); fx.setMix (0.5f); fx.setFeedback (0.5f);
                fx.prepare (spec);
                auto y = render ([&] (auto& ctx) { fx.process (ctx); }, sine (48000, 300.0f, 0.2f), nullptr, [&] (int b) { if (b == 150) fx.setStages (to); });
                return std::make_pair (maxStep (y, 150 * blockSize, y.size()), finiteAndBounded (y, 3.0f));
            };
            for (auto c : { Case { 4, 2 }, Case { 4, 6 }, Case { 4, 12 }, Case { 12, 4 }, Case { 2, 8 } })
            {
                const auto sw = run (c.from, c.to);
                const float ref = juce::jmax (run (c.from, c.from).first, run (c.to, c.to).first);
                check (sw.second && sw.first < 1.3f * ref + 0.0005f, "estágios "_u + juce::String (c.from) + " -> " + juce::String (c.to) + ": passo máx "_u + juce::String (sw.first, 4) + " <= 1,3 x referência sem trocar ("_u + juce::String (ref, 4) + ")");
            }
        }
        {
            Phaser fx;
            fx.setFeedback (0.5f);
            fx.prepare (spec);
            reportCpu ("phaser 4 estágios"_u, cpuMicrosPerBlock ([&] (auto& c) { fx.process (c); }));
            Phaser big;
            big.setStages (12); big.setFeedback (0.5f);
            big.prepare (spec);
            reportCpu ("phaser 12 estágios"_u, cpuMicrosPerBlock ([&] (auto& c) { big.process (c); }));
        }
    }

    // ------------------------------------------------------------------------------------
    Signal dcOnes (int n) { return Signal ((size_t) n, 1.0f); }

    void testTremolo()
    {
        std::cout << "Tremolo" << std::endl;
        const juce::dsp::ProcessSpec spec { sr, (juce::uint32) blockSize, 2 };

        {   // Com entrada DC = 1 a saída é o próprio ganho: taxa e profundidade
            Tremolo fx;
            fx.setRate (5.0f); fx.setDepth (0.7f); fx.setSync (false);
            fx.prepare (spec);
            auto g = render ([&] (auto& c) { fx.process (c); }, dcOnes (96000));
            const float lo = *std::min_element (g.begin(), g.end()), hi = *std::max_element (g.begin(), g.end());
            const float f = crossingFrequency (g, 0.65f);
            check (std::abs (f - 5.0f) < 0.05f, "modula a 5 Hz (medido " + juce::String (f, 3) + " Hz)");
            check (std::abs (lo - 0.3f) < 0.02f && std::abs (hi - 1.0f) < 0.01f, "profundidade 0,7: ganho de " + juce::String (lo, 3) + " a " + juce::String (hi, 3));
            check (fx.getLatencySamples() == 0, "latência 0"_u);
        }
        {   // Triangular
            Tremolo fx;
            fx.setRate (2.0f); fx.setDepth (1.0f); fx.setWave (Tremolo::Wave::triangle);
            fx.prepare (spec);
            auto g = render ([&] (auto& c) { fx.process (c); }, dcOnes (96000));
            check (std::abs (crossingFrequency (g, 0.5f) - 2.0f) < 0.03f && *std::min_element (g.begin(), g.end()) < 0.05f, "onda triangular: 2 Hz, profundidade total");
        }
        {   // Sync com o bpm
            struct Case { double bpm; Tremolo::Division div; float hz; const char* name; };
            for (auto c : { Case { 120.0, Tremolo::Division::quarter, 2.0f, "120 bpm, 1/4" },
                            Case { 90.0, Tremolo::Division::quarter, 1.5f, "90 bpm, 1/4" },
                            Case { 120.0, Tremolo::Division::eighth, 4.0f, "120 bpm, 1/8" },
                            Case { 120.0, Tremolo::Division::tripletEighth, 6.0f, "120 bpm, 1/8T" },
                            Case { 100.0, Tremolo::Division::dottedEighth, 100.0f / 60.0f / 0.75f, "100 bpm, 1/8 pontuada" },
                            Case { 140.0, Tremolo::Division::sixteenth, 9.3333f, "140 bpm, 1/16" },
                            Case { 60.0, Tremolo::Division::whole, 0.25f, "60 bpm, 1/1" } })
            {
                Tremolo fx;
                fx.setRate (13.0f); fx.setDepth (1.0f); fx.setSync (true); fx.setDivision (c.div);
                fx.prepare (spec);
                const int n = (int) (sr * juce::jmax (4.0f / c.hz, 4.0f));
                auto g = render ([&] (auto& ctx) { fx.process (ctx, c.bpm); }, dcOnes (n));
                const float f = crossingFrequency (g, 0.5f, (size_t) (0.5 * sr));
                check (std::abs (f / c.hz - 1.0f) < 0.01f, juce::String ("sync ") + c.name + ": " + juce::String (f, 3) + " Hz (esperado " + juce::String (c.hz, 3) + ", a taxa manual de 13 Hz é ignorada)"_u);
            }
        }
        {   // O bpm muda no meio: a taxa acompanha (120 -> 60 bpm, 1/4: 2 Hz -> 1 Hz)
            Tremolo fx;
            fx.setDepth (1.0f); fx.setSync (true); fx.setDivision (Tremolo::Division::quarter);
            fx.prepare (spec);
            double bpm = 120.0;
            auto g = render ([&] (auto& c) { fx.process (c, bpm); }, dcOnes (48000 * 12), nullptr, [&] (int b) { if (b == 2250) bpm = 60.0; });
            const float f1 = crossingFrequency (Signal (g.begin(), g.begin() + 48000 * 5), 0.5f);
            const float f2 = crossingFrequency (Signal (g.begin() + 48000 * 7, g.end()), 0.5f);
            check (std::abs (f1 - 2.0f) < 0.03f && std::abs (f2 - 1.0f) < 0.02f, "bpm 120 -> 60: " + juce::String (f1, 3) + " Hz -> " + juce::String (f2, 3) + " Hz");
        }
        {   // Seno de 1 kHz: o envelope acompanha o ganho; nunca passa da entrada
            Tremolo fx;
            fx.setRate (4.0f); fx.setDepth (1.0f);
            fx.prepare (spec);
            auto in = sine (96000, 1000.0f, 1.0f);
            auto y = render ([&] (auto& c) { fx.process (c); }, in);
            float peak = 0.0f, minEnv = 1.0f;
            for (int w = 0; w + 48 <= (int) y.size(); w += 48)   // janelas de 1 ms = 1 ciclo de 1 kHz
            {
                float p = 0.0f;
                for (int i = w; i < w + 48; ++i) p = juce::jmax (p, std::abs (y[(size_t) i]));
                peak = juce::jmax (peak, p); minEnv = juce::jmin (minEnv, p);
            }
            check (peak <= 1.0001f && peak > 0.95f && minEnv < 0.05f, "seno 0 dBFS: envelope entre " + juce::String (minEnv, 3) + " e " + juce::String (peak, 3));
        }
        {   // Impulso: ganho no instante do impulso (início do ciclo = 1; meio do ciclo = 1 - depth)
            Tremolo fx;
            fx.setRate (1.0f); fx.setDepth (0.6f);
            fx.prepare (spec);
            auto y = render ([&] (auto& c) { fx.process (c); }, impulseAt (96000, 0));
            auto z = [&]
            {
                Tremolo f2;
                f2.setRate (1.0f); f2.setDepth (0.6f);
                f2.prepare (spec);
                return render ([&] (auto& c) { f2.process (c); }, impulseAt (96000, 24000));
            }();
            check (std::abs (y[0] - 1.0f) < 0.01f, "impulso no início do ciclo: ganho 1"_u);
            check (std::abs (z[24000] - 0.4f) < 0.02f, "impulso a meio ciclo: ganho 0,4 (medido " + juce::String (z[24000], 3) + ")");
        }
        {   // bpm inválido e extremos com 0 dBFS
            Tremolo fx;
            fx.setSync (true); fx.setDepth (1.0f);
            fx.prepare (spec);
            juce::Random rnd (9);
            const double bad[] = { 0.0, -50.0, 1.0e9, std::nan (""), INFINITY, 120.0 };
            auto y = render ([&] (auto& c) { fx.process (c, bad[rnd.nextInt (6)]); }, squareFullScale (96000));
            check (finiteAndBounded (y, 1.0001f), "bpm inválido (0, negativo, NaN, Inf, enorme) + 0 dBFS: finito e <= 0 dBFS"_u);
            Tremolo fx2;
            fx2.prepare (spec);
            auto y2 = render ([&] (auto& c) { fx2.process (c); }, noise (96000, 1.0f), nullptr, [&] (int)
            {
                fx2.setRate (rnd.nextBool() ? 99.0f : -3.0f); fx2.setDepth (rnd.nextBool() ? 5.0f : -5.0f);
                fx2.setWave (rnd.nextBool() ? Tremolo::Wave::sine : Tremolo::Wave::triangle); fx2.setSync (rnd.nextBool());
            });
            check (finiteAndBounded (y2, 1.0001f), "parâmetros extremos (fora da faixa) + 0 dBFS: finito e <= 0 dBFS"_u);
        }
        {   // Sem estalo: o ganho (entrada DC) não dá degraus ao mexer
            Tremolo fx;
            fx.setRate (4.0f); fx.setDepth (0.3f);
            fx.prepare (spec);
            double bpm = 120.0;
            auto g = render ([&] (auto& c) { fx.process (c, bpm); }, dcOnes (96000), nullptr, [&] (int b)
            {
                if (b == 100) { fx.setRate (20.0f); fx.setDepth (1.0f); }
                if (b == 200) { fx.setRate (0.1f); fx.setDepth (0.0f); }
                if (b == 300) { fx.setWave (Tremolo::Wave::triangle); fx.setDepth (1.0f); }
                if (b == 400) { fx.setSync (true); fx.setDivision (Tremolo::Division::sixteenth); bpm = 200.0; }
                if (b == 500) { fx.setWave (Tremolo::Wave::sine); fx.setDepth (0.2f); bpm = 40.0; }
            });
            const float m = maxStep (g, 1, g.size());
            check (m < 0.02f, "mexer em taxa/profundidade/onda/sync/bpm: passo máx do ganho "_u + juce::String (m, 4) + " < 0,02");
        }
        {
            Tremolo fx;
            fx.prepare (spec);
            reportCpu ("tremolo seno", cpuMicrosPerBlock ([&] (auto& c) { fx.process (c); }));
            Tremolo sync;
            sync.setSync (true); sync.setWave (Tremolo::Wave::triangle);
            sync.prepare (spec);
            reportCpu ("tremolo triangular com sync", cpuMicrosPerBlock ([&] (auto& c) { sync.process (c, 123.0); }));
        }
    }

    // ------------------------------------------------------------------------------------
    template <class Setup>
    Signal wahPedalImpulse (Setup setup)
    {
        Wah fx;
        setup (fx);
        fx.prepare ({ sr, (juce::uint32) blockSize, 2 });
        auto y = render ([&] (auto& c) { fx.process (c); }, impulseAt (48000 + 8192, 48000));
        return Signal (y.begin() + 48000, y.end());
    }

    void testWah()
    {
        std::cout << "Wah" << std::endl;
        const juce::dsp::ProcessSpec spec { sr, (juce::uint32) blockSize, 2 };
        constexpr int order = 13;

        {   // Pedal: o pico de ressonância acompanha a posição
            float last = 0.0f;
            bool monotonic = true, accurate = true;
            juce::String detail;
            for (float pos : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
            {
                auto mag = magnitude (wahPedalImpulse ([&] (Wah& w) { w.setMode (Wah::Mode::pedal); w.setPedalPosition (pos); w.setResonance (5.0f); }), order);
                const float f = peakHz (mag, order, 200.0f, 4000.0f), expected = Wah::positionToHz (pos);
                const float peakGain = *std::max_element (mag.begin(), mag.end());
                monotonic = monotonic && f > last;
                accurate = accurate && std::abs (f / expected - 1.0f) < 0.05f && std::abs (peakGain - 2.0f) < 0.2f;
                detail << " " << juce::String (pos, 2) << "->" << juce::String (f, 0) << "Hz/" << juce::String (peakGain, 2);
                last = f;
            }
            check (monotonic && accurate, "pedal 0..1: pico em 400..2200 Hz, ganho de pico ~2 (+6 dB):" + detail);
        }
        {   // A ressonância (Q) estreita o pico
            auto bw = [&] (float q)
            {
                auto mag = magnitude (wahPedalImpulse ([&] (Wah& w) { w.setPedalPosition (0.5f); w.setResonance (q); }), order);
                const float pk = *std::max_element (mag.begin(), mag.end());
                int n = 0;
                for (auto m : mag) n += m > pk * 0.707f;
                return n;
            };
            check (bw (10.0f) < bw (2.0f) / 2, "Q maior: pico mais estreito");
        }
        {   // Automático: o envelope abre o filtro; sem sinal ele volta para o calcanhar
            auto peakAfter = [&] (int silence, float level, float sens)
            {
                Wah fx;
                fx.setMode (Wah::Mode::automatic); fx.setSensitivity (sens); fx.setDecay (150.0f); fx.setResonance (5.0f);
                fx.prepare (spec);
                const int burst = 24000;
                Signal in = noise (burst, level);
                in.resize ((size_t) burst + (size_t) silence + 2048, 0.0f);
                in[(size_t) burst + (size_t) silence] = 1.0e-3f;   // impulso minúsculo: não mexe no envelope
                auto y = render ([&] (auto& c) { fx.process (c); }, in);
                Signal h (y.begin() + burst + silence, y.end());
                for (auto& s : h) s *= 1.0e3f;
                return peakHz (magnitude (h, order), order, 200.0f, 4000.0f);
            };
            const float loud = peakAfter (480, 0.5f, 0.5f), rested = peakAfter (96000, 0.5f, 0.5f);
            check (loud > 1500.0f, "auto: logo após nota forte o pico está aberto ("_u + juce::String (loud, 0) + " Hz)");
            check (std::abs (rested / Wah::minHz - 1.0f) < 0.08f, "auto: sem sinal volta para o calcanhar (" + juce::String (rested, 0) + " Hz)");
            const float low = peakAfter (480, 0.03f, 0.0f), lowSens = peakAfter (480, 0.03f, 1.0f);
            check (lowSens > 1.15f * low, "auto: sensibilidade maior abre mais com o mesmo nível ("_u + juce::String (low, 0) + " -> " + juce::String (lowSens, 0) + " Hz)");
        }
        {   // Seno e impulso, nos dois modos
            for (auto mode : { Wah::Mode::pedal, Wah::Mode::automatic })
            {
                Wah fx;
                fx.setMode (mode);
                fx.prepare (spec);
                auto y = render ([&] (auto& c) { fx.process (c); }, sine (48000, 800.0f, 0.5f));
                check (finiteAndBounded (y, 3.0f) && rms (y) > 0.05f, juce::String (mode == Wah::Mode::pedal ? "pedal" : "automático"_u) + ": seno 800 Hz finito e com sinal");
            }
            Wah fx;
            check (fx.getLatencySamples() == 0, "latência 0"_u);
        }
        {
            for (auto in : { squareFullScale (96000), noise (96000, 1.0f) })
            {
                Wah fx;
                fx.prepare (spec);
                juce::Random rnd (11);
                auto y = render ([&] (auto& c) { fx.process (c); }, in, nullptr, [&] (int)
                {
                    fx.setMode (rnd.nextBool() ? Wah::Mode::pedal : Wah::Mode::automatic);
                    fx.setPedalPosition (rnd.nextBool() ? 5.0f : -5.0f); fx.setSensitivity (rnd.nextBool() ? 9.0f : -9.0f);
                    fx.setDecay (rnd.nextBool() ? 0.0f : 1.0e6f); fx.setResonance (rnd.nextBool() ? 0.0f : 1000.0f);
                });
                check (finiteAndBounded (y), "0 dBFS + parâmetros extremos (inclusive fora da faixa): sem NaN/Inf"_u);
            }
        }
        {   // Sem estalo: seno de 400 Hz na ressonância do calcanhar, pedal varrido de uma vez
            Wah fx;
            fx.setPedalPosition (0.0f); fx.setResonance (12.0f);
            fx.prepare (spec);
            clickTest ("wah", [&] (auto& c) { fx.process (c); }, sine (96000, 400.0f, 0.3f), {
                { 150, [&] { fx.setPedalPosition (1.0f); }, 0.045f, "pedal 0 -> 1" },
                { 300, [&] { fx.setPedalPosition (0.0f); }, 0.045f, "pedal 1 -> 0" },
                { 450, [&] { fx.setMode (Wah::Mode::automatic); fx.setSensitivity (1.0f); }, 0.045f, "pedal -> automático"_u },
                { 600, [&] { fx.setMode (Wah::Mode::pedal); fx.setPedalPosition (0.2f); fx.setResonance (1.0f); }, 0.045f, "automático -> pedal, Q 12 -> 1"_u } }, 0.04f);
        }
        {
            Wah fx;
            fx.setMode (Wah::Mode::pedal);
            fx.prepare (spec);
            reportCpu ("wah pedal", cpuMicrosPerBlock ([&] (auto& c) { fx.process (c); }));
            Wah autoWah;
            autoWah.setMode (Wah::Mode::automatic);
            autoWah.prepare (spec);
            reportCpu ("wah automático"_u, cpuMicrosPerBlock ([&] (auto& c) { autoWah.process (c); }));
        }
    }

    // ------------------------------------------------------------------------------------
    // O delay simples de antes do TBX-407, como referência: com os padrões dos parâmetros novos a saída
    // do Delay tem de ser idêntica, bit a bit (presets e sessões antigos soam igual). A lei do Mix é a nova
    // (0-50% efeito sobe em curva, 50-100% o original desce), escrita aqui de novo, sem usar MixLaw.h.
    class LegacyDelay
    {
    public:
        void prepare (const juce::dsp::ProcessSpec& spec)
        {
            sampleRate = spec.sampleRate;
            line.setMaximumDelayInSamples ((int) (2.0f * sampleRate) + 1);
            line.prepare (spec);
            delaySamples.reset (sampleRate, 0.05);
            feedbackSmoothed.reset (sampleRate, 0.02);
            mixSmoothed.reset (sampleRate, 0.02);
            line.reset();
        }

        void setParameters (float timeMs, float feedback, float mix)
        {
            const auto maxSamples = (float) (2.0f * sampleRate) - 1.0f;
            delaySamples.setTargetValue (juce::jlimit (1.0f, maxSamples, timeMs * 0.001f * (float) sampleRate));
            feedbackSmoothed.setTargetValue (juce::jlimit (0.0f, 0.95f, feedback));
            mixSmoothed.setTargetValue (juce::jlimit (0.0f, 1.0f, mix));
        }

        void process (const juce::dsp::AudioBlock<float>& buffer)
        {
            const int numChannels = (int) buffer.getNumChannels(), numSamples = (int) buffer.getNumSamples();
            if (! mixSmoothed.isSmoothing() && mixSmoothed.getTargetValue() <= 0.0f)
            {
                for (int i = 0; i < numSamples; ++i)   // com a correção da revisão (o pop anda a leitura)
                {
                    const float d = delaySamples.getNextValue();
                    for (int ch = 0; ch < numChannels; ++ch)
                    {
                        line.popSample (ch, d);
                        line.pushSample (ch, buffer.getSample (ch, i));
                    }
                }
                return;
            }
            for (int i = 0; i < numSamples; ++i)
            {
                const float d = delaySamples.getNextValue(), fb = feedbackSmoothed.getNextValue(), mix = mixSmoothed.getNextValue();
                const float wetGain = mix < 0.5f ? (2.0f * mix) * (2.0f * mix) : 1.0f;
                const float dryGain = mix <= 0.5f ? 1.0f : (2.0f * (1.0f - mix)) * (2.0f * (1.0f - mix));
                for (int ch = 0; ch < numChannels; ++ch)
                {
                    const float dry = buffer.getSample (ch, i);
                    const float wet = line.popSample (ch, d);
                    line.pushSample (ch, dry + wet * fb);
                    buffer.setSample (ch, i, dry * dryGain + wet * wetGain);
                }
            }
        }

    private:
        juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> line { 1 };
        juce::SmoothedValue<float> delaySamples, feedbackSmoothed, mixSmoothed;
        double sampleRate = 48000.0;
    };

    /** Impulso em `at` (depois de o suavizador do tempo chegar no alvo); devolve L. */
    Signal delayImpulse (Delay& fx, int at, int total)
    {
        return render ([&] (auto& c) { fx.process (c.getOutputBlock()); }, impulseAt (total, at));
    }

    /** Posição do maior pico em [centre - 3, centre + 3]; a amplitude vai em `amp`. */
    int peakNear (const Signal& v, int centre, float* amp = nullptr)
    {
        const int p = argMax (v, juce::jmax (0, centre - 3), juce::jmin ((int) v.size(), centre + 4));
        if (amp != nullptr) *amp = v[(size_t) p];
        return p;
    }

    void testDelay()
    {
        std::cout << "Delay" << std::endl;
        const juce::dsp::ProcessSpec spec { sr, (juce::uint32) blockSize, 2 };
        const int at = (int) (0.2 * sr);   // o tempo leva 50 ms para chegar no alvo
        auto samplesOf = [&] (double ms) { return (int) std::lround (ms * 0.001 * sr); };

        {   // Padrões neutros = delay de antes, bit a bit
            const Signal in = noise ((int) (2 * sr), 0.5f);
            Delay fx; fx.prepare (spec); fx.setParameters (250.0f, 0.4f, 0.3f);
            LegacyDelay old; old.prepare (spec); old.setParameters (250.0f, 0.4f, 0.3f);
            const auto y = render ([&] (auto& c) { fx.process (c.getOutputBlock()); }, in);
            const auto ref = render ([&] (auto& c) { old.process (c.getOutputBlock()); }, in);
            check (y == ref, "padrões neutros: saída idêntica (bit a bit) ao delay de antes do TBX-407 (com a lei de mix nova)"_u);

            Delay fx2; fx2.prepare (spec);   // e com o mix a zero e depois ligando
            LegacyDelay old2; old2.prepare (spec);
            auto y2 = render ([&] (auto& c) { fx2.process (c.getOutputBlock()); }, in, nullptr, [&] (int b) { fx2.setParameters (380.0f, 0.5f, b < 300 ? 0.0f : 0.5f); });
            auto ref2 = render ([&] (auto& c) { old2.process (c.getOutputBlock()); }, in, nullptr, [&] (int b) { old2.setParameters (380.0f, 0.5f, b < 300 ? 0.0f : 0.5f); });
            check (y2 == ref2, "padrões neutros: idêntico também ligando o mix no meio"_u);
        }
        {   // Revisão: depois de um tempo com mix 0 (o padrão), o eco continua no tempo certo
            for (const int silentBlocks : { 1, 100, 301 })
            {
                Delay fx; fx.prepare (spec); fx.setParameters (100.0f, 0.5f, 0.0f);
                juce::AudioBuffer<float> buf (2, blockSize);
                for (int b = 0; b < silentBlocks; ++b)
                {
                    buf.clear();
                    juce::dsp::AudioBlock<float> block (buf);
                    fx.process (block);
                }
                fx.setParameters (100.0f, 0.5f, 1.0f);
                const auto y = delayImpulse (fx, at, at + (int) (0.3 * sr));
                const int T = samplesOf (100.0), p = peakNear (y, at + T);
                check (p - at == T, "eco em 100 ms depois de " + juce::String (silentBlocks) + " blocos com mix 0 ("
                                    + juce::String (argMax (y, at + 1, (int) y.size()) - at) + " amostras)");
            }
        }
        {   // Impulso: repetições nos ms certos, amplitude = feedback^(n-1)
            Delay fx; fx.prepare (spec); fx.setParameters (100.0f, 0.5f, 1.0f);
            const auto y = delayImpulse (fx, at, at + (int) (0.7 * sr));
            const int T = samplesOf (100.0);
            float a1 = 0, a2 = 0, a3 = 0;
            const int p1 = peakNear (y, at + T, &a1), p2 = peakNear (y, at + 2 * T, &a2), p3 = peakNear (y, at + 3 * T, &a3);
            check (p1 - at == T && p2 - at == 2 * T && p3 - at == 3 * T, "impulso: repetições em 100, 200 e 300 ms ("_u + juce::String (p1 - at) + ", " + juce::String (p2 - at) + ", " + juce::String (p3 - at) + " amostras)");
            check (std::abs (a1 - 1.0f) < 0.01f && std::abs (a2 - 0.5f) < 0.01f && std::abs (a3 - 0.25f) < 0.01f, "impulso: amplitudes 1, 0,5, 0,25 (" + juce::String (a1, 3) + ", " + juce::String (a2, 3) + ", " + juce::String (a3, 3) + ")");
        }
        {   // Figura rítmica: o Time é a batida e a figura vale sempre (sem Sync): eco = Time x fator
            struct Case { Delay::Division div; double beatMs, expectedMs; juce::String name; };
            const Case cases[] = { { Delay::Division::quarter, 480.0, 480.0, "1/4 (1x)" },
                                   { Delay::Division::dottedEighth, 500.0, 375.0, "1/8 pontuada (0,75x)"_u },
                                   { Delay::Division::eighth, 480.0, 240.0, "1/8 (0,5x)" },
                                   { Delay::Division::tripletEighth, 500.0, 500.0 / 3.0, "1/8T (1/3x)" },
                                   { Delay::Division::sixteenth, 400.0, 100.0, "1/16 (0,25x)" },
                                   { Delay::Division::half, 480.0, 960.0, "1/2 (2x)" },
                                   { Delay::Division::whole, 480.0, 1920.0, "1/1 (4x)" },
                                   { Delay::Division::whole, 1000.0, 4000.0, "1/1 com Time 1000 ms = 4 s, sem cortar"_u },
                                   { Delay::Division::whole, 1500.0, 6000.0, "1/1 com Time no máximo, 1500 ms = 6 s"_u },
                                   { Delay::Division::half, 1500.0, 3000.0, "1/2 com Time no máximo = 3 s"_u } };
            bool ok = true;
            juce::String detail;
            for (auto& c : cases)
            {
                Delay fx; fx.prepare (spec); fx.setParameters ((float) c.beatMs, 0.0f, 1.0f); fx.setDivision (c.div);
                const auto y = delayImpulse (fx, at, at + (int) (juce::jmax (2.1, 0.001 * c.expectedMs + 0.1) * sr));
                const int expected = samplesOf (c.expectedMs);
                const int p = argMax (y, at + 100, (int) y.size()) - at;
                ok = ok && std::abs (p - expected) <= 1;
                detail << " " << c.name << ": " << p << "/" << expected << ";";
            }
            check (ok, "figura: eco = Time x fator da divisão, sem Sync (medido/esperado em amostras):"_u + detail);

            Delay def; def.prepare (spec); def.setParameters (380.0f, 0.0f, 1.0f);   // padrão = 1/4: o eco é o Time, como antes da figura valer sempre
            const auto yd = delayImpulse (def, at, at + (int) (0.6 * sr));
            check (std::abs (argMax (yd, at + 100, (int) yd.size()) - at - samplesOf (380.0)) <= 1, "figura padrão 1/4: eco no Time (380 ms), como antes"_u);

            check (std::abs (Delay::echoTimeMs (500.0f, Delay::Division::dottedEighth) - 375.0f) < 1.0e-3f && Delay::echoTimeMs (1500.0f, Delay::Division::whole) == 6000.0f
                       && Delay::echoTimeMs (std::numeric_limits<float>::infinity(), Delay::Division::whole) <= Delay::maxEchoMs && Delay::echoTimeMs (-5.0f, Delay::Division::whole) == 0.0f
                       && Delay::echoTimeMs (std::numeric_limits<float>::quiet_NaN(), Delay::Division::quarter) == 0.0f,
                   "echoTimeMs (usado no painel): 500 ms em 1/8 pontuada = 375; limita e não trava com valor absurdo nem NaN"_u);
        }
        {   // com Sync (TBX-506): a batida é o BPM, no tempo exato, e a troca é um crossfade que não desliza a afinação
            bool exact = true;
            juce::String detail;
            for (const double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
                for (const auto& [bpm, div, ms] : { std::tuple { 80.0, Delay::Division::whole, 3000.0 }, { 20.0, Delay::Division::whole, 12000.0 }, { 40.0, Delay::Division::half, 3000.0 },
                                                    { 97.3, Delay::Division::dottedEighth, 462.487 }, { 120.0, Delay::Division::quarter, 500.0 }, { 240.0, Delay::Division::tripletEighth, 83.333 }, { 999.0, Delay::Division::sixteenth, 15.015 } })
                {
                    if (rate > 48000.0 && ms > 3000.0) continue;   // 12 s a 192 kHz só repete a conta
                    Delay fx; fx.prepare ({ rate, 256, 2 }); fx.setParameters (380.0f, 0.0f, 1.0f); fx.setDivision (div); fx.setTempo (bpm);
                    const int n = (int) ((0.001 * ms + 0.1) * rate) / 256 * 256 + 256;
                    juce::AudioBuffer<float> b (2, n); b.clear(); b.setSample (0, 0, 1.0f); b.setSample (1, 0, 1.0f);
                    for (int k = 0; k < n; k += 256) fx.process (juce::dsp::AudioBlock<float> (b).getSubBlock ((size_t) k, 256));
                    double sum = 0.0, moment = 0.0;
                    for (int i = 1; i < n; ++i) { sum += b.getSample (0, i); moment += i * b.getSample (0, i); }
                    const double got = 1000.0 * moment / sum / rate;
                    if (std::abs (got - ms) > 0.02) { exact = false; detail << " " << rate << "/" << bpm << ": " << got << " x " << ms; }
                }
            check (exact, "Delay com Sync: toda figura no tempo exato, 1/1 a 80 BPM = 3 s e a 20 = 12 s, em quatro taxas"_u + detail);

            // 440 Hz passando pelo delay enquanto o BPM muda: conta os cruzamentos por zero do trecho da troca
            const auto pitchDuring = [&] (bool sync)
            {
                Delay fx; fx.prepare (spec); fx.setParameters (500.0f, 0.0f, 1.0f); fx.setTempo (sync ? 120.0 : 0.0);
                const auto y = render ([&] (auto& c) { fx.process (c.getOutputBlock()); }, sine ((int) (2.0 * sr), 440.0f, 0.5f), nullptr,
                                       [&] (int b) { if (b == (int) (1.2 * sr / blockSize)) { if (sync) fx.setTempo (150.0); else fx.setParameters (400.0f, 0.0f, 1.0f); } });
                int crossings = 0;
                const int from = (int) (1.2 * sr), to = from + (int) (0.05 * sr);
                for (int i = from + 1; i < to; ++i) crossings += (y[(size_t) i - 1] < 0.0f) != (y[(size_t) i] < 0.0f) ? 1 : 0;
                return 0.5 * crossings / 0.05;
            };
            const double synced = pitchDuring (true), free = pitchDuring (false);
            check (std::abs (synced - 440.0) < 25.0 && free > 700.0, "120 -> 150 BPM tocando: com Sync 440 Hz fica em "_u + juce::String (synced, 0) + " Hz; girando o Time, o deslize de sempre (" + juce::String (free, 0) + " Hz)");
        }
        {   // Trocar a figura com o eco tocando: o eco converge para o novo tempo
            Delay fx; fx.prepare (spec); fx.setParameters (500.0f, 0.0f, 1.0f); fx.setDivision (Delay::Division::quarter);
            const int at2 = (int) (2.0 * sr);
            auto y = render ([&] (auto& c) { fx.process (c.getOutputBlock()); }, impulseAt (at2 + (int) (1.3 * sr), at2), nullptr,
                             [&] (int b) { if (b == (int) (0.5 * sr / blockSize)) fx.setDivision (Delay::Division::dottedEighth); });
            const int p = argMax (y, at2 + 100, (int) y.size()) - at2;
            check (std::abs (p - samplesOf (375.0)) <= 1, "figura trocada no meio (1/4 -> 1/8 pontuada, Time 500): eco em 375 ms ("_u + juce::String (p) + " amostras)");
        }
        {   // Lei do Mix: o original fica em 1 até 50% e desce até zero; o efeito sobe em curva até 50% e fica em 1
            struct Case { float mix, dryExpected, wetExpected; };
            const Case cases[] { { 0.0f, 1.0f, 0.0f }, { 0.1f, 1.0f, 0.04f }, { 0.25f, 1.0f, 0.25f }, { 0.5f, 1.0f, 1.0f }, { 0.75f, 0.25f, 1.0f }, { 1.0f, 0.0f, 1.0f } };
            bool ok = true;
            juce::String detail;
            for (auto& c : cases)
            {
                Delay fx; fx.prepare (spec); fx.setParameters (100.0f, 0.0f, c.mix);   // feedback 0: 1ª repetição = impulso x ganho do efeito
                const auto y = delayImpulse (fx, at, at + (int) (0.3 * sr));
                const float dryGot = y[(size_t) at], wetGot = y[(size_t) (at + samplesOf (100.0))];
                ok = ok && std::abs (dryGot - c.dryExpected) < 0.002f && std::abs (wetGot - c.wetExpected) < 0.002f;
                detail << " " << juce::String (c.mix * 100.0f, 0) << "%: original " << juce::String (dryGot, 3) << " (" << juce::String (20.0f * std::log10 (juce::jmax (dryGot, 1.0e-6f)), 1)
                       << " dB), efeito " << juce::String (wetGot, 3) << " (" << juce::String (20.0f * std::log10 (juce::jmax (wetGot, 1.0e-6f)), 1) << " dB);";
            }
            check (ok, "lei do mix (impulso, feedback 0):"_u + detail);
            Delay half; half.prepare (spec); half.setParameters (100.0f, 0.0f, 0.5f);
            const auto y = delayImpulse (half, at, at + (int) (0.3 * sr));
            check (std::abs (y[(size_t) (at + samplesOf (100.0))] - y[(size_t) at]) < 1.0e-4f, "mix 50%: a 1ª repetição tem o mesmo nível do original"_u);
        }
        {   // Mix sem estalo: varrer o mix atravessando os 50% (onde a lei muda de forma)
            const Signal in = sine ((int) (3 * sr), 100.0f, 0.2f);
            Delay fx; fx.prepare (spec); fx.setParameters (300.0f, 0.4f, 0.3f);
            clickTest ("delay", [&] (auto& c) { fx.process (c.getOutputBlock()); }, in,
                       { { 150, [&] { fx.setParameters (300.0f, 0.4f, 0.8f); }, clickSlow, "mix 30% -> 80% (cruza os 50%)"_u },
                         { 300, [&] { fx.setParameters (300.0f, 0.4f, 0.2f); }, clickSlow, "mix 80% -> 20%" },
                         { 450, [&] { fx.setParameters (300.0f, 0.4f, 1.0f); }, clickSlow, "mix 20% -> 100%" } });
        }
        {   // Filtros nas repetições: a 2ª repetição perde agudos (passa-baixas) ou graves (passa-altas)
            auto burstEcho = [&] (const Signal& burst, float lowpassHz, float highpassHz)
            {
                Delay fx; fx.prepare (spec); fx.setParameters (100.0f, 0.7f, 1.0f); fx.setFilter (lowpassHz, highpassHz);
                Signal in (at + (int) (0.5 * sr), 0.0f);
                std::copy (burst.begin(), burst.end(), in.begin() + at);
                auto y = render ([&] (auto& c) { fx.process (c.getOutputBlock()); }, in);
                const int T = samplesOf (100.0);
                return Signal (y.begin() + at + 2 * T, y.begin() + at + 2 * T + (int) burst.size());   // só a 2ª repetição
            };
            auto hfRatio = [] (const Signal& v)   // energia da 1ª diferença / energia: ~2 para ruído branco, ~0 para graves
            {
                Signal d (v.size() - 1);
                for (size_t i = 1; i < v.size(); ++i) d[i - 1] = v[i] - v[i - 1];
                return rms (d) / rms (v);
            };
            const auto burst = noise (2400, 0.5f), low = sine (2400, 100.0f, 0.5f);
            const float hfOff = hfRatio (burstEcho (burst, 20000.0f, 20.0f)), hfOn = hfRatio (burstEcho (burst, 1000.0f, 20.0f));
            check (hfOff > 1.2f && hfOn < 0.45f * hfOff, "passa-baixas 1 kHz: agudos da repetição caem ("_u + juce::String (hfOff, 2) + " -> " + juce::String (hfOn, 2) + ")");
            const float lowOff = rms (burstEcho (low, 20000.0f, 20.0f)), lowOn = rms (burstEcho (low, 20000.0f, 1000.0f));
            check (lowOff > 0.2f && lowOn < 0.2f * lowOff, "passa-altas 1 kHz: um seno de 100 Hz cai na repetição ("_u + juce::String (lowOff, 3) + " -> " + juce::String (lowOn, 3) + ")");
        }
        {   // Modulação: o atraso das repetições varia (wow/flutter); profundidade 0 = fixo
            auto offsets = [&] (float depth)
            {
                Delay fx; fx.prepare (spec); fx.setParameters (100.0f, 0.0f, 1.0f); fx.setModulation (0.5f, depth);
                const int period = samplesOf (150.0), T = samplesOf (100.0), count = 40;
                Signal in ((size_t) (at + count * period), 0.0f);
                for (int k = 0; k < count; ++k) in[(size_t) (at + k * period)] = 1.0f;
                const auto y = render ([&] (auto& c) { fx.process (c.getOutputBlock()); }, in);
                int lo = 1 << 30, hi = -(1 << 30);
                for (int k = 0; k < count - 1; ++k)
                {
                    const int p = argMax (y, at + k * period + T - 200, at + k * period + T + 200) - (at + k * period);
                    lo = juce::jmin (lo, p); hi = juce::jmax (hi, p);
                }
                return hi - lo;
            };
            const int off = offsets (0.0f), on = offsets (1.0f);
            const int expectedSwing = (int) (2.0 * Delay::maxModDepthMs * 0.001 * sr);
            check (off == 0 && std::abs (on - expectedSwing) < expectedSwing / 5, "modulação: atraso fixo com profundidade 0 e oscilando "_u + juce::String (on) + " amostras com 1 (esperado ~" + juce::String (expectedSwing) + ")");
        }
        {   // Extremos a 0 dBFS: parâmetros e bpm fora da faixa, sem NaN/Inf
            const Signal in = noise ((int) (4 * sr), 1.0f);
            juce::Random rnd (99);
            Delay fx; fx.prepare (spec);
            Signal r;
            auto pick = [&] (float a, float b) { return rnd.nextBool() ? a : b; };
            auto y = render ([&] (auto& c) { fx.process (c.getOutputBlock()); }, in, &r, [&] (int)
            {
                fx.setParameters (pick (-5.0f, 1.0e6f), pick (0.0f, 9.0f), rnd.nextFloat() * 2.0f);
                fx.setDivision ((Delay::Division) rnd.nextInt (7));
                fx.setFilter (pick (-10.0f, 1.0e6f), pick (-10.0f, 1.0e6f)); fx.setModulation (pick (-5.0f, 100.0f), pick (-1.0f, 50.0f));
            });
            check (finiteAndBounded (y, 100.0f) && finiteAndBounded (r, 100.0f), "0 dBFS + parâmetros extremos: sem NaN/Inf"_u);

            Delay worst; worst.prepare (spec); worst.setParameters (300.0f, 0.95f, 1.0f); worst.setDivision (Delay::Division::dottedEighth);
            worst.setFilter (500.0f, 1000.0f); worst.setModulation (10.0f, 1.0f);
            auto y2 = render ([&] (auto& c) { worst.process (c.getOutputBlock()); }, in);
            check (finiteAndBounded (y2, 50.0f), "feedback no máximo + figura + filtros + modulação: limitado"_u);
        }
        {   // Sem estalo ao mexer nos parâmetros (seno de 100 Hz: passo natural ~0,0026)
            const Signal in = sine ((int) (5 * sr), 100.0f, 0.2f);
            // O passo cresce com o nível do wet (mix 0,35: wet 0,49; do mix 0,5 em diante, 1): os limites escalam por wet(mix) / wet(0,35).
            for (const float startMix : { 0.35f, 0.5f, 1.0f })
            {
                const float scale = (startMix < 0.5f ? 4.0f * startMix * startMix : 1.0f) / 0.49f;   // lei do mix escrita aqui, sem MixLaw.h
                Delay fx; fx.prepare (spec); fx.setParameters (300.0f, 0.4f, startMix);
                const auto mx = juce::String (startMix, 2);
                clickTest ("delay (mix " + mx + ")", [&] (auto& c) { fx.process (c.getOutputBlock()); }, in,
                           { { 150, [&] { fx.setParameters (330.0f, 0.4f, startMix); }, clickSlow, "tempo 300 -> 330 ms" },
                             { 300, [&] { fx.setDivision (Delay::Division::eighth); }, clickSlow, "figura 1/4 -> 1/8" },
                             { 450, [&] { fx.setDivision (Delay::Division::dottedEighth); }, clickSlow, "figura 1/8 -> 1/8 pontuada"_u },
                             { 600, [&] { fx.setDivision (Delay::Division::quarter); }, clickSlow, "figura 1/8 pontuada -> 1/4"_u },
                             { 750, [&] { fx.setParameters (500.0f, 0.4f, startMix); fx.setDivision (Delay::Division::tripletEighth); }, clickSlow, "Time 330 -> 500 ms com 1/8T"_u },
                             { 900, [&] { fx.setFilter (1500.0f, 20.0f); }, clickSlow, "passa-baixas 20 kHz -> 1,5 kHz" },
                             { 1050, [&] { fx.setFilter (1500.0f, 400.0f); }, clickSlow, "passa-altas 20 -> 400 Hz" },
                             { 1200, [&] { fx.setFilter (20000.0f, 20.0f); }, clickSlow, "filtros voltam ao neutro" },
                             { 1350, [&] { fx.setModulation (1.5f, 1.0f); }, clickSlow, "liga a modulação"_u },
                             { 1500, [&] { fx.setModulation (6.0f, 0.2f); }, clickSlow, "taxa e profundidade da modulação"_u } }, clickSlow, scale);
            }
        }
        {   // Tap tempo
            TapTempo t;
            check (t.tap (0.0, 10.0f, 1500.0f) == 0.0f, "tap: o primeiro toque ainda não dá tempo"_u);
            check (t.tap (500.0, 10.0f, 1500.0f) == 500.0f && t.tap (1000.0, 10.0f, 1500.0f) == 500.0f, "tap: toques a cada 500 ms = 500 ms");
            check (std::abs (t.tap (1520.0, 10.0f, 1500.0f) - (500.0f + 500.0f + 520.0f) / 3.0f) < 0.01f, "tap: média dos intervalos (500, 500, 520)"_u);
            // só os 4 últimos intervalos contam
            TapTempo w;
            float last = 0.0f;
            for (double ms : { 0.0, 1000.0, 1500.0, 2000.0, 2500.0, 3000.0 }) last = w.tap (ms, 10.0f, 1500.0f);
            check (last == 500.0f, "tap: só os 4 últimos intervalos contam (o 1º, de 1000 ms, saiu da média)"_u);
            check (w.tap (6000.0, 10.0f, 1500.0f) == 0.0f && w.tap (6400.0, 10.0f, 1500.0f) == 400.0f, "tap: depois de mais de 2 s parados recomeça a contagem"_u);
            TapTempo c;
            c.tap (0.0, 10.0f, 1500.0f);
            check (c.tap (1900.0, 10.0f, 1500.0f) == 1500.0f && c.tap (1905.0, 10.0f, 1500.0f) > 10.0f - 0.01f, "tap: limitado à faixa do parâmetro (10 a 1500 ms)"_u);
            TapTempo r;
            r.tap (100.0, 10.0f, 1500.0f);
            check (r.tap (100.0, 10.0f, 1500.0f) == 0.0f, "tap: relógio parado (mesmo instante) não gera tempo"_u);
        }
        {   // CPU (bloco de 128 amostras estéreo a 48 kHz)
            Delay plain; plain.prepare (spec); plain.setParameters (380.0f, 0.4f, 0.5f);
            reportCpu ("delay simples (padrões)"_u, cpuMicrosPerBlock ([&] (auto& c) { plain.process (c.getOutputBlock()); }));
            Delay full; full.prepare (spec); full.setParameters (380.0f, 0.5f, 0.5f);
            full.setDivision (Delay::Division::dottedEighth); full.setFilter (3000.0f, 150.0f); full.setModulation (1.0f, 0.6f);
            reportCpu ("delay completo (figura, filtros, modulação)"_u, cpuMicrosPerBlock ([&] (auto& c) { full.process (c.getOutputBlock()); }));
        }
    }

    // ------------------------------------------------------------------------------------
    // Rotary (TBX-414)
    std::vector<double> risingCrossings (const Signal& v, size_t from)
    {
        std::vector<double> t;
        for (size_t i = std::max<size_t> (from, 1); i < v.size(); ++i)
            if (v[i - 1] < 0.0f && v[i] >= 0.0f)
                t.push_back ((double) (i - 1) + (double) (-v[i - 1]) / (double) (v[i] - v[i - 1]));
        return t;
    }

    /** RMS de janelas consecutivas de `win` amostras, a partir de `from`. */
    Signal rmsEnvelope (const Signal& x, int win, size_t from)
    {
        Signal env;
        for (size_t i = from; i + (size_t) win <= x.size(); i += (size_t) win)
            env.push_back (rms (Signal (x.begin() + (long) i, x.begin() + (long) i + win)));
        return env;
    }

    /** Frequência (Hz) de um envelope periódico, pelas passagens ascendentes pela média; `envRate` = janelas por segundo. */
    float envelopeHz (const Signal& env, double envRate)
    {
        double mean = 0.0;
        for (auto e : env) mean += e;
        mean /= (double) env.size();
        std::vector<double> t;
        for (size_t i = 1; i < env.size(); ++i)
            if (env[i - 1] < mean && env[i] >= mean)
                t.push_back ((double) (i - 1) + (mean - env[i - 1]) / (double) (env[i] - env[i - 1]));
        return t.size() < 3 ? 0.0f : (float) ((double) (t.size() - 1) / (t.back() - t.front()) * envRate);
    }

    float rangeDb (const Signal& env)
    {
        return 20.0f * std::log10 (*std::max_element (env.begin(), env.end()) / std::max (1.0e-9f, *std::min_element (env.begin(), env.end())));
    }

    void prepareRotary (Rotary& fx, Rotary::Speed speed, float balance, float mix = 1.0f)
    {
        fx.setSpeed (speed);
        fx.setBalance (balance);
        fx.setMix (mix);
        fx.prepare ({ sr, (juce::uint32) blockSize, 2 });
    }

    /** Maior desvio de frequência relativo (Doppler) e variação pico a pico do atraso (amostras) de um seno que passa só por um rotor. */
    struct DopplerMeasure { float peakDeviation, delayPeakToPeak; };

    DopplerMeasure measureDoppler (float toneHz, float balance, double seconds)
    {
        Rotary fx;
        prepareRotary (fx, Rotary::Speed::fast, balance);
        const auto y = render ([&] (auto& c) { fx.process (c); }, sine ((int) (seconds * sr), toneHz, 0.3f));
        const auto t = risingCrossings (y, (size_t) (0.5 * sr));
        const double period = sr / (double) toneHz;
        double fMin = 1.0e9, fMax = 0.0, fSum = 0.0, dMin = 1.0e9, dMax = -1.0e9;
        for (size_t k = 1; k < t.size(); ++k)
        {
            const double f = sr / (t[k] - t[k - 1]);
            fMin = std::min (fMin, f); fMax = std::max (fMax, f); fSum += f;
            const double d = t[k] - t[0] - (double) k * period;
            dMin = std::min (dMin, d); dMax = std::max (dMax, d);
        }
        const double mean = fSum / (double) (t.size() - 1);
        return { (float) ((fMax - fMin) / 2.0 / mean), (float) (dMax - dMin) };
    }

    /** Desvio máximo de frequência previsto pela geometria: max |d(distância)/dt| / c, com a distância de um microfone à saída do rotor. */
    float expectedDeviation (float radius, float rotorHz)
    {
        float worst = 0.0f;
        for (int i = 0; i < 3600; ++i)
        {
            const float th = 2.0f * pi * (float) i / 3600.0f;
            const float d = Rotary::micDistance, dist = std::sqrt (d * d + radius * radius - 2.0f * d * radius * std::cos (th));
            worst = std::max (worst, d * radius * std::abs (std::sin (th)) / dist);
        }
        return worst * 2.0f * pi * rotorHz / Rotary::speedOfSound;
    }

    /** Constante de tempo medida (s): tempo para o rotor andar 63,2% do caminho entre a velocidade inicial e o alvo. */
    float measureTimeConstant (bool horn, bool accelerate, float* t90 = nullptr)
    {
        Rotary fx;
        prepareRotary (fx, accelerate ? Rotary::Speed::slow : Rotary::Speed::fast, 0.5f);
        fx.setSpeed (accelerate ? Rotary::Speed::fast : Rotary::Speed::slow);
        const float from = horn ? (accelerate ? Rotary::hornSlowHz : Rotary::hornFastHz) : (accelerate ? Rotary::drumSlowHz : Rotary::drumFastHz);
        const float to = horn ? (accelerate ? Rotary::hornFastHz : Rotary::hornSlowHz) : (accelerate ? Rotary::drumFastHz : Rotary::drumSlowHz);
        const float tau = horn ? (accelerate ? Rotary::hornAccSeconds : Rotary::hornDecSeconds) : (accelerate ? Rotary::drumAccSeconds : Rotary::drumDecSeconds);

        juce::AudioBuffer<float> buf (2, blockSize);
        buf.clear();
        juce::dsp::AudioBlock<float> ab (buf);
        float t63 = 0.0f, t95 = 0.0f, prev = 0.0f, last = 0.0f;
        const int blocks = (int) (9.0 * tau * sr / blockSize);
        bool monotonic = true;
        for (int b = 0; b < blocks; ++b)
        {
            juce::dsp::ProcessContextReplacing<float> ctx (ab);
            fx.process (ctx);
            const float progress = ((horn ? fx.getHornHz() : fx.getDrumHz()) - from) / (to - from);
            const float time = (float) ((b + 1) * blockSize / sr);
            if (progress < prev - 1.0e-6f) monotonic = false;
            if (t63 == 0.0f && progress >= 0.632f) t63 = time - (float) blockSize / (float) sr * (progress - 0.632f) / (progress - prev);
            if (t95 == 0.0f && progress >= 0.95f)  t95 = time;
            prev = progress; last = progress;
        }
        if (t90 != nullptr) *t90 = t95;
        return (monotonic && last > 0.999f && std::abs (t63 / tau - 1.0f) < 0.03f) ? t63 : -t63;   // negativo = falhou
    }

    void testRotary (double rate)
    {
        sr = rate;
        const juce::String tag = juce::String ((int) rate) + " Hz: ";
        const bool primary = rate == 48000.0;
        std::cout << "Rotary a " << (int) rate << " Hz" << std::endl;
        const juce::dsp::ProcessSpec spec { sr, (juce::uint32) blockSize, 2 };
        const int horn1ms = (int) std::lround (0.001 * sr), drum10ms = (int) std::lround (0.01 * sr);

        {   // velocidade de rotação medida no áudio (envelope da amplitude no microfone L), nos dois modos
            struct Case { Rotary::Speed speed; bool horn; float expected; const char* name; };
            for (auto c : { Case { Rotary::Speed::slow, true, Rotary::hornSlowHz, "corneta lenta" }, Case { Rotary::Speed::fast, true, Rotary::hornFastHz, "corneta rápida" },
                            Case { Rotary::Speed::slow, false, Rotary::drumSlowHz, "tambor lento" }, Case { Rotary::Speed::fast, false, Rotary::drumFastHz, "tambor rápido" } })
            {
                Rotary fx;
                prepareRotary (fx, c.speed, c.horn ? 1.0f : 0.0f);
                const float seconds = c.speed == Rotary::Speed::slow ? 10.0f : 4.0f;
                const auto y = render ([&] (auto& x) { fx.process (x); }, sine ((int) (seconds * (float) sr), c.horn ? 2000.0f : 100.0f, 0.3f));
                const int win = c.horn ? horn1ms : drum10ms;
                const float f = envelopeHz (rmsEnvelope (y, win, (size_t) (0.5 * sr)), sr / win);
                check (std::abs (f / c.expected - 1.0f) < 0.02f, tag + juce::String (c.name) + ": " + juce::String (f, 3) + " Hz (esperado " + juce::String (c.expected, 3) + ")");
            }
        }
        {   // inércia: constante de tempo (63%) de cada rotor na subida e na descida
            juce::String detail;
            bool ok = true;
            for (bool horn : { true, false })
                for (bool accelerate : { true, false })
                {
                    float t90 = 0.0f;
                    const float t = measureTimeConstant (horn, accelerate, &t90);
                    ok = ok && t > 0.0f;
                    detail << (horn ? " corneta " : " tambor ") << (accelerate ? "sobe " : "desce ") << juce::String (std::abs (t), 3) << " s (95%: " << juce::String (t90, 2) << " s);";
                }
            check (ok, tag + "inércia, 1ª ordem monotônica, constantes 0,161/0,321 s (corneta) e 4,127/1,371 s (tambor) a 3%:"_u + detail);
        }
        {   // Doppler: variação de frequência e de atraso, corneta e tambor (rápidos)
            const auto h = measureDoppler (2000.0f, 1.0f, 2.0), d = measureDoppler (100.0f, 0.0f, 3.0);
            const float eh = expectedDeviation (Rotary::hornRadius, Rotary::hornFastHz), ed = expectedDeviation (Rotary::drumRadius, Rotary::drumFastHz);
            // geometria (2 r / c) mais a diferença de atraso do passa-baixas de um polo entre "de frente" e "de costas" (1 / 2 pi fc)
            auto lag = [] (float away, float facing) { return 1.0f / (2.0f * pi * away) - 1.0f / (2.0f * pi * facing); };
            const float dh = (2.0f * Rotary::hornRadius / Rotary::speedOfSound + lag (Rotary::hornLowpassAwayHz, Rotary::hornLowpassFacingHz)) * (float) sr;
            const float dd = (2.0f * Rotary::drumRadius / Rotary::speedOfSound + lag (Rotary::drumLowpassAwayHz, Rotary::drumLowpassFacingHz)) * (float) sr;
            std::cout << "    Doppler corneta: desvio " << juce::String (100.0f * h.peakDeviation, 2).toRawUTF8() << " % (previsto " << juce::String (100.0f * eh, 2).toRawUTF8() << "), atraso pico a pico "
                      << juce::String (1000.0f * h.delayPeakToPeak / (float) sr, 3).toRawUTF8() << " ms (previsto " << juce::String (1000.0f * dh / (float) sr, 3).toRawUTF8() << "); tambor: desvio "
                      << juce::String (100.0f * d.peakDeviation, 2).toRawUTF8() << " % (previsto " << juce::String (100.0f * ed, 2).toRawUTF8() << "), atraso "
                      << juce::String (1000.0f * d.delayPeakToPeak / (float) sr, 3).toRawUTF8() << " ms (previsto " << juce::String (1000.0f * dd / (float) sr, 3).toRawUTF8() << ")" << std::endl;
            check (std::abs (h.peakDeviation / eh - 1.0f) < 0.10f && std::abs (d.peakDeviation / ed - 1.0f) < 0.10f, tag + "Doppler: desvio de frequência de pico dentro de 10% do previsto pela geometria"_u);
            check (std::abs (h.delayPeakToPeak / dh - 1.0f) < 0.05f && std::abs (d.delayPeakToPeak / dd - 1.0f) < 0.05f, tag + "Doppler: variação do atraso (2 r / c + atraso do filtro) da corneta e do tambor a 5%"_u);
        }
        {   // modulação de amplitude (microfone L) e do filtro: a corneta muda mais, e mais nos agudos
            auto am = [&] (float hz, float balance, int win)
            {
                Rotary fx;
                prepareRotary (fx, Rotary::Speed::fast, balance);
                const auto y = render ([&] (auto& x) { fx.process (x); }, sine ((int) (2.0 * sr), hz, 0.3f));
                return rangeDb (rmsEnvelope (y, win, (size_t) (0.5 * sr)));
            };
            const float h2k = am (2000.0f, 1.0f, horn1ms), h5k = am (5000.0f, 1.0f, horn1ms), d100 = am (100.0f, 0.0f, drum10ms);
            std::cout << "    AM: corneta " << juce::String (h2k, 1).toRawUTF8() << " dB a 2 kHz, " << juce::String (h5k, 1).toRawUTF8() << " dB a 5 kHz; tambor " << juce::String (d100, 1).toRawUTF8() << " dB a 100 Hz" << std::endl;
            check (h2k > 11.0f && h2k < 17.0f && d100 > 5.0f && d100 < 7.5f, tag + "AM: corneta 11 a 17 dB (piso -12 dB + filtro), tambor 5 a 7,5 dB (piso -6 dB)"_u);
            check (h5k > h2k + 3.0f, tag + "o filtro gira junto: a corneta fecha mais nos agudos (5 kHz varia mais de 3 dB além de 2 kHz)"_u);
        }
        {   // crossover em 800 Hz: cada tom segue só o seu rotor
            auto level = [&] (float hz, float balance)
            {
                Rotary fx;
                prepareRotary (fx, Rotary::Speed::fast, balance);
                const auto y = render ([&] (auto& x) { fx.process (x); }, sine ((int) (2.0 * sr), hz, 0.3f));
                return rms (Signal (y.begin() + (long) (0.5 * sr), y.end()));
            };
            const float leakLow = 20.0f * std::log10 (level (200.0f, 1.0f) / level (3000.0f, 1.0f));    // graves na corneta
            const float leakHigh = 20.0f * std::log10 (level (3000.0f, 0.0f) / level (200.0f, 0.0f));   // agudos no tambor
            check (leakLow < -35.0f && leakHigh < -35.0f, tag + "crossover: 200 Hz na corneta " + juce::String (leakLow, 1) + " dB, 3 kHz no tambor " + juce::String (leakHigh, 1) + " dB (< -35)");
            // com os dois rotores iguais (balanço central) o nível médio de cada banda fica perto do da entrada
            Rotary fx;
            prepareRotary (fx, Rotary::Speed::fast, 0.5f);
            const auto lo = render ([&] (auto& x) { fx.process (x); }, sine ((int) (6.0 * sr), 400.0f, 0.3f));
            Rotary fy;
            prepareRotary (fy, Rotary::Speed::fast, 0.5f);
            const auto hi = render ([&] (auto& x) { fy.process (x); }, sine ((int) (6.0 * sr), 1600.0f, 0.3f));
            const float rin = 0.3f / std::sqrt (2.0f);
            const float dbLo = 20.0f * std::log10 (rms (Signal (lo.begin() + (long) sr, lo.end())) / rin), dbHi = 20.0f * std::log10 (rms (Signal (hi.begin() + (long) sr, hi.end())) / rin);
            check (std::abs (dbLo) < 2.0f && std::abs (dbHi) < 2.0f, tag + "nível médio com balanço central: 400 Hz " + juce::String (dbLo, 2) + " dB, 1,6 kHz " + juce::String (dbHi, 2) + " dB (|x| < 2)");
        }
        {   // estéreo: L e R diferentes; com mix 0 sai a entrada
            Rotary fx;
            prepareRotary (fx, Rotary::Speed::fast, 0.5f);
            Signal right;
            const auto in = noise ((int) (2.0 * sr), 0.3f, 5);
            const auto left = render ([&] (auto& x) { fx.process (x); }, in, &right);
            Signal diff (left.size());
            double lr = 0.0, ll = 0.0, rr = 0.0;
            for (size_t i = (size_t) sr / 2; i < left.size(); ++i)
            {
                diff[i] = left[i] - right[i];
                lr += (double) left[i] * right[i]; ll += (double) left[i] * left[i]; rr += (double) right[i] * right[i];
            }
            const float corr = (float) (lr / std::sqrt (ll * rr)), ratio = rms (Signal (diff.begin() + (long) (sr / 2), diff.end())) / rms (left);
            check (ratio > 0.3f && corr < 0.9f, tag + "estéreo: (L - R) = " + juce::String (ratio, 2) + " do nível de L, correlação " + juce::String (corr, 2));

            Rotary dry;
            prepareRotary (dry, Rotary::Speed::fast, 0.5f, 0.0f);
            Signal dryRight;
            const auto dryLeft = render ([&] (auto& x) { dry.process (x); }, in, &dryRight);
            float err = 0.0f;
            for (size_t i = 0; i < in.size(); ++i) err = std::max ({ err, std::abs (dryLeft[i] - in[i]), std::abs (dryRight[i] - in[i]) });
            check (err < 1.0e-6f, tag + "mix 0: sai a entrada (erro " + juce::String (err, 8) + ")");
            check (fx.getLatencySamples() == 0, tag + "latência 0"_u);
        }
        {   // impulso: resposta curta e finita (só o crossover e o atraso do rotor), sem cauda
            Rotary fx;
            prepareRotary (fx, Rotary::Speed::slow, 0.5f);
            Signal right;
            const auto left = render ([&] (auto& x) { fx.process (x); }, impulseAt ((int) (0.3 * sr), 100), &right);
            const size_t tail = (size_t) (100 + 0.03 * sr);
            const float head = std::max (rms (Signal (left.begin(), left.begin() + (long) tail)), rms (Signal (right.begin(), right.begin() + (long) tail)));
            const float after = std::max (rms (Signal (left.begin() + (long) tail, left.end())), rms (Signal (right.begin() + (long) tail, right.end())));
            check (finiteAndBounded (left) && finiteAndBounded (right) && head > 1.0e-4f && after < 1.0e-4f * head, tag + "impulso: finito, resposta de 30 ms e depois silêncio (" + juce::String (20.0f * std::log10 (after / head + 1.0e-12f), 0) + " dB)");
        }
        if (primary)
        {
            // sem estalo: a maior variação de amostra a cada troca não passa de 1,25 do maior valor estável (lenta e rápida)
            struct Click { const char* name; float hz, balance; Rotary::Speed from, to; };
            for (auto c : { Click { "corneta, lenta -> rápida", 1500.0f, 1.0f, Rotary::Speed::slow, Rotary::Speed::fast }, Click { "corneta, rápida -> lenta", 1500.0f, 1.0f, Rotary::Speed::fast, Rotary::Speed::slow },
                            Click { "tambor, lento -> rápido", 100.0f, 0.0f, Rotary::Speed::slow, Rotary::Speed::fast }, Click { "tambor, rápido -> lento", 100.0f, 0.0f, Rotary::Speed::fast, Rotary::Speed::slow } })
            {
                Rotary fx;
                prepareRotary (fx, c.from, c.balance);
                const int switchBlock = (int) (3.0 * sr / blockSize);
                const auto y = render ([&] (auto& x) { fx.process (x); }, sine ((int) (16.0 * sr), c.hz, 0.2f), nullptr, [&] (int b) { if (b == switchBlock) fx.setSpeed (c.to); });
                const size_t cut = (size_t) switchBlock * blockSize;
                const float before = maxStep (y, (size_t) (0.5 * sr), cut), settled = maxStep (y, y.size() - (size_t) (3.0 * sr), y.size()), during = maxStep (y, cut, y.size());
                check (during < 1.25f * std::max (before, settled), tag + "troca de Speed sem estalo, " + c.name + ": passo máx " + juce::String (during, 4) + " (antes " + juce::String (before, 4) + ", depois " + juce::String (settled, 4) + ")");
            }
            {   // Balance e Mix também mudam sem degrau
                Rotary fx;
                prepareRotary (fx, Rotary::Speed::fast, 0.5f);
                const auto y = render ([&] (auto& x) { fx.process (x); }, sine ((int) (4.0 * sr), 600.0f, 0.2f), nullptr, [&] (int b)
                {
                    if (b == 600) fx.setBalance (0.0f);
                    if (b == 900) fx.setBalance (1.0f);
                    if (b == 1200) fx.setMix (0.0f);
                    if (b == 1500) fx.setMix (1.0f);
                    if (b == 1800) fx.setBalance (0.5f);
                });
                const float base = maxStep (y, (size_t) (0.5 * sr), 600 * blockSize), moved = maxStep (y, 600 * blockSize, y.size());
                check (moved < 1.5f * base, tag + "Balance e Mix: sem estalo, passo máx " + juce::String (moved, 4) + " (estável " + juce::String (base, 4) + ")");
            }
            {   // 0 dBFS e parâmetros fora da faixa mudando a cada bloco: finito e limitado
                Rotary fx;
                prepareRotary (fx, Rotary::Speed::slow, 0.5f);
                juce::Random rnd (31);
                auto setRandom = [&] (int) { fx.setSpeed (rnd.nextBool() ? Rotary::Speed::fast : Rotary::Speed::slow); fx.setBalance (rnd.nextFloat() * 3.0f - 1.0f); fx.setMix (rnd.nextFloat() * 3.0f - 1.0f); };
                Signal right;
                const auto a = render ([&] (auto& x) { fx.process (x); }, noise ((int) (2 * sr), 1.0f), &right, setRandom);
                const auto b = render ([&] (auto& x) { fx.process (x); }, squareFullScale ((int) (2 * sr)), nullptr, setRandom);
                check (finiteAndBounded (a, 8.0f) && finiteAndBounded (right, 8.0f) && finiteAndBounded (b, 8.0f), tag + "0 dBFS + parâmetros extremos a cada bloco: sem NaN/Inf, pico <= 8"_u);
            }
            {   // 0 alocações no process, mexendo nos controles
                Rotary fx;
                prepareRotary (fx, Rotary::Speed::slow, 0.5f);
                juce::AudioBuffer<float> buf (2, blockSize);
                juce::Random rnd (3);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < blockSize; ++i) buf.setSample (ch, i, 0.3f * (rnd.nextFloat() * 2.0f - 1.0f));
                juce::dsp::AudioBlock<float> ab (buf);
                AllocCounter::allocs = 0;
                AllocCounter::active = true;
                for (int b = 0; b < 2000; ++b)
                {
                    fx.setSpeed (b % 300 < 150 ? Rotary::Speed::slow : Rotary::Speed::fast);
                    fx.setBalance (rnd.nextFloat());
                    fx.setMix (rnd.nextFloat());
                    juce::dsp::ProcessContextReplacing<float> ctx (ab);
                    fx.process (ctx);
                }
                AllocCounter::active = false;
                check (AllocCounter::allocs.load() == 0, tag + "0 alocações no process ("_u + juce::String (AllocCounter::allocs.load()) + ")");
            }
        }
        {   // extremos nesta taxa
            Rotary fx;
            prepareRotary (fx, Rotary::Speed::fast, 0.5f);
            const auto y = render ([&] (auto& x) { fx.process (x); }, noise ((int) sr, 1.0f, 8));
            check (finiteAndBounded (y, 8.0f), tag + "ruído a 0 dBFS: finito"_u);
        }
        if (rate == 48000.0 || rate == 192000.0)
        {
            Rotary fx;
            prepareRotary (fx, Rotary::Speed::fast, 0.5f);
            reportCpu ("rotary a " + juce::String ((int) rate) + " Hz", cpuMicrosPerBlock ([&] (auto& c) { fx.process (c); }));
        }
        sr = 48000.0;
    }

    // ------------------------------------------------------------------------------------
    /** Comportamento principal de cada efeito em outra taxa (44,1 e 96 kHz), mais extremos sem NaN/Inf. */
    void testSampleRate (double rate)
    {
        sr = rate;
        const juce::String tag = juce::String ((int) rate) + " Hz: ";
        std::cout << "Taxa de " << (int) rate << " Hz" << std::endl;
        const juce::dsp::ProcessSpec spec { sr, (juce::uint32) blockSize, 2 };
        constexpr int order = 14;

        {   // Chorus: atraso fixo de 10 ms
            Chorus fx;
            fx.setDepth (0.0f); fx.setDelay (10.0f); fx.setMix (1.0f);
            fx.prepare (spec);
            auto y = render ([&] (auto& c) { fx.process (c); }, impulseAt ((int) (0.05 * sr), 0));
            const int p = argMax (y, 0, (int) y.size()), expected = (int) std::lround (0.010 * sr);
            check (std::abs (p - expected) <= 1, tag + "chorus: atraso de 10 ms em " + juce::String (p) + " amostras (esperado " + juce::String (expected) + ")");
        }
        {   // Phaser: notches de 4 estágios nas frequências previstas
            auto h = phaserImpulse ([] (Phaser& p) { p.setDepth (0.0f); p.setCentre (1000.0f); p.setFeedback (0.0f); p.setMix (0.5f); }, 4800, 1 << order);
            auto mag = magnitude (h, order);
            const float n1 = notchHz (mag, order, 150.0f, 1500.0f), n2 = notchHz (mag, order, 1500.0f, 8000.0f);
            check (std::abs (n1 / expectedNotch (1000.0f, 0) - 1.0f) < 0.04f && std::abs (n2 / expectedNotch (1000.0f, 1) - 1.0f) < 0.04f,
                   tag + "phaser: notches em " + juce::String (n1, 0) + " e " + juce::String (n2, 0) + " Hz (previstos " + juce::String (expectedNotch (1000.0f, 0), 0) + " e " + juce::String (expectedNotch (1000.0f, 1), 0) + ")");
        }
        {   // Tremolo: taxa livre e sync
            Tremolo fx;
            fx.setRate (5.0f); fx.setDepth (1.0f);
            fx.prepare (spec);
            auto g = render ([&] (auto& c) { fx.process (c); }, dcOnes ((int) (2 * sr)));
            const float f = crossingFrequency (g, 0.5f);
            Tremolo sy;
            sy.setSync (true); sy.setDepth (1.0f); sy.setDivision (Tremolo::Division::quarter);
            sy.prepare (spec);
            auto g2 = render ([&] (auto& c) { sy.process (c, 90.0); }, dcOnes ((int) (6 * sr)));
            const float f2 = crossingFrequency (g2, 0.5f, (size_t) (0.5 * sr));
            check (std::abs (f - 5.0f) < 0.05f && std::abs (f2 / 1.5f - 1.0f) < 0.01f, tag + "tremolo: " + juce::String (f, 3) + " Hz (esperado 5) e sync 90 bpm 1/4: " + juce::String (f2, 3) + " Hz (esperado 1,5)");
        }
        {   // Wah: pico do pedal
            bool ok = true;
            juce::String detail;
            for (float pos : { 0.0f, 0.5f, 1.0f })
            {
                auto mag = magnitude (wahPedalImpulse ([&] (Wah& w) { w.setPedalPosition (pos); w.setResonance (5.0f); }), order);
                const float f = peakHz (mag, order, 200.0f, 4000.0f);
                ok = ok && std::abs (f / Wah::positionToHz (pos) - 1.0f) < 0.05f;
                detail << " " << juce::String (pos, 1) << "->" << juce::String (f, 0);
            }
            check (ok, tag + "wah: pico acompanha o pedal (esperado 400, 938, 2200 Hz):" + detail);
        }
        {   // Delay: repetição em 100 ms e na figura (500 ms em 1/8 pontuada = 375 ms)
            Delay fx; fx.prepare (spec); fx.setParameters (100.0f, 0.0f, 1.0f);
            const int at = (int) (0.2 * sr);
            auto y = render ([&] (auto& c) { fx.process (c.getOutputBlock()); }, impulseAt (at + (int) (0.3 * sr), at));
            const int p = argMax (y, at + 100, (int) y.size()) - at, expected = (int) std::lround (0.100 * sr);
            Delay sy; sy.prepare (spec); sy.setParameters (500.0f, 0.0f, 1.0f); sy.setDivision (Delay::Division::dottedEighth);
            auto y2 = render ([&] (auto& c) { sy.process (c.getOutputBlock()); }, impulseAt (at + (int) (1.0 * sr), at));
            const int p2 = argMax (y2, at + 100, (int) y2.size()) - at, expected2 = (int) std::lround (0.375 * sr);
            check (std::abs (p - expected) <= 1 && std::abs (p2 - expected2) <= 1, tag + "delay: 100 ms em " + juce::String (p) + " (esperado " + juce::String (expected) + ") e 500 ms em 1/8 pontuada em " + juce::String (p2) + " (esperado " + juce::String (expected2) + ")");
        }
        {   // Extremos com 0 dBFS, todos os efeitos
            const Signal in = noise ((int) (2 * sr), 1.0f);
            juce::Random rnd (21);
            Chorus c; c.prepare (spec);
            Phaser p; p.prepare (spec);
            Tremolo t; t.prepare (spec);
            Wah w; w.prepare (spec);
            auto yc = render ([&] (auto& x) { c.process (x); }, in, nullptr, [&] (int) { c.setMode (rnd.nextBool() ? Chorus::Mode::flanger : Chorus::Mode::chorus); c.setRate (rnd.nextBool() ? 10.0f : 0.0f); c.setDepth (rnd.nextBool() ? 10.0f : 0.0f); c.setDelay (rnd.nextBool() ? 0.0f : 100.0f); c.setFeedback (rnd.nextBool() ? 5.0f : -5.0f); c.setMix (rnd.nextFloat()); });
            auto yp = render ([&] (auto& x) { p.process (x); }, in, nullptr, [&] (int) { p.setRate (rnd.nextBool() ? 10.0f : 0.0f); p.setDepth (rnd.nextFloat() * 2.0f); p.setCentre (rnd.nextBool() ? 20.0f : 99999.0f); p.setFeedback (rnd.nextBool() ? 5.0f : -5.0f); p.setMix (rnd.nextFloat()); p.setStages (rnd.nextInt (20) - 3); });
            auto yt = render ([&] (auto& x) { t.process (x, rnd.nextBool() ? 0.0 : 1.0e9); }, in, nullptr, [&] (int) { t.setSync (rnd.nextBool()); t.setRate (rnd.nextBool() ? 99.0f : -3.0f); t.setDepth (rnd.nextFloat() * 2.0f); });
            auto yw = render ([&] (auto& x) { w.process (x); }, in, nullptr, [&] (int) { w.setMode (rnd.nextBool() ? Wah::Mode::pedal : Wah::Mode::automatic); w.setPedalPosition (rnd.nextBool() ? 5.0f : -5.0f); w.setSensitivity (rnd.nextFloat() * 9.0f); w.setDecay (rnd.nextBool() ? 0.0f : 1.0e6f); w.setResonance (rnd.nextBool() ? 0.0f : 1000.0f); });
            check (finiteAndBounded (yc) && finiteAndBounded (yp) && finiteAndBounded (yt, 1.0001f) && finiteAndBounded (yw), tag + "chorus, phaser, tremolo e wah: 0 dBFS + extremos sem NaN/Inf"_u);
        }
        sr = 48000.0;
    }
    // ------------------------------------------------------------------------------------
    // Dual Delay (TBX-703)
    struct StereoSignal { Signal l, r; };

    /** Como render, mas com entrada estéreo. `onBlock` roda antes de cada bloco. */
    StereoSignal renderDual (DualDelay& fx, const StereoSignal& in, std::function<void (int)> onBlock = {}, bool monoOutput = false, int block = blockSize)
    {
        juce::ScopedNoDenormals noDenormals;
        StereoSignal out = in;
        for (int pos = 0, b = 0; pos < (int) in.l.size(); pos += block, ++b)
        {
            if (onBlock)
                onBlock (b);
            float* ch[] = { out.l.data() + pos, out.r.data() + pos };
            fx.process (juce::dsp::AudioBlock<float> (ch, 2, (size_t) juce::jmin (block, (int) in.l.size() - pos)), monoOutput);
        }
        return out;
    }

    StereoSignal both (const Signal& x) { return { x, x }; }

    DualDelay makeDual (double bpm, int left, int right, float feedback, float mix, DualDelay::Mode mode = DualDelay::Mode::dual)
    {
        DualDelay fx;
        fx.prepare ({ sr, (juce::uint32) blockSize, 2 });
        fx.setTimes (bpm, left, right);
        fx.setMode (mode);
        fx.setFeedback (feedback);
        fx.setMix (mix);
        return fx;
    }

    int divisionIndex (const char* name) { return DualDelay::divisionNames().indexOf (name); }

    struct Echo { int at; float amp; };
    std::vector<Echo> echoesOf (const Signal& v, float threshold = 1.0e-3f)
    {
        std::vector<Echo> out;
        for (size_t i = 0; i < v.size(); ++i)
            if (std::abs (v[i]) > threshold)
                out.push_back ({ (int) i, v[i] });
        return out;
    }

    bool echoesMatch (const std::vector<Echo>& got, const std::vector<Echo>& want)
    {
        if (got.size() != want.size())
            return false;
        for (size_t i = 0; i < got.size(); ++i)
            if (got[i].at != want[i].at || std::abs (got[i].amp - want[i].amp) > 1.0e-3f)
                return false;
        return true;
    }

    juce::String text (const std::vector<Echo>& e)
    {
        juce::StringArray parts;
        for (const auto& x : e)
            parts.add (juce::String (1000.0 * x.at / sr, 2) + " ms x" + juce::String (x.amp, 3));
        return parts.joinIntoString (", ");
    }

    void testDualDelay()
    {
        std::cout << "Dual Delay" << std::endl;
        using Mode = DualDelay::Mode;
        const int dotted8 = divisionIndex ("1/8 dotted"), quarter = divisionIndex ("1/4"), whole = divisionIndex ("1/1"), last = DualDelay::numDivisions - 1;
        const auto ms = [&] (double v) { return (int) std::lround (v * 0.001 * sr); };
        const auto samplesOf = [&] (double bpm, int d) { return (int) std::lround (DualDelay::beatsOf (d) * 60.0 / bpm * sr); };

        {   // o exemplo do roadmap: 120 BPM, L 1/8 pontuada (375 ms), R 1/4 (500 ms), feedback 0,5
            const float gR = std::pow (0.5f, 500.0f / 375.0f), gCycle = std::pow (0.5f, 875.0f / 375.0f);
            auto dual = makeDual (120.0, dotted8, quarter, 0.5f, 1.0f);
            const auto d = renderDual (dual, both (impulseAt (ms (1600), 0)));
            check (echoesMatch (echoesOf (d.l), { { ms (375), 1.0f }, { ms (750), 0.5f }, { ms (1125), 0.25f }, { ms (1500), 0.125f } }), "Dual, L em 375, 750, 1125 e 1500 ms: " + text (echoesOf (d.l)));
            check (echoesMatch (echoesOf (d.r), { { ms (500), 1.0f }, { ms (1000), gR }, { ms (1500), gR * gR } }), "Dual, R em 500, 1000 e 1500 ms: " + text (echoesOf (d.r)));

            auto ping = makeDual (120.0, dotted8, quarter, 0.5f, 1.0f, Mode::pingPong);
            const auto p = renderDual (ping, both (impulseAt (ms (1800), 0)));
            check (echoesMatch (echoesOf (p.l), { { ms (375), 1.0f }, { ms (1250), gCycle } }), "Ping-Pong, L em 375 e 1250 ms: " + text (echoesOf (p.l)));
            check (echoesMatch (echoesOf (p.r), { { ms (875), 1.0f }, { ms (1750), gCycle } }), "Ping-Pong, R em 875 e 1750 ms: " + text (echoesOf (p.r)));
        }
        {   // todas as figuras, dos dois lados, em vários BPMs (40 BPM em 1/1 = 6 s)
            for (const double bpm : { 40.0, 97.3, 120.0, 240.0 })
            {
                bool dualOk = true, pingOk = true;
                for (int l = 0; l <= last; ++l)
                {
                    const int r = last - l, tl = samplesOf (bpm, l), tr = samplesOf (bpm, r), total = tl + tr + juce::jmin (tl, tr) + 10;
                    auto dual = makeDual (bpm, l, r, 0.0f, 1.0f);
                    const auto d = renderDual (dual, both (impulseAt (total, 0)));
                    dualOk = dualOk && echoesMatch (echoesOf (d.l), { { tl, 1.0f } }) && echoesMatch (echoesOf (d.r), { { tr, 1.0f } });
                    auto ping = makeDual (bpm, l, r, 0.0f, 1.0f, Mode::pingPong);
                    const auto p = renderDual (ping, both (impulseAt (total, 0)));
                    pingOk = pingOk && echoesMatch (echoesOf (p.l), { { tl, 1.0f } }) && echoesMatch (echoesOf (p.r), { { tl + tr, 1.0f } });
                }
                check (dualOk && pingOk, juce::String (bpm, 1) + " BPM: as 13 figuras no tempo exato em L e R; feedback 0 = um eco por lado, no Dual e no Ping-Pong"_u);
            }
            check (std::abs (DualDelay::echoSeconds (40.0, whole) - 6.0) < 1.0e-9 && std::abs (DualDelay::echoSeconds (30.0, whole) - 8.0) < 1.0e-9 && std::abs (DualDelay::echoSeconds (80.0, whole) - 3.0) < 1.0e-9 && std::abs (DualDelay::echoSeconds (20.0, whole) - 12.0) < 1.0e-9
                       && DualDelay::echoSeconds (std::numeric_limits<double>::quiet_NaN(), quarter) == 0.5 && DualDelay::echoSeconds (0.0, quarter) == 0.5,
                   "1/1 a 40 BPM = 6 s, a 30 = 8 s, a 20 = 12 s, sem cortar; BPM inválido não passa"_u);
        }
        {   // o Ping-Pong alterna sempre, com qualquer par de figuras
            bool alternates = true;
            for (int l = 0; l <= last; ++l)
                for (int r = 0; r <= last; ++r)
                {
                    const int tl = samplesOf (240.0, l), tr = samplesOf (240.0, r);
                    auto ping = makeDual (240.0, l, r, 0.9f, 1.0f, Mode::pingPong);
                    const auto p = renderDual (ping, both (impulseAt (3 * (tl + tr) + 1, 0)));
                    const auto el = echoesOf (p.l, 1.0e-6f), er = echoesOf (p.r, 1.0e-6f);
                    alternates = alternates && ! el.empty() && el.size() == er.size();
                    for (size_t i = 0; alternates && i < el.size(); ++i)
                        alternates = el[i].at == tl + (int) i * (tl + tr) && er[i].at == ((int) i + 1) * (tl + tr) && std::abs (el[i].amp - er[i].amp) < 1.0e-6f;
                }
            check (alternates, "Ping-Pong: nas 169 combinações de figuras L e R alternam, com o mesmo nível em cada par"_u);
        }
        {   // compensação: os dois lados caem o mesmo tanto por segundo, e nenhum ganho passa do knob
            float worst = 0.0f, highest = 0.0f;
            for (int l = 0; l <= last; ++l)
                for (int r = 0; r <= last; ++r)
                    for (const float f : { 0.05f, 0.35f, 0.9f, 1.0f })
                    {
                        const double tl = DualDelay::beatsOf (l), tr = DualDelay::beatsOf (r);
                        const auto g = DualDelay::loopGains (f, tl, tr);
                        const auto rate = [] (double gain, double time) { return 20.0 * std::log10 (gain) / time; };   // dB por semínima
                        if (juce::jmin (g.side[0], g.side[1], g.pingPong) > 1.0e-30f)
                            worst = juce::jmax (worst, (float) std::abs (rate (g.side[0], tl) / rate (g.side[1], tr) - 1.0), (float) std::abs (rate (g.pingPong, tl + tr) / rate (g.side[0], tl) - 1.0));
                        highest = juce::jmax (highest, juce::jmax (g.side[0], g.side[1], g.pingPong) - juce::jmin (f, 0.9f));
                    }
            check (worst < 1.0e-3f, "mesma queda em dB por segundo em L, em R e no Ping-Pong, nas 169 combinações (desvio "_u + juce::String (worst, 6) + ")");
            check (highest < 1.0e-6f, "nenhum ganho do laço passa do Feedback, limitado a 0,9"_u);

            // medido no áudio: nível de cada lado perto de 1,5 s, com 1/8 pontuada x 1/4
            auto fx = makeDual (120.0, dotted8, quarter, 0.7f, 1.0f);
            const auto y = renderDual (fx, both (impulseAt (ms (1600), 0)));
            check (std::abs (y.l[(size_t) ms (1500)] / y.r[(size_t) ms (1500)] - std::pow (0.7f, 3.0f - 2.0f * 500.0f / 375.0f)) < 1.0e-3f,
                   "decaimento no áudio: em 1,5 s, L "_u + juce::String (y.l[(size_t) ms (1500)], 3) + " e R " + juce::String (y.r[(size_t) ms (1500)], 3));
        }
        {   // entrada mono e estéreo
            const Signal imp = impulseAt (ms (1000), 0), zero ((size_t) ms (1000), 0.0f);
            Signal minus = imp;
            minus[0] = -1.0f;
            auto a = makeDual (120.0, dotted8, quarter, 0.0f, 0.5f), b = makeDual (120.0, dotted8, quarter, 0.0f, 0.5f, Mode::pingPong), c = b;
            const auto onlyL = renderDual (a, { imp, zero }), pingL = renderDual (b, { imp, zero }), opposite = renderDual (c, { imp, minus });
            check (echoesMatch (echoesOf (onlyL.l), { { 0, 1.0f }, { ms (375), 1.0f } }) && echoesOf (onlyL.r).empty(), "Dual, entrada só em L: R fica em silêncio"_u);
            check (echoesMatch (echoesOf (pingL.l), { { 0, 1.0f }, { ms (375), 0.5f } }) && echoesMatch (echoesOf (pingL.r), { { ms (875), 0.5f } }), "Ping-Pong, entrada só em L: a média entra nos ecos (x0,5) e o original segue em L"_u);
            check (echoesMatch (echoesOf (opposite.l), { { 0, 1.0f } }) && echoesMatch (echoesOf (opposite.r), { { 0, -1.0f } }), "Ping-Pong, L e R em fase oposta: sem ecos, o original fica"_u);
        }
        {   // saída mono: nível igual ao de um delay simples com figuras iguais; nunca passa dele no Dual com figuras diferentes
            const Signal in = noise ((int) (6 * sr), 0.3f);
            Delay simple; simple.prepare ({ sr, (juce::uint32) blockSize, 2 }); simple.setParameters (500.0f, 0.5f, 1.0f);
            const float ref = rms (render ([&] (auto& c) { simple.process (c.getOutputBlock()); }, in));
            const auto db = [&] (const Signal& y) { return juce::Decibels::gainToDecibels (rms (y) / ref); };
            auto same = makeDual (120.0, quarter, quarter, 0.5f, 1.0f), other = makeDual (120.0, dotted8, quarter, 0.5f, 1.0f), ping = makeDual (120.0, quarter, quarter, 0.5f, 1.0f, Mode::pingPong),
                 pingOther = makeDual (120.0, dotted8, quarter, 0.5f, 1.0f, Mode::pingPong);
            const auto s = renderDual (same, both (in), {}, true), o = renderDual (other, both (in), {}, true), p = renderDual (ping, both (in), {}, true), po = renderDual (pingOther, both (in), {}, true);
            check (s.l == s.r && p.l == p.r, "saída mono: os dois canais levam a mesma soma"_u);
            check (std::abs (db (s.l)) < 0.3f, "saída mono, Dual 1/4 + 1/4: "_u + juce::String (db (s.l), 2) + " dB em relação ao Delay"_u);
            check (db (o.l) < 0.3f && db (o.l) > -4.0f, "saída mono, Dual 1/8 pontuada + 1/4: "_u + juce::String (db (o.l), 2) + " dB");
            pingOther.reset();
            const auto wide = renderDual (pingOther, both (in));
            const float energy = juce::Decibels::gainToDecibels (rms (po.l) / std::hypot (rms (wide.l), rms (wide.r)));
            check (std::abs (energy) < 0.3f, "saída mono, Ping-Pong: a mesma energia dos dois lados somados ("_u + juce::String (energy, 2) + " dB)");
            check (db (p.l) < 3.1f && db (po.l) < 3.1f, "saída mono, Ping-Pong contra o Delay: "_u + juce::String (db (p.l), 2) + " dB com figuras iguais, " + juce::String (db (po.l), 2) + " dB com diferentes (limite: +3, dois ecos por ciclo)");

            auto stereo = makeDual (120.0, dotted8, quarter, 0.5f, 0.5f), one = stereo;
            const auto ref2 = renderDual (stereo, both (in), {}, true);
            Signal y = in;
            for (int pos = 0; pos < (int) y.size(); pos += blockSize)
            {
                float* ch[] = { y.data() + pos };
                one.process (juce::dsp::AudioBlock<float> (ch, 1, (size_t) juce::jmin (blockSize, (int) y.size() - pos)));
            }
            check (y == ref2.l, "um canal só = saída mono de um bloco estéreo"_u);
        }
        {   // estabilidade: feedback no máximo, 0 dBFS, figuras extremas e trocas ao acaso
            const Signal hot = squareFullScale ((int) (20 * sr));
            juce::Random rnd (3);
            bool ok = true;
            float peak = 0.0f;
            for (const auto mode : { Mode::dual, Mode::pingPong })
                for (const auto& [l, r] : { std::pair { 0, last }, { last, last }, { dotted8, quarter } })
                {
                    auto fx = makeDual (240.0, l, r, 1.0f, 1.0f, mode);
                    const auto y = renderDual (fx, both (hot));
                    ok = ok && finiteAndBounded (y.l, 10.5f) && finiteAndBounded (y.r, 10.5f);   // soma geométrica de 0,9 = 10
                    for (const auto* c : { &y.l, &y.r })
                        peak = juce::jmax (peak, std::abs ((*c)[(size_t) argMax (*c, 0, (int) c->size())]));
                }
            check (ok, "feedback no máximo, 20 s de onda quadrada a 0 dBFS: pico "_u + juce::String (peak, 2) + " (limite teórico 10)"_u);
            auto fx = makeDual (120.0, 0, last, 1.0f, 1.0f);
            const auto y = renderDual (fx, both (hot), [&] (int b)
            {
                if (b % 7 == 0) fx.setTimes (rnd.nextFloat() * 1200.0 - 50.0, rnd.nextInt (13), rnd.nextInt (13));
                if (b % 31 == 0) fx.setMode (rnd.nextBool() ? Mode::dual : Mode::pingPong);
                if (b % 13 == 0) fx.setFilter (rnd.nextBool() ? 500.0f : 20000.0f, rnd.nextBool() ? 1000.0f : 20.0f);
            });
            check (finiteAndBounded (y.l, 20.0f) && finiteAndBounded (y.r, 20.0f), "trocas ao acaso de BPM, figura, modo e filtros com feedback máximo: finito e limitado"_u);

            // sem entrada, o máximo morre: 0,9 por repetição do lado curto
            auto tail = makeDual (240.0, last, divisionIndex ("1/16"), 0.9f, 1.0f);
            Signal burst = noise ((int) (12 * sr), 0.5f);
            std::fill (burst.begin() + (int) sr, burst.end(), 0.0f);
            const auto t = renderDual (tail, both (burst));
            check (rms (Signal (t.l.end() - (int) sr, t.l.end())) < 1.0e-3f && rms (Signal (t.r.end() - (int) sr, t.r.end())) < 1.0e-3f, "feedback máximo sem entrada: a cauda some"_u);
        }
        {   // filtros: o primeiro eco sai limpo, os seguintes perdem agudo
            auto fx = makeDual (120.0, quarter, quarter, 0.9f, 1.0f);
            fx.setFilter (1000.0f, 20.0f);
            const auto y = renderDual (fx, both (impulseAt (ms (1100), 0)));
            check (std::abs (y.l[(size_t) ms (500)] - 1.0f) < 1.0e-6f && y.l[(size_t) ms (1000)] < 0.2f, "High Cut: 1º eco limpo, 2º já filtrado"_u);

            // Low Cut em 1 kHz: um toque de 100 Hz (300 ms) volta inteiro na 1ª vez e quase some na 2ª
            auto low = makeDual (120.0, quarter, quarter, 0.9f, 1.0f);
            low.setFilter (20000.0f, 1000.0f);
            Signal note = sine (ms (1400), 100.0f, 0.5f);
            std::fill (note.begin() + ms (300), note.end(), 0.0f);
            const auto z = renderDual (low, both (note));
            const auto part = [&] (double from) { return rms (Signal (z.l.begin() + ms (from + 50), z.l.begin() + ms (from + 250))); };
            check (std::abs (part (500) - 0.3536f) < 0.005f && part (1000) < 0.15f * part (500), "Low Cut: 1º eco limpo ("_u + juce::String (part (500), 3) + "), 2º sem o grave ("_u + juce::String (part (1000), 3) + ")");
        }
        {   // mudanças tocando: sem estalo, sem deslizar a afinação, sem salto de nível
            const Signal in = sine ((int) (6 * sr), 100.0f, 0.2f);
            for (const auto mode : { Mode::dual, Mode::pingPong })
            {
                auto fx = makeDual (120.0, dotted8, quarter, 0.4f, 1.0f, mode);
                StereoSignal inOut = both (in);
                const juce::String tag = mode == Mode::dual ? "Dual" : "Ping-Pong";
                const auto run = [&] (std::function<void (int)> change) { fx.reset(); return renderDual (fx, inOut, change); };
                const auto calm = run ({});
                const float base = juce::jmax (maxStep (calm.l, (size_t) (3 * sr), calm.l.size()), maxStep (calm.r, (size_t) (3 * sr), calm.r.size()));
                const auto step = [&] (const StereoSignal& y) { return juce::jmax (maxStep (y.l, (size_t) (3 * sr), y.l.size()), maxStep (y.r, (size_t) (3 * sr), y.r.size())); };
                const int from = (int) (3 * sr / blockSize);
                struct Change { juce::String name; std::function<void (int)> apply; };
                for (const auto& c : { Change { "BPM 120 -> 97", [&] (int b) { fx.setTimes (b < from ? 120.0 : 97.0, dotted8, quarter); } },
                                       Change { "figuras trocadas", [&] (int b) { b < from ? fx.setTimes (120.0, dotted8, quarter) : fx.setTimes (120.0, last, whole); } },
                                       Change { "automação de BPM de 120 a 180 em 2 s"_u, [&] (int b) { fx.setTimes (120.0 + 60.0 * juce::jlimit (0.0, 1.0, (b - from) * blockSize / (2.0 * sr)), dotted8, quarter); } },
                                       Change { "troca de figura a cada bloco", [&] (int b) { b < from ? fx.setTimes (120.0, dotted8, quarter) : fx.setTimes (120.0, b % 13, (b * 5) % 13); } },
                                       Change { "troca de modo", [&] (int b) { fx.setTimes (120.0, dotted8, quarter); fx.setMode ((b < from) == (mode == Mode::dual) ? Mode::dual : Mode::pingPong); } } })
                {
                    const float m = step (run (c.apply));
                    fx.setMode (mode);
                    check (m < 2.5f * base, tag + ", " + c.name + ": passo máx "_u + juce::String (m, 4) + " (parado: " + juce::String (base, 4) + ")");
                }
            }

            // afinação: o seno do eco continua em 100 Hz durante a troca (o Delay desliza)
            const auto swing = [&] (const Signal& y)
            {
                double lo = 1.0e9, hi = 0.0;
                size_t last100 = 0;
                for (size_t i = (size_t) (2.9 * sr); i < (size_t) (3.3 * sr); ++i)
                    if (y[i - 1] < 0.0f && y[i] >= 0.0f)
                    {
                        if (last100 != 0) { lo = juce::jmin (lo, sr / (double) (i - last100)); hi = juce::jmax (hi, sr / (double) (i - last100)); }
                        last100 = i;
                    }
                return std::pair { lo, hi };
            };
            const int from = (int) (3 * sr / blockSize);
            auto fx = makeDual (120.0, quarter, quarter, 0.0f, 1.0f);
            const auto [lo, hi] = swing (renderDual (fx, both (in), [&] (int b) { fx.setTimes (b < from ? 120.0 : 60000.0 / 507.0, quarter, quarter); }).l);
            Delay old; old.prepare ({ sr, (juce::uint32) blockSize, 2 });
            const auto [oldLo, oldHi] = swing (render ([&] (auto& c) { old.process (c.getOutputBlock()); }, in, nullptr, [&] (int b) { old.setParameters (b < from ? 500.0f : 507.0f, 0.0f, 1.0f); }));
            check (oldLo < 90.0, "controle: o Delay atual desliza na mesma troca (de "_u + juce::String (oldLo, 1) + " a " + juce::String (oldHi, 1) + " Hz)");
            check (lo > 85.0 && hi < 115.0 && lo <= hi, "500 -> 507 ms: o eco de 100 Hz fica entre "_u + juce::String (lo, 1) + " e " + juce::String (hi, 1) + " Hz");

            // nível com sinal cheio: janelas de 20 ms em volta da troca
            const Signal n = noise ((int) (6 * sr), 0.3f);
            auto level = makeDual (120.0, quarter, dotted8, 0.35f, 1.0f);
            const auto y = renderDual (level, both (n), [&] (int b) { level.setTimes (b < from ? 120.0 : 90.0, quarter, dotted8); });
            const auto env = rmsEnvelope (y.l, ms (20), (size_t) (2.5 * sr));
            const float usual = rms (Signal (y.l.begin() + (int) (2 * sr), y.l.begin() + (int) (3 * sr)));
            const float lowest = juce::Decibels::gainToDecibels (*std::min_element (env.begin(), env.end()) / usual), top = juce::Decibels::gainToDecibels (*std::max_element (env.begin(), env.end()) / usual);
            check (lowest > -4.0f && top < 1.5f, "nível dos ecos numa troca, com ruído: de "_u + juce::String (lowest, 1) + " a +" + juce::String (top, 1) + " dB");
        }
        {   // o que está gravado continua: um impulso de antes da troca volta no tempo novo, sem duplicar nem sumir
            auto fx = makeDual (120.0, quarter, quarter, 0.5f, 1.0f);
            const int change = ms (200) / blockSize;
            const auto y = renderDual (fx, both (impulseAt (ms (1300), 0)), [&] (int b) { fx.setTimes (b < change ? 120.0 : 60000.0 / 400.0, quarter, quarter); });
            check (echoesMatch (echoesOf (y.l), { { ms (400), 1.0f }, { ms (800), 0.5f }, { ms (1200), 0.25f } }), "500 -> 400 ms com o eco a caminho: " + text (echoesOf (y.l)));
        }
        {   // reset é instantâneo e não deixa cauda; o tamanho do buffer não muda o som
            auto fx = makeDual (120.0, quarter, quarter, 0.9f, 1.0f);
            renderDual (fx, both (noise ((int) (2 * sr), 0.5f)));
            fx.reset();
            const auto y = renderDual (fx, both (Signal ((size_t) (2 * sr), 0.0f)));
            check (rms (y.l) == 0.0f && rms (y.r) == 0.0f, "reset: nenhuma cauda da vez anterior"_u);
            auto a = makeDual (120.0, dotted8, quarter, 0.5f, 0.5f), b = a;
            const auto in = both (noise ((int) (2 * sr), 0.5f));
            check (renderDual (a, in).l == renderDual (b, in, {}, false, 37).l, "buffers de 128 e de 37: saída idêntica"_u);
        }
        {   // outras taxas: tempo certo e memória
            for (const double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
            {
                sr = rate;
                auto fx = makeDual (120.0, dotted8, quarter, 0.0f, 1.0f, Mode::pingPong);
                const auto y = renderDual (fx, both (impulseAt ((int) sr, 0)));
                const auto l = echoesOf (y.l), r = echoesOf (y.r);
                check (l.size() == 1 && r.size() == 1 && std::abs (l[0].at - 0.375 * sr) <= 1.0 && std::abs (r[0].at - 0.875 * sr) <= 1.0,
                       juce::String (rate / 1000.0, 1) + " kHz: L " + text (l) + ", R " + text (r) + "; linhas: " + juce::String ((double) fx.getMemoryBytes() / 1.0e6, 2) + " MB");
            }
            sr = 48000.0;
        }
        {
            auto fx = makeDual (120.0, dotted8, quarter, 0.5f, 0.5f);
            fx.setFilter (3000.0f, 150.0f);
            reportCpu ("dual delay", cpuMicrosPerBlock ([&] (auto& c) { fx.process (c.getOutputBlock()); }));
            int n = 0;
            reportCpu ("dual delay em crossfade contínuo"_u, cpuMicrosPerBlock ([&] (auto& c) { fx.setTimes (100.0 + (n++ % 50), dotted8, quarter); fx.process (c.getOutputBlock()); }));
            const auto t0 = std::chrono::steady_clock::now();
            fx.reset();
            const auto us = std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - t0).count();
            check (us < 20.0, "reset em "_u + juce::String (us, 2) + " us (não zera megabytes na thread de áudio)"_u);
        }
    }
}

int main()
{
    testClickDetectorWorks();
    testChorus();
    testPhaser();
    testTremolo();
    testDelay();
    testDualDelay();
    testWah();
    testSampleRate (44100.0);
    testSampleRate (96000.0);
    for (const double rate : { 48000.0, 44100.0, 96000.0, 192000.0 })
        testRotary (rate);

    std::cout << (failures == 0 ? "\nTodos os testes passaram." : "\nHá testes falhando."_u) << std::endl;
    return failures == 0 ? 0 : 1;
}
