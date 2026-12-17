// Testes do reverb (TBX-408, TBX-413): RT60 por tipo, pré-delay, Low e High Damp, Mod, caráter de cada tipo,
// decorrelação L/R, estabilidade, sem estalo e CPU por bloco de 128 amostras a 48 kHz.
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

    /** RT60 (s) dos graves (h passa por dois passa-baixas de 500 Hz): com Low e High Damp 0 é o que o Decay define, sem o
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

    const char* typeName (Type t) { return t == Type::room ? "sala" : t == Type::hall ? "salao" : t == Type::plate ? "placa" : "mola"; }
    const Type allTypes[] { Type::room, Type::hall, Type::plate, Type::spring };

    /** h filtrado entre lo e hi Hz (passa-altas e passa-baixas Butterworth de 2ª ordem, duas vezes cada). */
    Signal bandPass (Signal h, float lo, float hi)
    {
        using C = juce::dsp::IIR::Coefficients<float>;
        for (auto coefs : { C::makeHighPass (sr, lo), C::makeHighPass (sr, lo), C::makeLowPass (sr, hi), C::makeLowPass (sr, hi) })
        {
            juce::dsp::IIR::Filter<float> f (coefs);
            for (auto& s : h) s = f.processSample (s);
        }
        return h;
    }

    /** RT60 (s) por Schroeder, ajuste entre -5 e -25 dB (T20 x 3). */
    float rt60Of (const Signal& h)
    {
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

    /** Densidade de eco normalizada (Abel e Huang 2006) em [from, to): fração das amostras acima do desvio padrão
        da janela, dividida pela de uma gaussiana (0,3173). ~1 = denso como ruído; perto de 0 = reflexões isoladas. */
    float echoDensity (const Signal& h, size_t from, size_t to)
    {
        double acc = 0.0;
        for (size_t i = from; i < to; ++i) acc += (double) h[i] * h[i];
        const double sd = std::sqrt (acc / (double) (to - from));
        int above = 0;
        for (size_t i = from; i < to; ++i) above += std::abs (h[i]) > sd ? 1 : 0;
        return (float) ((double) above / (double) (to - from) / 0.3173);
    }

    /** Instante (ms) do máximo do envelope de energia (janelas de 5 ms) nos primeiros 300 ms. */
    float envelopePeakMs (const Signal& h)
    {
        const size_t w = (size_t) (0.005 * sr);
        double best = -1.0;
        size_t at = 0;
        for (size_t i = 0; i + w < (size_t) (0.3 * sr); i += w)
            if (const double e = energy (h, i, i + w); e > best) { best = e; at = i; }
        return (float) (1000.0 * (double) at / sr);
    }

    /** Instante (ms) em que |x| passa de 20% do seu máximo nos primeiros 200 ms: a chegada de uma banda. */
    float onsetMs (const Signal& x)
    {
        const size_t n = std::min (x.size(), (size_t) (0.2 * sr));
        float peak = 0.0f;
        for (size_t i = 0; i < n; ++i) peak = std::max (peak, std::abs (x[i]));
        for (size_t i = 0; i < n; ++i)
            if (std::abs (x[i]) > 0.2f * peak) return (float) (1000.0 * (double) i / sr);
        return -1.0f;
    }

    /** Reflexões separadas: máximos locais de |h| acima de 5% do máximo, em [from, to). */
    int reflections (const Signal& h, size_t from, size_t to)
    {
        float peak = 0.0f;
        for (size_t i = from; i < to; ++i) peak = std::max (peak, std::abs (h[i]));
        int count = 0;
        for (size_t i = from + 1; i + 1 < to; ++i)
            if (std::abs (h[i]) > 0.05f * peak && std::abs (h[i]) > std::abs (h[i - 1]) && std::abs (h[i]) >= std::abs (h[i + 1])) ++count;
        return count;
    }

    /** Centro de energia (ms) de h entre 0 e `toMs`. */
    float energyCentroidMs (const Signal& h, float toMs)
    {
        double num = 0.0, den = 0.0;
        for (size_t i = 0; i < (size_t) (toMs * 0.001 * sr); ++i) { num += (double) i * h[i] * h[i]; den += (double) h[i] * h[i]; }
        return (float) (1000.0 * num / (den + 1.0e-30) / sr);
    }

    /** Espectro de potência com janela de Hann (2^16 pontos a partir de `from`); devolve a potência por bin. */
    std::vector<double> powerSpectrum (const Signal& x, size_t from)
    {
        constexpr int order = 16;
        const int n = 1 << order;
        juce::dsp::FFT fft (order);
        Signal d ((size_t) n * 2, 0.0f);
        for (int i = 0; i < n && from + (size_t) i < x.size(); ++i)
            d[(size_t) i] = x[from + (size_t) i] * (0.5f - 0.5f * std::cos (2.0f * pi * (float) i / (float) n));
        fft.performFrequencyOnlyForwardTransform (d.data());
        std::vector<double> p ((size_t) n / 2);
        for (size_t k = 0; k < p.size(); ++k) p[k] = (double) d[k] * d[k];
        return p;
    }

    double spectrumBand (const std::vector<double>& p, double lo, double hi)
    {
        const double binHz = sr / (double) (2 * p.size());
        double e = 0.0;
        for (size_t k = (size_t) std::max (0.0, std::ceil (lo / binHz)); k <= (size_t) (hi / binHz) && k < p.size(); ++k) e += p[k];
        return e;
    }

    // ------------------------------------------------------------------------------------
    void testRt60()
    {
        std::cout << "RT60 dos médios (0,7-2 kHz) por tipo (impulso, mix 1, Low e High Damp 0)" << std::endl;
        float measured[4] {};
        for (int t = 0; t < 4; ++t)
        {
            auto fx = makeFx ([&] (FdnReverb& r) { r.setType (allTypes[t]); r.setMix (1.0f); r.setDamping (0.0f); r.setLowDamp (0.0f); r.setSize (0.5f); });
            const float rt = rt60Of (bandPass (wetImpulse (fx, 14.0), 700.0f, 2000.0f));   // o Decay é o RT60 dos médios
            measured[t] = rt;
            const float nominal = FdnReverb::rt60Seconds (allTypes[t], 0.5f);
            std::cout << "  " << typeName (allTypes[t]) << ": RT60 medido " << juce::String (rt, 2).toRawUTF8() << " s, nominal "
                      << juce::String (nominal, 2).toRawUTF8() << " s" << std::endl;
            check (std::abs (rt / nominal - 1.0f) < 0.15f, juce::String (typeName (allTypes[t])) + ": RT60 medido dentro de 15% do nominal"_u);
        }
        check (measured[0] < measured[2] && measured[2] < measured[1], "ordem: sala < placa < salao");

        for (float size : { 0.0f, 1.0f })
        {
            auto fx = makeFx ([&] (FdnReverb& r) { r.setType (Type::hall); r.setMix (1.0f); r.setDamping (0.0f); r.setLowDamp (0.0f); r.setSize (size); });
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
                // a modulação das linhas move a 1ª chegada alguns samples (salão: 4); na mola, a chegada dispersa, até 16
                const int tolerance = t == Type::spring ? 16 : 8;
                ok = ok && arrival >= 0 && std::abs ((arrival - base) - expected) <= tolerance;
                detail << " " << juce::String (ms, 0) << " ms -> +" << (arrival - base) << " amostras (esperado " << expected << ")";
            }
            check (ok, juce::String (typeName (t)) + ": o wet chega atrasado pelo pré-delay (tolerância 8 amostras = 0,17 ms, na mola 16; a modulação das linhas):"_u + detail);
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
                const float hiLo = t == Type::spring ? 2000.0f : 6000.0f;   // a mola não passa de ~5 kHz
                ratio[i] = bandEnergy (h, from, hiLo, 2.0f * hiLo) / bandEnergy (h, from, 200.0f, 1000.0f);
            }
            const double dropDb = 10.0 * std::log10 (ratio[1] / ratio[0]);
            check (dropDb < -10.0, juce::String (typeName (t)) + ": agudos da cauda caem " + juce::String (-dropDb, 1) + " dB do High Damp 0 para 1 (mínimo 10 dB)"_u);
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
        // Nível medido com sinal de guitarra: ruído entre 100 Hz e 3 kHz (a saída de um gabinete). Com ruído branco a
        // calibração enganava: a guitarra saía 3 a 8 dB mais alta, e diferente em cada tipo (teste do usuário, TBX-413).
        const Signal guitarIn = bandPass (noise ((int) (10 * sr), 0.3f), 100.0f, 3000.0f);
        {   // normalização do wet: com sinal de guitarra contínuo e mix 100% (só o wet) o RMS é o da entrada, +-0,7 dB (medido: +-0,5),
            // em todos os tipos, tamanhos e abafamentos (L e R)
            const size_t from = (size_t) (6 * sr);
            const float inRms = rms (guitarIn, from, guitarIn.size());
            for (auto t : allTypes)
                for (const bool mod : { false, true })
                {
                    float lo = 99.0f, hi = -99.0f;
                    for (const float size : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
                        for (const float damp : { 0.0f, 0.4f, 1.0f })
                            for (const float lowDamp : { 0.0f, 0.5f, 1.0f })
                            {
                                auto fx = makeFx ([&] (FdnReverb& r) { r.setType (t); r.setMix (1.0f); r.setSize (size); r.setDamping (damp); r.setLowDamp (lowDamp); r.setMod (mod); });
                                Signal left, right;
                                left = render (fx, guitarIn, &right);
                                for (const Signal* ch : { &left, &right })
                                {
                                    const float db = 20.0f * std::log10 (rms (*ch, from, ch->size()) / inRms);
                                    lo = std::min (lo, db); hi = std::max (hi, db);
                                }
                            }
                    check (lo > -0.7f && hi < 0.7f, juce::String (typeName (t)) + (mod ? " (Mod)" : "") + ": RMS do wet / entrada com sinal de guitarra, 5 Decay x 3 High Damp x 3 Low Damp, L e R: "
                           + juce::String (lo, 2) + " a " + juce::String (hi, 2) + " dB (+-0,7)");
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
        {   // mix 50%: com sinal de guitarra contínuo o efeito (a cauda) tem o mesmo RMS do original, em cada tipo
            const size_t from = (size_t) (6 * sr);
            for (auto t : allTypes)
            {
                auto fx = makeFx ([&] (FdnReverb& r) { r.setType (t); r.setMix (0.5f); });
                auto y = render (fx, guitarIn);
                for (size_t i = 0; i < y.size(); ++i) y[i] -= guitarIn[i];   // sobra só o wet (original em ganho 1)
                const float db = 20.0f * std::log10 (rms (y, from, y.size()) / rms (guitarIn, from, guitarIn.size()));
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
                fx.setType ((Type) rnd.nextInt (4));
                fx.setSize (rnd.nextBool() ? 1.0f : rnd.nextBool() ? 0.0f : rnd.nextFloat());
                fx.setDamping (rnd.nextBool() ? 0.0f : rnd.nextFloat());
                fx.setLowDamp (rnd.nextBool() ? 0.0f : rnd.nextFloat());
                fx.setMod (rnd.nextBool());
                fx.setPreDelay (rnd.nextBool() ? 200.0f : rnd.nextFloat() * 200.0f);
                fx.setMix (rnd.nextBool() ? 1.0f : rnd.nextFloat());
            });
            check (finiteAndBounded (y), "ruído 0 dBFS, tipo/Decay/Low e High Damp/Mod/pré-delay/mix aleatórios por 30 s: sem NaN/Inf"_u);
        }
        {   // valores fora da faixa e NaN
            auto fx = makeFx ([&] (FdnReverb& r) { r.setMix (1.0f); });
            fx.setSize (1.0e9f); fx.setDamping (-5.0f); fx.setLowDamp (std::nanf ("")); fx.setPreDelay (1.0e9f); fx.setMix (std::nanf (""));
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
    // TBX-413: cada tipo com caráter próprio, medido na resposta ao impulso (L, mix 100%, padrões, pré-delay 0).
    void testCharacter()
    {
        std::cout << "Caráter de cada tipo (padrões, impulso)"_u << std::endl;
        struct M { float arrivalMs, density, peakMs, centroidMs, rtMid, brightDb, chirpMs; int reflections30; };
        M m[4] {};
        for (int t = 0; t < 4; ++t)
        {
            auto fx = makeFx ([&] (FdnReverb& r) { r.setType (allTypes[t]); r.setMix (1.0f); });
            const auto h = wetImpulse (fx, 8.0);
            const int a = std::max (0, firstArrival (h));
            m[t].arrivalMs = (float) (1000.0 * a / sr);
            m[t].density = echoDensity (h, (size_t) a, (size_t) a + (size_t) (0.02 * sr));
            m[t].peakMs = envelopePeakMs (h);
            m[t].centroidMs = energyCentroidMs (h, 150.0f);
            m[t].rtMid = rt60Of (bandPass (h, 700.0f, 2000.0f));
            const size_t tail = (size_t) (0.05 * sr);
            m[t].brightDb = (float) (10.0 * std::log10 (bandEnergy (h, tail, 3000.0f, 8000.0f) / bandEnergy (h, tail, 200.0f, 1000.0f)));
            m[t].reflections30 = reflections (h, (size_t) a, (size_t) a + (size_t) (0.03 * sr));
            // chirp: chegada de 150-500 Hz menos a de 1,5-2,5 kHz (positivo = os graves chegam depois, como numa mola)
            m[t].chirpMs = onsetMs (bandPass (h, 150.0f, 500.0f)) - onsetMs (bandPass (h, 1500.0f, 2500.0f));
            std::cout << "  " << typeName (allTypes[t]) << ": 1a chegada " << juce::String (m[t].arrivalMs, 2).toRawUTF8()
                      << " ms, densidade 0-20 ms " << juce::String (m[t].density, 2).toRawUTF8()
                      << ", reflexões em 30 ms "_u.toRawUTF8() << m[t].reflections30
                      << ", pico do envelope " << juce::String (m[t].peakMs, 0).toRawUTF8()
                      << " ms, centro de energia 0-150 ms " << juce::String (m[t].centroidMs, 1).toRawUTF8()
                      << " ms, RT60 0,7-2 kHz " << juce::String (m[t].rtMid, 2).toRawUTF8()
                      << " s, agudos/médios da cauda " << juce::String (m[t].brightDb, 1).toRawUTF8()
                      << " dB, chirp (chegada de 150-500 Hz menos a de 1,5-2,5 kHz) " << juce::String (m[t].chirpMs, 1).toRawUTF8() << " ms" << std::endl;
        }
        const M& room = m[0]; const M& hall = m[1]; const M& plate = m[2]; const M& spring = m[3];

        check (room.arrivalMs < 3.0f && room.density < 0.6f && room.peakMs < 20.0f,
               "sala: reflexões iniciais curtas e separadas (1a chegada < 3 ms, densidade 0-20 ms < 0,6, pico do envelope < 20 ms)"_u);
        check (room.reflections30 >= 2 * hall.reflections30 && room.reflections30 >= 10,
               "sala: reflexões iniciais densas (nos 30 ms depois da 1a chegada: "_u + juce::String (room.reflections30) + ", >= 10 e >= 2x as do salão, "_u + juce::String (hall.reflections30) + ")");
        check (hall.peakMs >= 40.0f && hall.peakMs > room.peakMs + 20.0f && hall.centroidMs > room.centroidMs + 15.0f,
               "salão: ataque mais lento (pico do envelope >= 40 ms e 20 ms depois da sala; centro de energia 15 ms depois)"_u);
        check (hall.rtMid > room.rtMid && hall.rtMid > plate.rtMid && hall.rtMid > spring.rtMid, "salão: a cauda mais longa (RT60 0,7-2 kHz)"_u);
        check (plate.arrivalMs < 1.0f && plate.density > 0.8f && plate.density > room.density && plate.density > hall.density,
               "placa: densa desde o início, sem reflexões separadas (1a chegada < 1 ms, densidade 0-20 ms > 0,8 e maior que sala e salão)"_u);
        check (plate.brightDb > room.brightDb + 3.0f && plate.brightDb > hall.brightDb + 3.0f && plate.brightDb > spring.brightDb + 3.0f,
               "placa: a cauda mais brilhante (agudos/médios 3 dB acima dos outros)"_u);
        check (spring.chirpMs > 10.0f, "mola: dispersão (150-500 Hz chegam > 10 ms depois de 1,5-2,5 kHz: o chirp que desce, como numa mola)"_u);
        check (std::abs (room.chirpMs) < 3.0f && std::abs (hall.chirpMs) < 3.0f && std::abs (plate.chirpMs) < 3.0f,
               "sala, salão e placa sem dispersão (|chirp| < 3 ms; os filtros de banda da medida atrasam os graves ~1-2 ms)"_u);
    }

    // Low Damp tira os graves da cauda: o RT60 de 80-250 Hz cai, o de 0,7-2 kHz fica.
    void testLowDamp()
    {
        std::cout << "Low Damp" << std::endl;
        for (auto t : allTypes)
        {
            float low[2] {}, mid[2] {};
            for (int i = 0; i < 2; ++i)
            {
                auto fx = makeFx ([&] (FdnReverb& r) { r.setType (t); r.setMix (1.0f); r.setDamping (0.0f); r.setLowDamp ((float) i); });
                const auto h = wetImpulse (fx, 8.0);
                low[i] = rt60Of (bandPass (h, 80.0f, 250.0f));
                mid[i] = rt60Of (bandPass (h, 700.0f, 2000.0f));
            }
            const auto s = [] (float v) { return juce::String (v, 2); };
            const auto tag = juce::String (typeName (t)) + ": RT60 80-250 Hz " + s (low[0]) + " -> " + s (low[1]) + " s, 0,7-2 kHz " + s (mid[0]) + " -> " + s (mid[1]) + " s";
            check (low[0] > 0.8f * mid[0], tag + " (Low Damp 0: graves não decaem antes dos médios)"_u);
            // a mola tem graves intrinsecamente mais lentos (dispersão), então o critério comum é: cai a menos de 60% e
            // termina antes dos médios
            check (low[1] < 0.6f * low[0] && low[1] < mid[1], tag + " (Low Damp 1: graves caem a menos de 60% e terminam antes dos médios)"_u);
            check (std::abs (mid[1] / mid[0] - 1.0f) < 0.15f, tag + " (médios mudam < 15%)"_u);
        }
        {   // padrões: a cauda tem menos grave que médio (o excesso de grave da versão anterior)
            auto fx = makeFx ([&] (FdnReverb& r) { r.setType (Type::hall); r.setMix (1.0f); });
            const auto h = wetImpulse (fx, 8.0);
            const float low = rt60Of (bandPass (h, 80.0f, 250.0f)), mid = rt60Of (bandPass (h, 700.0f, 2000.0f));
            check (low < 0.85f * mid, "padrões (salão): RT60 80-250 Hz "_u + juce::String (low, 2) + " s < 85% do de 0,7-2 kHz " + juce::String (mid, 2) + " s");
        }
    }

    // Mod: seno de 1 kHz contínuo; o espectro do wet espalha em volta de 1 kHz (audível) sem sair do tom.
    void testMod()
    {
        std::cout << "Mod" << std::endl;
        const auto in = sine ((int) (8 * sr), 1000.0f, 0.3f);
        for (auto t : allTypes)
        {
            double spread[2] {}, inTune[2] {}, centerHz[2] {};
            for (int i = 0; i < 2; ++i)
            {
                auto fx = makeFx ([&] (FdnReverb& r) { r.setType (t); r.setMix (1.0f); r.setMod (i == 1); });
                const auto p = powerSpectrum (render (fx, in), (size_t) (4 * sr));
                const double total = spectrumBand (p, 900.0, 1100.0);
                spread[i] = (total - spectrumBand (p, 998.0, 1002.0)) / total;
                inTune[i] = spectrumBand (p, 994.0, 1006.0) / total;
                double num = 0.0;   // centro de energia entre 990 e 1010 Hz: a altura média (o pico de um espectro modulado é arbitrário)
                for (size_t k = (size_t) std::ceil (990.0 / (sr / 65536.0)); k <= (size_t) (1010.0 / (sr / 65536.0)); ++k)
                    num += (double) k * sr / 65536.0 * p[k];
                centerHz[i] = num / spectrumBand (p, 990.0, 1010.0);
            }
            const double gainDb = 10.0 * std::log10 (spread[1] / spread[0]);
            check (gainDb > 6.0 && spread[1] > 0.02, juce::String (typeName (t)) + ": Mod espalha o espectro em volta de 1 kHz " + juce::String (gainDb, 1)
                   + " dB a mais que Normal (fora de +-2 Hz: " + juce::String (100.0 * spread[0], 1) + "% -> " + juce::String (100.0 * spread[1], 1) + "%; mínimo 6 dB e 2% da energia)"_u);
            check (inTune[1] > 0.9 && std::abs (centerHz[1] - 1000.0) < 1.5,   // 1,5 Hz = 2,6 cents (audível: ~5)
                   juce::String (typeName (t)) + ": Mod sem desafinar (" + juce::String (100.0 * inTune[1], 1) + "% da energia a +-6 Hz = +-10 cents; centro em "
                   + juce::String (centerHz[1], 2) + " Hz, +-1,5 = 2,6 cents)");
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
        const auto in = sine ((int) (23 * sr), 100.0f, 0.2f);   // o último passo (bloco b0 + 6400) + 500 blocos cabem em 21,6 s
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
                { b0 + 1400, [] (FdnReverb& r) { r.setDamping (1.0f); },    "High Damp 0,4 -> 1" },
                { b0 + 2100, [] (FdnReverb& r) { r.setPreDelay (150.0f); }, "pré-delay 0 -> 150 ms"_u },
                { b0 + 2800, [] (FdnReverb& r) { r.setMix (1.0f); },        "mix -> 1 (cruza os 50%)"_u },
                { b0 + 3500, [] (FdnReverb& r) { r.setMix (0.0f); },        "mix 1 -> 0" },
                { b0 + 4200, [] (FdnReverb& r) { r.setMix (0.3f); },        "mix 0 -> 0,3" },
                { b0 + 4900, [] (FdnReverb& r) { r.setLowDamp (1.0f); },    "Low Damp -> 1" },
                { b0 + 5400, [] (FdnReverb& r) { r.setLowDamp (0.0f); },    "Low Damp 1 -> 0" },
                { b0 + 5900, [] (FdnReverb& r) { r.setMod (true); },        "Mod ligado" },
                { b0 + 6400, [] (FdnReverb& r) { r.setMod (false); },       "Mod desligado" } }, startMix);
            clickTest (Type::room, {
                { b0,        [] (FdnReverb& r) { r.setType (Type::hall); },  "tipo sala -> salao" },
                { b0 + 1000, [] (FdnReverb& r) { r.setType (Type::plate); }, "tipo salao -> placa" },
                { b0 + 2000, [] (FdnReverb& r) { r.setType (Type::room); },  "tipo placa -> sala" },
                { b0 + 3000, [] (FdnReverb& r) { r.setType (Type::hall); r.setType (Type::plate); r.setType (Type::room); r.setType (Type::hall); }, "vários tipos no mesmo bloco"_u },
                { b0 + 3050, [] (FdnReverb& r) { r.setType (Type::plate); }, "tipo trocado no meio da troca anterior" },
                { b0 + 4000, [] (FdnReverb& r) { r.setType (Type::spring); }, "tipo placa -> mola" },
                { b0 + 5000, [] (FdnReverb& r) { r.setSize (1.0f); r.setMod (true); }, "mola: Decay -> 1 e Mod ligado" },
                { b0 + 6000, [] (FdnReverb& r) { r.setType (Type::room); },   "tipo mola -> sala" } }, startMix);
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
        auto fx = makeFx ([&] (FdnReverb& r) { r.setType (Type::hall); r.setMix (1.0f); r.setDamping (0.0f); r.setLowDamp (0.0f); }, rate);
        const float rt = rt60 (wetImpulse (fx, 14.0));
        const float nominal = FdnReverb::rt60Seconds (Type::hall, 0.5f);
        check (std::abs (rt / nominal - 1.0f) < 0.15f, "salao: RT60 " + juce::String (rt, 2) + " s, nominal " + juce::String (nominal, 2) + " s (15%)"_u);
        auto fx2 = makeFx ([&] (FdnReverb& r) { r.setMix (1.0f); r.setSize (1.0f); r.setPreDelay (200.0f); }, rate);
        check (finiteAndBounded (render (fx2, noise ((int) (4 * sr), 1.0f))), "ruído 0 dBFS, tamanho e pré-delay máximos: sem NaN/Inf"_u);
        {   // a calibração do nível depende da taxa (grade de frequências): sinal de guitarra, padrões, cada tipo
            const Signal in = bandPass (noise ((int) (8 * sr), 0.3f), 100.0f, 3000.0f);
            const size_t from = (size_t) (5 * sr);
            for (auto t : allTypes)
            {
                auto fx3 = makeFx ([&] (FdnReverb& r) { r.setType (t); r.setMix (1.0f); }, rate);
                const auto y = render (fx3, in);
                const float db = 20.0f * std::log10 (rms (y, from, y.size()) / rms (in, from, in.size()));
                check (std::abs (db) < 0.7f, juce::String (typeName (t)) + ": RMS do wet / entrada com sinal de guitarra = " + juce::String (db, 2) + " dB (+-0,7)");
            }
        }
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
    testCharacter();
    testLowDamp();
    testMod();
    testClicks();
    testCpu();
    testSampleRate (44100.0);
    testSampleRate (96000.0);

    std::cout << (failures == 0 ? "\nTodos os testes passaram." : "\nHá testes falhando."_u) << std::endl;
    return failures == 0 ? 0 : 1;
}
