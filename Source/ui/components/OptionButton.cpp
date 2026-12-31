#include "OptionButton.h"

using namespace Theme;

namespace ui
{

OptionButton::OptionButton (const juce::String& title, const juce::String& faceText, const juce::String& kindToShow, juce::Colour chosen)
    : juce::Button (title), face (faceText), kind (kindToShow), colour (chosen)
{
    setTitle (title);
    setWantsKeyboardFocus (true);
    setMouseClickGrabsKeyboardFocus (false);   // tocando, Espaço segue ligando e desligando o bloco
}

bool OptionButton::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::spaceKey)
    {
        triggerClick();
        return true;
    }
    const bool back = k == juce::KeyPress::upKey || k == juce::KeyPress::leftKey, on = k == juce::KeyPress::downKey || k == juce::KeyPress::rightKey;
    if (back || on)
    {
        if (onArrow) onArrow (back ? -1 : 1);
        return true;
    }
    return juce::Button::keyPressed (k);
}

void OptionButton::focusGained (FocusChangeType cause) { focusVisible = cause != focusChangedByMouseClick; repaint(); }

std::unique_ptr<juce::AccessibilityHandler> OptionButton::createAccessibilityHandler()
{
    struct Handler final : juce::AccessibilityHandler
    {
        explicit Handler (OptionButton& c)
            : juce::AccessibilityHandler (c, juce::AccessibilityRole::radioButton, juce::AccessibilityActions().addAction (juce::AccessibilityActionType::press, [&c] { c.triggerClick(); })), button (c) {}
        juce::AccessibleState getCurrentState() const override
        {
            const auto state = juce::AccessibilityHandler::getCurrentState().withCheckable();
            return button.getToggleState() ? state.withChecked() : state;
        }
        juce::String getTitle() const override { return button.getTitle(); }
        juce::String getHelp() const override  { return button.getTooltip(); }
        OptionButton& button;
    };
    return std::make_unique<Handler> (*this);
}

void OptionButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    const bool on = getToggleState(), joined = getConnectedEdgeFlags() != 0;
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    juce::Path body;
    body.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), Radius::control, Radius::control,
                              ! isConnectedOnLeft(), ! isConnectedOnRight(), ! isConnectedOnLeft(), ! isConnectedOnRight());
    g.setColour (down ? Colours::bgSunken : over || on ? Colours::bgHover : Colours::bgPanel);
    g.fillPath (body);
    g.setColour (on ? colour : Colours::lineStrong);
    g.strokePath (body, juce::PathStrokeType (1.0f));
    auto text = getLocalBounds().reduced (joined ? 0 : 10, 0);
    g.setFont (font (Type::bodyStrong));
    g.setColour (on ? colour : Colours::textPrimary);
    g.drawText (face, text, joined ? juce::Justification::centred : juce::Justification::centredLeft, false);
    if (kind.isNotEmpty() && getWidth() >= 120)
    {
        g.setFont (font (Type::small));
        g.setColour (Colours::textSecondary);
        g.drawText (kind, text, juce::Justification::centredRight, false);
    }
    if (focusVisible)
        drawFocusRing (g, getLocalBounds().toFloat(), Radius::control);
}

void OptionButton::step (const juce::OwnedArray<OptionButton>& group, int by)
{
    if (group.isEmpty())
        return;
    const auto now = std::find_if (group.begin(), group.end(), [] (auto* b) { return b->getToggleState(); });
    const int from = now == group.end() ? 0 : (int) (now - group.begin());
    auto* target = group[juce::jlimit (0, group.size() - 1, from + by)];
    target->triggerClick();
    target->grabKeyboardFocus();
}

// ---------------------------------------------------------------------------
SegmentedChoice::SegmentedChoice (juce::RangedAudioParameter& param, const juce::String& title, const juce::StringArray& tips, juce::Colour chosen)
{
    setTitle (title);
    const auto* choice = dynamic_cast<juce::AudioParameterChoice*> (&param);
    jassert (choice != nullptr);
    const auto names = choice != nullptr ? choice->choices : juce::StringArray();
    for (int i = 0; i < names.size(); ++i)
    {
        auto* b = options.add (new OptionButton (title + " " + names[i], names[i], {}, chosen));
        b->setTooltip (tips[i]);
        b->setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i + 1 < names.size() ? juce::Button::ConnectedOnRight : 0));
        b->onClick = [this, i] { if (i != index) attachment->setValueAsCompleteGesture ((float) i); };
        b->onArrow = [this] (int by) { OptionButton::step (options, by); };
        addAndMakeVisible (b);
    }
    attachment = std::make_unique<juce::ParameterAttachment> (param, [this] (float v)
    {
        index = juce::roundToInt (v);
        for (int i = 0; i < options.size(); ++i)
            options[i]->setToggleState (i == index, juce::dontSendNotification);
        if (auto* on = options[index]) on->toFront (false);   // a borda escolhida por cima da do vizinho
        if (onChange) onChange();
    });
    attachment->sendInitialUpdate();
}

int SegmentedChoice::getPreferredWidth() const
{
    int w = 1;   // a borda direita do último
    for (auto* b : options) w += juce::GlyphArrangement::getStringWidthInt (font (Type::bodyStrong), b->face) + 24;
    return w;
}

void SegmentedChoice::resized()
{
    int x = 0;
    for (auto* b : options)   // um pixel por cima do vizinho: a borda entre os dois é uma só
    {
        const int w = juce::GlyphArrangement::getStringWidthInt (font (Type::bodyStrong), b->face) + 24;
        b->setBounds (x, 0, w + 1, getHeight());
        x += w;
    }
}

} // namespace ui
