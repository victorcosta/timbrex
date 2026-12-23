#pragma once

#include <juce_core/juce_core.h>

#include <iostream>

/** Resultado de um limite de tempo de CPU. No CI (variável CI, do GitHub Actions) a máquina é compartilhada e mais lenta: lá a medida só informa.
    Fora dele, vale o limite. */
inline bool withinTime (bool ok)
{
    static const bool shared = juce::SystemStats::getEnvironmentVariable ("CI", {}).isNotEmpty();
    if (! ok && shared)
        std::cout << "  aviso: limite de tempo passado, sem reprovar no CI:" << std::endl;
    return ok || shared;
}
