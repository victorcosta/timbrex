#include "Delay.h"

#include "MixLaw.h"

void Delay::prepare (const juce::dsp::ProcessSpec& spec)
{
    jassert (spec.numChannels <= (juce::uint32) maxChannels);
    sampleRate = spec.sampleRate;
    line.setMaximumDelayInSamples ((int) (maxDelaySeconds * sampleRate) + 1);
    line.prepare (spec);

    delaySamples.reset (sampleRate, 0.05);
    feedbackSmoothed.reset (sampleRate, 0.02);
    mixSmoothed.reset (sampleRate, 0.02);
    pingPongSmoothed.reset (sampleRate, 0.03);
    lowpassCoef.reset (sampleRate, 0.02);
    highpassCoef.reset (sampleRate, 0.02);
    highpassAmount.reset (sampleRate, 0.02);
    modDepthSamples.reset (sampleRate, 0.02);
    lowpassCoef.setCurrentAndTargetValue (1.0f);   // filtros desligados: o coeficiente começa no neutro
    highpassCoef.setCurrentAndTargetValue (onePoleCoef (highpassOffHz));
    highpassAmount.setCurrentAndTargetValue (0.0f);
    reset();
}

void Delay::reset()
{
    line.reset();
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

float Delay::syncedTimeMs (Division d, double bpm, float maxMs) noexcept
{
    const double safeBpm = std::isfinite (bpm) ? juce::jlimit (20.0, 400.0, bpm) : 120.0;
    auto ms = (float) (60000.0 / safeBpm) * Tremolo::beatsPerCycle (d);
    while (ms > maxMs)
        ms *= 0.5f;
    return ms;
}

float Delay::onePoleCoef (float hz) const noexcept
{
    return 1.0f - std::exp (-juce::MathConstants<float>::twoPi * juce::jlimit (1.0f, 0.45f * (float) sampleRate, hz) / (float) sampleRate);
}

void Delay::process (const juce::dsp::AudioBlock<float>& buffer, double bpm) noexcept
{
    const int numChannels = juce::jmin ((int) buffer.getNumChannels(), maxChannels);
    const int numSamples  = (int) buffer.getNumSamples();

    const auto maxSamples = (float) (maxDelaySeconds * sampleRate) - 1.0f;
    const float wantedMs = sync ? syncedTimeMs (division, bpm, 1000.0f * (maxDelaySeconds - 1.0f / (float) sampleRate)) : timeMs;
    delaySamples.setTargetValue (juce::jlimit (1.0f, maxSamples, wantedMs * 0.001f * (float) sampleRate));
    pingPongSmoothed.setTargetValue (pingPong && numChannels == 2 ? 1.0f : 0.0f);
    lowpassCoef.setTargetValue (lowpassCutoff >= lowpassOffHz ? 1.0f : onePoleCoef (lowpassCutoff));
    highpassCoef.setTargetValue (onePoleCoef (juce::jmax (highpassOffHz, highpassCutoff)));
    highpassAmount.setTargetValue (highpassCutoff <= highpassOffHz ? 0.0f : 1.0f);   // mistura passa-altas/direto: liga e desliga sem degrau
    modDepthSamples.setTargetValue (juce::jlimit (0.0f, 1.0f, modDepth) * maxModDepthMs * 0.001f * (float) sampleRate);

    // Sem mix e sem rabo de delay tocando: economiza CPU.
    if (! mixSmoothed.isSmoothing() && mixSmoothed.getTargetValue() <= 0.0f)
    {
        // Continua alimentando a linha para não "estalar" ao ligar. O pop anda o ponteiro de leitura junto com o
        // de escrita (o DelayLine guarda os dois separados); sem ele o atraso cresce N amostras a cada N empurradas.
        for (int i = 0; i < numSamples; ++i)
        {
            const float d = delaySamples.getNextValue();
            for (int ch = 0; ch < numChannels; ++ch)
            {
                line.popSample (ch, d);
                line.pushSample (ch, buffer.getSample (ch, i));
            }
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
        float d         = delaySamples.getNextValue();
        const float fb  = feedbackSmoothed.getNextValue();
        const float mix = mixSmoothed.getNextValue();
        const float dryGain = MixLaw::dry (mix), wetGain = MixLaw::wet (mix);
        const float pp  = pingPongSmoothed.getNextValue();
        const float firstHopGain = fb + (1.0f - fb) * pp;   // ping-pong: a passagem L -> R não leva o feedback (as repetições saem em pares L, R de mesmo nível)
        const float lpA = lowpassCoef.getNextValue();
        const float hpA = highpassCoef.getNextValue();
        const float hpMix = highpassAmount.getNextValue();

        if (modOn)
        {
            d = juce::jlimit (1.0f, maxSamples, d + modDepthSamples.getNextValue() * std::sin (juce::MathConstants<float>::twoPi * (float) modPhase));
            modPhase += phaseStep;
            modPhase -= std::floor (modPhase);
        }

        if (pp == 0.0f && ! lowpassOn && ! highpassOn)   // o delay simples de sempre
        {
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const float dry = buffer.getSample (ch, i);
                const float wet = line.popSample (ch, d);
                line.pushSample (ch, dry + wet * fb);
                buffer.setSample (ch, i, dry * dryGain + wet * wetGain);
            }
            continue;
        }

        float dry[maxChannels] {}, wet[maxChannels] {}, back[maxChannels] {};
        for (int ch = 0; ch < numChannels; ++ch)
        {
            dry[ch] = buffer.getSample (ch, i);
            wet[ch] = line.popSample (ch, d);

            float f = wet[ch] * (ch == 0 ? firstHopGain : fb);
            if (lowpassOn)  { lowpassState[ch]  += lpA * (f - lowpassState[ch]);  f = lowpassState[ch]; }
            if (highpassOn) { highpassState[ch] += hpA * (f - highpassState[ch]); f -= hpMix * highpassState[ch]; }
            back[ch] = f;
        }

        if (pp != 0.0f && numChannels == 2)   // ping-pong (só estéreo; o suavizador pode estar descendo se o host virou mono): L recebe a entrada em mono + o que veio de R (com feedback); R só recebe o que veio de L (sem feedback)
        {
            const float mono = 0.5f * (dry[0] + dry[1]);
            line.pushSample (0, dry[0] + (mono - dry[0]) * pp + (back[0] + (back[1] - back[0]) * pp));
            line.pushSample (1, dry[1] * (1.0f - pp) + (back[1] + (back[0] - back[1]) * pp));
        }
        else
        {
            for (int ch = 0; ch < numChannels; ++ch)
                line.pushSample (ch, dry[ch] + back[ch]);
        }

        for (int ch = 0; ch < numChannels; ++ch)
            buffer.setSample (ch, i, dry[ch] * dryGain + wet[ch] * wetGain);
    }
}
