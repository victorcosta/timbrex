#include "CpuMeter.h"
#include "../components/PanelKeys.h"
#include "Text.h"

using namespace Theme;

namespace ui
{

namespace
{
    constexpr int boxWidth = 380, rowHeight = 24, titleHeight = 26, padding = Space::l, noteGap = Space::s;

    juce::Colour levelColour (budget::Level level, juce::Colour normal)
    {
        return level == budget::Level::ok ? normal : level == budget::Level::warn ? Colours::accent : Colours::danger;
    }

    juce::TextLayout layoutNote (const juce::String& text, int width)
    {
        juce::AttributedString s;
        s.append (text, font (Type::body), Colours::textSecondary);
        s.setLineSpacing (2.0f);
        juce::TextLayout layout;
        layout.createLayout (s, (float) width);
        return layout;
    }
}

juce::String CpuReading::estimateText() const
{
    return estimated (estimate.peak) + (calibrating ? ", calibrating…"_u : juce::String());
}

// ---------------------------------------------------------------------------
CpuMeter::CpuMeter() : juce::Button ("CPU")
{
    setTitle ("CPU meter");
    setHelpText ("Opens the processing details");
    setTooltip ("Processing details");
    setWantsKeyboardFocus (true);
}

void CpuMeter::set (const CpuReading& r)
{
    const auto before = getText();
    const auto old = now;
    if (r.misses > lastMisses)
        missesUntil = juce::Time::getMillisecondCounterHiRes() + 10000.0;
    lastMisses = r.misses;
    now = r;

    const auto text = getText();
    setDescription (! r.isOn() ? juce::String ("No audio")
                               : "CPU average " + percent (r.average) + ", peak " + percent (r.peak) + ", estimated peak " + r.estimateText()
                                     + ", " + r.missesName().toLowerCase() + " " + juce::String (r.misses));
    if (text != before || ! juce::approximatelyEqual (old.average, r.average) || ! juce::approximatelyEqual (old.peak, r.peak))
        repaint();
}

std::vector<CpuMeter::Part> CpuMeter::parts() const
{
    std::vector<Part> out { { "CPU " + percent (now.average), Colours::textSecondary } };
    if (now.estimate.level != budget::Level::ok)
        out.push_back ({ "Est. peak " + now.estimateText(), levelColour (now.estimate.level, Colours::textSecondary) });
    else if (now.calibrating)
        out.push_back ({ "Calibrating…"_u, Colours::textSecondary });
    if (now.misses > 0 && juce::Time::getMillisecondCounterHiRes() < missesUntil)
        out.push_back ({ now.missesName() + " " + juce::String (now.misses), Colours::danger });
    return out;
}

juce::String CpuMeter::getText() const
{
    juce::StringArray texts;
    for (const auto& p : parts())
        texts.add (p.text);
    return texts.joinIntoString (" · "_u);
}

bool CpuMeter::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::spaceKey)   // o JUCE só aciona com Enter, e o Espaço iria para o liga/desliga do editor
        return triggerClick(), true;
    return juce::Button::keyPressed (k);
}

int CpuMeter::getPreferredWidth() const
{
    return Space::xs + barWidth + Space::s + juce::GlyphArrangement::getStringWidthInt (font (Type::small), getText()) + Space::s;
}

void CpuMeter::paintButton (juce::Graphics& g, bool over, bool)
{
    const auto area = getLocalBounds().toFloat().reduced (0.0f, 3.0f);
    if (over || getToggleState())
    {
        g.setColour (Colours::bgHover);
        g.fillRoundedRectangle (area, Radius::control);
    }

    auto r = getLocalBounds().withTrimmedLeft (Space::xs);
    const auto bar = r.removeFromLeft (barWidth).toFloat().withSizeKeepingCentre ((float) barWidth, (float) barHeight);
    const auto level = juce::jmax (now.estimate.level, budget::levelFor (now.average));
    g.setColour (Colours::bgSunken);
    g.fillRoundedRectangle (bar, 3.0f);
    g.setColour (now.calibrating && level == budget::Level::ok ? Colours::textMuted : levelColour (level, Colours::success));
    g.fillRoundedRectangle (bar.withWidth (juce::jmax ((float) barHeight, barWidth * juce::jlimit (0.0f, 1.0f, now.average))), 3.0f);

    // mais alto que a barra e com um contorno escuro: aparece também quando encosta na parte cheia
    const auto mark = bar.withWidth (2.0f).withSizeKeepingCentre (2.0f, (float) markHeight)
                         .translated ((barWidth - 2.0f) * juce::jlimit (0.0f, 1.0f, now.peak), 0.0f);
    g.setColour (Colours::bgSunken);
    g.fillRect (mark.expanded (1.0f, 0.0f));
    g.setColour (Colours::textPrimary);
    g.fillRect (mark);

    r.removeFromLeft (Space::s);
    const auto f = font (Type::small);
    g.setFont (f);
    bool first = true;
    for (const auto& p : parts())
    {
        if (! first)
        {
            const auto dot = " · "_u;
            g.setColour (Colours::textMuted);
            g.drawText (dot, r.removeFromLeft (juce::GlyphArrangement::getStringWidthInt (f, dot)), juce::Justification::centredLeft, false);
        }
        first = false;
        g.setColour (p.colour);
        g.drawText (p.text, r.removeFromLeft (juce::GlyphArrangement::getStringWidthInt (f, p.text)), juce::Justification::centredLeft, false);
    }
    if (hasKeyboardFocus (false))
        drawFocusRing (g, area.reduced (1.0f), Radius::control);
}

// ---------------------------------------------------------------------------
CpuPanel::CpuPanel()
{
    setWantsKeyboardFocus (true);
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);
    reset.setTooltip ("Sets only this count back to zero");
    reset.onClick = [this] { if (onReset) onReset(); };
    addAndMakeVisible (reset);
    setVisible (false);
}

std::vector<CpuPanel::Row> CpuPanel::rows() const
{
    const auto dash = "–"_u;
    return { { "Average, last second", now.isOn() ? percent (now.average) : dash, Colours::textPrimary },
             { "Peak, last second", now.isOn() ? percent (now.peak) : dash, now.peak >= 1.0f ? Colours::danger : Colours::textPrimary },
             { "Estimated peak", now.isOn() ? now.estimateText() : dash, levelColour (now.estimate.level, Colours::textPrimary) },
             { now.missesName() + ", since reset", juce::String (now.misses), now.misses > 0 ? Colours::danger : Colours::textPrimary } };
}

juce::StringArray CpuPanel::notes() const
{
    juce::StringArray out;
    out.add ("The time Timbrex takes to process each audio block, as a share of the time available. It isn't your computer's total CPU use.");
    if (now.isOn() && now.estimate.level != budget::Level::ok)
        out.add (budgetAdvice (now.estimate, now.sampleRate, now.plugin));
    out.add ("The estimated peak is conservative: it also counts blocks that are off, so it can be higher than the current use. "
             "It doesn't guarantee dropout-free audio.");
    if (now.plugin)
        out.add ("Your host and other plugins also need processing time. Late blocks are the ones Timbrex finished late, not your host's dropouts.");
    else
        out.add (now.fromDevice ? "Dropouts are reported by the audio device and can have other causes."
                                : "This audio device doesn't report dropouts. Late blocks are the ones Timbrex finished late.");
    return out;
}

void CpuPanel::open (juce::Rectangle<int> anchor)
{
    openHeight = 0;
    setAnchor (anchor);
    setVisible (true);
    toFront (false);
    grabKeyboardFocus();
}

void CpuPanel::setAnchor (juce::Rectangle<int> anchor)
{
    anchorBox = anchor;
    if (auto* parent = getParentComponent())
        setBounds (parent->getLocalBounds());
    resized();
    repaint();
}

void CpuPanel::close()
{
    if (! isVisible())
        return;
    setVisible (false);
    if (onClose) onClose();
}

void CpuPanel::set (const CpuReading& r)
{
    now = r;
    juce::StringArray text;
    for (const auto& row : rows())
        text.add (row.label + ": " + row.value);
    text.addArray (notes());
    const auto all = text.joinIntoString (". ");
    if (all == shownText)
        return;
    shownText = all;
    setTitle (title());
    setDescription (all);
    reset.setTitle ("Reset " + now.missesName().toLowerCase() + " count");
    resized();
    repaint();
}

void CpuPanel::resized()
{
    const int inner = boxWidth - 2 * padding;
    int height = padding + titleHeight + (int) rows().size() * rowHeight + padding;
    for (const auto& note : notes())
        height += noteGap + juce::roundToInt (std::ceil (layoutNote (note, inner).getHeight()));

    height = openHeight = juce::jmax (height, openHeight);
    box = juce::Rectangle<int> (boxWidth, height).withPosition (anchorBox.getX(), anchorBox.getY() - Space::s - height)
              .constrainedWithin (getLocalBounds().reduced (Space::s));
    const int lastRow = box.getY() + padding + titleHeight + ((int) rows().size() - 1) * rowHeight;
    reset.setBounds (box.getRight() - padding - 64, lastRow, 64, rowHeight - 2);
}

void CpuPanel::paint (juce::Graphics& g)
{
    const auto b = box.toFloat();
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (b.translated (0.0f, 3.0f).expanded (2.0f), Radius::card);
    g.setColour (Colours::bgPanel);
    g.fillRoundedRectangle (b, Radius::card);
    g.setColour (Colours::lineStrong);
    g.drawRoundedRectangle (b.reduced (0.5f), Radius::card, 1.0f);

    auto r = box.reduced (padding);
    g.setFont (font (Type::bodyStrong));
    g.setColour (Colours::textPrimary);
    g.drawText (title(), r.removeFromTop (titleHeight).withTrimmedBottom (Space::xs), juce::Justification::centredLeft, false);

    const auto all = rows();
    g.setFont (font (Type::body));
    for (size_t i = 0; i < all.size(); ++i)
    {
        auto line = r.removeFromTop (rowHeight);
        if (i + 1 == all.size())
            line.removeFromRight (reset.getWidth() + Space::s);
        g.setColour (Colours::textSecondary);
        g.drawText (all[i].label, line, juce::Justification::centredLeft, false);
        g.setColour (all[i].colour);
        g.drawText (all[i].value, line, juce::Justification::centredRight, false);
    }
    for (const auto& note : notes())
    {
        r.removeFromTop (noteGap);
        const auto layout = layoutNote (note, r.getWidth());
        layout.draw (g, r.removeFromTop (juce::roundToInt (std::ceil (layout.getHeight()))).toFloat());
    }
}

void CpuPanel::mouseDown (const juce::MouseEvent& e)
{
    if (! box.contains (e.getPosition()))
        close();
}

bool CpuPanel::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey)
        return close(), true;
    return keepKeysInPanel (*this, k);
}

} // namespace ui
