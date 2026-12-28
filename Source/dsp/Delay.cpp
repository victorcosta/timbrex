#include "Delay.h"

#include "MixLaw.h"

void Delay::prepare (const juce::dsp::ProcessSpec& spec)
{
    jassert (spec.numChannels <= (juce::uint32) maxChannels);
    sampleRate = spec.sampleRate;
    size = (int) std::ceil ((maxEchoMs + maxModDepthMs) * 0.001 * sampleRate) + 4;
    line.assign (2 * (size_t) size, 0.0f);
    fadeLength = juce::jmax (1, (int) (0.04 * sampleRate));

    delaySamples.reset (sampleRate, 0.05);
    feedbackSmoothed.reset (sampleRate, 0.02);
    mixSmoothed.reset (sampleRate, 0.02);
    lowpassCoef.reset (sampleRate, 0.02);
    highpassCoef.reset (sampleRate, 0.02);
    highpassAmount.reset (sampleRate, 0.02);
    modDepthSamples.reset (sampleRate, 0.02);
    lowpassCoef.setCurrentAndTargetValue (1.0f);   // filtros desligados: o coeficiente começa no neutro
    highpassCoef.setCurrentAndTargetValue (onePoleCoef (highpassOffHz));
    highpassAmount.setCurrentAndTargetValue (0.0f);
    reset();
}

void Delay::reset() noexcept
{
    writePos = written = 0;
    fading = false;
    fadeWeight = 1.0f;
    std::fill (std::begin (lowpassState), std::end (lowpassState), 0.0f);
    std::fill (std::begin (highpassState), std::end (highpassState), 0.0f);
    modPhase = 0.0;
}

void Delay::setParameters (float newTimeMs, float feedback, float mix) noexcept
{
    timeMs = newTimeMs;
    feedbackSmoothed.setTargetValue (juce::jlimit (0.0f, 0.95f, feedback));
    mixSmoothed.setTargetValue (juce::jlimit (0.0f, 1.0f, mix));
}

float Delay::echoTimeMs (float beatMs, Division d) noexcept
{
    if (! std::isfinite (beatMs))
        beatMs = 0.0f;   // NaN passaria pelo jlimit e envenenaria a linha
    return juce::jlimit (0.0f, maxEchoMs, beatMs * Tremolo::beatsPerCycle (d));
}

float Delay::read (int channel, float delay) const noexcept
{
    const int whole = (int) delay;
    const auto at = [&] (int k)
    {
        if (k > written) return 0.0f;
        const int pos = writePos - k;
        return line[2 * (size_t) (pos < 0 ? pos + size : pos) + (size_t) channel];
    };
    const float a = at (whole);
    return a + (delay - (float) whole) * (at (whole + 1) - a);
}

void Delay::advance() noexcept
{
    writePos = writePos + 1 == size ? 0 : writePos + 1;
    written = juce::jmin (written + 1, size - 1);
}

float Delay::nextDelay (float wanted) noexcept
{
    if (! fading && bpm > 0.0 && ! juce::approximatelyEqual (delaySamples.getCurrentValue(), wanted))
    {
        fadeFrom = delaySamples.getCurrentValue();
        delaySamples.setCurrentAndTargetValue (wanted);
        fadePos = 0;
        fading = true;
    }
    if (! fading)
        return delaySamples.getNextValue();
    const float t = (float) ++fadePos / (float) fadeLength;
    fadeWeight = t * t * (3.0f - 2.0f * t);
    if (fadePos >= fadeLength)
        fading = false;   // esta amostra ainda sai do cruzamento, já com o peso inteiro no tempo novo
    return delaySamples.getCurrentValue();
}

float Delay::tap (int channel, float delay, float from) const noexcept
{
    const auto limit = (float) (size - 2);
    const float now = read (channel, juce::jlimit (1.0f, limit, delay));
    if (fadeWeight >= 1.0f)
        return now;
    const float was = read (channel, juce::jlimit (1.0f, limit, from));
    return was + fadeWeight * (now - was);
}

float Delay::onePoleCoef (float hz) const noexcept
{
    return 1.0f - std::exp (-juce::MathConstants<float>::twoPi * juce::jlimit (1.0f, 0.45f * (float) sampleRate, hz) / (float) sampleRate);
}

void Delay::process (const juce::dsp::AudioBlock<float>& buffer) noexcept
{
    const int numChannels = juce::jmin ((int) buffer.getNumChannels(), maxChannels);
    const int numSamples  = (int) buffer.getNumSamples();

    if (line.empty())
        return;
    const float beatMs = bpm > 0.0 ? (float) (60000.0 / bpm) : timeMs;
    const float wanted = juce::jlimit (1.0f, (float) (maxEchoMs * 0.001 * sampleRate), echoTimeMs (beatMs, division) * 0.001f * (float) sampleRate);
    if (bpm <= 0.0 && ! fading)
        delaySamples.setTargetValue (wanted);
    else if (written == 0)   // nada tocou ainda: entra já no tempo certo
        delaySamples.setCurrentAndTargetValue (wanted);
    lowpassCoef.setTargetValue (lowpassCutoff >= lowpassOffHz ? 1.0f : onePoleCoef (lowpassCutoff));
    highpassCoef.setTargetValue (onePoleCoef (juce::jmax (highpassOffHz, highpassCutoff)));
    highpassAmount.setTargetValue (highpassCutoff <= highpassOffHz ? 0.0f : 1.0f);   // mistura passa-altas/direto: liga e desliga sem degrau
    modDepthSamples.setTargetValue (juce::jlimit (0.0f, 1.0f, modDepth) * maxModDepthMs * 0.001f * (float) sampleRate);

    // Sem mix e sem rabo de delay tocando: economiza CPU.
    if (! mixSmoothed.isSmoothing() && mixSmoothed.getTargetValue() <= 0.0f)
    {
        // Continua alimentando a linha para não "estalar" ao ligar.
        for (int i = 0; i < numSamples; ++i)
        {
            nextDelay (wanted);
            for (int ch = 0; ch < numChannels; ++ch)
                push (ch, buffer.getSample (ch, i));
            advance();
        }
        std::fill (std::begin (lowpassState), std::end (lowpassState), 0.0f);
        std::fill (std::begin (highpassState), std::end (highpassState), 0.0f);
        return;
    }

    // Filtros e modulação desligados custam nada e deixam a saída idêntica à do delay simples.
    const bool lowpassOn  = lowpassCoef.isSmoothing() || lowpassCoef.getTargetValue() < 1.0f;
    const bool highpassOn = highpassAmount.isSmoothing() || highpassAmount.getTargetValue() > 0.0f;
    const bool modOn      = modDepthSamples.isSmoothing() || modDepthSamples.getTargetValue() > 0.0f;
    if (! highpassOn)
        std::fill (std::begin (highpassState), std::end (highpassState), 0.0f);   // o passa-altas liga a partir do zero (saída = entrada)
    const double phaseStep = (double) juce::jlimit (0.0f, 10.0f, modRate) / sampleRate;

    for (int i = 0; i < numSamples; ++i)
    {
        float d         = nextDelay (wanted);
        float from      = fadeFrom;
        const float fb  = feedbackSmoothed.getNextValue();
        const float mix = mixSmoothed.getNextValue();
        const float dryGain = MixLaw::dry (mix), wetGain = MixLaw::wet (mix);
        const float lpA = lowpassCoef.getNextValue();
        const float hpA = highpassCoef.getNextValue();
        const float hpMix = highpassAmount.getNextValue();

        if (modOn)
        {
            const float depth = modDepthSamples.getNextValue(), swing = std::sin (juce::MathConstants<float>::twoPi * (float) modPhase);
            d = d + depth * swing;
            from = from + depth * swing;
            modPhase += phaseStep;
            modPhase -= std::floor (modPhase);
        }

        if (! lowpassOn && ! highpassOn)   // o delay simples de sempre
        {
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const float dry = buffer.getSample (ch, i);
                const float wet = tap (ch, d, from);
                push (ch, dry + wet * fb);
                buffer.setSample (ch, i, dry * dryGain + wet * wetGain);
            }
            advance();
            continue;
        }

        float dry[maxChannels] {}, wet[maxChannels] {}, back[maxChannels] {};
        for (int ch = 0; ch < numChannels; ++ch)
        {
            dry[ch] = buffer.getSample (ch, i);
            wet[ch] = tap (ch, d, from);

            float f = wet[ch] * fb;
            if (lowpassOn)  { lowpassState[ch]  += lpA * (f - lowpassState[ch]);  f = lowpassState[ch]; }
            if (highpassOn) { highpassState[ch] += hpA * (f - highpassState[ch]); f -= hpMix * highpassState[ch]; }
            back[ch] = f;
        }

        for (int ch = 0; ch < numChannels; ++ch)
            push (ch, dry[ch] + back[ch]);
        advance();

        for (int ch = 0; ch < numChannels; ++ch)
            buffer.setSample (ch, i, dry[ch] * dryGain + wet[ch] * wetGain);
    }
}
