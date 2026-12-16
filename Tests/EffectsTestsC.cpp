// Testes do reverb FDN (TBX-408): RT60 por tipo, pré-delay, abafamento, decorrelação L/R, estabilidade,
// sem estalo e CPU por bloco de 128 amostras a 48 kHz.
// Rodar: cmake --build build --target TimbrexEffectsTestsC && ctest --test-dir build -R EffectsTestsC

#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>

#include "Text.h"

#include "dsp/FdnReverb.h"
#include "dsp/MixLaw.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <vector>

namespace
{
    double sr = 48000.0;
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
    using Type = FdnReverb::Type;

    bool finiteAndBounded (const Signal& v, float limit = 50.0f)
    {
        for (auto s : v)
            if (! std::isfinite (s) || std::abs (s) > limit)
                return false;
        return true;
    }

    float rms (const Signal& v, size_t from, size_t to)
    {
        double acc = 0.0;
        for (size_t i = from; i < std::min (to, v.size()); ++i) acc += (double) v[i] * v[i];
        return (float) std::sqrt (acc / (double) std::max<size_t> (1, to - from));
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

    Signal impulse (int n)
    {
        Signal x ((size_t) n, 0.0f);
        x[0] = 1.0f;
        return x;
    }

    /** Reverb pronto: prepara, aplica `setup` e faz reset() para os valores valerem de imediato. */
    template <class Setup>
    FdnReverb makeFx (Setup&& setup, double rate = 0.0)
    {
        FdnReverb fx;
        fx.prepare ({ rate > 0.0 ? rate : sr, (juce::uint32) blockSize, 2 });
        setup (fx);
        fx.reset();
        return fx;
    }

    /** Processa em blocos de 128, estéreo (L e R recebem a mesma entrada). Devolve L; R em `right`.
        `onBlock` roda antes de cada bloco. */
    Signal render (FdnReverb& fx, const Signal& in, Signal* right = nullptr, std::function<void (int)> onBlock = {}, const Signal* inRight = nullptr)
    {
        juce::ScopedNoDenormals noDenormals;
        juce::AudioBuffer<float> buf (2, blockSize);
        Signal out (in.size());
        if (right != nullptr)
            right->assign (in.size(), 0.0f);

        int blockIndex = 0;
        for (size_t pos = 0; pos < in.size(); pos += blockSize, ++blockIndex)
        {
            const int n = (int) std::min<size_t> (blockSize, in.size() - pos);
            for (int ch = 0; ch < 2; ++ch)
            {
                const Signal& src = ch == 1 && inRight != nullptr ? *inRight : in;
                std::copy (src.begin() + (long) pos, src.begin() + (long) pos + n, buf.getWritePointer (ch));
            }

            if (onBlock)
                onBlock (blockIndex);

            juce::dsp::AudioBlock<float> ab (buf);
            auto sub = ab.getSubBlock (0, (size_t) n);
            juce::dsp::ProcessContextReplacing<float> ctx (sub);
            fx.process (ctx);

            std::copy (buf.getReadPointer (0), buf.getReadPointer (0) + n, out.begin() + (long) pos);
            if (right != nullptr)
                std::copy (buf.getReadPointer (1), buf.getReadPointer (1) + n, right->begin() + (long) pos);
        }
        return out;
    }

    /** Entrada estéreo com L e R diferentes. Devolve L; R em `right`. */
    Signal renderStereo (FdnReverb& fx, const Signal& inL, const Signal& inR, Signal& right)
    {
        return render (fx, inL, &right, {}, &inR);
    }

    double energy (const Signal& v, size_t from, size_t to)
    {
        double acc = 0.0;
        for (size_t i = from; i < std::min (to, v.size()); ++i) acc += (double) v[i] * v[i];
        return acc;
    }

    /** Resposta ao impulso só do wet: use com mix 100% (na lei do mix, o original some em 100%). */
    Signal wetImpulse (FdnReverb& fx, double seconds, Signal* right = nullptr)
    {
        return render (fx, impulse ((int) (seconds * sr)), right);
    }

    /** RT60 (s) dos graves (h passa por dois passa-baixas de 500 Hz): é o que o tamanho define, sem o
        abafamento. Integração de Schroeder, ajuste entre -5 e -25 dB extrapolado (T20 x 3). */
    float rt60 (Signal h)
    {
        const float a = std::exp (-2.0f * pi * 500.0f / (float) sr);
        for (int pass = 0; pass < 2; ++pass)
        {
            float z = 0.0f;
            for (auto& s : h) { z = s + a * (z - s); s = z; }
        }
        std::vector<double> edc (h.size());
        double acc = 0.0;
        for (size_t i = h.size(); i-- > 0;) { acc += (double) h[i] * h[i]; edc[i] = acc; }
        auto timeAt = [&] (double db)
        {
            for (size_t i = 0; i < edc.size(); ++i)
                if (10.0 * std::log10 (edc[i] / edc[0] + 1.0e-30) <= db)
                    return (double) i / sr;
            return (double) h.size() / sr;
        };
        return (float) (3.0 * (timeAt (-25.0) - timeAt (-5.0)));
    }

    /** Primeira amostra com |h| > limiar. */
    int firstArrival (const Signal& h, float threshold = 1.0e-4f)
    {
        for (size_t i = 0; i < h.size(); ++i)
            if (std::abs (h[i]) > threshold) return (int) i;
        return -1;
    }

    float correlation (const Signal& a, const Signal& b, size_t from, size_t to)
    {
        double ab = 0.0, aa = 0.0, bb = 0.0;
        for (size_t i = from; i < to; ++i) { ab += (double) a[i] * b[i]; aa += (double) a[i] * a[i]; bb += (double) b[i] * b[i]; }
        return (float) (ab / std::sqrt (aa * bb + 1.0e-30));
    }

    /** Energia do espectro de h entre lo e hi Hz (FFT de 2^16 a partir da amostra `from`). */
    double bandEnergy (const Signal& h, size_t from, float lo, float hi)
    {
        constexpr int order = 16;
        const int n = 1 << order;
        juce::dsp::FFT fft (order);
        Signal d ((size_t) n * 2, 0.0f);
        std::copy (h.begin() + (long) from, h.begin() + (long) std::min (h.size(), from + (size_t) n), d.begin());
        fft.performFrequencyOnlyForwardTransform (d.data());
        double e = 0.0;
        for (int k = (int) std::lround (lo * n / sr); k <= (int) std::lround (hi * n / sr); ++k)
            e += (double) d[(size_t) k] * d[(size_t) k];
        return e;
    }

    float maxStep (const Signal& v, size_t from, size_t to)
    {
        float m = 0.0f;
        for (size_t i = std::max<size_t> (from, 1); i < std::min (to, v.size()); ++i)
            m = std::max (m, std::abs (v[i] - v[i - 1]));
        return m;
    }

    double cpuMicrosPerBlock (FdnReverb& fx, std::function<void (int)> perBlock = {})
    {
        juce::ScopedNoDenormals noDenormals;
        juce::AudioBuffer<float> buf (2, blockSize);
        juce::Random rnd (7);
        float refill[blockSize];
        for (int i = 0; i < blockSize; ++i)
            refill[i] = 0.3f * (rnd.nextFloat() * 2.0f - 1.0f);
        juce::dsp::AudioBlock<float> ab (buf);

        auto run = [&] (int index, bool timed) -> double
        {
            for (int ch = 0; ch < 2; ++ch)
                std::copy (refill, refill + blockSize, buf.getWritePointer (ch));
            if (perBlock) perBlock (index);
            juce::dsp::ProcessContextReplacing<float> ctx (ab);
            const auto t0 = std::chrono::steady_clock::now();
            fx.process (ctx);
            return timed ? std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - t0).count() : 0.0;
        };
        for (int i = 0; i < 2000; ++i) run (i, false);
        constexpr int blocks = 20000;
        double total = 0.0;
        for (int i = 0; i < blocks; ++i) total += run (i, true);
        return total / blocks;
    }

    void reportCpu (const juce::String& name, double micros)
    {
        const double budget = 1.0e6 * blockSize / sr;
        std::cout << "  CPU " << name << ": " << juce::String (micros, 2).toRawUTF8() << " us/bloco ("
                  << juce::String (100.0 * micros / budget, 2).toRawUTF8() << "% do orçamento de "_u
                  << juce::String (budget, 0).toRawUTF8() << " us)" << std::endl;
        check (micros < 0.10 * budget, name + ": CPU < 10% do orçamento do bloco"_u);
    }

    const char* typeName (Type t) { return t == Type::room ? "sala" : t == Type::hall ? "salao" : "placa"; }
    const Type allTypes[] { Type::room, Type::hall, Type::plate };

    // ------------------------------------------------------------------------------------
    void testRt60()
    {
        std::cout << "RT60 por tipo (impulso, mix 1, abafamento 0)" << std::endl;
        float measured[3] {};
        for (int t = 0; t < 3; ++t)
        {
            auto fx = makeFx ([&] (FdnReverb& r) { r.setType (allTypes[t]); r.setMix (1.0f); r.setDamping (0.0f); r.setSize (0.5f); });
            const float rt = rt60 (wetImpulse (fx, 14.0));
            measured[t] = rt;
            const float nominal = FdnReverb::rt60Seconds (allTypes[t], 0.5f);
            std::cout << "  " << typeName (allTypes[t]) << ": RT60 medido " << juce::String (rt, 2).toRawUTF8() << " s, nominal "
                      << juce::String (nominal, 2).toRawUTF8() << " s" << std::endl;
            check (std::abs (rt / nominal - 1.0f) < 0.15f, juce::String (typeName (allTypes[t])) + ": RT60 medido dentro de 15% do nominal"_u);
        }
        check (measured[0] < measured[2] && measured[2] < measured[1], "ordem: sala < placa < salao");

        for (float size : { 0.0f, 1.0f })
        {
            auto fx = makeFx ([&] (FdnReverb& r) { r.setType (Type::hall); r.setMix (1.0f); r.setDamping (0.0f); r.setSize (size); });
            const float rt = rt60 (wetImpulse (fx, 16.0));
            const float nominal = FdnReverb::rt60Seconds (Type::hall, size);
            std::cout << "  salao tamanho " << juce::String (size, 1).toRawUTF8() << ": RT60 medido " << juce::String (rt, 2).toRawUTF8()
                      << " s, nominal " << juce::String (nominal, 2).toRawUTF8() << " s" << std::endl;
            check (std::abs (rt / nominal - 1.0f) < 0.15f, "salao: RT60 acompanha o tamanho (dentro de 15%)"_u);
        }
    }

    void testPreDelay()
    {
        std::cout << "Pré-delay" << std::endl;
        for (auto t : allTypes)
        {
            int base = 0;
            bool ok = true;
            juce::String detail;
            for (float ms : { 0.0f, 50.0f, 200.0f })
            {
                auto fx = makeFx ([&] (FdnReverb& r) { r.setType (t); r.setMix (1.0f); r.setPreDelay (ms); });
                const int arrival = firstArrival (wetImpulse (fx, 1.0));
                if (ms == 0.0f) base = arrival;
                const int expected = (int) std::lround (ms * sr / 1000.0);
                ok = ok && arrival >= 0 && std::abs ((arrival - base) - expected) <= 8;   // a modulação das linhas move a 1ª reflexão alguns samples (salão: 4)
                detail << " " << juce::String (ms, 0) << " ms -> +" << (arrival - base) << " amostras (esperado " << expected << ")";
            }
            check (ok, juce::String (typeName (t)) + ": o wet chega atrasado pelo pré-delay (tolerância 8 amostras = 0,17 ms, a modulação das linhas):"_u + detail);
        }
    }

    void testDamping()
    {
        std::cout << "Abafamento" << std::endl;
        for (auto t : allTypes)
        {
            double ratio[2] {};
            for (int i = 0; i < 2; ++i)
            {
                auto fx = makeFx ([&] (FdnReverb& r) { r.setType (t); r.setMix (1.0f); r.setDamping (i == 0 ? 0.0f : 1.0f); });
                const auto h = wetImpulse (fx, 3.0);
                const size_t from = (size_t) (0.2 * sr);   // cauda, depois das primeiras reflexões
                ratio[i] = bandEnergy (h, from, 6000.0f, 12000.0f) / bandEnergy (h, from, 200.0f, 1000.0f);
            }
            const double dropDb = 10.0 * std::log10 (ratio[1] / ratio[0]);
            check (dropDb < -10.0, juce::String (typeName (t)) + ": agudos da cauda caem " + juce::String (-dropDb, 1) + " dB do abafamento 0 para 1 (mínimo 10 dB)"_u);
        }
    }

    void testStereoDecorrelation()
    {
        std::cout << "Estéreo decorrelacionado"_u << std::endl;
        for (auto t : allTypes)
        {
            auto fx = makeFx ([&] (FdnReverb& r) { r.setType (t); r.setMix (1.0f); });
            Signal right;
            const auto left = wetImpulse (fx, 2.0, &right);
            const float c = correlation (left, right, (size_t) (0.05 * sr), (size_t) (1.5 * sr));
            check (std::abs (c) < 0.2f && rms (left, 0, left.size()) > 1.0e-4f, juce::String (typeName (t)) + ": correlação L/R da cauda " + juce::String (c, 3) + " (|c| < 0,2)"_u);
        }
        {   // a entrada mono-compatível: L e R de entrada iguais, saídas diferentes
            auto fx = makeFx ([&] (FdnReverb& r) { r.setMix (1.0f); });
            Signal right;
            const auto left = render (fx, noise (24000, 0.5f), &right);
            check (left != right, "L e R de saída diferem com entrada igual nos dois canais"_u);
        }
    }

    // Entrada em L e R separados (o reverb não soma mais em mono): um som só em L começa a cauda em L e se espalha.
    void testStereoInput()
    {
        std::cout << "Entrada estéreo (L e R separados)"_u << std::endl;
        const Signal silence ((size_t) (2 * sr), 0.0f);
        for (auto t : allTypes)
        {   // impulso só em L, mix 100%: no início da cauda L > R; depois a energia se espalha
            auto fx = makeFx ([&] (FdnReverb& r) { r.setType (t); r.setMix (1.0f); });
            Signal right;
            const auto left = renderStereo (fx, impulse ((int) (2 * sr)), silence, right);
            const size_t a = (size_t) (0.05 * sr), b = (size_t) (1.2 * sr), c = (size_t) (1.7 * sr);
            const double early = std::min (60.0, 10.0 * std::log10 (energy (left, 0, a) / (energy (right, 0, a) + 1.0e-30)));
            const double late = 10.0 * std::log10 (energy (left, b, c) / (energy (right, b, c) + 1.0e-30));
            check (early > 6.0, juce::String (typeName (t)) + ": impulso só em L: energia L/R nos primeiros 50 ms = "_u + juce::String (early, 1) + " dB (mínimo 6; limitado a 60: R fica em silêncio até a primeira volta)"_u);
            check (std::abs (late) < 3.0, juce::String (typeName (t)) + ": impulso só em L: energia L/R entre 1,2 e 1,7 s = "_u + juce::String (late, 1) + " dB (espalhou, |x| < 3)"_u);
        }
        {   // ruído só em L, mix 100%: R não é silencioso
            auto fx = makeFx ([&] (FdnReverb& r) { r.setMix (1.0f); });
            Signal right;
            const auto in = noise ((int) (6 * sr), 0.3f);
            const auto left = renderStereo (fx, in, Signal (in.size(), 0.0f), right);
            const size_t from = (size_t) (2 * sr);
            const float db = 20.0f * std::log10 (rms (right, from, right.size()) / rms (left, from, left.size()));
            check (db > -12.0f && rms (right, from, right.size()) > 1.0e-3f, "ruído só em L: RMS de R / RMS de L = "_u + juce::String (db, 2) + " dB (R não fica mudo, > -12; as linhas pares recebem a entrada direta)"_u);
        }
        {   // ping-pong: rajadas de ruído de 100 ms alternando L e R a cada 400 ms. Separação = energia do canal ativo / do outro, em 150 ms
            const int n = (int) (8 * sr), burst = (int) (0.1 * sr), period = (int) (0.4 * sr);
            Signal inL ((size_t) n, 0.0f), inR ((size_t) n, 0.0f);
            const auto src = noise (n, 0.3f, 5);
            for (int k = 0, i = 0; i + burst < n; i += period, ++k)
                std::copy (src.begin() + i, src.begin() + i + burst, (k % 2 == 0 ? inL : inR).begin() + i);
            for (const float mix : { 0.5f, 0.75f, 1.0f })
            {
                auto fx = makeFx ([&] (FdnReverb& r) { r.setMix (mix); });
                Signal right;
                const auto left = renderStereo (fx, inL, inR, right);
                double active = 0.0, other = 0.0;
                for (int k = 0, i = 0; i + (int) (0.15 * sr) < n; i += period, ++k)
                {
                    const auto& on = k % 2 == 0 ? left : right;
                    const auto& off = k % 2 == 0 ? right : left;
                    active += energy (on, (size_t) i, (size_t) (i + 0.15 * sr));
                    other += energy (off, (size_t) i, (size_t) (i + 0.15 * sr));
                }
                const double sepDb = 10.0 * std::log10 (active / other);
                // com o reverb somando em mono, a separação em 75% era 1,6 dB e em 100% 0,1 dB (medido antes desta mudança)
                const double minDb = 8.0;   // medido: 15,8 / 12,2 / 11,9 dB em mix 50 / 75 / 100%
                check (sepDb > minDb, "ping-pong através do reverb, mix "_u + juce::String (mix * 100.0f, 0) + "%: separação L/R = " + juce::String (sepDb, 2) + " dB (mínimo " + juce::String (minDb, 0) + ")"_u);
            }
        }
        {   // 1 canal continua funcionando
            FdnReverb fx;
            fx.prepare ({ sr, (juce::uint32) blockSize, 1 });
            fx.setMix (1.0f);
            fx.reset();
            juce::AudioBuffer<float> buf (1, blockSize);
            bool ok = true;
            const auto in = noise ((int) (2 * sr), 0.3f);
            double acc = 0.0;
            for (size_t pos = 0; pos + blockSize <= in.size(); pos += blockSize)
            {
                std::copy (in.begin() + (long) pos, in.begin() + (long) pos + blockSize, buf.getWritePointer (0));
                juce::dsp::AudioBlock<float> ab (buf);
                juce::dsp::ProcessContextReplacing<float> ctx (ab);
                fx.process (ctx);
                for (int i = 0; i < blockSize; ++i) { ok = ok && std::isfinite (buf.getSample (0, i)); acc += (double) buf.getSample (0, i) * buf.getSample (0, i); }
            }
            check (ok && acc > 1.0, "1 canal: saída finita e com sinal"_u);
        }
    }

    void testEnergyAndLevel()
    {
        std::cout << "Nível e mix"_u << std::endl;
        const Signal in = noise ((int) (6 * sr), 0.3f);
        {   // normalização do wet: com ruído branco contínuo e mix 100% (só o wet) o RMS é o da entrada, +-1,1 dB,
            // em todos os tipos, tamanhos e abafamentos (L e R)
            const Signal noiseIn = noise ((int) (10 * sr), 0.3f);
            const size_t from = (size_t) (6 * sr);
            const float inRms = rms (noiseIn, from, noiseIn.size());
            for (auto t : allTypes)
            {
                float lo = 99.0f, hi = -99.0f, loDef = 99.0f, hiDef = -99.0f;
                for (const float size : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
                    for (const float damp : { 0.0f, 0.4f, 1.0f })
                    {
                        auto fx = makeFx ([&] (FdnReverb& r) { r.setType (t); r.setMix (1.0f); r.setSize (size); r.setDamping (damp); });
                        Signal left, right;
                        left = render (fx, noiseIn, &right);
                        for (const Signal* ch : { &left, &right })
                        {
                            const float db = 20.0f * std::log10 (rms (*ch, from, ch->size()) / inRms);
                            lo = std::min (lo, db); hi = std::max (hi, db);
                            if (damp == 0.4f) { loDef = std::min (loDef, db); hiDef = std::max (hiDef, db); }
                        }
                    }
                check (lo > -1.1f && hi < 1.1f, juce::String (typeName (t)) + ": RMS do wet / entrada em ruído branco, 5 tamanhos x 3 abafamentos, L e R: "
                       + juce::String (lo, 2) + " a " + juce::String (hi, 2) + " dB (abafamento 0,4: " + juce::String (loDef, 2) + " a " + juce::String (hiDef, 2) + " dB; +-1,1)");
            }
        }
        {   // lei do mix: o original (impulso, amostra 0) e o wet (ruído, relativo ao wet em mix 100%) em cada mix
            struct Case { float mix, dryExpected, wetExpectedDb; };
            const Case cases[] { { 0.1f, 1.0f, -28.0f }, { 0.25f, 1.0f, -12.0f }, { 0.5f, 1.0f, 0.0f }, { 0.75f, 0.25f, 0.0f }, { 1.0f, 0.0f, 0.0f } };
            auto fullFx = makeFx ([&] (FdnReverb& r) { r.setMix (1.0f); });
            const auto wetFull = render (fullFx, in);
            bool ok = true;
            juce::String detail;
            for (auto& c : cases)
            {
                auto fx = makeFx ([&] (FdnReverb& r) { r.setMix (c.mix); });
                const float dryGot = render (fx, impulse ((int) (0.1 * sr)))[0];
                auto fx2 = makeFx ([&] (FdnReverb& r) { r.setMix (c.mix); });
                auto y = render (fx2, in);
                for (size_t i = 0; i < y.size(); ++i) y[i] -= dryGot * in[i];   // só o wet
                const float wetDb = 20.0f * std::log10 (std::max (rms (y, 0, y.size()), 1.0e-9f) / rms (wetFull, 0, wetFull.size()));
                ok = ok && std::abs (dryGot - c.dryExpected) < 0.002f && std::abs (wetDb - c.wetExpectedDb) < 0.1f;
                detail << " " << juce::String (c.mix * 100.0f, 0) << "%: original " << juce::String (dryGot, 3) << ", efeito " << juce::String (wetDb, 1) << " dB;";
            }
            check (ok, "lei do mix (original em ganho; efeito em dB rel. ao mix 100%; esperado 1/-28, 1/-12, 1/0, 0,25/0, 0/0):"_u + detail);
        }
        {   // mix 50%: com ruído branco contínuo o efeito (a cauda) tem o mesmo RMS do original, em cada tipo
            const Signal noiseIn = noise ((int) (10 * sr), 0.3f);
            const size_t from = (size_t) (6 * sr);
            for (auto t : allTypes)
            {
                auto fx = makeFx ([&] (FdnReverb& r) { r.setType (t); r.setMix (0.5f); });
                auto y = render (fx, noiseIn);
                for (size_t i = 0; i < y.size(); ++i) y[i] -= noiseIn[i];   // sobra só o wet (original em ganho 1)
                const float db = 20.0f * std::log10 (rms (y, from, y.size()) / rms (noiseIn, from, noiseIn.size()));
                check (std::abs (db) < 1.5f, juce::String (typeName (t)) + ": mix 50%, RMS do efeito / original = " + juce::String (db, 2) + " dB (+-1,5)");
            }
        }
        {   // mix 0: saída idêntica à entrada, bit a bit
            auto fx = makeFx ([&] (FdnReverb& r) { r.setMix (0.0f); });
            check (render (fx, in) == in, "mix 0: saída idêntica à entrada (bit a bit)"_u);
        }
        {   // a cauda antiga não volta quando o mix sobe de novo
            auto fx = makeFx ([&] (FdnReverb& r) { r.setMix (1.0f); });
            render (fx, noise ((int) sr, 0.5f));
            fx.setMix (0.0f);
            render (fx, Signal ((size_t) sr, 0.0f));
            fx.setMix (1.0f);
            const auto y = render (fx, Signal ((size_t) sr, 0.0f));
            check (rms (y, 0, y.size()) == 0.0f, "mix 0 e depois 1: sem cauda velha (silêncio exato)"_u);
        }
    }

    void testStability()
    {
        std::cout << "Estabilidade" << std::endl;
        {   // seno a 0 dBFS com decaimento máximo por muitos segundos
            for (auto t : allTypes)
            {
                auto fx = makeFx ([&] (FdnReverb& r) { r.setType (t); r.setMix (1.0f); r.setSize (1.0f); r.setDamping (0.0f); r.setPreDelay (200.0f); });
                Signal right;
                const auto y = render (fx, sine ((int) (30 * sr), 220.0f, 1.0f), &right);
                check (finiteAndBounded (y) && finiteAndBounded (right) && rms (y, (size_t) (20 * sr), y.size()) > 0.1f,
                       juce::String (typeName (t)) + ": seno 0 dBFS por 30 s com tamanho máximo sem NaN/Inf, sem explodir"_u);
            }
        }
        {   // ruído a 0 dBFS com parâmetros aleatórios nos extremos a cada bloco
            auto fx = makeFx ([&] (FdnReverb& r) { r.setMix (1.0f); });
            juce::Random rnd (21);
            const auto y = render (fx, noise ((int) (30 * sr), 1.0f), nullptr, [&] (int)
            {
                fx.setType ((Type) rnd.nextInt (3));
                fx.setSize (rnd.nextBool() ? 1.0f : rnd.nextBool() ? 0.0f : rnd.nextFloat());
                fx.setDamping (rnd.nextBool() ? 0.0f : rnd.nextFloat());
                fx.setPreDelay (rnd.nextBool() ? 200.0f : rnd.nextFloat() * 200.0f);
                fx.setMix (rnd.nextBool() ? 1.0f : rnd.nextFloat());
            });
            check (finiteAndBounded (y), "ruído 0 dBFS, tipo/tamanho/abafamento/pré-delay/mix aleatórios por 30 s: sem NaN/Inf"_u);
        }
        {   // valores fora da faixa e NaN
            auto fx = makeFx ([&] (FdnReverb& r) { r.setMix (1.0f); });
            fx.setSize (1.0e9f); fx.setDamping (-5.0f); fx.setPreDelay (1.0e9f); fx.setMix (std::nanf (""));
            fx.setType ((Type) 7);
            const auto y = render (fx, noise ((int) (2 * sr), 1.0f));
            check (finiteAndBounded (y), "parâmetros fora da faixa e NaN: saída finita"_u);
        }
        {   // a cauda morre: depois do ruído, silêncio. O RT60 do salão máximo é 6 s, então 20 s dão -200 dB.
            auto fx = makeFx ([&] (FdnReverb& r) { r.setType (Type::hall); r.setMix (1.0f); r.setSize (1.0f); });
            Signal in = noise ((int) (2 * sr), 1.0f);
            in.resize ((size_t) (22 * sr), 0.0f);
            const auto y = render (fx, in);
            check (rms (y, (size_t) (20 * sr), y.size()) < 1.0e-5f, "cauda do salão máximo decai para o silêncio em 20 s"_u);
        }
        {   // 1 canal
            auto fx = makeFx ([&] (FdnReverb& r) { r.setMix (0.5f); });
            juce::AudioBuffer<float> mono (1, blockSize);
            bool ok = true;
            for (int b = 0; b < 400; ++b)
            {
                for (int i = 0; i < blockSize; ++i) mono.setSample (0, i, 0.5f * std::sin (0.1f * (float) (i + b * blockSize)));
                juce::dsp::AudioBlock<float> ab (mono);
                juce::dsp::ProcessContextReplacing<float> ctx (ab);
                fx.process (ctx);
                for (int i = 0; i < blockSize; ++i) ok = ok && std::isfinite (mono.getSample (0, i));
            }
            check (ok, "bloco mono (1 canal): saída finita"_u);
        }
    }

    // ------------------------------------------------------------------------------------
    // Seno de 100 Hz com 0,2: passo natural ~0,0026. O limite escala com o ganho do wet: o passo de uma troca de tipo ou
    // tamanho cresce com o nível do wet (no mix 0,3 o wet é 0,36; do mix 0,5 em diante é 1, ~2,8x). Limite = clickLimit x
    // wet(mix inicial) / wet(0,3). Não dá para comparar com o passo "assentado" do mesmo sinal: o seno através do reverb cai
    // em ressonâncias e anti-ressonâncias da cauda, então o nível assentado varia de 0,002 a 0,008 de uma configuração a outra.
    constexpr float clickLimit = 0.012f;

    struct ClickStep { int block; std::function<void (FdnReverb&)> apply; juce::String name; };

    float clickLimitFor (float mix) { return clickLimit * MixLaw::wet (mix) / MixLaw::wet (0.3f); }

    void clickTest (Type start, const std::vector<ClickStep>& steps, float startMix = 0.3f)
    {
        const float limit = clickLimitFor (startMix);
        const auto tag = " [mix inicial " + juce::String (startMix, 1) + "]";
        auto fx = makeFx ([&] (FdnReverb& r) { r.setType (start); r.setMix (startMix); r.setSize (0.5f); r.setDamping (0.4f); });
        const auto in = sine ((int) (17 * sr), 100.0f, 0.2f);
        const auto y = render (fx, in, nullptr, [&] (int b) { for (auto& st : steps) if (st.block == b) st.apply (fx); });
        const float base = maxStep (y, (size_t) (3 * sr), (size_t) steps.front().block * blockSize);
        check (base < limit, "sem mexer" + tag + ": passo máx "_u + juce::String (base, 4) + " < " + juce::String (limit, 3));
        for (auto& st : steps)
        {
            const float m = maxStep (y, (size_t) st.block * blockSize, (size_t) (st.block + 500) * blockSize);
            check (m < limit, st.name + tag + ": passo máx "_u + juce::String (m, 4) + " < " + juce::String (limit, 3));
        }
    }

    void testClicks()
    {
        std::cout << "Sem estalo" << std::endl;
        {   // controle: o detector enxerga um corte brusco do wet
            Signal s = sine (4800, 100.0f, 0.2f);
            for (size_t i = 2460; i < s.size(); ++i) s[i] += 0.1f;
            check (maxStep (s, 0, s.size()) > 2.0f * clickLimit, "controle: o detector de estalo enxerga um degrau");
            check (maxStep (s, 0, s.size()) > 2.0f * clickLimitFor (1.0f), "controle: o limite escalado do mix 1,0 também enxerga o degrau"_u);
        }
        const int b0 = 1200;   // 3,2 s: a cauda do seno já está estável
        for (const float startMix : { 0.3f, 0.5f, 1.0f })
        {
            clickTest (Type::hall, {
                { b0,        [] (FdnReverb& r) { r.setSize (1.0f); },       "tamanho 0,5 -> 1" },
                { b0 + 700, [] (FdnReverb& r) { r.setSize (0.0f); },       "tamanho 1 -> 0" },
                { b0 + 1400, [] (FdnReverb& r) { r.setDamping (1.0f); },    "abafamento 0,4 -> 1" },
                { b0 + 2100, [] (FdnReverb& r) { r.setPreDelay (150.0f); }, "pré-delay 0 -> 150 ms"_u },
                { b0 + 2800, [] (FdnReverb& r) { r.setMix (1.0f); },        "mix -> 1 (cruza os 50%)"_u },
                { b0 + 3500, [] (FdnReverb& r) { r.setMix (0.0f); },        "mix 1 -> 0" },
                { b0 + 4200, [] (FdnReverb& r) { r.setMix (0.3f); },        "mix 0 -> 0,3" } }, startMix);
            clickTest (Type::room, {
                { b0,        [] (FdnReverb& r) { r.setType (Type::hall); },  "tipo sala -> salao" },
                { b0 + 1000, [] (FdnReverb& r) { r.setType (Type::plate); }, "tipo salao -> placa" },
                { b0 + 2000, [] (FdnReverb& r) { r.setType (Type::room); },  "tipo placa -> sala" },
                { b0 + 3000, [] (FdnReverb& r) { r.setType (Type::hall); r.setType (Type::plate); r.setType (Type::room); r.setType (Type::hall); }, "vários tipos no mesmo bloco"_u },
                { b0 + 3050, [] (FdnReverb& r) { r.setType (Type::plate); }, "tipo trocado no meio da troca anterior" } }, startMix);
        }
    }

    void testCpu()
    {
        std::cout << "CPU (bloco de 128 amostras, estéreo, 48 kHz)" << std::endl;
        for (auto t : allTypes)
        {
            auto fx = makeFx ([&] (FdnReverb& r) { r.setType (t); r.setMix (0.5f); r.setSize (1.0f); r.setPreDelay (80.0f); });
            reportCpu (juce::String ("reverb ") + typeName (t) + " (tamanho 1, pré-delay 80 ms)", cpuMicrosPerBlock (fx));
        }
        {
            auto fx = makeFx ([&] (FdnReverb& r) { r.setMix (0.5f); });
            reportCpu ("reverb com parâmetros mexendo a cada bloco"_u, cpuMicrosPerBlock (fx, [&] (int b)
            {
                fx.setSize (0.5f + 0.5f * std::sin (0.01f * (float) b));
                fx.setDamping (0.5f + 0.5f * std::sin (0.013f * (float) b));
                fx.setPreDelay (50.0f + 50.0f * std::sin (0.007f * (float) b));
            }));
        }
        {
            auto fx = makeFx ([&] (FdnReverb& r) { r.setMix (0.0f); });
            reportCpu ("reverb com mix 0 (parado)"_u, cpuMicrosPerBlock (fx));
        }
    }

    void testSampleRate (double rate)
    {
        sr = rate;
        std::cout << "Taxa de " << juce::String (rate, 0).toRawUTF8() << " Hz" << std::endl;
        auto fx = makeFx ([&] (FdnReverb& r) { r.setType (Type::hall); r.setMix (1.0f); r.setDamping (0.0f); }, rate);
        const float rt = rt60 (wetImpulse (fx, 14.0));
        const float nominal = FdnReverb::rt60Seconds (Type::hall, 0.5f);
        check (std::abs (rt / nominal - 1.0f) < 0.15f, "salao: RT60 " + juce::String (rt, 2) + " s, nominal " + juce::String (nominal, 2) + " s (15%)"_u);
        auto fx2 = makeFx ([&] (FdnReverb& r) { r.setMix (1.0f); r.setSize (1.0f); r.setPreDelay (200.0f); }, rate);
        check (finiteAndBounded (render (fx2, noise ((int) (4 * sr), 1.0f))), "ruído 0 dBFS, tamanho e pré-delay máximos: sem NaN/Inf"_u);
        sr = 48000.0;
    }
}

int main()
{
    testRt60();
    testPreDelay();
    testDamping();
    testStereoDecorrelation();
    testStereoInput();
    testEnergyAndLevel();
    testStability();
    testClicks();
    testCpu();
    testSampleRate (44100.0);
    testSampleRate (96000.0);

    std::cout << (failures == 0 ? "\nTodos os testes passaram." : "\nHá testes falhando."_u) << std::endl;
    return failures == 0 ? 0 : 1;
}
