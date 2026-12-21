// Calibração dos reverbs (TBX-415): mede cada motor e imprime as tabelas de Source/dsp/Reverb.cpp.
// 1. RT60 dos médios (impulso, 0,7 a 2 kHz, Schroeder T20 x 3, Low e High Damp 0) numa grade do parâmetro de decaimento
//    do motor -> tabela Decay.
// 2. Nível do wet com sinal de guitarra (ruído de 100 Hz a 3 kHz, amplitude 0,3) na grade Decay x High Damp x
//    (Low Damp ou Spin), usando a tabela do passo 1 -> ganho (dB) que leva o RMS do wet ao da entrada.
// Mesmas medidas de Tests/EffectsTestsC.cpp (Tests/ReverbMeasures.h). Não roda no ctest:
//   cmake --build build --target TimbrexReverbCalibration && build/TimbrexReverbCalibration_artefacts/Release/TimbrexReverbCalibration
#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>
#include "dsp/Reverb.h"
#include "dsp/ReverbEngines.h"
#include "ReverbMeasures.h"

#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
    using namespace ReverbEngines;
    using Signal = std::vector<float>;
    constexpr double sr = 48000.0;

    Signal noise (int n, float amp, int seed = 1) { return ReverbMeasures::noise (n, amp, seed); }
    Signal bandPass (Signal h, float lo, float hi) { return ReverbMeasures::bandPass (std::move (h), lo, hi, sr); }
    float rt60Of (const Signal& h) { return ReverbMeasures::rt60Of (h, sr); }

    float rms (const Signal& v, size_t from)
    {
        double acc = 0.0;
        for (size_t i = from; i < v.size(); ++i) acc += (double) v[i] * v[i];
        return (float) std::sqrt (acc / (double) (v.size() - from));
    }

    /** Wet do motor (mesma entrada em L e R), recém-preparado (limpo). */
    void render (Kind kind, const Settings& s, const Signal& in, Signal& left, Signal& right)
    {
        auto engine = make (kind);
        engine->prepare (sr);
        engine->set (s);
        left.assign (in.size(), 0.0f);
        right.assign (in.size(), 0.0f);
        for (size_t pos = 0; pos < in.size(); pos += Engine::maxBlock)
        {
            const int n = (int) std::min<size_t> (Engine::maxBlock, in.size() - pos);
            engine->process (in.data() + pos, in.data() + pos, left.data() + pos, right.data() + pos, n);
        }
    }

    struct Calib { Kind kind; Reverb::Type type; const char* name; std::vector<float> grid; double irSeconds; };
}

int main()
{
    juce::ScopedNoDenormals noDenormals;
    const Calib calibs[] {
        { Kind::room,   Reverb::Type::room,   "room",   { 0.03f, 0.05f, 0.08f, 0.12f, 0.18f, 0.27f, 0.4f, 0.6f, 0.9f, 1.35f, 2.0f }, 8.0 },
        { Kind::hall,   Reverb::Type::hall,   "hall",   { 0.6f, 0.9f, 1.3f, 2.0f, 3.0f, 4.5f, 6.5f, 9.5f }, 16.0 },
        { Kind::plate,  Reverb::Type::plate,  "plate",  { 0.0f, 0.1f, 0.2f, 0.3f, 0.45f, 0.55f, 0.65f, 0.72f, 0.78f, 0.83f, 0.87f }, 10.0 },
        { Kind::spring, Reverb::Type::spring, "spring", { 0.0f, 0.2f, 0.4f, 0.6f, 0.8f, 1.0f, 1.2f, 1.4f, 1.6f }, 10.0 },
        { Kind::cloud,  Reverb::Type::cloud,  "cloud",  { 0.35f, 0.42f, 0.5f, 0.57f, 0.64f, 0.7f, 0.76f, 0.82f, 0.88f }, 34.0 },
    };
    const float sizeGrid[] { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f }, dampGrid[] { 0.0f, 0.4f, 1.0f }, axisGrid[] { 0.0f, 0.5f, 1.0f };
    const Signal guitar = ReverbMeasures::guitar (10.0, sr);
    const size_t from = (size_t) (6 * sr);
    const float inRms = rms (guitar, from);

    for (const auto& c : calibs)
    {
        std::srand (1);
        // 1. Decay
        std::vector<DecayPoint> points;
        Signal imp ((size_t) (c.irSeconds * sr), 0.0f), l, r;
        imp[0] = 1.0f;
        for (float native : c.grid)
        {
            Settings s;
            s.decay = native;
            s.damping = 0.0f;
            s.lowDamp = 0.0f;
            render (c.kind, s, imp, l, r);
            const float rt = rt60Of (bandPass (l, 700.0f, 2000.0f));
            std::fprintf (stderr, "%s decay %.3f -> RT60 %.2f s\n", c.name, native, rt);
            // curva crescente: um ponto mais curto que os anteriores (o começo da Room não é monotônico) os substitui
            while (! points.empty() && rt <= points.back().rt60 * 1.02f)
                points.pop_back();
            points.push_back ({ native, rt });
        }
        std::printf ("    constexpr DecayPoint %sDecay[] {", c.name);
        for (size_t i = 0; i < points.size(); ++i)
            std::printf ("%s { %.4ff, %.3ff }", i ? "," : "", points[i].native, points[i].rt60);
        std::printf (" };\n");
        std::fflush (stdout);

        // 1b. Cloud: RT60 pela difusão, relativo ao da difusão padrão, no Decay 0,5 (o Reverb divide o Decay por isto)
        if (c.kind == Kind::cloud)
        {
            auto rtAt = [&] (float diffusion)
            {
                Settings s;
                s.decay = nativeDecay (points.data(), (int) points.size(), Reverb::rt60Seconds (c.type, 0.5f));
                s.damping = 0.0f;
                s.lowDamp = 0.0f;
                s.diffusion = diffusion;
                render (c.kind, s, imp, l, r);
                return rt60Of (bandPass (l, 700.0f, 2000.0f));
            };
            const float ref = rtAt (Reverb::defaultDiffusion);
            std::printf ("    constexpr float cloudDiffusionRt[] {");
            for (float d : { 0.0f, 0.25f, 0.5f, 0.8f, 1.0f })
                std::printf ("%s %.3ff", d > 0.0f ? "," : "", rtAt (d) / ref);
            std::printf (" };\n");
        }

        // 2. Nível
        std::printf ("    constexpr float %sTrim[] {", c.name);
        const char* sep = "";
        for (float size : sizeGrid)
        {
            for (float damp : dampGrid)
                for (float axis : axisGrid)
                {
                    Settings s;
                    s.decay = nativeDecay (points.data(), (int) points.size(), Reverb::rt60Seconds (c.type, size));
                    s.damping = damp;
                    (c.kind == Kind::spring ? s.spin : s.lowDamp) = axis;
                    render (c.kind, s, guitar, l, r);
                    const float wet = std::sqrt (0.5f * (rms (l, from) * rms (l, from) + rms (r, from) * rms (r, from)));
                    std::printf ("%s %.2ff", sep, -20.0f * std::log10 (wet / inRms));
                    sep = ",";
                }
            if (size < 1.0f)
            {
                std::printf (",\n                                ");
                sep = "";
            }
        }
        std::printf (" };\n");
        std::fflush (stdout);
    }
    return 0;
}
