#include "BlockCard.h"
#include "Text.h"

using namespace Theme;

namespace ui
{

void SignalBadge::setFlow (const SignalFlow& f)
{
    flow = f;
    const auto note = signalNote (f);
    setTooltip (signalFormat (f) + (note.isNotEmpty() ? "\n" + note : juce::String()));
    repaint();
}

void SignalBadge::paint (juce::Graphics& g)
{
    juce::Path lines, arrow;
    const auto line = [&lines] (float x1, float x2, float y) { lines.startNewSubPath (x1, y); lines.lineTo (x2, y); };

    if (! flow.stereoIn)
        line (1.0f, 9.0f, 5.0f);
    else
        for (const float y : { 2.0f, 8.0f })
        {
            line (1.0f, flow.mixesInput ? 4.0f : 9.0f, y);
            if (flow.mixesInput)   // as duas linhas se juntam: o efeito parte da soma
                lines.lineTo (9.0f, 5.0f);
        }
    if (! flow.stereoOut)
        line (19.0f, 27.0f, 5.0f);
    else
        for (const float y : { 2.0f, 8.0f })
            line (19.0f, 27.0f, y);
    arrow.startNewSubPath (12.5f, 2.0f);
    arrow.lineTo (15.5f, 5.0f);
    arrow.lineTo (12.5f, 8.0f);

    const auto place = juce::AffineTransform::translation (getGlyphBounds().getPosition().toFloat());
    const juce::PathStrokeType stroke (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour (Colours::textSecondary);
    g.strokePath (lines, stroke, place);
    g.setColour (Colours::textPrimary);
    g.strokePath (arrow, stroke, place);
}

// ---------------------------------------------------------------------------
BlockCard::BlockCard (const juce::String& name, Category c)
    : juce::Component (name), blockName (name), category (c), footswitch (name)
{
    setWantsKeyboardFocus (true);
    setTitle (name);
    footswitch.setCategory (c);
    footswitch.setWantsKeyboardFocus (false);   // uma parada de Tab por cartão: Enter seleciona, Espaço liga/desliga
    footswitch.setMouseClickGrabsKeyboardFocus (false);   // senão o foco iria para o cartão, e Espaço agiria nele e não no selecionado
    footswitch.setToggleState (true, juce::dontSendNotification);
    footswitch.onClick = [this] { updateAlpha(); refreshAccessibility(); repaint(); };
    addAndMakeVisible (signal);
    addAndMakeVisible (footswitch);
    addMouseListener (this, true);   // hover também quando o mouse está sobre o footswitch
    setSize (getPreferredSize().x, getPreferredSize().y);
    refreshAccessibility();
}

juce::Rectangle<float> BlockCard::cardBounds() const
{
    return getLocalBounds().toFloat().reduced ((float) padding).translated (0.0f, -hover.get());   // eleva 1 px no hover
}

void BlockCard::setKeyValue (const juce::String& v) { keyValue = v; refreshAccessibility(); repaint(); }
void BlockCard::setSignalFlow (const SignalFlow& f) { signal.setFlow (f); refreshAccessibility(); }
void BlockCard::setSelected (bool s)       { selected = s; refreshAccessibility(); repaint(); }
void BlockCard::setDropBefore (bool b)     { dropBefore = b; repaint(); }
void BlockCard::setFileDropHint (bool b)   { fileHint = b; repaint(); }
void BlockCard::setCompact (bool c)        { if (c != compact) { compact = c; resized(); repaint(); } }

void BlockCard::setDragging (bool d)
{
    dragging = d;
    setTransform (d ? juce::AffineTransform::rotation (juce::degreesToRadians (3.0f), (float) getBounds().getCentreX(), (float) getBounds().getCentreY())
                          .scaled (1.03f, 1.03f, (float) getBounds().getCentreX(), (float) getBounds().getCentreY())
                    : juce::AffineTransform());
    updateAlpha();
    repaint();
}

void BlockCard::updateAlpha() { setAlpha (dragging ? 0.85f : isBlockOn() ? 1.0f : 0.5f); }

void BlockCard::refreshAccessibility()
{
    const auto note = signalNote (signal.getFlow());
    setDescription ((keyValue.isNotEmpty() ? keyValue + ", " : juce::String()) + (isBlockOn() ? "on" : "off")
                    + (selected ? ", selected" : "") + ", " + signalFormat (signal.getFlow(), ", ") + (note.isNotEmpty() ? ". " + note : juce::String()));
}

juce::Rectangle<int> BlockCard::getTextBounds() const
{
    const auto r = getLocalBounds().reduced (padding);
    return compact ? r.withTrimmedLeft (10).withTrimmedRight (Size::footswitch + 8 + Space::xs).withTrimmedTop (Size::cardStripe + 8).withHeight (20 + Space::xs + 18)
                   : r.reduced (Space::m, 0).withTrimmedTop (14 + 6 + Size::cardIcon + Space::s).withHeight (20 + Space::xs + 34);
}

void BlockCard::resized()
{
    const auto r = getLocalBounds().reduced (padding);
    const int d = Size::footswitch + 8;   // área maior que o botão: cabe o anel de foco
    if (compact)   // à direita: o indicador em cima, logo abaixo da faixa, e o footswitch
    {
        footswitch.setBounds (juce::Rectangle<int> (d, d).withCentre ({ r.getRight() - Space::xs - d / 2, r.getCentreY() + Size::cardStripe / 2 + Space::xs }));
        signal.setBounds (footswitch.getX(), r.getY() + Size::cardStripe + 1, d, 14);
    }
    else
    {
        footswitch.setBounds (juce::Rectangle<int> (d, d).withCentre ({ r.getCentreX(), r.getBottom() - Space::m - d / 2 }));
        signal.setBounds (footswitch.getX(), getTextBounds().getBottom(), d, footswitch.getY() - getTextBounds().getBottom());
    }
}

void BlockCard::mouseEnter (const juce::MouseEvent&) { hover.animateTo (1.0f, Motion::standardMs); }
void BlockCard::mouseExit (const juce::MouseEvent&)
{
    if (! isMouseOver (true))
        hover.animateTo (0.0f, Motion::standardMs);
}

void BlockCard::mouseUp (const juce::MouseEvent& e)
{
    if (e.originalComponent == &footswitch)   // a chave só liga e desliga (o cartão ouve os filhos por causa do hover)
        return;
    if (! e.mouseWasDraggedSinceMouseDown() && getLocalBounds().contains (e.getEventRelativeTo (this).getPosition()) && onSelect)
        onSelect();
}

bool BlockCard::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress (juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0))
    {
        if (onMenu) onMenu();
        return true;
    }
    if (k == juce::KeyPress::returnKey)  { if (onSelect) onSelect(); return true; }
    if (k == juce::KeyPress::spaceKey)   { footswitch.triggerClick(); return true; }
    return false;
}

void BlockCard::focusGained (FocusChangeType cause) { focusVisible = cause != focusChangedByMouseClick; repaint(); }
void BlockCard::focusLost (FocusChangeType)         { focusVisible = false; repaint(); }

void BlockCard::paint (juce::Graphics& g)
{
    using namespace Theme::Colours;

    const auto card = cardBounds();
    const auto cat = categoryColour (category);
    const float lift = hover.get();

    if (dropBefore)
    {
        g.setColour (accent);
        g.fillRoundedRectangle (juce::Rectangle<float> (3.0f, card.getHeight() - 16.0f).withCentre ({ 5.0f, card.getCentreY() }), 1.5f);
    }

    drawShadow (g, card, Radius::card, dragging ? 0.6f : 0.4f);

    // corpo: gradiente vertical sutil (bgRaised +3% no topo)
    g.setGradientFill (juce::ColourGradient (bgRaised.brighter (0.12f), 0.0f, card.getY(), bgRaised, 0.0f, card.getBottom(), false));
    g.fillRoundedRectangle (card, Radius::card);

    if (fileHint)   // vale mais que a seleção: é o que o usuário precisa ver enquanto arrasta o arquivo
    {
        juce::Path p;
        p.addRoundedRectangle (card.reduced (0.75f), Radius::card);
        juce::Path dashed;
        const float dashes[] = { 5.0f, 4.0f };
        juce::PathStrokeType (1.5f).createDashedStroke (dashed, p, dashes, 2);
        g.setColour (accent);
        g.fillPath (dashed);
    }
    else if (selected)
    {
        g.setColour (cat.withAlpha (0.16f));                                  // halo
        g.drawRoundedRectangle (card.expanded (2.0f), Radius::card + 2.0f, 4.0f);
        g.setColour (cat);
        g.drawRoundedRectangle (card.reduced (0.75f), Radius::card, 1.5f);
    }
    else
    {
        g.setColour (line.interpolatedWith (lineStrong, lift));
        g.drawRoundedRectangle (card.reduced (0.5f), Radius::card, 1.0f);
    }

    // faixa de 4 px no topo
    {
        juce::Path stripe;
        const auto s = juce::Rectangle<float> (card.getX() + 10.0f, card.getY(), card.getWidth() - 20.0f, (float) Size::cardStripe);
        stripe.addRoundedRectangle (s.getX(), s.getY(), s.getWidth(), s.getHeight(), 4.0f, 4.0f, false, false, true, true);
        g.setColour (cat);
        g.fillPath (stripe);
    }

    if (compact)
    {
        // ícone (16 px) e nome na 1ª linha, valor-chave na 2ª; o footswitch ocupa a direita (resized)
        auto text = getTextBounds().translated (0, -juce::roundToInt (lift));
        auto top = text.removeFromTop (20);
        icon.draw (g, Icons::forCategory (category), cat, top.removeFromLeft (16).toFloat().withSizeKeepingCentre (16.0f, 16.0f));
        top.removeFromLeft (6);
        g.setFont (font (Type::bodyStrong));
        g.setColour (textPrimary);
        g.drawText (blockName, top, juce::Justification::centredLeft, true);
        text.removeFromTop (Space::xs);
        g.setFont (font (Type::value));
        g.setColour (textSecondary);
        g.drawText (keyValue, text.removeFromTop (18), juce::Justification::centredLeft, true);
        if (focusVisible)
            drawFocusRing (g, card.expanded (3.0f), Radius::card + 3.0f);
        return;
    }

    // ícone (24 px), nome, valor-chave
    const float cx = card.getCentreX();
    icon.draw (g, Icons::forCategory (category), cat, juce::Rectangle<float> ((float) Size::cardIcon, (float) Size::cardIcon)
                                                            .withCentre ({ cx, card.getY() + 14.0f + 6.0f + Size::cardIcon * 0.5f }));

    auto text = getTextBounds().translated (0, -juce::roundToInt (lift));
    g.setFont (font (Type::bodyStrong));
    g.setColour (textPrimary);
    g.drawFittedText (blockName, text.removeFromTop (20), juce::Justification::centred, 1);

    text.removeFromTop (Space::xs);
    g.setFont (font (Type::value));
    g.setColour (textSecondary);
    g.drawFittedText (keyValue, text.removeFromTop (34), juce::Justification::centredTop, 2);

    if (focusVisible)
        drawFocusRing (g, card.expanded (3.0f), Radius::card + 3.0f);
}

// ---------------------------------------------------------------------------
std::unique_ptr<juce::AccessibilityHandler> BlockCard::createAccessibilityHandler()
{
    struct Handler final : public juce::AccessibilityHandler
    {
        explicit Handler (BlockCard& c)
            : juce::AccessibilityHandler (c, juce::AccessibilityRole::button,
                                          juce::AccessibilityActions().addAction (juce::AccessibilityActionType::press,
                                                                                  [&c] { if (c.onSelect) c.onSelect(); })
                                                                      .addAction (juce::AccessibilityActionType::showMenu,
                                                                                  [&c] { if (c.onMenu) c.onMenu(); })),
              card (c) {}

        juce::AccessibleState getCurrentState() const override
        {
            auto s = juce::AccessibilityHandler::getCurrentState().withSelectable();
            return card.isSelected() ? s.withSelected() : s;
        }

        BlockCard& card;
    };

    return std::make_unique<Handler> (*this);
}

} // namespace ui
