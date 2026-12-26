#include "IconButton.h"

using namespace Theme;

namespace ui
{

IconButton::IconButton (Icons::Id i, const juce::String& accessibleName) : juce::Button (accessibleName), icon (i)
{
    setWantsKeyboardFocus (true);
    setTitle (accessibleName);
    setTooltip (accessibleName);
    setSize (Size::iconButton, Size::iconButton);
}

void IconButton::focusGained (FocusChangeType cause) { focusVisible = cause != focusChangedByMouseClick; repaint(); }
void IconButton::focusLost (FocusChangeType)         { focusVisible = false; repaint(); }

void IconButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    using namespace Theme::Colours;

    const auto r = getLocalBounds().toFloat();
    const bool toggled = getToggleState();

    if (isEnabled() && (down || over || toggled))
    {
        g.setColour (down ? bgSunken : toggled && ! over ? bgHover : bgPanel);
        g.fillRoundedRectangle (r, Radius::control);
    }

    const auto colour = ! isEnabled() ? textMuted.withAlpha (0.5f)
                      : toggled       ? accent
                      : (over || down) ? textPrimary
                                       : textSecondary;

    cache.draw (g, icon, colour, juce::Rectangle<float> ((float) Size::iconGlyph, (float) Size::iconGlyph).withCentre (r.getCentre()));

    if (dot)
    {
        g.setColour (accent);
        g.fillEllipse (r.getRight() - 11.0f, 4.0f, 7.0f, 7.0f);
    }
    if (focusVisible)
        drawFocusRing (g, r, Radius::control);
}

} // namespace ui
