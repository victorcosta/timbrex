#pragma once

// Medidas do reverb usadas pelos testes (EffectsTestsC) e pela calibração (ReverbCalibration): as tabelas de
// Source/dsp/Reverb.cpp só batem com os testes se os dois medem do mesmo jeito.
#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>

#include <cmath>
#include <vector>

namespace ReverbMeasures
{
    using Signal = std::vector<float>;

    inline Signal noise (int n, float amp, int seed = 1)
    {
        juce::Random rnd (seed);
        Signal x ((size_t) n);
        for (auto& s : x) s = amp * (rnd.nextFloat() * 2.0f - 1.0f);
        return x;
    }

    /** h filtrado entre lo e hi Hz (passa-altas e passa-baixas Butterworth de 2ª ordem, duas vezes cada). */
    inline Signal bandPass (Signal h, float lo, float hi, double sampleRate)
    {
        using C = juce::dsp::IIR::Coefficients<float>;
        for (auto coefs : { C::makeHighPass (sampleRate, lo), C::makeHighPass (sampleRate, lo), C::makeLowPass (sampleRate, hi), C::makeLowPass (sampleRate, hi) })
        {
            juce::dsp::IIR::Filter<float> f (coefs);
            for (auto& s : h) s = f.processSample (s);
        }
        return h;
    }

    /** RT60 (s) por Schroeder, ajuste entre -5 e -25 dB (T20 x 3). */
    inline float rt60Of (const Signal& h, double sampleRate)
    {
        std::vector<double> edc (h.size());
        double acc = 0.0;
        for (size_t i = h.size(); i-- > 0;) { acc += (double) h[i] * h[i]; edc[i] = acc; }
        auto timeAt = [&] (double db)
        {
            for (size_t i = 0; i < edc.size(); ++i)
                if (10.0 * std::log10 (edc[i] / edc[0] + 1.0e-30) <= db)
                    return (double) i / sampleRate;
            return (double) h.size() / sampleRate;
        };
        return (float) (3.0 * (timeAt (-25.0) - timeAt (-5.0)));
    }

    /** Sinal de guitarra para o nível: ruído de 100 Hz a 3 kHz (a saída de um gabinete), amplitude 0,3. */
    inline Signal guitar (double seconds, double sampleRate, int seed = 1)
    {
        return bandPass (noise ((int) (seconds * sampleRate), 0.3f, seed), 100.0f, 3000.0f, sampleRate);
    }
}
