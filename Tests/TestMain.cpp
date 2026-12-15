// Testes de linha de comando do Timbrex.
// Rodar: cmake -B build -DTIMBREX_BUILD_TESTS=ON && cmake --build build --target TimbrexTests && ctest --test-dir build

#include <juce_core/juce_core.h>
#include "Text.h"
#include <juce_dsp/juce_dsp.h>

#include "dsp/Delay.h"
#include "dsp/NamAmp.h"

#include <cmath>
#include <vector>

namespace
{
    int failures = 0;

    void check (bool condition, const juce::String& what)
    {
        std::cout << (condition ? "  ok    " : "  FALHA ") << what.toRawUTF8() << std::endl;
        if (! condition)
            ++failures;
    }

    std::vector<float> makeGuitarLikeSignal (int n, double sr)
    {
        std::vector<float> x ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr;
            const double env = std::exp (-3.0 * t);
            x[(size_t) i] = (float) (0.3 * env * (std::sin (2.0 * juce::MathConstants<double>::pi * 110.0 * t)
                                                  + 0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * t)));
        }
        return x;
    }

    bool allFinite (const std::vector<float>& v)
    {
        for (auto s : v)
            if (! std::isfinite (s))
                return false;
        return true;
    }

    float rms (const std::vector<float>& v)
    {
        double acc = 0.0;
        for (auto s : v) acc += (double) s * s;
        return (float) std::sqrt (acc / (double) v.size());
    }

    void testNamModel (const juce::File& file)
    {
        std::cout << "Captura: " << file.getFileName() << std::endl;

        constexpr double sr = 48000.0;
        constexpr int block = 256;
        constexpr int total = 48000;

        NamAmp amp;
        amp.prepare (sr, block);

        const auto error = amp.loadModel (file);
        check (error.isEmpty(), "captura carregada" + (error.isEmpty() ? juce::String() : " -> " + error));
        if (error.isNotEmpty())
            return;
        check (amp.hasModel(), "modelo marcado como carregado");

        auto input = makeGuitarLikeSignal (total, sr);
        auto signal = input;

        for (int pos = 0; pos < total; pos += block)
            amp.process (signal.data() + pos, juce::jmin (block, total - pos));

        check (allFinite (signal), "saída sem NaN/Inf"_u);
        check (rms (signal) > 1.0e-5f, "saída não é silêncio"_u);
        check (signal != input, "o modelo alterou o sinal");

        amp.clearModel();
        amp.releaseRetiredModels();
        auto dry = input;
        amp.process (dry.data(), block);   // aplica o pedido de remoção
        amp.releaseRetiredModels();
        dry = input;
        amp.process (dry.data(), block);
        check (std::equal (dry.begin(), dry.begin() + block, input.begin()), "sem modelo o sinal passa limpo");
    }

    void testDelay()
    {
        std::cout << "Delay" << std::endl;
        constexpr double sr = 48000.0;
        Delay d;
        d.prepare ({ sr, 512, 2 });
        d.setParameters (10.0f, 0.0f, 1.0f);

        juce::AudioBuffer<float> buf (2, 2048);
        buf.clear();
        buf.setSample (0, 0, 1.0f);
        buf.setSample (1, 0, 1.0f);

        // Deixa os parâmetros suavizados chegarem no alvo
        juce::AudioBuffer<float> warm (2, 4096);
        warm.clear();
        d.process (warm);
        d.reset();

        d.process (buf);
        const int expected = (int) (0.010 * sr);
        check (std::abs (buf.getSample (0, expected) - 1.0f) < 0.05f, "eco aparece em 10 ms");
    }
}

int main()
{
    const juce::File modelsDir (TIMBREX_EXAMPLE_MODELS);
    for (const auto& name : { "wavenet.nam", "lstm.nam", "A2.nam", "wavenet_a1_standard.nam" })
        testNamModel (modelsDir.getChildFile (name));

    testDelay();

    std::cout << (failures == 0 ? "\nTodos os testes passaram." : "\nHá testes falhando.") << std::endl;
    return failures == 0 ? 0 : 1;
}
