#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace ui
{

/** Teclas de um painel aberto por cima do editor (chamar no fim do keyPressed dele). Tab e Shift+Tab andam só entre os controles do
    painel, em círculo: o JUCE só move o foco se ninguém consumir a tecla, e o painel consome. Espaço aciona o botão com foco. As outras
    sem Cmd/Ctrl param aqui, para os atalhos do editor não agirem por baixo. */
inline bool keepKeysInPanel (juce::Component& panel, const juce::KeyPress& k)
{
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    if (k.isKeyCode (juce::KeyPress::tabKey))
    {
        const auto all = panel.createKeyboardFocusTraverser()->getAllComponents (&panel);
        if (! all.empty())
        {
            const bool back = k.getModifiers().isShiftDown();
            const auto it = std::find (all.begin(), all.end(), focused);
            const auto n = (std::ptrdiff_t) all.size(), i = it - all.begin();
            all[(size_t) (it == all.end() ? (back ? n - 1 : 0) : (i + (back ? n - 1 : 1)) % n)]->grabKeyboardFocus();
        }
        return true;
    }
    if (k == juce::KeyPress::spaceKey)
        if (auto* button = dynamic_cast<juce::Button*> (focused); button != nullptr && panel.isParentOf (button))
            button->triggerClick();
    return ! k.getModifiers().isCommandDown();
}

} // namespace ui
