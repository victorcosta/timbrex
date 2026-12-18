#pragma once

// Timbrex: substitui o pch.h do BYOD (src/pch.h), que puxa o plugin inteiro (RTNeural, Eigen, magic_enum...).
// Só o que os arquivos da mola usam: JUCE, os módulos do chowdsp_utils e o `using namespace juce` do BYOD.
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <chowdsp_dsp_utils/chowdsp_dsp_utils.h>
#include <chowdsp_buffers/chowdsp_buffers.h>

using namespace juce;

/** Zera um chowdsp::DelayLine de verdade. O reset() dele chama Buffer::clear(), que não faz nada quando o buffer se
    acha limpo; e o DelayLine escreve por ponteiros guardados no prepare, sem avisar o Buffer. Então, depois do prepare,
    o reset() nunca zera as amostras (chowdsp_utils 34db5bd). */
template <typename Delay>
void clearDelayLine (Delay& delay) noexcept
{
    auto view = delay.getRawDelayBuffer();
    for (int ch = 0; ch < view.getNumChannels(); ++ch)
    {
        auto* data = view.getWritePointer (ch);   // float ou xsimd::batch (as all-pass da mola)
        std::fill (data, data + view.getNumSamples(), std::remove_reference_t<decltype (*data)> {});
    }
    delay.reset();
}
