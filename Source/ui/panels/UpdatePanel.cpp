#include "UpdatePanel.h"

#include "../components/PanelKeys.h"
#include "Text.h"

using namespace Theme;

namespace ui
{

namespace
{
    constexpr int boxWidth = 400, padding = Space::l, titleHeight = 24, rowHeight = 24, messageHeight = 52, notesHeight = 180, buttonHeight = 32;
}

UpdatePanel::UpdatePanel()
{
    setWantsKeyboardFocus (true);
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);
    setTitle ("Updates");

    notes.setMultiLine (true);
    notes.setReadOnly (true);
    notes.setCaretVisible (false);
    notes.setScrollbarsShown (true);
    notes.setTitle ("What's new");
    notes.setFont (font (Type::body));
    page.setTooltip ("Opens the release page in your browser");
    page.onClick = [this] { if (onOpenPage) onOpenPage ((result ? *result : update::Result()).page()); };
    check.onClick = [this] { if (onCheck) onCheck(); };
    closeButton.onClick = [this] { close(); };
    addChildComponent (notes);
    for (auto* b : { &page, &check, &closeButton })
        addAndMakeVisible (b);
    setVisible (false);
}

juce::String UpdatePanel::latestText() const
{
    const bool known = result && (result->state == update::Result::State::available || result->state == update::Result::State::upToDate);
    return known ? result->latest.toString() : "–"_u;
}

void UpdatePanel::open (juce::Rectangle<int> anchor)
{
    setVisible (true);
    toFront (false);
    setAnchor (anchor);
    if (isShowing())
        closeButton.grabKeyboardFocus();
}

void UpdatePanel::close()
{
    if (! isVisible())
        return;
    setVisible (false);
    if (onClose) onClose();
}

void UpdatePanel::setAnchor (juce::Rectangle<int> anchor)
{
    anchorBox = anchor;
    if (auto* parent = getParentComponent())
        setBounds (parent->getLocalBounds());
    resized();
    repaint();
}

void UpdatePanel::showChecking()
{
    result.reset();
    refresh();
}

void UpdatePanel::showResult (const update::Result& r)
{
    result = r;
    refresh();
}

void UpdatePanel::refresh()
{
    notes.setText (isAvailable() ? result->notes : juce::String(), false);
    notes.setCaretPosition (0);
    notes.setVisible (notes.getText().isNotEmpty());
    page.setColour (juce::TextButton::buttonColourId, isAvailable() ? Colours::accent : Colours::bgRaised);
    page.setColour (juce::TextButton::textColourOffId, isAvailable() ? Colours::textOnAccent : Colours::textPrimary);

    const auto text = getMessage() + ". Installed version " + update::installed().toString() + (latestText() == "–"_u ? juce::String() : ", latest version " + latestText());
    if (text != getDescription())
    {
        setDescription (text);
        if (isShowing())
            juce::AccessibilityHandler::postAnnouncement (getMessage(), juce::AccessibilityHandler::AnnouncementPriority::medium);
    }
    resized();
    repaint();
}

void UpdatePanel::resized()
{
    const int height = padding + titleHeight + 2 * rowHeight + messageHeight + (notes.isVisible() ? notesHeight + Space::m : 0) + buttonHeight + padding;
    box = juce::Rectangle<int> (boxWidth, height).withPosition (anchorBox.getRight() - boxWidth, anchorBox.getBottom() + Space::s)
              .constrainedWithin (getLocalBounds().reduced (Space::s));

    auto r = box.reduced (padding);
    auto buttons = r.removeFromBottom (buttonHeight);
    closeButton.setBounds (buttons.removeFromRight (80));
    buttons.removeFromRight (Space::s);
    check.setBounds (buttons.removeFromRight (112));
    page.setBounds (buttons.removeFromLeft (136));
    if (notes.isVisible())
    {
        r.removeFromBottom (Space::m);
        notes.setBounds (r.removeFromBottom (notesHeight));
    }
}

void UpdatePanel::paint (juce::Graphics& g)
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
    g.drawText ("Updates", r.removeFromTop (titleHeight).withTrimmedBottom (Space::xs), juce::Justification::centredLeft, false);

    g.setFont (font (Type::body));
    for (const auto& [label, value] : { std::pair { "Installed version", update::installed().toString() }, { "Latest version", latestText() } })
    {
        const auto line = r.removeFromTop (rowHeight);
        g.setColour (Colours::textSecondary);
        g.drawText (label, line, juce::Justification::centredLeft, false);
        g.setColour (Colours::textPrimary);
        g.drawText (value, line, juce::Justification::centredRight, false);
    }
    g.setColour (isAvailable() ? Colours::accent : Colours::textPrimary);
    g.drawFittedText (getMessage(), r.removeFromTop (messageHeight), juce::Justification::centredLeft, 2, 1.0f);
}

void UpdatePanel::mouseDown (const juce::MouseEvent& e)
{
    if (! box.contains (e.getPosition()))
        close();
}

bool UpdatePanel::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey)
        return close(), true;
    return keepKeysInPanel (*this, k);
}

} // namespace ui
