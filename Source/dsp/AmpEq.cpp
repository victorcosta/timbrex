#include "AmpEq.h"

#include <cmath>

namespace
{
    using Coeffs = juce::dsp::IIR::ArrayCoefficients<double>;
    constexpr double freqHz[AmpEq::numBands] = { 120.0, 650.0, 2800.0, 5500.0 };
    constexpr double q[AmpEq::numBands] = { 0.7071, 0.7, 0.7, 0.7071 };
    constexpr double tailSeconds = 0.1;   // a cauda dos filtros (o mais lento é o shelf de 120 Hz) some bem antes
}

void AmpEq::prepare (double newSampleRate, bool active)
{
    sampleRate = newSampleRate;
    for (auto& g : gainDb)
    {
        const float t = g.getTargetValue();
        g.reset (sampleRate / controlInterval, 0.03);   // anda uma vez por intervalo de controle
        g.setCurrentAndTargetValue (active ? t : 0.0f);
        g.setTargetValue (t);                           // inativo: sobe do neutro quando ficar ativo
    }
    wasActive = active;
    reset();
}

void AmpEq::setGainDb (int band, float db) noexcept
{
    // o 0 dB do parâmetro (faixa ±12 em passos de 0,1) chega como ~1,8e-7: abaixo de 0,001 dB é o neutro
    if (band >= 0 && band < numBands)
        gainDb[(size_t) band].setTargetValue (std::abs (db) < 0.001f ? 0.0f : juce::jlimit (-maxDb, maxDb, db));
}

void AmpEq::reset() noexcept
{
    for (auto& f : filters)
        f.reset();
    untilUpdate = 0;
    tailLeft = 0;
    running = false;
    updateCoefficients (false);
}

bool AmpEq::isSmoothing() const noexcept
{
    for (auto& g : gainDb)
        if (g.isSmoothing())
            return true;
    return false;
}

bool AmpEq::targetIsFlat() const noexcept
{
    for (auto& g : gainDb)
        if (g.getTargetValue() != 0.0f)
            return false;
    return true;
}

// Sem captura: o sinal é o seco, então os ganhos vão ao neutro na hora (uma rampa o colorizaria). Os alvos ficam: ao voltar
// a captura, sobem do neutro pela rampa (a rampa só anda no process ativo).
void AmpEq::goNeutral() noexcept
{
    for (auto& g : gainDb)
    {
        const float t = g.getTargetValue();
        g.setCurrentAndTargetValue (0.0f);
        g.setTargetValue (t);
    }
    reset();
}

void AmpEq::updateCoefficients (bool advance) noexcept
{
    const double nyquistLimit = 0.45 * sampleRate;
    for (int i = 0; i < numBands; ++i)
    {
        auto& g = gainDb[(size_t) i];
        const double f = juce::jmin (freqHz[i], nyquistLimit);
        const double gain = std::pow (10.0, (double) (advance ? g.getNextValue() : g.getCurrentValue()) / 20.0);
        filters[(size_t) i].setCoefficients (i == bass     ? Coeffs::makeLowShelf  (sampleRate, f, q[i], gain)
                                           : i == presence ? Coeffs::makeHighShelf (sampleRate, f, q[i], gain)
                                                           : Coeffs::makePeakFilter (sampleRate, f, q[i], gain));
    }
}

void AmpEq::process (float* x, int numSamples, bool active) noexcept
{
    if (! active)
    {
        if (wasActive)
            goNeutral();
        wasActive = false;
        return;
    }
    wasActive = true;

    const bool flat = targetIsFlat() && ! isSmoothing();
    if (! running)
    {
        if (flat)
            return;   // neutro: não toca no sinal
        running = true;
    }

    for (int pos = 0; pos < numSamples;)
    {
        if (untilUpdate <= 0)
        {
            if (isSmoothing())
                updateCoefficients();
            untilUpdate = controlInterval;
        }
        const int n = juce::jmin (untilUpdate, numSamples - pos);
        for (int i = pos; i < pos + n; ++i)
        {
            double y = x[i];
            for (auto& f : filters)
                y = f.process (y);
            x[i] = (float) y;
        }
        pos += n;
        untilUpdate -= n;
    }

    // NaN/Inf (vindo de antes) não fica preso no estado: zera e segue
    for (auto& f : filters)
        if (! f.isFinite())
            { reset(); running = true; break; }

    // de volta ao neutro: processa mais um pouco (a cauda do estado some) e então para, com o estado zerado
    if (flat)
    {
        tailLeft -= numSamples;
        if (tailLeft <= 0)
            reset();
    }
    else
        tailLeft = (int) (tailSeconds * sampleRate);
}
