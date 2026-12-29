// Testes do motor do gabinete de referência (TBX-751). Uso: TimbrexCabTests [entrada.wav pasta]: com argumentos, grava a entrada pelas 28 medidas.
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>

#include "AllocCounter.h"
#include "Text.h"
#include "TimeLimit.h"
#include "dsp/DreamerCab.h"

#include <chrono>
#include <iostream>
#include <set>

namespace
{
    int failures = 0;
    void check (bool ok, const juce::String& what) { std::cout << (ok ? "  ok    " : "  FALHA ") << what << std::endl; if (! ok) ++failures; }
    juce::String num (double v, int d = 2) { return (d == 0 ? juce::String (juce::roundToInt (v)) : juce::String (v, d)).replaceCharacter ('.', ','); }
    double db (double x) { return 20.0 * std::log10 (std::max (std::abs (x), 1.0e-12)); }

    std::vector<float> plucks (double sr, double seconds)
    {
        std::vector<float> x ((size_t) (sr * seconds));
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double t = std::fmod ((double) i / sr, 0.4);
            x[i] = (float) (0.4 * std::exp (-4.0 * t) * (std::sin (691.0 * t) + 0.5 * std::sin (2073.0 * t) + 0.3 * std::sin (9425.0 * t) + 0.2 * std::sin (18850.0 * t)));
        }
        return x;
    }
    std::vector<float> run (DreamerCab& cab, std::vector<float> x, int block, const std::function<void (size_t)>& before = {})
    {
        for (size_t pos = 0; pos < x.size(); pos += (size_t) block)
        {
            if (before) before (pos);
            cab.process (x.data() + pos, (int) std::min ((size_t) block, x.size() - pos));
        }
        return x;
    }
    double difference (const std::vector<float>& a, const std::vector<float>& b, size_t from = 0)
    {
        double e = 0.0, r = 0.0;
        for (size_t i = from; i < a.size(); ++i) { e += (a[i] - b[i]) * (double) (a[i] - b[i]); r += a[i] * (double) a[i]; }
        return 10.0 * std::log10 (e / r + 1.0e-20);
    }
    float maxStep (const std::vector<float>& x, size_t from, size_t to) { float m = 0.0f; for (size_t i = from + 2; i < to; ++i) m = std::max (m, std::abs (x[i] - 2.0f * x[i - 1] + x[i - 2])); return m; }

    void testSetups()
    {
        std::cout << "As 28 medidas incorporadas"_u << std::endl;
        std::map<juce::String, int> perMic;
        std::set<juce::String> names;
        for (const auto& s : DreamerCab::setups()) { ++perMic[s.mic]; names.insert (juce::String (s.mic) + " " + s.position); }
        check (names.size() == 28 && perMic["SM57"] == 4 && perMic["i5"] == 4 && perMic["MD421"] == 4 && perMic["SM7B"] == 4 && perMic["SM94"] == 4 && perMic["C414"] == 4 && perMic["R121"] == 4,
               "28 combinações diferentes, com o número certo por microfone"_u);
        DreamerCab cab;
        cab.prepare (48000.0);
        bool distinct = true, sane = true;
        for (int i = 0; i < DreamerCab::numIrs; ++i)
        {
            float peak = 0.0f;
            for (const float v : cab.getIr (i)) peak = std::max (peak, std::abs (v));
            sane = sane && peak > 0.005f && peak < 0.3f;
            for (int k = 0; k < i; ++k) distinct = distinct && difference (cab.getIr (i), cab.getIr (k)) > -40.0;
        }
        check (sane && distinct, "cada uma aponta para um arquivo que existe, com som, e nenhuma repete outra"_u);
    }

    void testConvolution()
    {
        std::cout << "Convolução contra a conta direta"_u << std::endl;
        for (const double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            const auto x = plucks (sr, 0.25);
            double worst = -200.0;
            for (const int block : { 1, 32, 100, 128, 480, 1024 })
            {
                if (block == 1 && sr > 50000.0) continue;
                DreamerCab cab;
                cab.prepare (sr);
                cab.setSetup (24);
                const auto& h = cab.getIr (24);
                std::vector<float> want (x.size());
                for (size_t n = 0; n < x.size(); n += 7)   // uma em cada 7 basta
                {
                    double s = 0.0;
                    for (size_t k = 0; k <= std::min (n, h.size() - 1); ++k) s += h[k] * (double) x[n - k];
                    want[n] = (float) s;
                }
                auto got = run (cab, x, block);
                for (size_t n = 0; n < got.size(); ++n) if (n % 7) got[n] = 0.0f;
                worst = std::max (worst, difference (want, got));
            }
            check (worst < -100.0, num (sr, 0) + " Hz, blocos de 1 a 1024, sem latência: erro de "_u + num (worst, 0) + " dB");
        }
        DreamerCab a, b;   // a mesma resposta nas outras taxas
        a.prepare (48000.0);
        double worst = 0.0;
        for (const double sr : { 44100.0, 96000.0, 192000.0 })
        {
            b.prepare (sr);
            for (const int i : { 1, 6, 24, 27 })
                for (const double f : { 60.0, 120.0, 400.0, 1500.0, 4000.0, 8000.0 })
                {
                    const auto level = [f] (const std::vector<float>& h, double rate) { std::complex<double> s; for (size_t k = 0; k < h.size(); ++k) s += (double) h[k] * std::polar (1.0, -juce::MathConstants<double>::twoPi * f / rate * (double) k); return db (std::abs (s)); };
                    worst = std::max (worst, std::abs (level (a.getIr (i), 48000.0) - level (b.getIr (i), sr)));
                }
        }
        check (worst < 0.3, "44,1, 96 e 192 kHz soam como 48: até "_u + num (worst) + " dB de 60 Hz a 8 kHz"_u);
    }

    void testChange()
    {
        std::cout << "Trocar de microfone e posição com som"_u << std::endl;
        const auto x = plucks (48000.0, 1.2);
        double worst = 0.0, late = -200.0;
        juce::Random random (3);
        for (int n = 0; n < 60; ++n)
        {
            const int from = random.nextInt (DreamerCab::numIrs), to = (from + 1 + random.nextInt (DreamerCab::numIrs - 1)) % DreamerCab::numIrs;
            const size_t at = 128 * (size_t) (200 + random.nextInt (60));
            DreamerCab a, b, c;
            for (auto* cab : { &a, &b, &c }) cab->prepare (48000.0);
            const auto ya = run (a, x, 128, [&] (size_t) { a.setSetup (from); }), yb = run (b, x, 128, [&] (size_t) { b.setSetup (to); });
            const auto yc = run (c, x, 128, [&] (size_t pos) { c.setSetup (pos < at ? from : to); });
            worst = std::max (worst, (double) (maxStep (yc, at - 4, at + 1200) / std::max (maxStep (ya, at - 4000, at + 20000), maxStep (yb, at - 4000, at + 20000))));
            late = std::max (late, difference ({ yb.begin() + (long) at + 960, yb.end() }, { yc.begin() + (long) at + 960, yc.end() }));
        }
        check (worst < 1.2, "60 trocas ao acaso: maior salto "_u + num (worst) + "x o do regime");
        check (late < -90.0, "20 ms depois, o som é o da medida nova, com a cauda inteira ("_u + num (late, 0) + " dB)");
        DreamerCab cab;
        cab.prepare (48000.0);
        const auto y = run (cab, x, 32, [&] (size_t pos) { cab.setSetup ((int) (pos / 32) % DreamerCab::numIrs); });   // automação a cada 0,7 ms
        check (maxStep (y, 100, y.size()) < 1.5f * maxStep (x, 100, x.size()) && std::all_of (y.begin(), y.end(), [] (float v) { return std::isfinite (v); }), "automação mais rápida que a passagem: sem estalo nem erro"_u);
    }

    void testRealtime()
    {
        std::cout << "Tempo real, CPU e memória"_u << std::endl;
        auto x = plucks (48000.0, 2.0);
        DreamerCab cab;
        cab.prepare (48000.0);
        AllocCounter::allocs = AllocCounter::frees = 0;
        AllocCounter::active = true;
        for (int i = 0; i < 200; ++i) { cab.setSetup (i % DreamerCab::numIrs); if (i % 50 == 49) cab.reset(); cab.process (x.data() + 100 * i, 1 + i % 100); }
        AllocCounter::active = false;
        check (AllocCounter::allocs == 0 && AllocCounter::frees == 0, "nenhuma alocação ao tocar, trocar e reiniciar"_u);
        auto bad = x; bad[5000] = std::numeric_limits<float>::quiet_NaN();
        cab.reset(); cab.setSetup (1);
        const auto y = run (cab, bad, 128);
        check (std::all_of (y.begin(), y.end(), [] (float v) { return std::isfinite (v); }), "um NaN na entrada não fica no gabinete"_u);

        for (const auto& [sr, n] : { std::pair { 48000.0, 32 }, { 48000.0, 128 }, { 96000.0, 64 }, { 192000.0, 32 } })
            for (const bool changing : { false, true })
            {
                DreamerCab c;
                const auto t0 = std::chrono::steady_clock::now();
                c.prepare (sr);
                const double prepareMs = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
                auto s = plucks (sr, 2.0);
                std::vector<double> us;
                for (size_t pos = 0; pos + (size_t) n <= s.size(); pos += (size_t) n)
                {
                    c.setSetup (changing ? (int) (pos / (size_t) n / 4) % DreamerCab::numIrs : 1);
                    const auto t = std::chrono::steady_clock::now();
                    c.process (s.data() + pos, n);
                    us.push_back (std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - t).count());
                }
                std::sort (us.begin(), us.end());
                double mean = 0.0; for (const double u : us) mean += u / (double) us.size();
                const double deadline = 1.0e6 * n / sr;
                std::cout << "    " << num (sr / 1000.0, 0) << "k/" << n << (changing ? ", trocando sem parar: " : ": ") << "média "_u << num (mean, 1) << " us (" << num (100.0 * mean / deadline) << " %), p99 " << num (us[us.size() * 99 / 100], 1)
                          << ", pior " << num (us.back(), 1) << "; preparo " << num (prepareMs, 1) << " ms; IRs prontas " << num ((double) c.getSharedBytes() / 1.0e6, 1) << " MB, uma vez só"_u << std::endl;
                check (withinTime (mean < 0.05 * deadline), "média abaixo de 5 % do prazo"_u);
            }
    }

    int render (const juce::File& in, const juce::File& dir)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        const std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (in));
        juce::AudioBuffer<float> b (1, (int) r->lengthInSamples);
        r->read (&b, 0, b.getNumSamples(), 0, true, false);
        for (int i = 0; i < DreamerCab::numIrs; ++i)
        {
            DreamerCab cab;
            cab.prepare (r->sampleRate);
            cab.setSetup (i);
            const auto y = run (cab, { b.getReadPointer (0), b.getReadPointer (0) + b.getNumSamples() }, 128);
            const float* p = y.data();
            const auto f = dir.getChildFile (juce::String (i) + ".wav");
            f.deleteFile();
            const std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (f), r->sampleRate, 1, 24, {}, 0));
            w->writeFromFloatArrays (&p, 1, (int) y.size());
        }
        return 0;
    }
}

int main (int argc, char** argv)
{
    if (argc > 2) return render (juce::File (argv[1]), juce::File (argv[2]));
    testSetups();
    testConvolution();
    testChange();
    testRealtime();
    std::cout << (failures == 0 ? juce::String ("Todos os testes passaram.") : juce::String (failures) + " falha(s).") << std::endl;
    return failures == 0 ? 0 : 1;
}
