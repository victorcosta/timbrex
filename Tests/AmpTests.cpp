// Testes dos amps modelados do circuito (TBX-713). Uso: TimbrexAmpTests [--quick] [dreamer|vocare|albus]
// Os mesmos testes para todos: cada amp entra por um "Rig" com os knobs, os nós e as referências dele.
//   --quick: só o repouso e o circuito contra o ngspice, sem aliasing nem CPU.
#include <juce_dsp/juce_dsp.h>

#include "AlbusSpice.h"
#include "AllocCounter.h"
#include "AmpSpice.h"
#include "TimeLimit.h"
#include "Text.h"
#include "VocareSpice.h"
#include "dsp/Albus.h"
#include "dsp/Dreamer.h"
#include "dsp/Vocare.h"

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

    using Knobs = std::array<float, 12>;   // cada amp usa os primeiros
    struct Move { const char* name; Knobs from, to; };
    struct AliasCase { Knobs knobs; std::array<double, 3> limit; };   // limite = medido + 2 dB

    struct DreamerRig
    {
        using Amp = Dreamer;
        static constexpr const char* name = "Dreamer";
        static constexpr double sheetTolerance = 0.20;   // a da própria folha
        static constexpr int numKnobs = 3;
        static void set (Amp& d, const float* k) { d.setVolume (k[0]); d.setTreble (k[1]); d.setBass (k[2]); }
        static std::vector<std::pair<const char*, double>> bias()
        {
            const auto b = Amp::bias();
            return { { "va", b.va }, { "vb", b.vb }, { "vc", b.vc }, { "vd", b.vd }, { "p1", b.p1 }, { "k1", b.k1 }, { "p2", b.p2 }, { "ka", b.ka }, { "p4", b.p4 }, { "ke", b.ke },
                     { "pa", b.pa }, { "pb", b.pb }, { "k5", b.k5 } };
        }
        static constexpr const auto& spiceBias = ampSpice::bias;
        static constexpr const auto& small = ampSpice::small;
        static constexpr const auto& big = ampSpice::big;
        static constexpr const auto& notes = ampSpice::notes;
        static constexpr const auto& wave = ampSpice::wave;
        static constexpr Knobs mid { 0.6f, 0.5f, 0.5f };
        static constexpr const char* nodes[] { "grade do 2o estágio", "grade do estágio extra", "saída do estágio extra", "grade da 6V6", "alto-falante" };
        static constexpr Move moves[] { { "Volume 0,2 -> 0,8", { 0.2f, 0.5f, 0.5f }, { 0.8f, 0.5f, 0.5f } }, { "Volume 0,8 -> 0,2", { 0.8f, 0.5f, 0.5f }, { 0.2f, 0.5f, 0.5f } },
                                        { "Treble 0 -> 1", { 0.5f, 0.0f, 0.5f }, { 0.5f, 1.0f, 0.5f } }, { "Bass 1 -> 0", { 0.5f, 0.5f, 1.0f }, { 0.5f, 0.5f, 0.0f } },
                                        { "tudo 0 -> 1", { 0.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f } } };
        static constexpr AliasCase alias[] { { { 0.5f, 0.5f, 0.5f }, { -94.5, -65.5, -50.5 } }, { { 1.0f, 0.7f, 0.5f }, { -49.0, -40.0, -31.5 } } };
    };

    struct VocareRig
    {
        using Amp = Vocare;
        static constexpr const char* name = "Vocare";
        static constexpr double sheetTolerance = 0.20;
        static constexpr int numKnobs = 5;   // com a chave Mode (0 = Bright, 1 = Dark)
        static void set (Amp& d, const float* k) { d.setVolume (k[0]); d.setTreble (k[1]); d.setBass (k[2]); d.setCut (k[3]); d.setMode (k[4] > 0.5f ? Vocare::Mode::dark : Vocare::Mode::bright); }
        static std::vector<std::pair<const char*, double>> bias()
        {
            const auto b = Amp::bias();
            return { { "va", b.va }, { "vb", b.vb }, { "vc", b.vc }, { "vd", b.vd }, { "ve", b.ve }, { "p1", b.p1 }, { "k1", b.k1 }, { "pa", b.pa }, { "ka", b.ka }, { "kf", b.kf },
                     { "p5", b.p5 }, { "p6", b.p6 }, { "k5", b.k5 }, { "kk", b.kk } };
        }
        static constexpr const auto& spiceBias = vocareSpice::bias;
        static constexpr const auto& small = vocareSpice::small;
        static constexpr const auto& big = vocareSpice::big;
        static constexpr const auto& notes = vocareSpice::notes;
        static constexpr const auto& wave = vocareSpice::wave;
        static constexpr Knobs mid { 0.6f, 0.5f, 0.5f, 0.3f };
        static constexpr const char* nodes[] { "grade do Top Boost", "saída do seguidor de catodo", "entrada do inversor", "grade das EL84", "alto-falante" };
        static constexpr Move moves[] { { "Volume 0,2 -> 0,8", { 0.2f, 0.5f, 0.5f, 0.3f }, { 0.8f, 0.5f, 0.5f, 0.3f } }, { "Volume 0,8 -> 0,2", { 0.8f, 0.5f, 0.5f, 0.3f }, { 0.2f, 0.5f, 0.5f, 0.3f } },
                                        { "Treble 0 -> 1", { 0.5f, 0.0f, 0.5f, 0.3f }, { 0.5f, 1.0f, 0.5f, 0.3f } }, { "Bass 1 -> 0", { 0.5f, 0.5f, 1.0f, 0.3f }, { 0.5f, 0.5f, 0.0f, 0.3f } },
                                        { "Bright -> Dark", { 0.5f, 0.8f, 0.5f, 0.0f, 0.0f }, { 0.5f, 0.8f, 0.5f, 0.0f, 1.0f } }, { "Dark -> Bright", { 0.5f, 0.8f, 0.5f, 0.0f, 1.0f }, { 0.5f, 0.8f, 0.5f, 0.0f, 0.0f } },
                                        { "Cut 0 -> 1", { 0.5f, 0.5f, 0.5f, 0.0f }, { 0.5f, 0.5f, 0.5f, 1.0f } }, { "tudo 0 -> 1", { 0.0f, 0.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f, 1.0f } } };
        static constexpr AliasCase alias[] { { { 0.5f, 0.5f, 0.5f, 0.3f }, { -78.0, -48.0, -46.5 } }, { { 1.0f, 0.7f, 0.5f, 0.0f }, { -35.0, -35.0, -28.0 } } };
    };
    constexpr Knobs with (Knobs k, size_t at, float v) { k[at] = v; return k; }
    struct AlbusRig
    {
        using Amp = Albus;
        static constexpr const char* name = "Albus";
        static constexpr double sheetTolerance = 0.05;
        static constexpr int numKnobs = 12;   // os oito knobs, Voice (0 = Rock, 1 = Jazz, 2 = PAB), Deep, Bright e o canal overdrive
        static void set (Amp& d, const float* k)
        {
            d.setVolume (k[0]); d.setTreble (k[1]); d.setMiddle (k[2]); d.setBass (k[3]); d.setOverdrive (k[4]); d.setRatio (k[5]); d.setMaster (k[6]); d.setPresence (k[7]);
            d.setVoice (k[8] > 1.5f ? Albus::Voice::pab : k[8] > 0.5f ? Albus::Voice::jazz : Albus::Voice::rock);
            d.setDeep (k[9] > 0.5f); d.setBright (k[10] > 0.5f); d.setOverdriveOn (k[11] > 0.5f);
        }
        static std::vector<std::pair<const char*, double>> bias()
        {
            const auto b = Amp::bias();
            return { { "va", b.va }, { "vb", b.vb }, { "vc", b.vc }, { "vd", b.vd }, { "ve", b.ve }, { "p1", b.p1 }, { "k1", b.k1 }, { "p2", b.p2 }, { "p3", b.p3 }, { "k3", b.k3 },
                     { "p4", b.p4 }, { "p5", b.p5 }, { "p6", b.p6 }, { "k5", b.k5 } };
        }
        static constexpr const auto& spiceBias = albusSpice::bias;
        static constexpr const auto& small = albusSpice::small;
        static constexpr const auto& big = albusSpice::big;
        static constexpr const auto& notes = albusSpice::notes;
        static constexpr const auto& wave = albusSpice::wave;
        static constexpr const char* nodes[] { "grade do 2o triodo", "saída do pré limpo", "entrada do inversor", "grade das 6L6", "alto-falante" };
        static constexpr Knobs mid { 0.6f, 0.5f, 0.5f, 0.5f, 0.6f, 0.5f, 0.4f, 0.5f, 0.0f, 0.0f, 0.0f, 1.0f };   // com o overdrive, que é o caso mais caro
        static constexpr Knobs clean { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f };
        static constexpr Knobs hot { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 2.0f, 1.0f, 1.0f, 1.0f };
        static constexpr Move moves[] { { "Volume 0,2 -> 0,8", with (clean, 0, 0.2f), with (clean, 0, 0.8f) }, { "Treble 0 -> 1", with (clean, 1, 0.0f), with (clean, 1, 1.0f) },
                                        { "Middle 0 -> 1", with (clean, 2, 0.0f), with (clean, 2, 1.0f) }, { "Bass 1 -> 0", with (clean, 3, 1.0f), with (clean, 3, 0.0f) },
                                        { "Overdrive 0,2 -> 0,9", with (mid, 4, 0.2f), with (mid, 4, 0.9f) }, { "Ratio 0 -> 1", with (mid, 5, 0.0f), with (mid, 5, 1.0f) },
                                        { "Master 0,1 -> 0,8", with (clean, 6, 0.1f), with (clean, 6, 0.8f) }, { "Master 0,8 -> 0,1", with (mid, 6, 0.8f), with (mid, 6, 0.1f) },
                                        { "Presence 0 -> 1", with (clean, 7, 0.0f), with (clean, 7, 1.0f) }, { "Rock -> Jazz", with (clean, 8, 0.0f), with (clean, 8, 1.0f) },
                                        { "Jazz -> PAB", with (clean, 8, 1.0f), with (clean, 8, 2.0f) }, { "PAB -> Rock, no overdrive", with (mid, 8, 2.0f), with (mid, 8, 0.0f) },
                                        { "Deep liga", with (clean, 9, 0.0f), with (clean, 9, 1.0f) }, { "Bright liga", with (clean, 10, 0.0f), with (clean, 10, 1.0f) },
                                        { "Deep e Bright desligam", with (with (clean, 9, 1.0f), 10, 1.0f), clean }, { "limpo -> overdrive", with (mid, 11, 0.0f), mid },
                                        { "overdrive -> limpo", mid, with (mid, 11, 0.0f) }, { "tudo 0 -> 1", {}, hot } };
        static constexpr AliasCase alias[] { { clean, { -86.0, -82.0, -81.0 } }, { mid, { -57.0, -42.5, -37.0 } },
                                              { { 1.0f, 0.7f, 0.5f, 0.5f, 1.0f, 0.5f, 0.4f, 0.5f, 2.0f, 0.0f, 1.0f, 1.0f }, { -32.5, -31.5, -31.5 } } };
    };
    // Iguais nas três referências (amps.py)
    static_assert (std::size (ampSpice::freqs) == std::size (vocareSpice::freqs) && std::size (ampSpice::amps) == std::size (vocareSpice::amps)
                   && ampSpice::numHarmonics == vocareSpice::numHarmonics);
    static_assert (std::size (ampSpice::freqs) == std::size (albusSpice::freqs) && std::size (ampSpice::amps) == std::size (albusSpice::amps)
                   && ampSpice::numHarmonics == albusSpice::numHarmonics);

    /** Todos os controles em `v`, de 0 a 1; nas chaves de três posições, 1 é a última. */
    template <class Rig> Knobs all (float v) { Knobs k; k.fill (v); if constexpr (std::is_same_v<Rig, AlbusRig>) k[8] = 2.0f * v; return k; }

    template <class Rig> juce::String knobText (const float* k)
    {
        juce::StringArray t;
        for (int i = 0; i < Rig::numKnobs; ++i) t.add (num (k[i]));
        return t.joinIntoString ("/");
    }
    template <class Amp> void prepare (Amp& d, double sr = 48000.0, int block = blockSize) { d.prepare ({ sr, (juce::uint32) block, 1 }); }

    /** Pelo caminho do bloco: oversampling incluído. */
    template <class Amp>
    Signal run (Amp& d, const Signal& in, const std::function<void (int)>& beforeBlock = {}, int block = blockSize)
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
    template <class Rig>
    void testBias()
    {
        std::cout << Rig::name << ": tensões de repouso contra o ngspice e contra as anotadas no esquema"_u << std::endl;
        const auto ours = Rig::bias();
        double worst = 0.0, worstSheet = 0.0;
        for (const auto& [name, v] : ours)
            for (const auto& r : Rig::spiceBias)
                if (juce::String (r.node) == name)
                {
                    worst = std::max (worst, std::abs (v / r.spice - 1.0));
                    if (r.schematic > 0.0) worstSheet = std::max (worstSheet, std::abs (v / r.schematic - 1.0));
                    std::cout << "    " << std::setw (3) << name << "  " << num (v) << " V; ngspice " << num (r.spice) << (r.schematic > 0.0 ? "; esquema " + num (r.schematic, 1) : juce::String()) << std::endl;
                }
        check (worst < 0.005, juce::String ((int) ours.size()) + " pontos iguais ao ngspice: pior "_u + num (worst * 100.0) + " %");
        check (worstSheet < Rig::sheetTolerance, "a até "_u + num (100.0 * Rig::sheetTolerance, 0) + " % das anotadas no esquema: pior "_u + num (worstSheet * 100.0, 1) + " %");
    }

    template <class Rig>
    void testSmallSignal()
    {
        std::cout << Rig::name << ": pequeno sinal em cada estágio, contra o ngspice"_u << std::endl;
        typename Rig::Amp d;
        std::array<double, 5> worst {};
        for (const auto& k : Rig::small)
        {
            Rig::set (d, k.knobs);
            prepare (d);
            const double rate = d.getCircuitRate();
            const auto n = (size_t) (0.6 * rate);
            Signal impulse (n, 0.0), a (n), z (n);
            double loudest = -200.0;                         // pequeno em qualquer estágio e posição dos knobs: com o Master em 0, o alto-falante sozinho não diz quanto o pré amplifica
            for (const auto& stage : k.db) loudest = std::max (loudest, *std::max_element (std::begin (stage), std::end (stage)));
            const double height = 0.3 / juce::Decibels::decibelsToGain (loudest);
            for (size_t s = 0; s < 5; ++s)
            {
                impulse[0] = -height;                        // metade da diferença entre os dois sentidos: tira o repouso e os harmônicos pares
                d.runCircuit (impulse.data(), z.data(), (int) n, (typename Rig::Amp::Node) s);
                impulse[0] = height;
                d.runCircuit (impulse.data(), a.data(), (int) n, (typename Rig::Amp::Node) s);
                for (size_t i = 0; i < n; ++i) a[i] = 0.5 * (a[i] - z[i]);
                for (size_t f = 0; f < std::size (ampSpice::freqs); ++f)
                {
                    const double got = db (std::abs (tone (a, 0, n, ampSpice::freqs[f], rate)) * (double) n / 2.0 / height);
                    const double e = got - k.db[s][f];
                    worst[s] = std::max (worst[s], std::abs (e));
                    if (std::abs (e) > 0.5)
                        std::cout << "    " << knobText<Rig> (k.knobs) << ", " << juce::String::fromUTF8 (Rig::nodes[s]) << ", " << ampSpice::freqs[f] << " Hz: "
                                  << num (got) << " dB, ngspice " << num (k.db[s][f]) << std::endl;
                }
            }
        }
        for (size_t s = 0; s < 5; ++s)
            check (worst[s] < 0.5, juce::String::fromUTF8 (Rig::nodes[s]) + ": 40 Hz a 12 kHz em "_u + juce::String ((int) std::size (Rig::small)) + " posições dos knobs, pior erro "_u + num (worst[s]) + " dB");
    }

    template <class Rig>
    void testLargeSignal()
    {
        std::cout << Rig::name << ": nível, harmônicos e queda da fonte com sinal forte, contra o ngspice"_u << std::endl;
        typename Rig::Amp d;
        double worstLevel = 0.0, worstThd = 0.0, worstSupply = 0.0;
        for (const auto& k : Rig::big)
            for (size_t a = 0; a < std::size (ampSpice::amps); ++a)
            {
                Rig::set (d, k.knobs);
                prepare (d);
                const double rate = d.getCircuitRate();
                const auto window = (size_t) std::lround (rate / ampSpice::f0 * 8.0), n = (size_t) (0.6 * rate) + window;
                Signal in (n), out (n), supply (n);
                for (size_t i = 0; i < n; ++i) in[i] = ampSpice::amps[a] * std::sin (2.0 * pi * ampSpice::f0 / rate * (double) i);
                d.runCircuit (in.data(), out.data(), (int) n, Rig::Amp::speaker, supply.data());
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
                std::cout << "    " << knobText<Rig> (k.knobs) << ", " << num (ampSpice::amps[a]) << " V: " << num (h1) << " V ("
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

    template <class Rig>
    void testNote()
    {
        std::cout << Rig::name << ": forma de onda de uma nota, do repouso, contra o ngspice"_u << std::endl;
        typename Rig::Amp d;
        size_t w = 0;
        for (const auto& note : Rig::notes)
        {
            Rig::set (d, note.knobs);
            prepare (d);
            const double rate = d.getCircuitRate();
            const int factor = (int) std::lround (rate / ampSpice::noteRate);
            const size_t points = std::size (Rig::wave[w]);
            Signal in (points * (size_t) factor), out (in.size());
            for (size_t i = 0; i < in.size(); ++i) in[i] = note.amp * pluck ((double) i / rate);
            d.runCircuit (in.data(), out.data(), (int) in.size());
            double err = 0.0, ref = 0.0, peak = 0.0;
            for (size_t i = 0; i < points; ++i)
            {
                const double want = Rig::wave[w][i], got = out[i * (size_t) factor];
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

    template <class Rig>
    void testSilence()
    {
        std::cout << Rig::name << ": silêncio e repouso"_u << std::endl;
        for (const double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            for (const float k : { 0.5f, 1.0f })   // o ganho com tudo no máximo passa de 90 dB
            {
                typename Rig::Amp d;
                Rig::set (d, all<Rig> (k).data());
                prepare (d, sr);
                const auto out = run (d, Signal ((size_t) sr, 0.0));
                double start = 0.0, later = 0.0;
                for (size_t i = 0; i < out.size(); ++i) { auto& m = i < out.size() * 9 / 10 ? start : later; m = std::max (m, std::abs (out[i])); }
                check (db (start) < (k < 1.0f ? -100.0 : -70.0) && db (later) < -100.0, "knobs em " + num (k, 1) + ", sem sinal, a " + num (sr, 0) + " Hz: " + num (db (start), 0) + " dB ao ligar, "
                           + num (std::max (db (later), -200.0), 0) + " dB depois");
            }
        }
    }

    template <class Rig>
    void testRates()
    {
        std::cout << Rig::name << ": o mesmo som em qualquer taxa, com a latência informada"_u << std::endl;
        Knobs knobs = Rig::mid;
        knobs[0] = 0.5f;
        double reference[4] {};
        for (const double sr : { 48000.0, 44100.0, 88200.0, 96000.0, 192000.0 })
        {
            typename Rig::Amp d;
            Rig::set (d, knobs.data());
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

    template <class Rig>
    void testKnobMoves (double sr)
    {
        std::cout << Rig::name << ": mexer nos knobs tocando não estala, a "_u << num (sr, 0) << " Hz" << std::endl;
        const auto in = guitarish (sr, 1.5, 0.15);
        const size_t at = (size_t) (0.48 * sr) / blockSize * blockSize;
        for (const Move& m : Rig::moves)
        {
            typename Rig::Amp d;
            Rig::set (d, m.from.data()); prepare (d, sr);
            const auto a = run (d, in);
            Rig::set (d, m.to.data()); prepare (d, sr);
            const auto b = run (d, in);
            Rig::set (d, m.from.data()); prepare (d, sr);
            const auto c = run (d, in, [&] (int block) { if ((size_t) block * blockSize == at) Rig::set (d, m.to.data()); });
            const double regime = std::max (maxStep (a, at, in.size()), maxStep (b, at, in.size())), event = maxStep (c, at, in.size());
            double left = 0.0, change = 0.0;                 // e chega ao som do ajuste novo: o que falta no fim, contra o que ele mudou. Com tudo no máximo, a fonte ainda se recupera
            for (size_t i = in.size() - (size_t) (0.25 * sr); i < in.size(); ++i) { left += (c[i] - b[i]) * (c[i] - b[i]); change += (a[i] - b[i]) * (a[i] - b[i]); }
            const double settled = 10.0 * std::log10 (std::max (left, 1.0e-30) / std::max (change, 1.0e-30));
            check (event <= 1.2 * regime && settled < -20.0, juce::String::fromUTF8 (m.name) + ": maior salto "_u + num (event / regime) + "x o do regime; chega ao ajuste novo (faltam " + num (settled, 0) + " dB da mudança)"_u);
        }
        typename Rig::Amp d;   // parado, sem sinal: o tone não tem corrente contínua, então girar não faz nada
        const auto low = all<Rig> (0.0f), high = all<Rig> (1.0f);
        Rig::set (d, low.data()); prepare (d, sr);
        double peak = 0.0;
        for (const double v : run (d, Signal (48000, 0.0), [&] (int block) { Rig::set (d, (block % 40 < 20 ? low : high).data()); })) peak = std::max (peak, std::abs (v));
        check (peak < 1.0e-4, "sem sinal, girar os knobs não faz ruído: "_u + num (db (peak), 0) + " dB");
    }

    template <class Rig>
    void testRobustness()
    {
        std::cout << Rig::name << ": entradas extremas, NaN e alocações"_u << std::endl;
        juce::Random random (1);
        for (const double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            double peak = 0.0;
            bool finite = true;
            const auto listen = [&] (typename Rig::Amp& d, const Signal& in)
            {
                prepare (d, sr);
                for (const double v : run (d, in)) { finite = finite && std::isfinite (v); peak = std::max (peak, std::abs (v)); }
            };
            tube::iterations.reset();
            auto open = all<Rig> (1.0f);                  // no Vocare, com o Cut aberto e nas duas posições do Mode
            if constexpr (std::is_same_v<Rig, VocareRig>) open[3] = 0.0f;
            auto other = open;
            other[4] = 0.0f;
            auto quiet = open;                            // no Albus, o canal limpo
            quiet[11] = 0.0f;
            for (const auto& k : { Rig::mid, other, open, quiet })
            {
                typename Rig::Amp d;
                Rig::set (d, k.data());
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
            check (finite && peak < 5.0, num (sr, 0) + " Hz, até 3 V na entrada: saída finita, pico de "_u + num (peak * Rig::Amp::voltsPerUnit, 0) + " V no alto-falante");
            check ((double) it.exhausted < 1.0e-5 * (double) it.solves, "    Newton: "_u + num ((double) it.total / (double) it.solves) + " voltas em média; esgotou "_u + juce::String ((juce::int64) it.exhausted) + " de "
                       + juce::String ((juce::int64) it.solves));
        }

        const float* mid = Rig::mid.data();
        const auto in = guitarish (48000.0, 1.0, 0.2);
        typename Rig::Amp clean, hurt;
        Rig::set (clean, mid); prepare (clean);
        Rig::set (hurt, mid); prepare (hurt);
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
            typename Rig::Amp d;
            Rig::set (d, mid); prepare (d);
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
            auto turned = all<Rig> (v);
            turned[1] = turned[3] = 1.0f - v;
            Rig::set (hurt, turned.data());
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

    template <class Rig>
    void testAliasing()
    {
        std::cout << Rig::name << ": aliasing até 20 kHz, seno de 0,25 V"_u << std::endl;
        const double sr = 48000.0;
        for (const AliasCase& c : Rig::alias)
        {
            std::array<double, 3> got {};
            size_t i = 0;
            for (const double f : { 1230.0, 2210.0, 3310.0 })
            {
                typename Rig::Amp d;
                Rig::set (d, c.knobs.data());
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

    template <class Rig>
    void testCpu()
    {
        std::cout << Rig::name << ": CPU por bloco (saturado; e com os knobs girando)"_u << std::endl;
        for (const auto& [sr, n] : { std::pair { 48000.0, 32 }, { 48000.0, 128 }, { 96000.0, 64 }, { 192000.0, 32 } })
            for (const bool moving : { false, true })
            {
                typename Rig::Amp d;
                Rig::set (d, Rig::mid.data());
                prepare (d, sr, n);
                const auto in = guitarish (sr, 3.0, 0.3);
                juce::AudioBuffer<float> buffer (1, n);
                std::vector<double> us;
                for (size_t pos = 0; pos + (size_t) n <= in.size(); pos += (size_t) n)
                {
                    for (int i = 0; i < n; ++i) buffer.setSample (0, i, (float) in[pos + (size_t) i]);
                    if (moving) { const float v = (pos / (size_t) (0.03 * sr)) % 2 == 0 ? 0.3f : 0.8f; auto turned = all<Rig> (v); if constexpr (std::is_same_v<Rig, AlbusRig>) turned[11] = 1.0f; Rig::set (d, turned.data()); }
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
        std::cout << "    memória: "_u << sizeof (typename Rig::Amp) << " bytes por instância, fora os buffers do oversampling"_u << std::endl;
    }
}

/** O canal overdrive ligado logo depois de tocar forte no limpo, com a fonte ainda cedida: as válvulas dele partem do repouso daquele momento. O que sobra é a fonte voltando,
    amplificada pelo canal, e o circuito calculado o tempo todo dá o mesmo (1,2 V no alto-falante aos 500 ms). Do repouso normal, eram 3,4 V aos 100 ms. */
static void testAlbusChannelAfterSag()
{
    std::cout << "Albus: ligar o overdrive com a fonte cedida"_u << std::endl;
    for (const double sr : { 48000.0, 192000.0 })
        for (const double wait : { 0.1, 0.5 })
        {
            Albus d;
            Knobs k = AlbusRig::clean;
            k[0] = 0.8f; k[6] = 1.0f;
            AlbusRig::set (d, k.data());
            prepare (d, sr);
            const size_t loud = (size_t) sr, at = (size_t) ((1.0 + wait) * sr) / blockSize * blockSize, n = at + (size_t) (0.4 * sr);
            Signal in (n, 0.0);
            for (size_t i = 0; i < loud; ++i) in[i] = 0.5 * std::sin (2.0 * pi * 220.0 / sr * (double) i);
            const auto still = run (d, in);
            prepare (d, sr);
            const auto out = run (d, in, [&] (int block) { if ((size_t) block * blockSize == at) d.setOverdriveOn (true); });
            double thump = 0.0;
            for (size_t i = at; i < n; ++i) thump = std::max (thump, std::abs (out[i] - still[i]));
            check (thump < 0.035, num (sr, 0) + " Hz, " + num (wait * 1000.0, 0) + " ms depois da nota: baque de "_u + num (db (thump), 0) + " dB");
        }
    for (const double sr : { 48000.0, 192000.0 })   // desligado no meio de uma nota e religado no silêncio: volta do repouso, e não de onde parou (que daria -61 a -68 dB)
    {
        Albus d;
        AlbusRig::set (d, AlbusRig::mid.data());
        prepare (d, sr);
        const auto blockAt = [&] (double t) { return (int) (t * sr) / blockSize; };
        const int off = blockAt (0.3), on = blockAt (1.0);
        Signal in ((size_t) (1.4 * sr), 0.0);
        for (size_t i = 0; i < (size_t) (0.5 * sr); ++i) in[i] = 0.3 * std::sin (2.0 * pi * 220.0 / sr * (double) i);
        const auto out = run (d, in, [&] (int block) { if (block == off || block == on) d.setOverdriveOn (block == on); });
        double thump = 0.0;
        for (size_t i = (size_t) on * blockSize; i < out.size(); ++i) thump = std::max (thump, std::abs (out[i]));
        check (db (thump) < -71.0, num (sr, 0) + " Hz, religar no silêncio: "_u + num (db (thump), 0) + " dB");
    }
}

template <class Rig>
static void testAmp (bool quick)
{
    testBias<Rig>();
    testSmallSignal<Rig>();
    testLargeSignal<Rig>();
    testNote<Rig>();
    if (quick) return;
    testSilence<Rig>();
    testRates<Rig>();
    testKnobMoves<Rig> (48000.0);
    testKnobMoves<Rig> (192000.0);
    testRobustness<Rig>();
    testAliasing<Rig>();
    testCpu<Rig>();
}

int main (int argc, char** argv)
{
    const juce::StringArray args (argv + 1, argc - 1);
    const bool quick = args.contains ("--quick");
    const bool every = ! args.contains ("dreamer") && ! args.contains ("vocare") && ! args.contains ("albus");
    if (every || args.contains ("dreamer")) testAmp<DreamerRig> (quick);
    if (every || args.contains ("vocare"))  testAmp<VocareRig> (quick);
    if (every || args.contains ("albus"))   testAmp<AlbusRig> (quick);
    if ((every || args.contains ("albus")) && ! quick) testAlbusChannelAfterSag();
    std::cout << (failures == 0 ? juce::String ("Todos os testes passaram.") : juce::String (failures) + " falha(s).") << std::endl;
    return failures == 0 ? 0 : 1;
}
