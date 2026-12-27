#pragma once

#include "../Icons.h"

namespace ui
{

/** Botão quadrado de 32 px só com ícone (barra superior: desfazer, refazer, configurações...).
    Fundo transparente; hover clareia, pressionado escurece, ligado (toggle) pinta o ícone de âmbar. */
class IconButton final : public juce::Button
{
public:
    /** `accessibleName` é o nome lido pelo leitor de tela e a dica ("Desfazer"). */
    IconButton (Icons::Id icon, const juce::String& accessibleName);

    /** Ponto âmbar no canto: há algo novo atrás do botão. */
    void setDot (bool shouldShow) { if (std::exchange (dot, shouldShow) != shouldShow) repaint(); }
    bool hasDot() const { return dot; }

    void paintButton (juce::Graphics&, bool isMouseOver, bool isButtonDown) override;
    void focusGained (FocusChangeType) override;
    void focusLost (FocusChangeType) override;

private:
    Icons::Id icon;
    bool focusVisible = false, dot = false;
    Icons::Cached cache;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (IconButton)
};

} // namespace ui
