// Testes de pitch (TBX-409): PitchShifter (Signalsmith Stretch; blocos Pitch e Octaver) e Harmonizer (PSOLA).
// Afinação medida com o YIN do afinador, acorde, latência da voz, seco intacto, nível, estabilidade, estalo,
// taxas e tamanhos de bloco, e CPU por bloco de 128 amostras a 48 kHz.
// Rodar: cmake --build build --target TimbrexEffectsTestsD && ctest --test-dir build -R EffectsTestsD

#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>

#include "Text.h"
#include "TimeLimit.h"

#include "dsp/Harmonizer.h"
#include "dsp/PitchShifter.h"
#include "dsp/Tuner.h"

#include "AllocCounter.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <iostream>
#include <vector>

namespace
{
    constexpr float pi = juce::MathConstants<float>::pi;
    int failures = 0;

    void check (bool condition, const juce::String& what)
    {
        std::cout << (condition ? "  ok    " : "  FALHA ") << what.toRawUTF8() << std::endl;
        if (! condition)
            ++failures;
    }

    using Signal = std::vector<float>;

    // Tom harmônico estável (10 harmônicos, 1/h), parecido com uma corda sustentada
    Signal tone (int n, double sr, double f0, float amp = 0.3f, int startAt = 0, double phase = 0.0)   // phase: fração do período
    {
        Signal x ((size_t) n, 0.0f);
        for (int i = startAt; i < n; ++i)
        {
            double v = 0.0;
            for (int h = 1; h <= 10; ++h)
                v += std::sin (2.0 * juce::MathConstants<double>::pi * h * (f0 * (i - startAt) / sr + phase)) / h;
            x[(size_t) i] = amp * (float) v / 2.0f;
        }
        return x;
    }

    Signal add (Signal a, const Signal& b)
    {
        for (size_t i = 0; i < a.size(); ++i) a[i] += b[i];
        return a;
    }

    float rms (const Signal& v, size_t from, size_t to)
    {
        double acc = 0.0;
        for (size_t i = from; i < std::min (to, v.size()); ++i) acc += (double) v[i] * v[i];
        return (float) std::sqrt (acc / (double) std::max<size_t> (1, to - from));
    }

    bool finiteAndBounded (const Signal& v, float limit)
    {
        for (auto s : v)
            if (! std::isfinite (s) || std::abs (s) > limit)
                return false;
        return true;
    }

    // Os dois DSPs têm a mesma interface depois do prepare
    struct Fx
    {
        std::function<void (double sr, int block)> prepare;
        std::function<void (int, float, float)> setVoice;
        std::function<void (float)> setDry;
        std::function<void (juce::dsp::AudioBlock<float>)> process;
        std::function<int()> latency;
        std::function<void()> reset;   // leva os ganhos direto ao alvo (sem a rampa de 20 ms)
    };

    template <typename T>
    Fx wrap (T& fx, std::function<void (double, int)> prepare)
    {
        return { prepare,
                 [&fx] (int i, float st, float g) { fx.setVoice (i, st, g); },
                 [&fx] (float g) { fx.setDryGain (g); },
                 [&fx] (juce::dsp::AudioBlock<float> b) { fx.process (b); },
                 [&fx] { return fx.getVoiceLatencySamples(); },
                 [&fx] { fx.reset(); } };
    }

    /** Mono por blocos. `perBlock` (opcional) mexe nos parâmetros antes de cada bloco. */
    Signal render (Fx& fx, const Signal& x, int block, const std::function<void (int)>& perBlock = {})
    {
        Signal y = x;
        for (int start = 0; start < (int) y.size(); start += block)
        {
            if (perBlock) perBlock (start);
            const int n = std::min (block, (int) y.size() - start);
            float* ch[1] = { y.data() + start };
            fx.process (juce::dsp::AudioBlock<float> (ch, 1, (size_t) n));
        }
        return y;
    }

    /** Afinação (Hz) em quadros de YIN de `from` ao fim; devolve a mediana e o desvio (percentil 90) em cents ao alvo. */
    std::pair<float, float> pitchCents (const Signal& y, double sr, size_t from, double target)
    {
        YinDetector yin;
        yin.prepare (sr);
        std::vector<float> cents;
        for (size_t s = from; s + (size_t) yin.getFrameSize() <= y.size(); s += 1024)
            if (const float f = yin.detect (y.data() + s); f > 0.0f)
                cents.push_back ((float) (1200.0 * std::log2 (f / target)));
        if (cents.size() < 5)
            return { 9999.0f, 9999.0f };
        std::sort (cents.begin(), cents.end());
        const float median = cents[cents.size() / 2];
        std::vector<float> dev;
        for (auto c : cents) dev.push_back (std::abs (c - median));
        std::sort (dev.begin(), dev.end());
        return { median, dev[dev.size() * 9 / 10] };
    }

    // ---------------------------------------------------------------------------------------------
    void testPitch (const char* name, Fx& fx, float tolerance)
    {
        constexpr double sr = 48000.0;
        std::cout << name << ": afinação da voz (YIN, mediana)" << std::endl;
        const std::vector<std::pair<double, float>> cases { { 110.0, 7.0f }, { 110.0, 12.0f }, { 220.0, -12.0f }, { 196.0, 4.0f },
                                                            { 82.41, 12.0f }, { 329.63, -5.0f }, { 164.8, -12.0f }, { 146.8, 19.0f } };
        for (auto [f0, st] : cases)
        {
            fx.prepare (sr, 128);
            fx.setVoice (0, st, 1.0f);
            fx.setVoice (1, 0.0f, 0.0f);
            fx.setDry (0.0f);
            const auto y = render (fx, tone ((int) (2.0 * sr), sr, f0), 128);
            const double target = f0 * std::pow (2.0, st / 12.0);
            const auto [median, spread] = pitchCents (y, sr, (size_t) sr, target);
            check (std::abs (median) <= tolerance && spread <= 2.0f * tolerance,
                   juce::String (f0, 1) + " Hz " + (st > 0 ? "+" : "") + juce::String (st, 0) + " -> " + juce::String (target, 1) + " Hz: "
                       + juce::String (median, 1) + " cents (desvio " + juce::String (spread, 1) + "; limite " + juce::String (tolerance, 0) + ")");
        }
    }

    /** Energia (%) do espectro até 2 kHz a até 30 cents dos harmônicos das notas `f0s` multiplicadas por `ratio`. */
    double harmonicEnergy (const Signal& y, double sr, const std::vector<double>& f0s, double ratio)
    {
        constexpr int order = 15, size = 1 << order;
        juce::dsp::FFT fft (order);
        std::vector<float> buf (2 * size, 0.0f);
        for (int i = 0; i < size; ++i)
            buf[(size_t) i] = y[y.size() - (size_t) size + (size_t) i] * (0.5f - 0.5f * std::cos (2.0f * pi * (float) i / (float) size));
        fft.performFrequencyOnlyForwardTransform (buf.data());
        const double tol = std::pow (2.0, 30.0 / 1200.0) - 1.0;
        double total = 0.0, near = 0.0;
        for (int k = 1; k < size / 2; ++k)
        {
            const double f = k * sr / size, e = (double) buf[(size_t) k] * buf[(size_t) k];
            if (f > 2000.0) break;
            total += e;
            bool hit = false;
            for (double f0 : f0s)
                for (int h = 1; h * f0 * ratio < 2100.0; ++h)
                    hit |= std::abs (f / (h * f0 * ratio) - 1.0) < tol;
            if (hit) near += e;
        }
        return 100.0 * near / total;
    }

    // Acorde de tons harmônicos +6 (trítono: harmônicos de origem e de destino não coincidem). A energia precisa ir
    // para os harmônicos transpostos e sair dos originais. Medido: o seco tem 2-3% nos alvos; o Stretch de 43 ms, 37-69%,
    // e o resto fica espalhado entre os harmônicos (limite conhecido, ADR-006).
    void testChord (Fx& fx)
    {
        constexpr double sr = 48000.0;
        std::cout << "Pitch: acordes (tons harmônicos) +6" << std::endl;
        const double ratio = std::pow (2.0, 6.0 / 12.0);
        for (const auto& f0s : { std::vector<double> { 110.0, 138.59 }, std::vector<double> { 220.0, 277.18 } })
        {
            fx.prepare (sr, 128);
            fx.setVoice (0, 6.0f, 1.0f);
            fx.setVoice (1, 0.0f, 0.0f);
            fx.setDry (0.0f);
            const int n = (int) (2.0 * sr);
            const auto x = add (tone (n, sr, f0s[0]), tone (n, sr, f0s[1]));
            const auto y = render (fx, x, 128);
            const double target = harmonicEnergy (y, sr, f0s, ratio), original = harmonicEnergy (y, sr, f0s, 1.0),
                         control = harmonicEnergy (x, sr, f0s, ratio);
            check (target >= 25.0 && target >= 3.0 * original,
                   juce::String (f0s[0], 0) + " + " + juce::String (f0s[1], 0) + " Hz: " + juce::String (juce::roundToInt (target)) + "% da energia nos harmônicos transpostos (seco: "
                       + juce::String (juce::roundToInt (control)) + "%), " + juce::String (juce::roundToInt (original)) + "% nos originais (mínimo 25% e 3x os originais)"_u);
        }
    }

    void testLatencyAndDry (const char* name, Fx& fx, int expectedLatency)
    {
        constexpr double sr = 48000.0;
        std::cout << name << ": latência da voz e seco intacto" << std::endl;
        fx.prepare (sr, 128);
        check (fx.latency() == expectedLatency, "latência da voz "_u + juce::String (fx.latency()) + " amostras ("
                                                    + juce::String (fx.latency() * 1000.0 / sr, 1) + " ms)");

        // Tom que começa em 0,5 s: a voz aparece em até latência + 5 ms
        fx.setVoice (0, 7.0f, 1.0f);
        fx.setVoice (1, 0.0f, 0.0f);
        fx.setDry (0.0f);
        const int start = (int) (0.5 * sr);
        const auto y = render (fx, tone ((int) (1.5 * sr), sr, 196.0, 0.3f, start), 128);
        float peak = 0.0f;
        for (size_t i = (size_t) sr; i < y.size(); ++i) peak = std::max (peak, std::abs (y[i]));
        int onset = -1;
        for (int i = 0; i < (int) y.size(); ++i)
            if (std::abs (y[(size_t) i]) > 0.1f * peak) { onset = i - start; break; }
        check (onset >= 0 && onset <= fx.latency() + (int) (0.005 * sr),
               "voz chega "_u + juce::String (onset * 1000.0 / sr, 1) + " ms depois do seco (informado " + juce::String (fx.latency() * 1000.0 / sr, 1) + " ms)");

        // Vozes em 0 e seco 1: estéreo intacto, sem atraso, bit a bit
        fx.prepare (sr, 128);
        fx.setVoice (0, 7.0f, 0.0f);
        fx.setVoice (1, -12.0f, 0.0f);
        fx.setDry (1.0f);
        fx.reset();
        const auto left = tone (24000, sr, 110.0), right = tone (24000, sr, 233.0);
        Signal l = left, r = right;
        for (int s = 0; s < 24000; s += 128)
        {
            float* ch[2] = { l.data() + s, r.data() + s };
            fx.process (juce::dsp::AudioBlock<float> (ch, 2, 128));
        }
        check (l == left && r == right, "vozes em 0 e seco 1: L e R saem bit a bit iguais à entrada"_u);
    }

    /** Nível da voz/entrada em 7 notas (82 a 440 Hz) x 7 intervalos. `avgLimit` vale para a média de cada intervalo
        nas 7 notas; `noteLimit`, para cada nota. */
    void testLevel (const char* name, Fx& fx, float avgLimit, float noteLimit)
    {
        constexpr double sr = 48000.0;
        std::cout << name << ": nível da voz igual ao do seco (linhas: 82 a 440 Hz; colunas: -12 -7 -5 +3 +4 +7 +12)" << std::endl;
        const std::vector<double> notes { 82.41, 110.0, 146.8, 196.0, 246.9, 329.63, 440.0 };
        const std::vector<float> steps { -12.0f, -7.0f, -5.0f, 3.0f, 4.0f, 7.0f, 12.0f };
        std::vector<double> sum (steps.size(), 0.0);
        float lo = 99.0f, hi = -99.0f, worstAvg = 0.0f;
        for (double f0 : notes)
        {
            std::cout << "       ";
            for (size_t s = 0; s < steps.size(); ++s)
            {
                fx.prepare (sr, 128);
                fx.setVoice (0, steps[s], 1.0f);
                fx.setVoice (1, 0.0f, 0.0f);
                fx.setDry (0.0f);
                const auto x = tone ((int) (2.0 * sr), sr, f0);
                const auto y = render (fx, x, 128);
                const float db = juce::Decibels::gainToDecibels (rms (y, (size_t) sr, y.size()) / rms (x, (size_t) sr, x.size()));
                std::cout << juce::String (db, 1).paddedLeft (' ', 6).toRawUTF8();
                sum[s] += db;
                lo = std::min (lo, db);
                hi = std::max (hi, db);
            }
            std::cout << std::endl;
        }
        for (auto v : sum)
            if (std::abs (v / (double) notes.size()) > std::abs (worstAvg)) worstAvg = (float) (v / (double) notes.size());
        check (std::abs (worstAvg) <= avgLimit, "média por intervalo a até "_u + juce::String (std::abs (worstAvg), 2) + " dB (limite "
                                                    + juce::String (avgLimit, 1) + ")");
        check (lo >= -noteLimit && hi <= noteLimit, "cada nota de "_u + juce::String (lo, 2) + " a " + juce::String (hi, 2) + " dB (limite ±"
                                                        + juce::String (noteLimit, 1) + ")");
    }

    /** Nível da voz com o tom começando em 10 fases do período: com marcas fora do pulso da onda, o nível de cada
        nota dependia da fase em que ela começava (até ~5 dB em +7). */
    void testLevelVsPhase (const char* name, Fx& fx, float limit)
    {
        constexpr double sr = 48000.0;
        std::cout << name << ": nível da voz independe da fase em que a nota começa" << std::endl;
        for (double f0 : { 196.0, 329.63 })
            for (float st : { -12.0f, 4.0f, 7.0f })
            {
                float lo = 99.0f, hi = -99.0f;
                for (int k = 0; k < 10; ++k)
                {
                    fx.prepare (sr, 128);
                    fx.setVoice (0, st, 1.0f);
                    fx.setVoice (1, 0.0f, 0.0f);
                    fx.setDry (0.0f);
                    fx.reset();
                    const auto x = tone ((int) (1.5 * sr), sr, f0, 0.3f, 0, k / 10.0);
                    const auto y = render (fx, x, 128);
                    const float db = juce::Decibels::gainToDecibels (rms (y, (size_t) (0.5 * sr), y.size()) / rms (x, (size_t) (0.5 * sr), x.size()));
                    lo = std::min (lo, db);
                    hi = std::max (hi, db);
                }
                check (hi - lo <= limit, juce::String (f0, 0) + " Hz " + (st > 0 ? "+" : "") + juce::String (st, 0) + ": de "_u + juce::String (lo, 2)
                                             + " a " + juce::String (hi, 2) + " dB nas 10 fases (variação máxima " + juce::String (limit, 1) + " dB)");
            }
    }

    void testStability (const char* name, Fx& fx)
    {
        constexpr double sr = 48000.0;
        std::cout << name << ": 10 s de ruído a 0 dBFS com parâmetros aleatórios" << std::endl;
        fx.prepare (sr, 512);
        juce::Random rng (409);
        Signal x ((size_t) (10.0 * sr));
        for (auto& s : x) s = rng.nextFloat() * 2.0f - 1.0f;
        const auto y = render (fx, x, 512, [&] (int start)
        {
            if (start % 2048 != 0) return;
            fx.setVoice (0, rng.nextFloat() * 48.0f - 24.0f, rng.nextFloat());
            fx.setVoice (1, (float) (rng.nextInt (49) - 24), rng.nextFloat());
            fx.setDry (rng.nextFloat());
        });
        check (finiteAndBounded (y, 8.0f), "saída finita e abaixo de 8"_u);
    }

    void testClicks (const char* name, Fx& fx)
    {
        constexpr double sr = 48000.0;
        std::cout << name << ": sem estalo ao mexer" << std::endl;
        struct Change { const char* what; std::function<void()> apply; };
        const std::vector<Change> changes {
            { "intervalo +4 -> +7", [&] { fx.setVoice (0, 7.0f, 0.7f); } },
            { "nível da voz 0,7 -> 0", [&] { fx.setVoice (0, 4.0f, 0.0f); } },
            { "seco 1 -> 0,2", [&] { fx.setDry (0.2f); } },
        };
        for (const auto& c : changes)
        {
            fx.prepare (sr, 128);
            fx.setVoice (0, 4.0f, 0.7f);
            fx.setVoice (1, 0.0f, 0.0f);
            fx.setDry (1.0f);
            const int at = (int) (1.0 * sr);
            const auto y = render (fx, tone ((int) (2.0 * sr), sr, 220.0), 128, [&] (int start) { if (start == at) c.apply(); });
            auto maxStep = [&] (int a, int b) { float m = 0.0f; for (int i = a + 1; i < b; ++i) m = std::max (m, std::abs (y[(size_t) i] - y[(size_t) i - 1])); return m; };
            const float before = maxStep (at - (int) (0.3 * sr), at), during = maxStep (at, at + (int) (0.1 * sr)),
                        after = maxStep (at + (int) (0.5 * sr), (int) y.size());
            const float ref = std::max (before, after);
            check (during <= 1.5f * ref, juce::String::fromUTF8 (c.what) + ": maior passo "_u + juce::String (during, 4) + " (antes "
                                             + juce::String (before, 4) + ", depois " + juce::String (after, 4) + ")");
        }
    }

    void testRatesAndBlocks (const char* name, Fx& fx, float tolerance)
    {
        std::cout << name << ": taxas de 22,05 a 192 kHz e blocos de 1 a 4096" << std::endl;
        for (double sr : { 22050.0, 44100.0, 96000.0, 192000.0 })
            for (int block : { 1, 37, 128, 4096 })
            {
                fx.prepare (sr, block);
                fx.setVoice (0, 7.0f, 1.0f);
                fx.setVoice (1, -12.0f, 0.5f);
                fx.setDry (0.0f);
                const auto y = render (fx, tone ((int) (1.0 * sr), sr, 196.0), block);
                bool ok = finiteAndBounded (y, 4.0f) && rms (y, y.size() / 2, y.size()) > 0.02f;
                if (block == 128)
                {
                    fx.setVoice (1, 0.0f, 0.0f);
                    fx.prepare (sr, block);
                    fx.setVoice (0, 7.0f, 1.0f);
                    fx.setVoice (1, 0.0f, 0.0f);
                    const auto z = render (fx, tone ((int) (2.0 * sr), sr, 196.0), block);
                    const auto [median, spread] = pitchCents (z, sr, (size_t) sr, 196.0 * std::pow (2.0, 7.0 / 12.0));
                    ok &= std::abs (median) <= tolerance;
                    check (ok, juce::String (sr / 1000.0, 2) + " kHz, bloco 128: finito, com sinal, +7 a "_u + juce::String (median, 1) + " cents");
                }
                else
                    check (ok, juce::String (sr / 1000.0, 2) + " kHz, bloco " + juce::String (block) + ": finito e com sinal"_u);
            }
    }

    // Nada aloca no process(), nos setters nem no reset: silêncio, tom, silêncio e ruído, intervalo trocando a cada
    // bloco e reset a cada 97 blocos, em 22,05, 48 e 192 kHz, com blocos de 1 e 4096.
    void testAllocations (const char* name, Fx& fx)
    {
        std::cout << name << ": sem alocação na thread de áudio" << std::endl;
        AllocCounter::allocs = 0;
        AllocCounter::active = true;
        int* volatile probe = new int (1);   // volatile: o compilador não pode eliminar o par new/delete
        delete probe;
        AllocCounter::active = false;
        check (AllocCounter::allocs.load() == 1, "contador de alocações enxerga new"_u);
        for (double sr : { 22050.0, 48000.0, 192000.0 })
            for (int block : { 1, 4096 })
            {
                fx.prepare (sr, block);
                const int part = (int) (0.4 * sr);
                Signal x ((size_t) (4 * part), 0.0f);
                const auto t = tone (part, sr, 196.0);
                juce::Random rng (3);
                for (int i = 0; i < part; ++i)
                {
                    x[(size_t) (part + i)] = t[(size_t) i];
                    x[(size_t) (3 * part + i)] = rng.nextFloat() * 2.0f - 1.0f;
                }
                Signal y (x.size());
                std::copy (x.begin(), x.end(), y.begin());
                AllocCounter::allocs = 0;
                AllocCounter::frees = 0;
                for (int s = 0, b = 0; s < (int) y.size(); s += block, ++b)
                {
                    const int n = std::min (block, (int) y.size() - s);
                    float* ch[1] = { y.data() + s };
                    AllocCounter::active = true;
                    fx.setVoice (0, (float) ((b % 49) - 24), 1.0f);
                    fx.setVoice (1, (float) (((b * 7) % 49) - 24), 0.5f);
                    fx.setDry (0.5f);
                    if (b % 97 == 96) fx.reset();
                    fx.process (juce::dsp::AudioBlock<float> (ch, 1, (size_t) n));
                    AllocCounter::active = false;
                }
                check (AllocCounter::allocs.load() == 0 && AllocCounter::frees.load() == 0 && finiteAndBounded (y, 8.0f),
                       juce::String (sr / 1000.0, 2) + " kHz, bloco " + juce::String (block) + ": " + juce::String (AllocCounter::allocs.load())
                           + " new, " + juce::String (AllocCounter::frees.load()) + " delete, saída finita");
            }
    }

    // Troca de nota (196 -> 247 Hz): a voz acompanha em pouco tempo e o nível não salta.
    void testNoteChange (const char* name, Fx& fx)
    {
        constexpr double sr = 48000.0;
        std::cout << name << ": troca de nota" << std::endl;
        fx.prepare (sr, 128);
        fx.setVoice (0, 7.0f, 1.0f);
        fx.setVoice (1, 0.0f, 0.0f);
        fx.setDry (0.0f);
        fx.reset();
        const int half = (int) (0.8 * sr);
        auto x = tone (2 * half, sr, 196.0);
        const auto second = tone (half, sr, 246.94);
        std::copy (second.begin(), second.end(), x.begin() + half);
        const auto y = render (fx, x, 128);
        const Signal after (y.begin() + half + (int) (0.15 * sr), y.end());
        const auto [median, spread] = pitchCents (after, sr, 0, 246.94 * std::pow (2.0, 7.0 / 12.0));
        float steady = 0.0f, around = 0.0f;
        for (int i = half / 2; i < half - 4800; ++i) steady = std::max (steady, std::abs (y[(size_t) i]));
        for (int i = half - 4800; i < half + 9600; ++i) around = std::max (around, std::abs (y[(size_t) i]));
        check (std::abs (median) <= 5.0f && finiteAndBounded (y, 4.0f), "150 ms depois da troca, +7 da nova nota a "_u + juce::String (median, 1) + " cents");
        check (around <= 1.5f * steady, "pico na troca "_u + juce::String (around, 3) + " (estável " + juce::String (steady, 3) + ")");
    }

    void testCpu (const char* name, Fx& fx, int voices)
    {
        constexpr double sr = 48000.0;
        fx.prepare (sr, 128);
        fx.setVoice (0, 7.0f, 1.0f);
        fx.setVoice (1, -12.0f, voices > 1 ? 1.0f : 0.0f);
        fx.setDry (1.0f);
        const auto x = tone ((int) (10.0 * sr), sr, 146.8);
        Signal y = x;
        double total = 0.0, worst = 0.0;
        int blocks = 0;
        for (int s = 0; s + 128 <= (int) y.size(); s += 128, ++blocks)
        {
            float* ch[1] = { y.data() + s };
            const auto t0 = std::chrono::steady_clock::now();
            fx.process (juce::dsp::AudioBlock<float> (ch, 1, 128));
            const double us = std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - t0).count();
            if (blocks > 50) { total += us; worst = std::max (worst, us); }
        }
        const double mean = total / (blocks - 51), budget = 128.0 / sr * 1.0e6;
        std::cout << "  CPU " << name << ": " << juce::String (mean, 1).toRawUTF8() << " µs por bloco de 128 ("
                  << juce::String (100.0 * mean / budget, 2).toRawUTF8() << "%), pior " << juce::String (worst, 1).toRawUTF8() << " µs ("
                  << juce::String (100.0 * worst / budget, 1).toRawUTF8() << "%)" << std::endl;
        check (withinTime (mean < 0.05 * budget), juce::String (name) + ": média abaixo de 5% do orçamento"_u);
    }
}

int main()
{

    PitchShifter shifter;
    Fx pitch = wrap (shifter, [&] (double sr, int block) { shifter.prepare (sr, block, 1); });
    Fx octaver = wrap (shifter, [&] (double sr, int block) { shifter.prepare (sr, block, 2); });
    Harmonizer harmonizer;
    Fx harm = wrap (harmonizer, [&] (double sr, int block) { harmonizer.prepare (sr, block); });

    // Signalsmith com bloco de 43 ms (escolha do usuário): até ~16 cents em tons estáveis; 20 guarda contra regressão.
    testPitch ("Pitch (Signalsmith)", pitch, 20.0f);
    testPitch ("Harmonizer (PSOLA)", harm, 5.0f);
    testChord (pitch);
    testLatencyAndDry ("Pitch", octaver, 2048);
    testLatencyAndDry ("Harmonizer", harm, 2 * 686 + 3);
    testLevel ("Pitch", pitch, 1.5f, 1.5f);
    testLevel ("Harmonizer", harm, 1.5f, 1.5f);
    testLevelVsPhase ("Harmonizer", harm, 1.5f);
    testStability ("Octaver", octaver);
    testStability ("Harmonizer", harm);
    testClicks ("Pitch", pitch);
    testClicks ("Harmonizer", harm);
    testRatesAndBlocks ("Octaver", octaver, 5.0f);
    testRatesAndBlocks ("Harmonizer", harm, 5.0f);
    testAllocations ("Pitch", pitch);
    testAllocations ("Octaver", octaver);
    testAllocations ("Harmonizer", harm);
    testNoteChange ("Harmonizer", harm);
    testNoteChange ("Pitch", pitch);
    std::cout << "CPU a 48 kHz" << std::endl;
    testCpu ("Pitch, 1 voz", pitch, 1);
    testCpu ("Octaver, 2 vozes", octaver, 2);
    testCpu ("Harmonizer, 2 vozes", harm, 2);

    std::cout << (failures == 0 ? "\nTodos os testes passaram." : "\nFalhas: ") << (failures == 0 ? "" : juce::String (failures).toRawUTF8()) << std::endl;
    return failures == 0 ? 0 : 1;
}
