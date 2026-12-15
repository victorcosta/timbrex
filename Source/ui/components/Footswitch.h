#pragma once

#include "../Theme.h"
#include "Fade.h"

namespace ui
{

/** Botão redondo com LED (liga/desliga de bloco, DESIGN.md §4). Botão de alternância do JUCE:
    ligado = LED na cor da categoria com brilho; desligado = LED apagado. Espaço/Enter acionam com foco. */
class Footswitch final : public juce::Button
{
public:
    /** `blockName` forma o nome acessível: "Ligar/desligar <blockName>". */
    explicit Footswitch (const juce::String& blockName);

    void setCategory (Theme::Category);

    void paintButton (juce::Graphics&, bool isMouseOver, bool isButtonDown) override;
    void focusGained (FocusChangeType) override;
    void focusLost (FocusChangeType) override;

private:
    Theme::Category category = Theme::Category::amp;
    bool focusVisible = false;
    std::optional<bool> shownOn;
    Fade led { [this] { repaint(); } };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Footswitch)
};

} // namespace ui
