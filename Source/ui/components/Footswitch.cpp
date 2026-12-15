#include "Footswitch.h"
#include "Text.h"

using namespace Theme;

namespace ui
{

Footswitch::Footswitch (const juce::String& blockName) : juce::Button (blockName)
{
    setClickingTogglesState (true);
    setWantsKeyboardFocus (true);
    setTitle ("Ligar/desligar " + blockName);
    setTooltip ("Liga/desliga (Espaço)"_u);
}

void Footswitch::setCategory (Category c) { category = c; repaint(); }

void Footswitch::focusGained (FocusChangeType cause) { focusVisible = cause != focusChangedByMouseClick; repaint(); }
void Footswitch::focusLost (FocusChangeType)         { focusVisible = false; repaint(); }

void Footswitch::paintButton (juce::Graphics& g, bool over, bool down)
{
    using namespace Theme::Colours;

    const bool on = getToggleState();
    if (shownOn != on)   // LED acende em 80 ms e apaga em 200 ms; a primeira pintura não anima
    {
        if (shownOn.has_value())
            led.animateTo (on ? 1.0f : 0.0f, on ? Motion::ledOnMs : Motion::ledOffMs);
        else
            led.snapTo (on ? 1.0f : 0.0f);
        shownOn = on;
    }

    const float alpha = isEnabled() ? 1.0f : 0.4f;
    const float d = (float) Size::footswitch;
    const auto body = juce::Rectangle<float> (d, d).withCentre (getLocalBounds().toFloat().getCentre());
    const auto c = body.getCentre();

    // corpo: gradiente radial (mockup: círculo a 40%/35%), mais escuro quando pressionado
    juce::ColourGradient grad (lineStrong.brighter (over && ! down ? 0.12f : 0.0f).darker (down ? 0.25f : 0.0f),
                               body.getX() + d * 0.4f, body.getY() + d * 0.35f,
                               bgRaised.darker (0.2f), body.getRight(), body.getBottom(), true);
    g.setGradientFill (grad);
    g.setOpacity (alpha);
    g.fillEllipse (body);
    g.setColour ((over || down ? textMuted : lineStrong).withMultipliedAlpha (alpha));
    g.drawEllipse (body.reduced (0.5f), 1.0f);

    // LED
    const float t = led.get();
    const float ledD = (float) Size::led;
    const auto catColour = categoryColour (category);
    const auto ledRect = juce::Rectangle<float> (ledD, ledD).withCentre (c);

    if (t > 0.01f)
    {
        juce::ColourGradient glow (catColour.withAlpha (0.55f * t * alpha), c.x, c.y,
                                   catColour.withAlpha (0.0f), c.x + ledD * 0.5f + 8.0f, c.y, true);
        glow.addColour (ledD * 0.5f / (ledD * 0.5f + 8.0f), catColour.withAlpha (0.55f * t * alpha));
        g.setGradientFill (glow);
        g.fillEllipse (ledRect.expanded (8.0f));
    }
    g.setColour (bgHover.interpolatedWith (catColour, t).withMultipliedAlpha (alpha));
    g.fillEllipse (ledRect);

    if (focusVisible)
        drawFocusRing (g, body.expanded (3.0f), (d + 6.0f) * 0.5f);
}

} // namespace ui
