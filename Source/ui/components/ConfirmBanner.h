#pragma once

#include "../Theme.h"

namespace ui
{

/** Pergunta dentro da janela, sem modal (DESIGN.md §4), no estilo da faixa do navegador de presets: texto, a ação e Cancel.
    Abre com o foco no Cancel; Escape cancela. As outras teclas sem Cmd/Ctrl param aqui, para os atalhos do editor não agirem. */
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

    void ask (const juce::String& question, const juce::String& actionLabel, std::function<void()> action)
    {
        text = question;
        yes.setButtonText (actionLabel);
        onYes = std::move (action);
        setTitle (question);
        setVisible (true);
        toFront (false);
        repaint();
        if (isShowing())
            cancel.grabKeyboardFocus();
    }

    void dismiss()
    {
        onYes = nullptr;
        setVisible (false);
    }

    const juce::String& getText() const { return text; }
    juce::Button& getYesButton() { return yes; }
    juce::Button& getCancelButton() { return cancel; }

    void paint (juce::Graphics& g) override
    {
        using namespace Theme::Colours;
        const auto box = getLocalBounds().toFloat();
        g.setColour (bgPanel);
        g.fillRoundedRectangle (box, Theme::Radius::control);
        g.setColour (accent);
        g.drawRoundedRectangle (box.reduced (0.5f), Theme::Radius::control, 1.0f);
        g.setFont (Theme::font (Theme::Type::body));
        g.setColour (textPrimary);
        g.drawFittedText (text, getLocalBounds().reduced (Theme::Space::m, 0).withRight (yes.getX() - Theme::Space::m), juce::Justification::centredLeft, 2);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (Theme::Space::m);
        cancel.setBounds (r.removeFromRight (96));
        r.removeFromRight (Theme::Space::s);
        yes.setBounds (r.removeFromRight (150));
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey)
        {
            dismiss();
            return true;
        }
        return ! k.getModifiers().isCommandDown();
    }

    static constexpr int height = 56;

private:
    juce::String text;
    std::function<void()> onYes;
    juce::TextButton yes, cancel { "Cancel" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ConfirmBanner)
};

} // namespace ui
