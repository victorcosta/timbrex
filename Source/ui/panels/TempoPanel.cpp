#include "TempoPanel.h"

#include "../components/PanelKeys.h"
#include "Text.h"

using namespace Theme;

namespace ui
{

namespace
{
    constexpr int boxWidth = 340, padding = Space::l, fieldHeight = 36, noteHeight = 36, headingHeight = 20;
}

TempoPanel::Option::Option (const juce::String& text, const juce::String& h, bool isRound) : juce::ToggleButton (text), hint (h), round (isRound)
{
    setTitle (text);
    setDescription (hint);
}

void TempoPanel::Option::paintButton (juce::Graphics& g, bool over, bool)
{
    const float alpha = isEnabled() ? 1.0f : 0.5f;
    auto r = getLocalBounds();
    const auto mark = r.removeFromLeft (16).withHeight (16).translated (0, 2).toFloat();
    const float corner = round ? 8.0f : 4.0f;
    g.setColour ((getToggleState() ? Colours::accent : over && isEnabled() ? Colours::bgHover : Colours::bgSunken).withMultipliedAlpha (alpha));
    g.fillRoundedRectangle (mark, corner);
    if (getToggleState())
    {
        g.setColour (Colours::textOnAccent.withMultipliedAlpha (alpha));
        if (round)
            g.fillEllipse (mark.reduced (5.0f));
        else
        {
            juce::Path tick;
            tick.startNewSubPath (mark.getX() + 4.0f, mark.getCentreY());
            tick.lineTo (mark.getX() + 7.0f, mark.getCentreY() + 3.0f);
            tick.lineTo (mark.getRight() - 4.0f, mark.getCentreY() - 3.5f);
            g.strokePath (tick, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }
    else
    {
        g.setColour (Colours::lineStrong.withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (mark.reduced (0.5f), corner, 1.0f);
    }

    r.removeFromLeft (10);
    g.setFont (font (Type::value));
    g.setColour (Colours::textPrimary.withMultipliedAlpha (alpha));
    g.drawText (getButtonText(), r.removeFromTop (20), juce::Justification::centredLeft, false);
    g.setFont (font (Type::small));
    g.setColour (Colours::textSecondary.withMultipliedAlpha (alpha));
    g.drawFittedText (hint, r.removeFromTop (18), juce::Justification::centredLeft, 1, 0.9f);

    if (hasKeyboardFocus (true))
        drawFocusRing (g, mark.expanded (2.0f), corner + 2.0f);
}

/** Uma letra não entra, e não pode apagar o número selecionado. É aqui, e não no keyPressed, que o macOS entrega o que se digita. */
void TempoPanel::Field::insertTextAtCaret (const juce::String& text)
{
    if (text.isEmpty() || text.containsAnyOf ("0123456789.,"))
        return juce::TextEditor::insertTextAtCaret (text);
    if (text.equalsIgnoreCase ("b") && onBeat)
        onBeat();
}

TempoPanel::TempoPanel()
{
    setWantsKeyboardFocus (true);
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);
    setTitle ("Tempo");

    field.setTitle ("BPM");
    field.setTooltip ("40 to 240 BPM");
    field.setFont (font (Type::title));
    field.setInputRestrictions (6, "0123456789.,");
    field.setSelectAllWhenFocused (true);
    field.setJustification (juce::Justification::centredLeft);
    field.onBeat = [this] { if (field.getText() == view.bpm && onTapKey) onTapKey(); };   // no meio da digitação, não
    field.onReturnKey = [this] { if (commit()) close(); };
    field.onEscapeKey = [this] { field.setText (view.bpm, false); close(); };
    field.onFocusLost = [this] { if (isVisible()) commit(); };

    tap.setTriggeredOnMouseDown (true);
    tap.setTitle ("Tap tempo");
    tap.setTooltip ("Tap the tempo (B)");
    tap.onClick = [this] { if (onTap) onTap(); };
    action.onClick = [this]
    {
        if (view.lost) { if (onFollowHost) onFollowHost (false); }
        else if (onUseSaved) onUseSaved();
    };
    follow.onClick = [this] { if (onFollowHost) onFollowHost (follow.getToggleState()); };
    for (auto* o : { &usePreset, &keep })
    {
        o->setRadioGroupId (1);
        o->onClick = [this, o] { if (o->getToggleState() && onGlobal) onGlobal (o == &keep); };   // o que se apaga também avisa
    }
    for (auto* c : std::initializer_list<juce::Component*> { &field, &tap, &action, &follow, &usePreset, &keep })
        addAndMakeVisible (c);
    setVisible (false);
    view.source = {};   // para o primeiro set() montar tudo
    set ({});
}

juce::String TempoPanel::getNote() const
{
    if (view.lost)               return "Your DAW stopped sending the tempo. Keeping " + view.bpm + " BPM.";
    if (view.refused.isNotEmpty()) return refusedTempoText (view.refused);
    if (view.saved.isNotEmpty()) return "Saved in this preset: " + view.saved + " BPM";
    return {};
}

bool TempoPanel::commit()
{
    const auto text = field.getText().trim().replaceCharacter (',', '.');
    if (view.locked || text == view.bpm)
        return true;
    const bool number = text.containsAnyOf ("0123456789") && text.indexOfChar ('.') == text.lastIndexOfChar ('.');
    if (onType && onType (number ? text.getDoubleValue() : std::numeric_limits<double>::quiet_NaN()))
        return true;
    field.setText (view.bpm, false);
    field.selectAll();
    return false;
}

void TempoPanel::set (const TempoView& v)
{
    if (v == view)
        return;
    const auto old = std::exchange (view, v);
    if (! field.hasKeyboardFocus (true) || field.getText() == old.bpm || v.locked)   // no meio da digitação, o que se escreve fica
    {
        field.setText (v.bpm, false);
        if (field.hasKeyboardFocus (true))
            field.selectAll();
    }
    field.setEnabled (! v.locked);
    field.setColour (juce::TextEditor::textColourId, v.locked ? Colours::textMuted : Colours::textPrimary);
    field.applyColourToAllText (v.locked ? Colours::textMuted : Colours::textPrimary);
    tap.setEnabled (! v.locked);
    follow.setVisible (v.plugin);
    follow.setToggleState (v.followHost, juce::dontSendNotification);
    (v.global ? keep : usePreset).setToggleState (true, juce::dontSendNotification);
    usePreset.setEnabled (! v.locked);
    keep.setEnabled (! v.locked);
    action.setVisible (v.lost || (v.saved.isNotEmpty() && v.refused.isEmpty()));
    action.setButtonText (v.lost ? juce::String ("Use Timbrex tempo") : "Use " + v.saved);
    resized();
    repaint();
}

void TempoPanel::open (juce::Rectangle<int> anchor)
{
    setVisible (true);
    toFront (false);
    setAnchor (anchor);
    if (! isShowing())
        return;
    if (view.locked)
        follow.grabKeyboardFocus();
    else
        field.grabKeyboardFocus();
}

void TempoPanel::close()
{
    if (! isVisible())
        return;
    setVisible (false);
    if (onClose) onClose();
}

void TempoPanel::setAnchor (juce::Rectangle<int> anchor)
{
    anchorBox = anchor;
    if (auto* parent = getParentComponent())
        setBounds (parent->getLocalBounds());
    resized();
    repaint();
}

void TempoPanel::resized()
{
    const bool note = getNote().isNotEmpty();
    const int height = padding + fieldHeight + (note ? Space::s + noteHeight : 0) + (view.lost ? 28 + Space::xs : 0)
                     + (view.plugin ? Space::m + Option::height : 0) + Space::m + 1 + Space::m + headingHeight + Space::s + 2 * Option::height + Space::xs + padding;
    box = juce::Rectangle<int> (boxWidth, height).withPosition (anchorBox.getRight() - boxWidth, anchorBox.getBottom() + Space::s)
              .constrainedWithin (getLocalBounds().reduced (Space::s));

    auto r = box.reduced (padding);
    auto row = r.removeFromTop (fieldHeight);
    field.setBounds (row.removeFromLeft (104));
    row.removeFromLeft (Space::s);
    unitArea = row.removeFromLeft (40);
    tap.setBounds (row.removeFromRight (84).withSizeKeepingCentre (84, 32));

    noteArea = {};
    if (note)
    {
        r.removeFromTop (Space::s);
        noteArea = r.removeFromTop (noteHeight);
        if (view.lost)
        {
            r.removeFromTop (Space::xs);
            action.setBounds (r.removeFromTop (28).removeFromLeft (148));
        }
        else if (action.isVisible())
        {
            action.setBounds (noteArea.removeFromRight (84).withSizeKeepingCentre (84, 28));
            noteArea.removeFromRight (Space::s);
        }
    }
    if (view.plugin)
    {
        r.removeFromTop (Space::m);
        follow.setBounds (r.removeFromTop (Option::height));
    }
    r.removeFromTop (Space::m);
    lineArea = r.removeFromTop (1);
    r.removeFromTop (Space::m);
    headingArea = r.removeFromTop (headingHeight);
    r.removeFromTop (Space::s);
    usePreset.setBounds (r.removeFromTop (Option::height));
    r.removeFromTop (Space::xs);
    keep.setBounds (r.removeFromTop (Option::height));
}

void TempoPanel::paint (juce::Graphics& g)
{
    const auto b = box.toFloat();
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (b.translated (0.0f, 3.0f).expanded (2.0f), Radius::card);
    g.setColour (Colours::bgPanel);
    g.fillRoundedRectangle (b, Radius::card);
    g.setColour (Colours::lineStrong);
    g.drawRoundedRectangle (b.reduced (0.5f), Radius::card, 1.0f);

    g.setFont (font (Type::body));
    g.setColour (Colours::textSecondary);
    g.drawText ("BPM", unitArea, juce::Justification::centredLeft, false);
    if (! noteArea.isEmpty())
        g.drawFittedText (getNote(), noteArea, juce::Justification::centredLeft, 2, 1.0f);
    g.setColour (Colours::line);
    g.fillRect (lineArea);
    g.setFont (font (Type::label));
    g.setColour (Colours::textSecondary);
    g.drawText (labelText ("When I change presets"), headingArea, juce::Justification::centredLeft, false);
}

void TempoPanel::mouseDown (const juce::MouseEvent& e)
{
    if (! box.contains (e.getPosition()) && commit())
        close();
}

bool TempoPanel::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey)
        return close(), true;
    if (const auto c = k.getTextCharacter(); (c == 'b' || c == 'B') && ! k.getModifiers().isCommandDown() && ! k.getModifiers().isCtrlDown() && ! k.getModifiers().isAltDown())
    {
        if (onTapKey) onTapKey();
        return true;
    }
    return keepKeysInPanel (*this, k);
}

} // namespace ui
