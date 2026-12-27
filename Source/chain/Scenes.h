#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <map>
#include <optional>

/** Ajustes de blocos: id do parâmetro ("delay1.mix", "delay1.bypass") -> valor normalizado. */
using SceneValues = std::map<juce::String, float>;

/**
    Os ajustes guardados das quatro cenas do preset (ADR-010 §1 e §2). A cena A tem sempre os dela, com todos os parâmetros de cada bloco da cadeia; B, C e D
    seguem a A até a primeira edição, em que copiam a A inteira. É a fonte do que é salvo: o que soa pode ser outra coisa, com automação.
    Só dados, sob a trava do processor.
*/
struct Scenes
{
    static constexpr int count = 4;

    std::array<std::optional<SceneValues>, count> own { SceneValues() };   // vazio = segue a A

    const SceneValues& values (int scene) const { return own[(size_t) scene] ? *own[(size_t) scene] : *own[0]; }
    bool followsA (int scene) const             { return ! own[(size_t) scene]; }

    /** Para mudar a cena: se ela seguia a A, fica independente. */
    SceneValues& edit (int scene)
    {
        auto& s = own[(size_t) scene];
        if (! s)
            s = own[0];
        return *s;
    }

    void removeBlock (const juce::String& blockId)
    {
        for (auto& s : own)
            if (s)
                std::erase_if (*s, [&] (const auto& entry) { return entry.first.startsWith (blockId + "."); });
    }

    bool operator== (const Scenes&) const = default;
};
