#include "TempoBox.h"

using namespace Theme;

namespace ui
{

TempoBox::TempoBox()
{
    value.onClick = [this] { if (onOpen) onOpen(); };
    tap.setTriggeredOnMouseDown (true);
    tap.onClick = [this] { if (onTap) onTap(); };
    tap.setTitle ("Tap tempo");
    for (auto* b : { &value, &tap })
    {
        b->setWantsKeyboardFocus (true);
        addAndMakeVisible (b);
    }
    view.source = {};   // para o primeiro set() escrever os textos
    set ({});
}

void TempoBox::set (const TempoView& v)
{
    if (v == view)
        return;
    view = v;
    value.setTitle ("Tempo " + view.bpm + " BPM, " + view.source);
    value.setTooltip (view.refused.isNotEmpty() ? refusedTempoText (view.refused) : juce::String ("Set the tempo, and choose where it comes from"));
    tap.setEnabled (! view.locked);
    tap.setTooltip (view.locked ? "Your DAW sets the tempo. Click the BPM to change that." : "Tap the tempo (B)");
    repaint();
}

void TempoBox::flash()
{
    lit = true;
    startTimer (120);
    tap.repaint();
}

void TempoBox::timerCallback()
{
    stopTimer();
    lit = false;
    tap.repaint();
}

void TempoBox::resized()
{
    auto r = getLocalBounds();
    tap.setBounds (r.removeFromRight (46));
    value.setBounds (r);
}

void TempoBox::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    g.setColour (Colours::bgPanel);
    g.fillRoundedRectangle (r, Radius::control);
    g.setColour (Colours::line);
    g.drawRoundedRectangle (r.reduced (0.5f), Radius::control, 1.0f);
    g.fillRect (tap.getX(), 1, 1, getHeight() - 2);
}

void TempoBox::Part::paintButton (juce::Graphics& g, bool over, bool down)
{
    using namespace Theme::Colours;

    const auto r = getLocalBounds().toFloat().reduced (1.0f);
    const auto& v = owner.view;
    const bool isTap = this == &owner.tap, hit = isTap && isEnabled() && (owner.lit || down);
    if (hit || (isEnabled() && (over || down)))
    {
        g.setColour (hit ? accent : down ? bgSunken : bgHover);
        g.fillRoundedRectangle (r, Radius::control - 1.0f);
    }

    if (isTap)
    {
        g.setFont (font (Type::value));
        g.setColour (hit ? textOnAccent : isEnabled() ? textPrimary : textMuted.withAlpha (0.5f));
        g.drawText ("Tap", getLocalBounds(), juce::Justification::centred, false);
    }
    else
    {
        const auto big = font (Type::bodyStrong), small = font (Type::small);
        const auto textWidth = [] (const juce::Font& f, const juce::String& t) { return juce::GlyphArrangement::getStringWidthInt (f, t); };
        auto box = getLocalBounds().withSizeKeepingCentre (getWidth(), 30);

        const int numberW = textWidth (big, v.bpm), unitW = textWidth (small, "BPM");
        auto top = box.removeFromTop (17).withSizeKeepingCentre (numberW + 4 + unitW, 17);
        g.setFont (big);
        g.setColour (textPrimary);
        g.drawText (v.bpm, top.removeFromLeft (numberW), juce::Justification::centredLeft, false);
        g.setFont (small);
        g.setColour (textSecondary);
        g.drawText ("BPM", top.removeFromRight (unitW), juce::Justification::centredLeft, false);

        const int sourceW = textWidth (small, v.source), iconW = v.lost ? 14 : 0;   // o elo partido, para não depender só da cor
        auto bottom = box.withSizeKeepingCentre (sourceW + iconW, box.getHeight());
        const auto colour = v.locked ? accent : textSecondary;
        if (v.lost)
            owner.link.draw (g, Icons::Id::brokenLink, colour, bottom.removeFromLeft (iconW).withSizeKeepingCentre (11, 11).translated (-1, 0).toFloat());
        g.setColour (colour);
        g.drawText (v.source, bottom, juce::Justification::centredLeft, false);
    }

    if (focusVisible)
        drawFocusRing (g, r, Radius::control);
}

} // namespace ui
