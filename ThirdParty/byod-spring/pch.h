#pragma once

// Timbrex: substitui o pch.h do BYOD (src/pch.h), que puxa o plugin inteiro (RTNeural, Eigen, magic_enum...).
// Só o que os arquivos da mola usam: JUCE, os módulos do chowdsp_utils e o `using namespace juce` do BYOD.
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <chowdsp_dsp_utils/chowdsp_dsp_utils.h>
#include <chowdsp_buffers/chowdsp_buffers.h>

using namespace juce;
