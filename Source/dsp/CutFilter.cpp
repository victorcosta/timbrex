#include "CutFilter.h"

#include <cmath>

float CutFilter::clampHz (float hz) const noexcept
{
    const float lo = type == Type::lowCut ? lowCutOffHz : highCutMinHz;
    const float hi = type == Type::lowCut ? lowCutMaxHz : highCutOffHz;
    return juce::jlimit (lo, juce::jmin (hi, (float) (0.45 * sampleRate)), hz);   // o SVF não aceita Nyquist
}

void CutFilter::prepare (double newSampleRate, bool active)
{
    sampleRate = newSampleRate;
    svf.setType (type == Type::lowCut ? juce::dsp::StateVariableTPTFilterType::highpass : juce::dsp::StateVariableTPTFilterType::lowpass);
    svf.prepare ({ sampleRate, 512, 1 });   // o tamanho do bloco não importa ao SVF
    svf.setResonance (1.0f / juce::MathConstants<float>::sqrt2);
    cutoff.reset (sampleRate / controlInterval, 0.03);   // anda uma vez por intervalo de controle
    cutoff.setCurrentAndTargetValue (clampHz (target));
    svf.setCutoffFrequency (cutoff.getCurrentValue());
    wet.reset (sampleRate, 0.02);
    wet.setCurrentAndTargetValue (active && ! isOff (target) ? 1.0f : 0.0f);
    wasActive = active;
    reset();
}

void CutFilter::setCutoffHz (float hz) noexcept { target = hz; }

void CutFilter::reset() noexcept
{
    svf.reset();
    untilUpdate = 0;
}

void CutFilter::process (float* x, int numSamples, bool active) noexcept
{
    if (! active)
    {
        // sem IR o sinal é o seco: sai na hora; ao voltar a IR o filtro entra pela transição
        wet.setCurrentAndTargetValue (0.0f);
        wasActive = false;
        return;
    }
    wasActive = true;

    if (isOff (target))
        wet.setTargetValue (0.0f);
    else
    {
        if (! wet.isSmoothing() && wet.getCurrentValue() == 0.0f)
        {
            // saindo do Off: começa direto na frequência pedida, com o estado zerado (nada de deslizar do valor antigo)
            cutoff.setCurrentAndTargetValue (clampHz (target));
            svf.setCutoffFrequency (cutoff.getCurrentValue());
            reset();
        }
        else
            cutoff.setTargetValue (clampHz (target));
        wet.setTargetValue (1.0f);
    }

    if (! wet.isSmoothing() && wet.getCurrentValue() == 0.0f)
        return;   // Off: não toca no sinal

    for (int pos = 0; pos < numSamples;)
    {
        if (untilUpdate <= 0)
        {
            if (cutoff.isSmoothing())
                svf.setCutoffFrequency (cutoff.getNextValue());
            untilUpdate = controlInterval;
        }
        const int n = juce::jmin (untilUpdate, numSamples - pos);
        if (wet.isSmoothing())
            // amostra a amostra: a transição pode acabar no meio do trecho; nas pontas sai exato (filtrado ou seco)
            for (int i = pos; i < pos + n; ++i)
            {
                const float filtered = svf.processSample (0, x[i]);
                const float w = wet.getNextValue();
                x[i] = w >= 1.0f ? filtered : x[i] + w * (filtered - x[i]);
            }
        else if (wet.getCurrentValue() > 0.0f)
            for (int i = pos; i < pos + n; ++i)
                x[i] = svf.processSample (0, x[i]);
        // senão a saída para o Off acabou neste bloco: o resto passa intacto (o estado zera ao religar)
        pos += n;
        untilUpdate -= n;
    }

    // NaN/Inf (vindo de antes) não fica preso no estado do filtro: zera e segue
    if (numSamples > 0 && ! std::isfinite (x[numSamples - 1]))
        svf.reset();
}
