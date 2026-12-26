#pragma once

#include "../Theme.h"

namespace ui
{

/** Um dos quatro botões de cena da barra superior (TBX-503, DESIGN.md §4). Selecionado: âmbar com traço embaixo. Borda tracejada: a cena ainda segue a A.
    Clique direito, Shift+F10 ou a ação de menu do leitor de tela abrem o menu dela. */
class SceneButton final : public juce::Button
{
public:
    explicit SceneButton (int scene);

    std::function<void()> onMenu;
    void set (bool isSelected, bool isFollowingA);
    bool followsA() const { return follows; }

    void paintButton (juce::Graphics&, bool over, bool down) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void focusGained (FocusChangeType) override;
    void focusLost (FocusChangeType) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    static juce::String letter (int scene) { return juce::String::charToString ((juce::juce_wchar) ('A' + scene)); }
    static constexpr int width = 34;

private:
    const int scene;
    bool follows = false, focusVisible = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SceneButton)
};

} // namespace ui
