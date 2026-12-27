#pragma once

#include "../Theme.h"
#include "PanelKeys.h"

namespace ui
{

/** Pergunta dentro da janela, sem modal (DESIGN.md §4), no estilo da faixa do navegador de presets: pergunta, o que tentar, a ação e
    Cancel. `strong`: borda em danger.
    Abre com o foco no Cancel; Escape cancela; Tab alterna entre os dois botões. */
class ConfirmBanner final : public juce::Component
{
public:
    ConfirmBanner()
    {
        yes.setColour (juce::TextButton::buttonColourId, Theme::Colours::danger);
        yes.setColour (juce::TextButton::textColourOffId, Theme::Colours::textOnAccent);
        yes.onClick = [this]
        {
            const auto action = std::exchange (onYes, nullptr);
            dismiss();
            if (action) action();
        };
        cancel.onClick = [this] { dismiss(); };
        addAndMakeVisible (yes);
        addAndMakeVisible (cancel);
        setVisible (false);
    }

    void ask (const juce::String& question, const juce::String& advice, const juce::String& actionLabel, bool strong, std::function<void()> action)
    {
        if (! hasKeyboardFocus (true))
            opener = getCurrentlyFocusedComponent();
        text = question;
        detail = advice;
        isStrong = strong;
        yes.setButtonText (actionLabel);
        onYes = std::move (action);
        resized();   // a largura do botão muda com o texto
        setBounds (getBounds().withTop (getBottom() - getWantedHeight()));
        setTitle (question + " " + advice);
        setVisible (true);
        toFront (false);
        repaint();
        if (isShowing())
            cancel.grabKeyboardFocus();
    }

    void dismiss()
    {
        onYes = nullptr;
        const bool hadFocus = hasKeyboardFocus (true);
        setVisible (false);
        if (hadFocus && opener != nullptr && opener->isShowing())
            opener->grabKeyboardFocus();
    }

    const juce::String& getText() const { return text; }
    const juce::String& getDetail() const { return detail; }
    bool isStrongWarning() const { return isStrong; }
    juce::Button& getYesButton() { return yes; }
    juce::Button& getCancelButton() { return cancel; }

    void paint (juce::Graphics& g) override
    {
        using namespace Theme::Colours;
        const auto box = getLocalBounds().toFloat();
        g.setColour (bgPanel);
        g.fillRoundedRectangle (box, Theme::Radius::control);
        g.setColour (isStrong ? danger : accent);
        g.drawRoundedRectangle (box.reduced (0.5f), Theme::Radius::control, 1.0f);
        g.setFont (Theme::font (Theme::Type::body));
        g.setColour (textPrimary);
        auto area = getLocalBounds().reduced (Theme::Space::m, Theme::Space::s).withRight (yes.getX() - Theme::Space::m);
        g.drawText (text, area.removeFromTop (20), juce::Justification::centredLeft, true);
        g.setFont (Theme::font (Theme::Type::small));
        g.setColour (textSecondary);
        g.drawFittedText (detail, area, juce::Justification::centredLeft, 3, 1.0f);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (Theme::Space::m).withSizeKeepingCentre (getWidth() - 2 * Theme::Space::m, 32);
        cancel.setBounds (r.removeFromRight (96));
        r.removeFromRight (Theme::Space::s);
        yes.setBounds (r.removeFromRight (juce::jmax (150, 32 + juce::GlyphArrangement::getStringWidthInt (Theme::font (Theme::Type::value), yes.getButtonText()))));
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey)
        {
            dismiss();
            return true;
        }
        return keepKeysInPanel (*this, k);
    }

    static constexpr int height = 56;
    /** Mais alta quando a explicação não cabe numa linha. */
    int getWantedHeight() const
    {
        const int room = juce::jmax (100, getWidth() - 3 * Theme::Space::m - Theme::Space::s - 96 - yes.getWidth());
        const int lines = juce::jlimit (1, 3, 1 + (juce::GlyphArrangement::getStringWidthInt (Theme::font (Theme::Type::small), detail) + 24) / room);
        return height + (lines - 1) * 14;
    }

private:
    juce::String text, detail;
    bool isStrong = false;
    std::function<void()> onYes;
    juce::Component::SafePointer<juce::Component> opener;   // recebe o foco de volta
    juce::TextButton yes, cancel { "Cancel" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ConfirmBanner)
};

} // namespace ui
