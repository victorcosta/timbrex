// Testes dos amps modelados do circuito (TBX-713). Uso: TimbrexAmpTests [--quick]
//   --quick: só o repouso e o circuito contra o ngspice, sem aliasing nem CPU.
#include <juce_dsp/juce_dsp.h>

#include "AllocCounter.h"
#include "AmpSpice.h"
#include "TimeLimit.h"
#include "Text.h"
#include "dsp/Dreamer.h"

#include <chrono>
#include <iomanip>
#include <iostream>

namespace
{
    int failures = 0;
    constexpr double pi = juce::MathConstants<double>::pi;

    void check (bool ok, const juce::String& what)
    {
        std::cout << (ok ? "  ok    " : "  FALHA ") << what << std::endl;
        if (! ok) ++failures;
    }
    juce::String num (double v, int decimals = 2) { return (decimals == 0 ? juce::String (juce::roundToInt (v)) : juce::String (v, decimals)).replaceCharacter ('.', ','); }
    double db (double x) { return 20.0 * std::log10 (std::max (std::abs (x), 1.0e-30)); }

    using Signal = std::vector<double>;
    constexpr int blockSize = 128;

    std::complex<double> tone (const Signal& y, size_t from, size_t n, double f, double rate)
    {
        std::complex<double> a;
        for (size_t i = 0; i < n; ++i) a += y[from + i] * std::polar (1.0, -2.0 * pi * f / rate * (double) i);
        return a * (2.0 / (double) n);
    }

    void setKnobs (Dreamer& d, const float* k) { d.setVolume (k[0]); d.setTreble (k[1]); d.setBass (k[2]); }
    void prepare (Dreamer& d, double sr = 48000.0, int block = blockSize) { d.prepare ({ sr, (juce::uint32) block, 1 }); }

    /** Pelo caminho do bloco: oversampling incluído. */
    Signal run (Dreamer& d, const Signal& in, const std::function<void (int)>& beforeBlock = {}, int block = blockSize)
    {
        Signal out (in.size());
        juce::AudioBuffer<float> buffer (1, block);
        for (size_t pos = 0; pos < in.size(); pos += (size_t) block)
        {
            const int n = (int) std::min ((size_t) block, in.size() - pos);
            if (beforeBlock) beforeBlock ((int) (pos / (size_t) block));
            for (int i = 0; i < n; ++i) buffer.setSample (0, i, (float) in[pos + (size_t) i]);
            juce::dsp::AudioBlock<float> all (buffer);
            auto sub = all.getSubBlock (0, (size_t) n);
            juce::dsp::ProcessContextReplacing<float> ctx (sub);
            d.process (ctx);
            for (int i = 0; i < n; ++i) out[pos + (size_t) i] = buffer.getSample (0, i);
        }
        return out;
    }

    /** Um dedilhado de teste: 82,4 Hz e harmônicos, com queda. Só para medir; som para ouvir usa guitarra gravada. */
    double pluck (double t) { return std::exp (-t / 0.08) * (0.5 * std::sin (2 * pi * 82.4 * t) + 0.35 * std::sin (2 * pi * 164.8 * t) + 0.25 * std::sin (2 * pi * 247.2 * t)
                                                             + 0.15 * std::sin (2 * pi * 412.0 * t) + 0.08 * std::sin (2 * pi * 659.2 * t)); }
    Signal guitarish (double rate, double seconds, double amp)
    {
        Signal x ((size_t) (seconds * rate));
        for (size_t i = 0; i < x.size(); ++i) x[i] = amp * pluck (std::fmod ((double) i / rate, 0.25));
        return x;
    }

    // ------------------------------------------------------------------------------------------------------------------------
    void testBias()
    {
        std::cout << "Dreamer: tensões de repouso contra o ngspice e contra as anotadas no esquema"_u << std::endl;
        const auto b = Dreamer::bias();
        const std::pair<const char*, double> ours[] { { "va", b.va }, { "vb", b.vb }, { "vc", b.vc }, { "vd", b.vd }, { "p1", b.p1 }, { "k1", b.k1 }, { "p2", b.p2 },
                                                      { "ka", b.ka }, { "p4", b.p4 }, { "ke", b.ke }, { "pa", b.pa }, { "pb", b.pb }, { "k5", b.k5 } };
        double worst = 0.0, worstSheet = 0.0;
        for (const auto& [name, v] : ours)
            for (const auto& r : ampSpice::bias)
                if (juce::String (r.node) == name)
                {
                    worst = std::max (worst, std::abs (v / r.spice - 1.0));
                    if (r.schematic > 0.0) worstSheet = std::max (worstSheet, std::abs (v / r.schematic - 1.0));
                    std::cout << "    " << std::setw (3) << name << "  " << num (v) << " V; ngspice " << num (r.spice) << (r.schematic > 0.0 ? "; esquema " + num (r.schematic, 1) : juce::String()) << std::endl;
                }
        check (worst < 0.005, "13 pontos iguais ao ngspice: pior "_u + num (worst * 100.0) + " %");
        check (worstSheet < 0.20, "dentro dos 20 % que o esquema admite: pior "_u + num (worstSheet * 100.0, 1) + " %");
    }

    void testSmallSignal()
    {
        std::cout << "Dreamer: pequeno sinal em cada estágio, contra o ngspice"_u << std::endl;
        Dreamer d;
        const char* names[] { "grade do 2o estágio", "grade do estágio extra", "saída do estágio extra", "grade da 6V6", "alto-falante" };
        std::array<double, 5> worst {};
        for (const auto& k : ampSpice::small)
        {
            setKnobs (d, k.knobs);
            prepare (d);
            const double rate = d.getCircuitRate();
            const auto n = (size_t) (0.6 * rate);
            Signal impulse (n, 0.0), a (n), z (n);
            const double height = 1.0 / juce::Decibels::decibelsToGain (*std::max_element (std::begin (k.db[4]), std::end (k.db[4])));   // pequeno em todas as posições dos knobs
            for (size_t s = 0; s < 5; ++s)
            {
                impulse[0] = -height;                        // metade da diferença entre os dois sentidos: tira o repouso e os harmônicos pares
                d.runCircuit (impulse.data(), z.data(), (int) n, (Dreamer::Node) s);
                impulse[0] = height;
                d.runCircuit (impulse.data(), a.data(), (int) n, (Dreamer::Node) s);
                for (size_t i = 0; i < n; ++i) a[i] = 0.5 * (a[i] - z[i]);
                for (size_t f = 0; f < std::size (ampSpice::freqs); ++f)
                {
                    const double got = db (std::abs (tone (a, 0, n, ampSpice::freqs[f], rate)) * (double) n / 2.0 / height);
                    const double e = got - k.db[s][f];
                    worst[s] = std::max (worst[s], std::abs (e));
                    if (std::abs (e) > 0.5)
                        std::cout << "    " << num (k.knobs[0]) << "/" << num (k.knobs[1]) << "/" << num (k.knobs[2]) << ", " << juce::String::fromUTF8 (names[s]) << ", " << ampSpice::freqs[f] << " Hz: "
                                  << num (got) << " dB, ngspice " << num (k.db[s][f]) << std::endl;
                }
            }
        }
        for (size_t s = 0; s < 5; ++s)
            check (worst[s] < 0.5, juce::String::fromUTF8 (names[s]) + ": 40 Hz a 12 kHz em 10 posições dos knobs, pior erro "_u + num (worst[s]) + " dB");
    }

    void testLargeSignal()
    {
        std::cout << "Dreamer: nível, harmônicos e queda da fonte com sinal forte, contra o ngspice"_u << std::endl;
        Dreamer d;
        double worstLevel = 0.0, worstThd = 0.0, worstSupply = 0.0;
        for (const auto& k : ampSpice::big)
            for (size_t a = 0; a < std::size (ampSpice::amps); ++a)
            {
                setKnobs (d, k.knobs);
                prepare (d);
                const double rate = d.getCircuitRate();
                const auto window = (size_t) std::lround (rate / ampSpice::f0 * 8.0), n = (size_t) (0.6 * rate) + window;
                Signal in (n), out (n), supply (n);
                for (size_t i = 0; i < n; ++i) in[i] = ampSpice::amps[a] * std::sin (2.0 * pi * ampSpice::f0 / rate * (double) i);
                d.runCircuit (in.data(), out.data(), (int) n, Dreamer::speaker, supply.data());
                double h1 = 0.0, rest = 0.0, mean = 0.0, h2 = 0.0, h3 = 0.0;
                for (int h = 1; h <= ampSpice::numHarmonics; ++h)
                {
                    const double v = std::abs (tone (out, n - window, window, ampSpice::f0 * h, rate));
                    (h == 1 ? h1 : rest) += h == 1 ? v : v * v;
                    if (h == 2) h2 = v;
                    if (h == 3) h3 = v;
                }
                for (size_t i = n - window; i < n; ++i) mean += supply[i] / (double) window;
                const auto& r = k.level[a];
                const double thd = std::sqrt (rest) / h1, e = db (h1 / r.h1), et = 100.0 * (thd - r.thd);
                std::cout << "    " << num (k.knobs[0]) << "/" << num (k.knobs[1]) << "/" << num (k.knobs[2]) << ", " << num (ampSpice::amps[a]) << " V: " << num (h1) << " V ("
                          << num (h1 * h1 / 16.0, 1) << " W), " << num (e) << " dB; THD " << num (100.0 * thd, 1) << " %, ngspice " << num (100.0 * r.thd, 1) << "; 2o " << num (100 * h2 / h1, 1) << "/"
                          << num (100 * r.h2 / r.h1, 1) << ", 3o " << num (100 * h3 / h1, 1) << "/" << num (100 * r.h3 / r.h1, 1) << "; fonte " << num (mean, 0) << " V, ngspice " << num (r.supply, 0) << std::endl;
                worstLevel = std::max (worstLevel, std::abs (e));
                worstThd = std::max (worstThd, std::abs (et));
                worstSupply = std::max (worstSupply, std::abs (mean - r.supply));
            }
        check (worstLevel < 0.5, "nível da fundamental, 18 casos: pior "_u + num (worstLevel) + " dB");
        check (worstThd < 2.0, "THD: pior diferença "_u + num (worstThd) + " pontos");
        check (worstSupply < 4.0, "a fonte cede como no ngspice: pior "_u + num (worstSupply, 1) + " V");
    }

    void testNote()
    {
        std::cout << "Dreamer: forma de onda de uma nota, do repouso, contra o ngspice"_u << std::endl;
        Dreamer d;
        size_t w = 0;
        for (const auto& note : ampSpice::notes)
        {
            setKnobs (d, note.knobs);
            prepare (d);
            const double rate = d.getCircuitRate();
            const int factor = (int) std::lround (rate / ampSpice::noteRate);
            const size_t points = std::size (ampSpice::wave[w]);
            Signal in (points * (size_t) factor), out (in.size());
            for (size_t i = 0; i < in.size(); ++i) in[i] = note.amp * pluck ((double) i / rate);
            d.runCircuit (in.data(), out.data(), (int) in.size());
            double err = 0.0, ref = 0.0, peak = 0.0;
            for (size_t i = 0; i < points; ++i)
            {
                const double want = ampSpice::wave[w][i], got = out[i * (size_t) factor];
                err += (got - want) * (got - want);
                ref += want * want;
                peak = std::max (peak, std::abs (want));
            }
            const double e = 10.0 * std::log10 (err / ref);
            check (e < -40.0, "Volume " + num (note.knobs[0]) + " (pico de "_u + num (peak, 1) + " V no alto-falante): erro de "_u + num (e, 1) + " dB");
            ++w;
        }
    }

    // ------------------------------------------------------------------------------------------------------------------------ pelo caminho do bloco
    double maxStep (const Signal& x, size_t from, size_t to)
    {
        double m = 0.0;
        for (size_t i = from + 1; i < to; ++i) m = std::max (m, std::abs (x[i] - x[i - 1]));
        return m;
    }

    void testSilence()
    {
        std::cout << "Dreamer: silêncio e repouso"_u << std::endl;
        for (const double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            for (const float k : { 0.5f, 1.0f })   // o ganho com tudo no máximo passa de 90 dB
            {
                Dreamer d;
                const float knobs[] { k, k, k };
                setKnobs (d, knobs);
                prepare (d, sr);
                const auto out = run (d, Signal ((size_t) sr, 0.0));
                double start = 0.0, later = 0.0;
                for (size_t i = 0; i < out.size(); ++i) { auto& m = i < out.size() * 9 / 10 ? start : later; m = std::max (m, std::abs (out[i])); }
                check (db (start) < (k < 1.0f ? -100.0 : -70.0) && db (later) < -100.0, "knobs em " + num (k, 1) + ", sem sinal, a " + num (sr, 0) + " Hz: " + num (db (start), 0) + " dB ao ligar, "
                           + num (std::max (db (later), -200.0), 0) + " dB depois");
            }
        }
    }

    void testRates()
    {
        std::cout << "Dreamer: o mesmo som em qualquer taxa, com a latência informada"_u << std::endl;
        const float knobs[] { 0.5f, 0.5f, 0.5f };
        double reference[4] {};
        for (const double sr : { 48000.0, 44100.0, 88200.0, 96000.0, 192000.0 })
        {
            Dreamer d;
            setKnobs (d, knobs);
            prepare (d, sr);
            double worst = 0.0, worstLatency = 0.0;
            int i = 0;
            for (const double f : { 110.0, 500.0, 2000.0, 8000.0 })
            {
                prepare (d, sr);
                const auto n = (size_t) (0.6 * sr), window = (size_t) std::lround (sr * 0.1);
                Signal in (n);
                for (size_t k = 0; k < n; ++k) in[k] = 1.0e-3 * std::sin (2.0 * pi * f / sr * (double) k);
                const auto out = run (d, in);
                const auto g = tone (out, n - window, window, f, sr) / tone (in, n - window, window, f, sr);
                const double level = db (std::abs (g));
                if (sr == 48000.0) reference[i] = level;
                else worst = std::max (worst, std::abs (level - reference[i]));
                if (f == 500.0 || f == 2000.0)
                {   // atraso além do que o circuito já tem: a fase do bloco contra a do circuito sozinho
                    const double rate = d.getCircuitRate();
                    const auto m = (size_t) (0.6 * rate), w = (size_t) std::lround (rate * 0.1);
                    Signal ci (m), co (m);
                    for (size_t k = 0; k < m; ++k) ci[k] = 1.0e-3 * std::sin (2.0 * pi * f / rate * (double) k);
                    d.runCircuit (ci.data(), co.data(), (int) m);
                    const auto c = tone (co, m - w, w, f, rate) / tone (ci, m - w, w, f, rate);
                    const double samples = -std::arg (g / c) / (2.0 * pi * f) * sr;
                    worstLatency = std::max (worstLatency, std::abs (samples - (double) d.getLatencySamples()));
                }
                ++i;
            }
            check (worst < 0.3 && worstLatency < 0.15, num (sr, 0) + " Hz: ganho a "_u + num (worst) + " dB dos 48 kHz; latência "_u + juce::String (d.getLatencySamples()) + " amostras, medida a "_u + num (worstLatency) + " dela");
        }
    }

    void testKnobMoves()
    {
        std::cout << "Dreamer: mexer nos knobs tocando não estala"_u << std::endl;
        const double sr = 48000.0;
        const auto in = guitarish (sr, 1.5, 0.15);
        const size_t at = 180 * (size_t) blockSize;
        struct Move { const char* name; float from[3], to[3]; };
        for (const Move& m : { Move { "Volume 0,2 -> 0,8", { 0.2f, 0.5f, 0.5f }, { 0.8f, 0.5f, 0.5f } }, Move { "Volume 0,8 -> 0,2", { 0.8f, 0.5f, 0.5f }, { 0.2f, 0.5f, 0.5f } },
                               Move { "Treble 0 -> 1", { 0.5f, 0.0f, 0.5f }, { 0.5f, 1.0f, 0.5f } }, Move { "Bass 1 -> 0", { 0.5f, 0.5f, 1.0f }, { 0.5f, 0.5f, 0.0f } },
                               Move { "tudo 0 -> 1", { 0.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f } } })
        {
            Dreamer d;
            setKnobs (d, m.from); prepare (d);
            const auto a = run (d, in);
            setKnobs (d, m.to); prepare (d);
            const auto b = run (d, in);
            setKnobs (d, m.from); prepare (d);
            const auto c = run (d, in, [&] (int block) { if ((size_t) block * blockSize == at) setKnobs (d, m.to); });
            const double regime = std::max (maxStep (a, at, in.size()), maxStep (b, at, in.size())), event = maxStep (c, at, in.size());
            check (event <= 1.2 * regime, juce::String::fromUTF8 (m.name) + ": maior salto "_u + num (event / regime) + "x o do regime");
        }
        Dreamer d;   // parado, sem sinal: o tone não tem corrente contínua, então girar não faz nada
        const float low[] { 0.0f, 0.0f, 0.0f }, high[] { 1.0f, 1.0f, 1.0f };
        setKnobs (d, low); prepare (d);
        double peak = 0.0;
        for (const double v : run (d, Signal (48000, 0.0), [&] (int block) { setKnobs (d, block % 40 < 20 ? low : high); })) peak = std::max (peak, std::abs (v));
        check (peak < 1.0e-4, "sem sinal, girar os três knobs não faz ruído: "_u + num (db (peak), 0) + " dB");
    }

    void testRobustness()
    {
        std::cout << "Dreamer: entradas extremas, NaN e alocações"_u << std::endl;
        juce::Random random (1);
        for (const double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            double peak = 0.0;
            bool finite = true;
            const auto listen = [&] (Dreamer& d, const Signal& in)
            {
                prepare (d, sr);
                for (const double v : run (d, in)) { finite = finite && std::isfinite (v); peak = std::max (peak, std::abs (v)); }
            };
            tube::iterations.reset();
            for (const auto& k : { std::array<float, 3> { 0.5f, 0.5f, 0.5f }, std::array<float, 3> { 1.0f, 1.0f, 1.0f } })
            {
                Dreamer d;
                setKnobs (d, k.data());
                const auto n = (size_t) (0.3 * sr);
                for (const double f : { 82.0, 997.0, 3300.0, 9000.0 })
                    for (const double a : { 0.3, 3.0 })
                    {
                        Signal in (n);
                        for (size_t i = 0; i < n; ++i) in[i] = a * std::sin (2.0 * pi * f / sr * (double) i);
                        listen (d, in);
                    }
                Signal noise (n), square (n);
                for (size_t i = 0; i < n; ++i) { noise[i] = 3.0 * (2.0 * random.nextDouble() - 1.0); square[i] = (i / 100) % 2 == 0 ? 3.0 : -3.0; }
                listen (d, noise);
                listen (d, square);
            }
            const auto& it = tube::iterations;
            check (finite && peak < 5.0, num (sr, 0) + " Hz, até 3 V na entrada: saída finita, pico de "_u + num (peak * Dreamer::voltsPerUnit, 0) + " V no alto-falante");
            check ((double) it.exhausted < 1.0e-5 * (double) it.solves, "    Newton: "_u + num ((double) it.total / (double) it.solves) + " voltas em média; esgotou "_u + juce::String ((juce::int64) it.exhausted) + " de "
                       + juce::String ((juce::int64) it.solves));
        }

        const float mid[] { 0.6f, 0.5f, 0.5f };
        const auto in = guitarish (48000.0, 1.0, 0.2);
        Dreamer clean, hurt;
        setKnobs (clean, mid); prepare (clean);
        setKnobs (hurt, mid); prepare (hurt);
        const auto good = run (clean, in);
        auto bad = in;
        for (size_t i = 4000; i < 4010; ++i) bad[i] = i % 2 ? std::numeric_limits<double>::quiet_NaN() : std::numeric_limits<double>::infinity();
        const auto out = run (hurt, bad, [&] (int block) { if (block == 100) hurt.poisonNext = true; });   // NaN na entrada e, depois, dentro do circuito
        double err = 0.0, ref = 0.0;
        bool finite = true;
        for (size_t i = 0; i < out.size(); ++i)
        {
            finite = finite && std::isfinite (out[i]);
            if (i > 40000) { err += (out[i] - good[i]) * (out[i] - good[i]); ref += good[i] * good[i]; }
        }
        check (finite && 10.0 * std::log10 (err / ref) < -30.0, "NaN e infinito na entrada e no estado: nunca saem, e o som volta ao normal ("_u + num (10.0 * std::log10 (err / ref), 0) + " dB de diferença depois)"_u);

        {   // um bloco anterior com defeito: amostras absurdas, mas finitas
            Dreamer d;
            setKnobs (d, mid); prepare (d);
            auto wild = in;
            for (size_t i = 4000; i < 4010; ++i) wild[i] = i % 2 ? 1.0e20 : -1.0e20;
            const auto y = run (d, wild);
            double e = 0.0, r = 0.0, peak = 0.0;
            for (size_t i = 0; i < y.size(); ++i)
            {
                peak = std::max (peak, std::isfinite (y[i]) ? std::abs (y[i]) : 1.0e30);
                if (i > 40000) { e += (y[i] - good[i]) * (y[i] - good[i]); r += good[i] * good[i]; }
            }
            check (peak < 5.0 && 10.0 * std::log10 (e / r) < -30.0, "amostras de 1e20 na entrada: saída limitada (pico "_u + num (peak) + "), e o som volta ao normal ("_u + num (10.0 * std::log10 (e / r), 0) + " dB de diferença depois)"_u);
        }

        juce::AudioBuffer<float> buffer (1, 512);
        AllocCounter::allocs = AllocCounter::frees = 0;
        for (int block = 0; block < 60; ++block)
        {
            const float v = (float) (block % 7) / 6.0f;
            hurt.setVolume (v); hurt.setTreble (1.0f - v); hurt.setBass (v);
            const int n = block % 3 == 0 ? 1 : block % 3 == 1 ? 512 : 77;
            for (int i = 0; i < n; ++i) buffer.setSample (0, i, 0.3f * std::sin (0.05f * (float) i));
            juce::dsp::AudioBlock<float> all (buffer);
            auto sub = all.getSubBlock (0, (size_t) n);
            juce::dsp::ProcessContextReplacing<float> ctx (sub);
            AllocCounter::active = true;
            if (block % 20 == 19) hurt.reset();
            hurt.process (ctx);
            AllocCounter::active = false;
        }
        check (AllocCounter::allocs == 0 && AllocCounter::frees == 0, "nenhuma alocação ao tocar, girar knobs, reiniciar e mudar o tamanho do bloco"_u);
    }

    void testAliasing()
    {
        std::cout << "Dreamer: aliasing até 20 kHz, seno de 0,25 V"_u << std::endl;
        const double sr = 48000.0;
        struct Case { float knobs[3]; std::array<double, 3> limit; };   // limite = medido + 2 dB
        for (const Case& c : { Case { { 0.5f, 0.5f, 0.5f }, { -94.5, -65.5, -50.5 } }, Case { { 1.0f, 0.7f, 0.5f }, { -49.0, -40.0, -31.5 } } })
        {
            std::array<double, 3> got {};
            size_t i = 0;
            for (const double f : { 1230.0, 2210.0, 3310.0 })
            {
                Dreamer d;
                setKnobs (d, c.knobs);
                prepare (d);
                const size_t n = (size_t) (1.5 * sr), window = 4800;   // 10 Hz por raia: a fundamental e os harmônicos caem nelas
                Signal in (n);
                for (size_t k = 0; k < n; ++k) in[k] = 0.25 * std::sin (2.0 * pi * f / sr * (double) k);
                const auto out = run (d, in);
                double harmonic = 0.0, other = 0.0;
                for (int bin = 1; bin <= 2000; ++bin)
                {
                    const double p = std::norm (tone (out, n - window, window, 10.0 * bin, sr));
                    (std::fmod (10.0 * bin, f) < 0.5 ? harmonic : other) += p;
                }
                got[i++] = 10.0 * std::log10 (other / harmonic);
            }
            check (got[0] < c.limit[0] && got[1] < c.limit[1] && got[2] < c.limit[2],
                   "Volume " + num (c.knobs[0]) + ", Treble " + num (c.knobs[1]) + ": " + num (got[0], 1) + " / " + num (got[1], 1) + " / " + num (got[2], 1) + " dB a 1,23 / 2,21 / 3,31 kHz");
        }
    }

    void testCpu()
    {
        std::cout << "Dreamer: CPU por bloco (saturado; e com os knobs girando)"_u << std::endl;
        for (const auto& [sr, n] : { std::pair { 48000.0, 32 }, { 48000.0, 128 }, { 96000.0, 64 }, { 192000.0, 32 } })
            for (const bool moving : { false, true })
            {
                Dreamer d;
                const float mid[] { 0.6f, 0.5f, 0.5f };
                setKnobs (d, mid);
                prepare (d, sr, n);
                const auto in = guitarish (sr, 3.0, 0.3);
                juce::AudioBuffer<float> buffer (1, n);
                std::vector<double> us;
                for (size_t pos = 0; pos + (size_t) n <= in.size(); pos += (size_t) n)
                {
                    for (int i = 0; i < n; ++i) buffer.setSample (0, i, (float) in[pos + (size_t) i]);
                    if (moving) { const float v = (pos / (size_t) (0.03 * sr)) % 2 == 0 ? 0.3f : 0.8f; d.setVolume (v); d.setTreble (v); d.setBass (v); }
                    juce::dsp::AudioBlock<float> all (buffer);
                    juce::dsp::ProcessContextReplacing<float> ctx (all);
                    const auto t = std::chrono::steady_clock::now();
                    d.process (ctx);
                    us.push_back (std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - t).count());
                }
                std::sort (us.begin(), us.end());
                double mean = 0.0;
                for (const double u : us) mean += u / (double) us.size();
                const double deadline = 1.0e6 * n / sr, p99 = us[us.size() * 99 / 100];
                std::cout << "    " << num (sr / 1000.0, 0) << "k/" << n << (moving ? ", girando: " : ": ") << "média "_u << num (mean, 1) << " us (" << num (100.0 * mean / deadline, 1) << " %), p99 " << num (p99, 1) << " ("
                          << num (100.0 * p99 / deadline, 1) << " %), pior " << num (us.back(), 1) << " (" << num (100.0 * us.back() / deadline, 1) << " %)" << std::endl;
                check (withinTime (mean < 0.25 * deadline), "média abaixo de 25 % do prazo"_u);
            }
        std::cout << "    memória: "_u << sizeof (Dreamer) << " bytes por instância, fora os buffers do oversampling"_u << std::endl;
    }
}

int main (int argc, char** argv)
{
    const bool quick = argc > 1 && juce::String (argv[1]) == "--quick";
    testBias();
    testSmallSignal();
    testLargeSignal();
    testNote();
    if (! quick)
    {
        testSilence();
        testRates();
        testKnobMoves();
        testRobustness();
        testAliasing();
        testCpu();
    }
    std::cout << (failures == 0 ? juce::String ("Todos os testes passaram.") : juce::String (failures) + " falha(s).") << std::endl;
    return failures == 0 ? 0 : 1;
}
