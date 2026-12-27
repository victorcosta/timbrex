#pragma once

#include "../Theme.h"

namespace ui
{

/** Um ponto dos caminhos paralelos na cadeia (TBX-708, DESIGN.md §4): o Split, o Mix ou, sem Mix, a saída de um caminho.
    Só mostra; quem arrasta, abre o menu e muda a cadeia é a ChainView. */
class PathPoint final : public juce::Button
{
public:
    enum class Kind { split, mix, left, right };
    explicit PathPoint (Kind);

    /** As linhas embaixo do nome ("A 0 dB  L100"), e se dali sai estéreo (só no Mix). */
    void set (const juce::StringArray& lines, bool stereoOut, const juce::String& description);
    void setSelected (bool);

    std::function<void()> onMenu;                 // clique direito, Shift+F10 e a ação do leitor de tela
    std::function<void (int direction)> onStep;   // Alt+← (-1) e Alt+→ (+1); vazio = não anda

    void paintButton (juce::Graphics&, bool over, bool down) override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void focusGained (FocusChangeType) override;
    void focusLost (FocusChangeType) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    static constexpr int splitWidth = 28, mixWidth = 84, outWidth = 96;

private:
    const Kind kind;
    juce::StringArray lines;
    bool stereo = false, selected = false, focusVisible = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PathPoint)
};

} // namespace ui
