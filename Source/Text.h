#pragma once

#include <juce_core/juce_core.h>

/**
    Literal de texto UTF-8 para o JUCE.

    juce::String trata `const char*` como ASCII: "Saída" vira "SaÃ­da".
    Use sempre o sufixo _u em textos com acento:  "Saída"_u
*/
inline juce::String operator""_u (const char* text, std::size_t length)
{
    return juce::String::fromUTF8 (text, (int) length);
}
