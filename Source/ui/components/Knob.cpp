#include "Knob.h"

using namespace Theme;

namespace ui
{

Knob::Knob (const juce::String& name, Size s) : juce::Slider (name), size (s)
{
    setSliderStyle (RotaryHorizontalVerticalDrag);
    setTextBoxStyle (NoTextBox, false, 0, 0);
    setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    setWantsKeyboardFocus (true);
    setTitle (name);

    editor.setJustification (juce::Justification::centred);
    editor.setFont (font (Type::value));
    editor.setSelectAllWhenFocused (true);
    editor.setTitle (name + ", type a value");
    editor.onReturnKey = [this]
    {
        {
            const ScopedDragNotification gesture (*this);   // sem o gesto o ajuste não entraria na cena nem no desfazer
            setValue (getValueFromText (editor.getText()), juce::sendNotificationSync);
        }
        hideValueEditor();
    };
    editor.onEscapeKey = editor.onFocusLost = [this] { hideValueEditor(); };
    addChildComponent (editor);
}

bool Knob::keyPressed (const juce::KeyPress& key)
{
    const bool arrow = key.isKeyCode (juce::KeyPress::upKey) || key.isKeyCode (juce::KeyPress::downKey)
                       || key.isKeyCode (juce::KeyPress::leftKey) || key.isKeyCode (juce::KeyPress::rightKey);
    if (! arrow || isMouseButtonDown())   // arrastando, o gesto já está aberto
        return juce::Slider::keyPressed (key);
    const ScopedDragNotification gesture (*this);   // o juce::Slider muda o valor pelas setas sem gesto
    return juce::Slider::keyPressed (key);
}

void Knob::setCategory (Category c) { category = c; repaint(); }

void Knob::setUsableRange (double lo, double hi) { hasUsableRange = true; usableLo = lo; usableHi = hi; repaint(); }
void Knob::clearUsableRange()                    { hasUsableRange = false; repaint(); }

juce::Point<int> Knob::getPreferredSize() const
{
    return { 96, preferredHeight (size) };   // S só encolhe o disco: o rótulo ("FEEDBACK", "OUTPUT VOLUME") precisa da mesma largura
}

bool Knob::isShowingValue() const
{
    return isMouseOverOrDragging (true) || focusVisible;
}

void Knob::resized()
{
    juce::Slider::resized();
    editor.setBounds (getLocalBounds().removeFromBottom (labelHeight + 4).reduced (Space::s, 0));
}

void Knob::paint (juce::Graphics& g)
{
    using namespace Theme::Colours;

    const bool enabled = isEnabled();
    const float k = dialDiameter() / 72.0f;                       // o desenho é 72x72 (mockup)
    const auto dial = juce::Rectangle<float> (dialDiameter(), dialDiameter())
                          .withCentre ({ (float) getWidth() * 0.5f, (float) dialTop + dialDiameter() * 0.5f });
    const auto c = dial.getCentre();

    const float a0 = getRotaryParameters().startAngleRadians, a1 = getRotaryParameters().endAngleRadians;
    const auto angleFor = [&] (double v) { return a0 + (a1 - a0) * (float) valueToProportionOfLength (v); };
    const float angle = angleFor (getValue());
    const float arcR = 30.0f * k, stroke = 5.0f * k;
    const auto catColour = enabled ? categoryColour (category) : textMuted;

    const auto arc = [&] (float from, float to)
    {
        juce::Path p;
        p.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, from, to, true);
        return p;
    };
    const juce::PathStrokeType round (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    g.setColour (bgSunken);
    g.strokePath (arc (a0, a1), round);

    // faixa sem efeito: trilho tracejado, e o arco que a cobre fica apagado
    float live0 = a0, live1 = a1;
    if (hasUsableRange)
    {
        live0 = angleFor (juce::jlimit (getMinimum(), getMaximum(), usableLo));
        live1 = angleFor (juce::jlimit (getMinimum(), getMaximum(), usableHi));
        const float dashes[] = { 3.0f * k, 3.0f * k };
        for (auto [from, to] : { std::pair { a0, live0 }, std::pair { live1, a1 } })
            if (to - from > 0.02f)
            {
                juce::Path dashed;
                juce::PathStrokeType (stroke * 0.5f).createDashedStroke (dashed, arc (from, to), dashes, 2);
                g.setColour (lineStrong);
                g.fillPath (dashed);
            }
    }

    const auto valueArc = [&] (float from, float to, float alpha)
    {
        if (to - from > 0.02f)
        {
            g.setColour (catColour.withAlpha ((enabled ? 1.0f : 0.35f) * alpha));
            g.strokePath (arc (from, to), round);
        }
    };
    valueArc (a0, juce::jmin (angle, live0), 0.3f);                              // abaixo da faixa
    valueArc (live0, juce::jmax (live0, juce::jmin (angle, live1)), 1.0f);       // dentro
    valueArc (live1, angle, 0.3f);                                               // acima

    // tique do valor padrão no trilho
    if (isDoubleClickReturnEnabled())
    {
        const float da = angleFor (getDoubleClickReturnValue()) - juce::MathConstants<float>::halfPi;
        g.setColour (textMuted);
        g.fillEllipse (juce::Rectangle<float> (3.2f * k, 3.2f * k).withCentre ({ c.x + arcR * std::cos (da), c.y + arcR * std::sin (da) }));
    }

    // corpo
    const float bodyR = 22.0f * k;
    const bool hot = enabled && isMouseOverOrDragging (true);
    juce::ColourGradient body (lineStrong.brighter (hot ? 0.1f : 0.0f), c.x - bodyR * 0.2f, c.y - bodyR * 0.3f,
                               bgRaised, c.x + bodyR, c.y + bodyR, true);
    g.setGradientFill (body);
    g.fillEllipse (juce::Rectangle<float> (bodyR * 2, bodyR * 2).withCentre (c));
    g.setColour (lineStrong.withAlpha (enabled ? 1.0f : 0.5f));
    g.drawEllipse (juce::Rectangle<float> (bodyR * 2, bodyR * 2).withCentre (c).reduced (0.5f), 1.0f);

    // ponteiro
    const float pa = angle - juce::MathConstants<float>::halfPi;
    g.setColour (textPrimary.withAlpha (enabled ? 1.0f : 0.4f));
    g.drawLine (c.x + 8.0f * k * std::cos (pa), c.y + 8.0f * k * std::sin (pa),
                c.x + 18.0f * k * std::cos (pa), c.y + 18.0f * k * std::sin (pa), 2.5f * k);

    if (focusVisible)
        g.setColour (focus), g.drawEllipse (dial.expanded (1.0f), 2.0f);

    // rótulo / valor
    if (! editor.isVisible())
    {
        const auto row = getLocalBounds().removeFromBottom (labelHeight);
        if (isShowingValue())
        {
            g.setFont (font (Type::value));
            g.setColour (enabled ? textPrimary : textMuted);
            g.drawFittedText (getValueText(), row, juce::Justification::centred, 1);
        }
        else
        {
            g.setFont (font (Type::label));
            g.setColour (enabled ? textSecondary : textMuted);
            g.drawFittedText (labelText (getName()), row, juce::Justification::centred, 1);
        }
    }
}

void Knob::mouseEnter (const juce::MouseEvent& e) { juce::Slider::mouseEnter (e); repaint(); }
void Knob::mouseExit (const juce::MouseEvent& e)  { juce::Slider::mouseExit (e);  repaint(); }

void Knob::focusGained (FocusChangeType cause)
{
    focusVisible = cause != focusChangedByMouseClick;
    // dentro de uma área com rolagem (painel do EQ na janela mínima): Tab traz o knob para a vista
    if (auto* view = findParentComponentOfClass<juce::Viewport>(); view != nullptr && view->getViewedComponent() == getParentComponent())
    {
        const auto pos = view->getViewPosition();
        const int top = getY() - Theme::Space::s, bottom = getBottom() + Theme::Space::s;
        if (top < pos.y)                               view->setViewPosition (pos.x, top);
        else if (bottom > pos.y + view->getViewHeight()) view->setViewPosition (pos.x, bottom - view->getViewHeight());
    }
    repaint();
}

void Knob::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    // num painel que rola, a roda rola o painel; com Cmd/Ctrl ela mexe no knob (senão o trackpad alteraria valores sem querer)
    if (auto* view = findParentComponentOfClass<juce::Viewport>(); view != nullptr && view->canScrollVertically() && ! e.mods.isCommandDown())
        return view->mouseWheelMove (e.getEventRelativeTo (view), wheel);
    juce::Slider::mouseWheelMove (e, wheel);
}

void Knob::focusLost (FocusChangeType)
{
    focusVisible = false;
    repaint();
}

// Shift = ajuste fino: acumulamos o movimento do mouse numa posição virtual (10x menor com Shift),
// sem salto quando a tecla muda no meio do arraste.
void Knob::mouseDown (const juce::MouseEvent& e)
{
    if (isEnabled() && e.mods.isPopupMenu())
        return showValueEditor();

    rawLast = virtualPos = e.position;
    juce::Slider::mouseDown (e);
    repaint();
}

void Knob::mouseDrag (const juce::MouseEvent& e)
{
    virtualPos += (e.position - rawLast) * (e.mods.isShiftDown() ? fineAdjust : 1.0f);
    rawLast = e.position;
    juce::Slider::mouseDrag (e.withNewPosition (virtualPos));
}

void Knob::showValueEditor()
{
    // sem sufixo: "-12,0", não "-12,0 dB"
    auto text = getValueText();
    if (getTextValueSuffix().isNotEmpty() && text.endsWith (getTextValueSuffix()))
        text = text.dropLastCharacters (getTextValueSuffix().length());
    editor.setText (text.trim(), false);
    editor.setVisible (true);
    editor.toFront (true);
    editor.grabKeyboardFocus();
    editor.selectAll();
    repaint();
}

void Knob::hideValueEditor()
{
    if (! editor.isVisible())
        return;

    editor.setVisible (false);
    grabKeyboardFocus();
    repaint();
}

} // namespace ui
