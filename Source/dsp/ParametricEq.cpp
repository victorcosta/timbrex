#include "ParametricEq.h"

namespace
{
    using Coeffs = juce::dsp::IIR::ArrayCoefficients<double>;
    constexpr float defaultFreqs[ParametricEq::numBands] = { 100.0f, 400.0f, 1000.0f, 2500.0f, 6000.0f };
}

ParametricEq::ParametricEq()
{
    for (int i = 0; i < numBands; ++i)
        bands[(size_t) i].freq.setCurrentAndTargetValue (defaultFreqs[i]);
}

void ParametricEq::prepare (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
    numChannels = juce::jmin ((int) spec.numChannels, maxChannels);

    // Os suavizadores andam uma vez por intervalo de controle (32 amostras): rampa de 30 ms.
    const double controlRate = sampleRate / controlInterval;
    for (int i = 0; i < numBands; ++i)
    {
        auto& b = bands[(size_t) i];
        b.freq.reset (controlRate, 0.03);
        b.q.reset (controlRate, 0.03);
        b.gainDb.reset (controlRate, 0.03);
    }
    lowCut.reset (controlRate, 0.03);
    highCut.reset (controlRate, 0.03);

    lowCutFilter.setType (juce::dsp::StateVariableTPTFilterType::highpass);
    highCutFilter.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
    for (auto* f : { &lowCutFilter, &highCutFilter })
    {
        f->prepare ({ sampleRate, spec.maximumBlockSize, (juce::uint32) numChannels });
        f->setResonance (0.70710678f);
    }

    reset();
    untilUpdate = 0;
    updateCoefficients();
    for (auto& b : bands)
        b.filter.arrive();
    moving = false;
}

void ParametricEq::reset() noexcept
{
    for (auto& b : bands)
        b.filter.reset();
    lowCutFilter.reset();
    highCutFilter.reset();
}

void ParametricEq::setBand (int band, float freqHz, float gainDb, float q) noexcept
{
    if (band < 0 || band >= numBands)
        return;
    auto& b = bands[(size_t) band];
    b.freq.setTargetValue (juce::jlimit (20.0f, 20000.0f, freqHz));
    b.gainDb.setTargetValue (juce::jlimit (-18.0f, 18.0f, gainDb));
    b.q.setTargetValue (juce::jlimit (0.1f, 10.0f, q));
}

void ParametricEq::setLowCutHz (float hz) noexcept  { lowCut.setTargetValue (juce::jlimit (20.0f, 500.0f, hz)); }
void ParametricEq::setHighCutHz (float hz) noexcept { highCut.setTargetValue (juce::jlimit (2000.0f, 20000.0f, hz)); }

bool ParametricEq::isSmoothing() const noexcept
{
    if (lowCut.isSmoothing() || highCut.isSmoothing())
        return true;
    for (auto& b : bands)
        if (b.freq.isSmoothing() || b.q.isSmoothing() || b.gainDb.isSmoothing())
            return true;
    return false;
}

void ParametricEq::updateCoefficients() noexcept
{
    const double nyquistLimit = 0.45 * sampleRate;
    const auto clampF = [nyquistLimit] (float f) { return (float) juce::jmin ((double) f, nyquistLimit); };

    for (int i = 0; i < numBands; ++i)
    {
        auto& b = bands[(size_t) i];
        const double f = clampF (b.freq.getNextValue());
        const double q = b.q.getNextValue();
        const double gain = std::pow (10.0, (double) b.gainDb.getNextValue() / 20.0);

        if (i == 0)
            b.filter.setCoefficients (Coeffs::makeLowShelf (sampleRate, f, q, gain));
        else if (i == numBands - 1)
            b.filter.setCoefficients (Coeffs::makeHighShelf (sampleRate, f, q, gain));
        else
            b.filter.setCoefficients (Coeffs::makePeakFilter (sampleRate, f, q, gain));
    }

    lowCutFilter.setCutoffFrequency (lowCut.getNextValue());
    highCutFilter.setCutoffFrequency (clampF (highCut.getNextValue()));
}

void ParametricEq::process (juce::dsp::ProcessContextReplacing<float>& context) noexcept
{
    auto& block = context.getOutputBlock();
    // A cadeia sempre prepara 2 canais (ADR-004); canal além dos preparados não é processado.
    jassert ((int) block.getNumChannels() <= numChannels);
    const int channels = juce::jmin ((int) block.getNumChannels(), numChannels);
    const int total = (int) block.getNumSamples();

    for (int pos = 0; pos < total;)
    {
        if (untilUpdate <= 0)
        {
            if (moving)
                for (auto& b : bands)
                    b.filter.arrive();
            moving = isSmoothing();
            if (moving)
            {
                updateCoefficients();
                for (auto& b : bands)
                    b.filter.leave (controlInterval);
            }
            untilUpdate = controlInterval;
        }

        const int n = juce::jmin (untilUpdate, total - pos);
        if (moving)
        {
            for (int i = 0; i < n; ++i)
            {
                for (auto& b : bands)
                    b.filter.advance();
                for (int ch = 0; ch < channels; ++ch)
                {
                    auto& sample = block.getChannelPointer ((size_t) ch)[pos + i];
                    double x = lowCutFilter.processSample (ch, sample);
                    for (auto& b : bands)
                        x = b.filter.process ((size_t) ch, x);
                    sample = highCutFilter.processSample (ch, (float) x);
                }
            }
            pos += n;
            untilUpdate -= n;
            continue;
        }
        for (int ch = 0; ch < channels; ++ch)
        {
            auto* d = block.getChannelPointer ((size_t) ch) + pos;
            const auto c = (size_t) ch;
            for (int i = 0; i < n; ++i)
            {
                double x = lowCutFilter.processSample ((int) c, d[i]);
                for (auto& b : bands)
                    x = b.filter.process (c, x);
                d[i] = highCutFilter.processSample ((int) c, (float) x);
            }
        }
        pos += n;
        untilUpdate -= n;
    }
}
