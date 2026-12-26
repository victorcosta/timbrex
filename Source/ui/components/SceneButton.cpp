#include "SceneButton.h"

using namespace Theme;

namespace ui
{

SceneButton::SceneButton (int s) : juce::Button (letter (s)), scene (s)
{
    setButtonText (letter (s));
    setWantsKeyboardFocus (true);
    setMouseClickGrabsKeyboardFocus (false);   // tocando, Espaço segue ligando e desligando o bloco selecionado
    set (s == 0, false);
}

void SceneButton::set (bool isSelected, bool isFollowingA)
{
    setToggleState (isSelected, juce::dontSendNotification);
    follows = isFollowingA;
    setTooltip ("Scene " + letter (scene) + " (" + juce::String (scene + 1) + ")" + (follows ? ". Same as A until you edit it." : "") + " Right-click to copy or reset.");
    setTitle ("Scene " + letter (scene) + (follows ? ", same as A" : ""));
    repaint();
}

void SceneButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    using namespace Theme::Colours;

    const bool first = scene == 0, last = scene == 3, on = getToggleState();
    juce::Path shape;
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    if (! first)
        r.setLeft (-1.0f);   // a borda esquerda é a direita do vizinho
    shape.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), Radius::control, Radius::control, first, last, first, last);
    g.setColour (down ? bgSunken : over || on ? bgHover : bgPanel);
    g.fillPath (shape);

    if (follows)
    {
        const float dashes[] { 3.0f, 3.0f };
        juce::Path dashed;
        juce::PathStrokeType (1.0f).createDashedStroke (dashed, shape, dashes, 2);
        g.setColour (textMuted);
        g.fillPath (dashed);
    }
    else
    {
        g.setColour (line);
        g.strokePath (shape, juce::PathStrokeType (1.0f));
    }

    g.setFont (font (Type::value));
    g.setColour (on ? accent : follows && ! over ? textMuted : textSecondary);   // no hover o fundo clareia: muted ficaria abaixo de 4,5:1
    g.drawText (getButtonText(), getLocalBounds(), juce::Justification::centred, false);
    if (on)
        g.fillRect (r.withTop (r.getBottom() - 2.0f).reduced (first || last ? Radius::control * 0.5f : 0.0f, 0.0f));
    if (focusVisible)
        drawFocusRing (g, getLocalBounds().toFloat(), Radius::control);
}

void SceneButton::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        if (onMenu) onMenu();
        return;
    }
    juce::Button::mouseDown (e);
}

void SceneButton::mouseUp (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
        juce::Button::mouseUp (e);
}

bool SceneButton::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress (juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0))
    {
        if (onMenu) onMenu();
        return true;
    }
    if (k == juce::KeyPress::spaceKey)   // o JUCE só aciona com Enter, e o Espaço iria para o liga/desliga do editor
    {
        triggerClick();
        return true;
    }
    return juce::Button::keyPressed (k);
}

void SceneButton::focusGained (FocusChangeType cause) { focusVisible = cause != focusChangedByMouseClick; repaint(); }
void SceneButton::focusLost (FocusChangeType)         { focusVisible = false; repaint(); }

std::unique_ptr<juce::AccessibilityHandler> SceneButton::createAccessibilityHandler()
{
    struct Handler final : juce::AccessibilityHandler
    {
        explicit Handler (SceneButton& b)
            : juce::AccessibilityHandler (b, juce::AccessibilityRole::radioButton,
                                          juce::AccessibilityActions().addAction (juce::AccessibilityActionType::press, [&b] { b.triggerClick(); })
                                                                      .addAction (juce::AccessibilityActionType::showMenu, [&b] { if (b.onMenu) b.onMenu(); })),
              button (b) {}

        juce::AccessibleState getCurrentState() const override
        {
            const auto state = juce::AccessibilityHandler::getCurrentState().withCheckable();
            return button.getToggleState() ? state.withChecked() : state;
        }

        juce::String getTitle() const override { return button.getTitle(); }
        juce::String getHelp() const override  { return button.getTooltip(); }

        SceneButton& button;
    };
    return std::make_unique<Handler> (*this);
}

} // namespace ui
