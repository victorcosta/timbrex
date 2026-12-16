// Testes dos efeitos de modulação do M4: Chorus/Flanger (TBX-404), Phaser (TBX-405),
// Tremolo (TBX-406), Delay (TBX-407) e Wah (TBX-410). Mede também a CPU por bloco de 128 amostras a 48 kHz.
// Rodar: cmake --build build --target TimbrexEffectsTestsB && ctest --test-dir build -R EffectsTestsB

#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>

#include "Text.h"

#include "dsp/Chorus.h"
#include "dsp/Delay.h"
#include "dsp/Phaser.h"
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
        check (micros < 0.10 * budget, juce::String (name) + ": CPU < 10% do orçamento do bloco"_u);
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

    /** Impulso em `at` (depois de o suavizador do tempo chegar no alvo); devolve L e, se pedido, R. */
    Signal delayImpulse (Delay& fx, int at, int total, double bpm = 120.0, Signal* right = nullptr)
    {
        return render ([&] (auto& c) { fx.process (c.getOutputBlock(), bpm); }, impulseAt (total, at), right);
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
        {   // Sync: bpm e divisão mandam; o parâmetro de tempo é ignorado
            struct Case { double bpm; Delay::Division div; double expectedMs; juce::String name; };
            const Case cases[] = { { 120.0, Delay::Division::quarter, 500.0, "120 bpm 1/4" },
                                   { 90.0, Delay::Division::eighth, 333.3333, "90 bpm 1/8" },
                                   { 100.0, Delay::Division::dottedEighth, 450.0, "100 bpm 1/8 pontuada" },
                                   { 120.0, Delay::Division::tripletEighth, 166.6667, "120 bpm 1/8 tercina" },
                                   { 140.0, Delay::Division::sixteenth, 107.1429, "140 bpm 1/16" },
                                   { 60.0, Delay::Division::whole, 2000.0 / 2.0, "60 bpm 1/1 (4 s não cabe: metade)"_u } };
            bool ok = true;
            juce::String detail;
            for (auto& c : cases)
            {
                Delay fx; fx.prepare (spec); fx.setParameters (100.0f, 0.0f, 1.0f); fx.setSync (true); fx.setDivision (c.div);
                const auto y = delayImpulse (fx, at, at + (int) (1.3 * sr), c.bpm);
                const int expected = samplesOf (c.expectedMs);
                const int p = argMax (y, at + 100, (int) y.size()) - at;
                ok = ok && std::abs (p - expected) <= 1;
                detail << " " << c.name << ": " << p << "/" << expected << ";";
            }
            check (ok, "sync: repetição no tempo da divisão (medido/esperado em amostras):"_u + detail);
        }
        {   // Sync: o bpm muda no meio e o eco segue (sem NaN); o tempo converge para o novo
            Delay fx; fx.prepare (spec); fx.setParameters (100.0f, 0.0f, 1.0f); fx.setSync (true); fx.setDivision (Delay::Division::quarter);
            double bpm = 120.0;
            const int at2 = (int) (2.0 * sr);
            auto y = render ([&] (auto& c) { fx.process (c.getOutputBlock(), bpm); }, impulseAt (at2 + (int) (1.3 * sr), at2), nullptr, [&] (int b) { if (b == (int) (0.5 * sr / blockSize)) bpm = 60.0; });
            const int p = argMax (y, at2 + 100, (int) y.size()) - at2;
            check (std::abs (p - samplesOf (1000.0)) <= 1, "sync: bpm 120 -> 60 move o eco para 1/4 de 60 bpm = 1 s ("_u + juce::String (p) + " amostras)");
        }
        {   // Ping-pong: repetições em pares de mesmo nível, L (1), R (1), L (fb), R (fb), L (fb²), R (fb²); sem ping-pong os dois canais repetem juntos
            Delay fx; fx.prepare (spec); fx.setParameters (100.0f, 0.5f, 1.0f); fx.setPingPong (true);
            Signal r;
            const auto l = delayImpulse (fx, at, at + (int) (0.7 * sr), 120.0, &r);
            const int T = samplesOf (100.0);
            auto a = [&] (const Signal& v, int n) { return std::abs (v[(size_t) (at + n * T)]); };
            const float side[] { a (l, 1), a (r, 2), a (l, 3), a (r, 4), a (l, 5), a (r, 6) };   // o lado que toca em cada repetição
            const float other[] { a (r, 1), a (l, 2), a (r, 3), a (l, 4), a (r, 5), a (l, 6) };   // o outro lado, que fica mudo
            const float expected[] { 1.0f, 1.0f, 0.5f, 0.5f, 0.25f, 0.25f };
            bool ok = true;
            juce::String detail;
            for (int k = 0; k < 6; ++k)
            {
                ok = ok && std::abs (side[k] - expected[k]) < 0.01f && other[k] < 0.01f;
                detail << " " << juce::String (side[k], 2);
            }
            check (ok, "ping-pong: repetições L, R, L, R, L, R em pares de mesmo nível (1, 1, 0,5, 0,5, 0,25, 0,25):"_u + detail + "; o outro lado fica mudo");

            Delay nf; nf.prepare (spec); nf.setParameters (100.0f, 0.5f, 1.0f);
            Signal r2;
            const auto l2 = delayImpulse (nf, at, at + (int) (0.5 * sr), 120.0, &r2);
            check (a (l2, 1) > 0.95f && a (r2, 1) > 0.95f && a (l2, 2) > 0.45f && a (r2, 2) > 0.45f, "sem ping-pong: os dois canais repetem juntos"_u);
        }
        {   // Ping-pong: o volume não salta ao ligar (ruído contínuo, só o wet) e os dois lados têm o mesmo nível
            const Signal in = noise ((int) (10 * sr), 0.3f);
            const size_t from = (size_t) (5 * sr);
            auto tail = [&] (const Signal& v) { return Signal (v.begin() + (long) from, v.end()); };
            auto db = [] (float x) { return 20.0f * std::log10 (x); };
            for (const float fb : { 0.35f, 0.6f, 0.9f })
            {
                Delay off; off.prepare (spec); off.setParameters (300.0f, fb, 1.0f);
                Delay on;  on.prepare (spec);  on.setParameters (300.0f, fb, 1.0f); on.setPingPong (true);
                Signal rOff, rOn;
                const auto lOff = render ([&] (auto& c) { off.process (c.getOutputBlock()); }, in, &rOff);
                const auto lOn  = render ([&] (auto& c) { on.process (c.getOutputBlock()); }, in, &rOn);
                const float off0 = rms (tail (lOff)), l = rms (tail (lOn)), r = rms (tail (rOn));   // mix 1: a saída é só o wet
                check (std::abs (db (l / off0)) < 0.5f && std::abs (db (r / off0)) < 0.5f && std::abs (db (l / r)) < 0.5f,
                       "ping-pong, feedback " + juce::String (fb, 2) + ": RMS do wet sem " + juce::String (db (off0), 1) + " dB; com L " + juce::String (db (l), 1)
                       + " dB e R " + juce::String (db (r), 1) + " dB (diferença < 0,5 dB)");
            }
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
            double bpm = 120.0;
            Signal r;
            auto pick = [&] (float a, float b) { return rnd.nextBool() ? a : b; };
            auto y = render ([&] (auto& c) { fx.process (c.getOutputBlock(), bpm); }, in, &r, [&] (int)
            {
                fx.setParameters (pick (-5.0f, 1.0e6f), pick (0.0f, 9.0f), rnd.nextFloat() * 2.0f);
                fx.setSync (rnd.nextBool()); fx.setDivision ((Delay::Division) rnd.nextInt (7)); fx.setPingPong (rnd.nextBool());
                fx.setFilter (pick (-10.0f, 1.0e6f), pick (-10.0f, 1.0e6f)); fx.setModulation (pick (-5.0f, 100.0f), pick (-1.0f, 50.0f));
                bpm = pick (0.0f, 1.0e9f) * (rnd.nextBool() ? 1.0 : -1.0);
                if (rnd.nextInt (20) == 0) bpm = std::numeric_limits<double>::quiet_NaN();
            });
            check (finiteAndBounded (y, 100.0f) && finiteAndBounded (r, 100.0f), "0 dBFS + parâmetros e bpm extremos: sem NaN/Inf"_u);

            Delay worst; worst.prepare (spec); worst.setParameters (300.0f, 0.95f, 1.0f); worst.setPingPong (true); worst.setSync (true);
            worst.setFilter (500.0f, 1000.0f); worst.setModulation (10.0f, 1.0f);
            auto y2 = render ([&] (auto& c) { worst.process (c.getOutputBlock(), 133.0); }, in);
            check (finiteAndBounded (y2, 50.0f), "feedback no máximo + ping-pong + filtros + modulação: limitado"_u);
        }
        {   // Sem estalo ao mexer nos parâmetros (seno de 100 Hz: passo natural ~0,0026)
            const Signal in = sine ((int) (5 * sr), 100.0f, 0.2f);
            // O passo cresce com o nível do wet (mix 0,35: wet 0,49; do mix 0,5 em diante, 1): os limites escalam por wet(mix) / wet(0,35).
            for (const float startMix : { 0.35f, 0.5f, 1.0f })
            {
                const float scale = (startMix < 0.5f ? 4.0f * startMix * startMix : 1.0f) / 0.49f;   // lei do mix escrita aqui, sem MixLaw.h
                Delay fx; fx.prepare (spec); fx.setParameters (300.0f, 0.4f, startMix);
                double bpm = 120.0;
                const auto mx = juce::String (startMix, 2);
                clickTest ("delay (mix " + mx + ")", [&] (auto& c) { fx.process (c.getOutputBlock(), bpm); }, in,
                           { { 150, [&] { fx.setParameters (330.0f, 0.4f, startMix); }, clickSlow, "tempo 300 -> 330 ms" },
                             { 300, [&] { fx.setSync (true); fx.setDivision (Delay::Division::eighth); }, clickSlow, "liga o sync (1/8 a 120 bpm)" },
                             { 450, [&] { bpm = 140.0; }, clickSlow, "bpm 120 -> 140" },
                             { 600, [&] { fx.setDivision (Delay::Division::dottedEighth); }, clickSlow, "divisão 1/8 -> 1/8 pontuada"_u },
                             { 750, [&] { fx.setSync (false); }, clickSlow, "desliga o sync" },
                             { 900, [&] { fx.setFilter (1500.0f, 20.0f); }, clickSlow, "passa-baixas 20 kHz -> 1,5 kHz" },
                             { 1050, [&] { fx.setFilter (1500.0f, 400.0f); }, clickSlow, "passa-altas 20 -> 400 Hz" },
                             { 1200, [&] { fx.setFilter (20000.0f, 20.0f); }, clickSlow, "filtros voltam ao neutro" },
                             { 1350, [&] { fx.setModulation (1.5f, 1.0f); }, clickSlow, "liga a modulação"_u },
                             { 1500, [&] { fx.setModulation (6.0f, 0.2f); }, clickSlow, "taxa e profundidade da modulação"_u } }, clickSlow, scale);
            }

            // Ping-pong liga/desliga: o canal que muda é o R
            Delay pp; pp.prepare (spec); pp.setParameters (300.0f, 0.5f, 1.0f);
            Signal r;
            render ([&] (auto& c) { pp.process (c.getOutputBlock()); }, in, &r, [&] (int b) { if (b == 300) pp.setPingPong (true); if (b == 600) pp.setPingPong (false); });
            check (maxStep (r, 9600, 300 * blockSize) < clickSlow && maxStep (r, 300 * blockSize, 440 * blockSize) < clickSlow && maxStep (r, 600 * blockSize, 740 * blockSize) < clickSlow,
                   "delay: ping-pong ligado e desligado sem estalo (canal R)"_u);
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
            full.setSync (true); full.setPingPong (true); full.setFilter (3000.0f, 150.0f); full.setModulation (1.0f, 0.6f);
            reportCpu ("delay completo (sync, ping-pong, filtros, modulação)"_u, cpuMicrosPerBlock ([&] (auto& c) { full.process (c.getOutputBlock(), 120.0); }));
        }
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
        {   // Delay: repetição em 100 ms e no sync (90 bpm, 1/4 = 666,67 ms)
            Delay fx; fx.prepare (spec); fx.setParameters (100.0f, 0.0f, 1.0f);
            const int at = (int) (0.2 * sr);
            auto y = render ([&] (auto& c) { fx.process (c.getOutputBlock()); }, impulseAt (at + (int) (0.3 * sr), at));
            const int p = argMax (y, at + 100, (int) y.size()) - at, expected = (int) std::lround (0.100 * sr);
            Delay sy; sy.prepare (spec); sy.setParameters (100.0f, 0.0f, 1.0f); sy.setSync (true); sy.setDivision (Delay::Division::quarter);
            auto y2 = render ([&] (auto& c) { sy.process (c.getOutputBlock(), 90.0); }, impulseAt (at + (int) (1.0 * sr), at));
            const int p2 = argMax (y2, at + 100, (int) y2.size()) - at, expected2 = (int) std::lround (60.0 / 90.0 * sr);
            check (std::abs (p - expected) <= 1 && std::abs (p2 - expected2) <= 1, tag + "delay: 100 ms em " + juce::String (p) + " (esperado " + juce::String (expected) + ") e sync 90 bpm 1/4 em " + juce::String (p2) + " (esperado " + juce::String (expected2) + ")");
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
}

int main()
{
    testClickDetectorWorks();
    testChorus();
    testPhaser();
    testTremolo();
    testDelay();
    testWah();
    testSampleRate (44100.0);
    testSampleRate (96000.0);

    std::cout << (failures == 0 ? "\nTodos os testes passaram." : "\nHá testes falhando."_u) << std::endl;
    return failures == 0 ? 0 : 1;
}
