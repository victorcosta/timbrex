#include "PathPoint.h"

#include "Text.h"

using namespace Theme;

namespace ui
{

namespace
{
    juce::String nameOf (PathPoint::Kind k)
    {
        switch (k)
        {
            case PathPoint::Kind::split: return "Split";
            case PathPoint::Kind::mix:   return "Mix";
            case PathPoint::Kind::left:  return "L";
            case PathPoint::Kind::right: break;
        }
        return "R";
    }
}

PathPoint::PathPoint (Kind k) : juce::Button (nameOf (k)), kind (k)
{
    setWantsKeyboardFocus (true);
    switch (kind)
    {
        case Kind::split:
            setTitle ("Split");
            setTooltip ("Both paths get the same signal from here. Drag it, or press Alt+Left or Alt+Right, to move it.");
            break;
        case Kind::mix:
            setTitle ("Mix");
            setTooltip ("The paths join here. Click to set level and pan. Drag it, or press Alt+Left or Alt+Right, to move it.");
            break;
        case Kind::left:
        case Kind::right:
            setTitle (kind == Kind::left ? "Path A, left output" : "Path B, right output");
            setTooltip (juce::String ("Path ") + (kind == Kind::left ? "A goes to the left output." : "B goes to the right output.") + " A stereo path is summed to mono on its side. Click to set the level.");
            break;
    }
}

void PathPoint::set (const juce::StringArray& newLines, bool stereoOut, const juce::String& description)
{
    if (newLines == lines && stereoOut == stereo && description == getDescription())
        return;
    lines = newLines;
    stereo = stereoOut;
    setDescription (description);
    repaint();
}

void PathPoint::setSelected (bool s) { if (std::exchange (selected, s) != s) repaint(); }

void PathPoint::paintButton (juce::Graphics& g, bool over, bool down)
{
    using namespace Theme::Colours;
    const auto r = getLocalBounds().toFloat().reduced (3.0f);   // folga para o anel de foco
    g.setColour (down ? bgSunken : over ? bgHover : bgRaised);
    g.fillRoundedRectangle (r, Radius::card);
    g.setColour (selected ? accent : over ? lineStrong : line);
    g.drawRoundedRectangle (r.reduced (0.5f), Radius::card, selected ? 1.5f : 1.0f);

    g.setColour (textPrimary);
    if (kind == Kind::split)
    {
        juce::Graphics::ScopedSaveState state (g);
        g.setFont (font (Type::value));
        g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi, r.getCentreX(), r.getCentreY()));
        g.drawText (getButtonText(), juce::Rectangle<float> (r.getHeight(), r.getWidth()).withCentre (r.getCentre()), juce::Justification::centred, false);
    }
    else
    {
        const int rows = lines.size() + (stereo ? 1 : 0);
        auto text = getLocalBounds().withSizeKeepingCentre (getWidth() - 8, 20 + rows * 15);
        g.setFont (font (Type::bodyStrong));
        g.drawText (getButtonText(), text.removeFromTop (20), juce::Justification::centred, false);
        g.setFont (font (Type::small));
        g.setColour (textSecondary);
        for (const auto& line : lines)
            g.drawText (line, text.removeFromTop (15), juce::Justification::centred, false);
        if (stereo)
            g.drawText ("Stereo", text.removeFromTop (15), juce::Justification::centred, false);
    }
    if (focusVisible)
        drawFocusRing (g, getLocalBounds().toFloat(), Radius::card + 2.0f);
}

void PathPoint::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
        return juce::Button::mouseDown (e);
    if (onMenu) onMenu();
}

bool PathPoint::keyPressed (const juce::KeyPress& k)
{
    const bool left = k.isKeyCode (juce::KeyPress::leftKey), right = k.isKeyCode (juce::KeyPress::rightKey);
    if (k.getModifiers().isAltDown() && (left || right) && onStep)
        return onStep (left ? -1 : 1), true;
    if (k == juce::KeyPress (juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0) && onMenu)
        return onMenu(), true;
    if (k == juce::KeyPress::spaceKey)   // o JUCE só aciona com Enter, e o Espaço iria para o liga/desliga do editor
        return triggerClick(), true;
    return juce::Button::keyPressed (k);
}

void PathPoint::focusGained (FocusChangeType cause) { focusVisible = cause != focusChangedByMouseClick; repaint(); }
void PathPoint::focusLost (FocusChangeType)         { focusVisible = false; repaint(); }

std::unique_ptr<juce::AccessibilityHandler> PathPoint::createAccessibilityHandler()
{
    struct Handler final : juce::AccessibilityHandler
    {
        /** Só o que funciona: o Split não abre nada nem tem menu, então não é um botão. */
        static juce::AccessibilityActions actionsOf (PathPoint& p)
        {
            juce::AccessibilityActions actions;
            if (p.onClick) actions.addAction (juce::AccessibilityActionType::press, [&p] { p.triggerClick(); });
            if (p.onMenu)  actions.addAction (juce::AccessibilityActionType::showMenu, [&p] { p.onMenu(); });
            return actions;
        }

        explicit Handler (PathPoint& p)
            : juce::AccessibilityHandler (p, p.kind == Kind::split ? juce::AccessibilityRole::group : juce::AccessibilityRole::button, actionsOf (p)), point (p) {}

        juce::AccessibleState getCurrentState() const override
        {
            const auto s = juce::AccessibilityHandler::getCurrentState();
            return point.kind == Kind::split ? s : point.selected ? s.withSelectable().withSelected() : s.withSelectable();
        }

        juce::String getTitle() const override { return point.getTitle(); }
        juce::String getHelp() const override  { return point.getTooltip(); }

        PathPoint& point;
    };
    return std::make_unique<Handler> (*this);
}

} // namespace ui
