#include "TopBar.h"

using namespace Theme;

namespace ui
{

namespace
{
    constexpr int iconSize = 14, iconGap = 6, dotSize = 7, dotGap = 8;

    /** O "x" da marca: 50% maior que o resto do wordmark (pedido do usuário, DESIGN.md §9). */
    juce::Font wordmarkX (const juce::Font& f) { return f.withHeight (f.getHeight() * 1.5f); }
}

TopBar::PresetButton::PresetButton() : juce::Button ("Preset")
{
    setWantsKeyboardFocus (true);
    setTooltip ("Abrir o navegador de presets");
    set ("Sem título"_u, false);
}

void TopBar::PresetButton::set (const juce::String& name, bool isModified)
{
    if (name == getButtonText() && isModified == modified)
        return;
    modified = isModified;
    setButtonText (name);
    setTitle ("Preset " + name + (modified ? ", modificado" : ""));
    repaint();
}

void TopBar::PresetButton::focusGained (FocusChangeType cause) { focusVisible = cause != focusChangedByMouseClick; repaint(); }
void TopBar::PresetButton::focusLost (FocusChangeType)         { focusVisible = false; repaint(); }

void TopBar::PresetButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    using namespace Theme::Colours;

    const auto r = getLocalBounds().toFloat();
    if (over || down)
    {
        g.setColour (down ? bgSunken : bgHover);
        g.fillRoundedRectangle (r, Radius::control);
    }

    const auto f = font (Type::title);
    const int extra = modified ? dotSize + dotGap : 0;
    const int textW = juce::jmin (juce::GlyphArrangement::getStringWidthInt (f, getButtonText()), getWidth() - 2 * Space::s - extra);
    auto row = juce::Rectangle<int> (textW + extra, getHeight()).withCentre (getLocalBounds().getCentre());

    g.setFont (f);
    g.setColour (textPrimary);
    g.drawFittedText (getButtonText(), row.removeFromLeft (textW), juce::Justification::centredLeft, 1);
    if (modified)
    {
        const auto dot = juce::Rectangle<float> ((float) dotSize, (float) dotSize).withCentre ({ (float) row.getRight() - dotSize * 0.5f, r.getCentreY() });
        g.setColour (accent.withAlpha (0.28f));
        g.fillEllipse (dot.expanded (3.0f));   // brilho: box-shadow 0 0 8px do mockup
        g.setColour (accent);
        g.fillEllipse (dot);
    }

    if (focusVisible)
        drawFocusRing (g, r, Radius::control);
}

TopBar::IconTextButton::IconTextButton (const juce::String& text, Icons::Id i) : juce::TextButton (text), icon (i)
{
    setTooltip (text);
}

int TopBar::IconTextButton::idealWidth() const
{
    return Space::m * 2 + iconSize + iconGap + juce::GlyphArrangement::getStringWidthInt (font (Type::value), getButtonText());
}

void TopBar::IconTextButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    using namespace Theme::Colours;

    auto& lf = getLookAndFeel();
    lf.drawButtonBackground (g, *this, findColour (buttonColourId), over, down);

    const bool primary = findColour (buttonColourId) == accent;
    const auto colour = ! isEnabled()    ? textMuted
                      : primary          ? textOnAccent
                      : getToggleState() ? accent
                                         : textPrimary;

    const auto f = font (Type::value);
    const int textW = juce::GlyphArrangement::getStringWidthInt (f, getButtonText());
    auto r = juce::Rectangle<int> (iconSize + iconGap + textW, getHeight()).withCentre (getLocalBounds().getCentre());
    cache.draw (g, icon, colour, r.removeFromLeft (iconSize).withSizeKeepingCentre (iconSize, iconSize).toFloat());
    r.removeFromLeft (iconGap);
    g.setFont (f);
    g.setColour (colour);
    g.drawText (getButtonText(), r, juce::Justification::centredLeft, false);
}

TopBar::TopBar()
{
    save.setColour (juce::TextButton::buttonColourId, Colours::accent);   // botão primário
    tuner.setTooltip ("Afinador (T)");
    tuner.onClick = [this] { if (onTuner) onTuner(); };

    for (auto* b : { &abA, &abB })
    {
        b->setColour (juce::TextButton::buttonOnColourId, Colours::bgHover);
        b->setColour (juce::TextButton::textColourOnId, Colours::accent);
        b->setColour (juce::TextButton::textColourOffId, Colours::textSecondary);   // no hover o fundo clareia: muted ficaria abaixo de 4,5:1
        b->setRadioGroupId (1);
        b->setClickingTogglesState (true);
        b->setTooltip ("Comparar A/B: duas versões do preset atual");
        b->onClick = [this, b] { if (onSlot) onSlot (b == &abB ? 1 : 0); };
    }
    abA.setToggleState (true, juce::dontSendNotification);
    abA.setConnectedEdges (juce::Button::ConnectedOnRight);
    abB.setConnectedEdges (juce::Button::ConnectedOnLeft);

    prevPreset.setTooltip ("Preset anterior (←)"_u);
    nextPreset.setTooltip ("Próximo preset (→)"_u);
    prevPreset.onClick = [this] { if (onStepPreset) onStepPreset (-1); };
    nextPreset.onClick = [this] { if (onStepPreset) onStepPreset (+1); };
    preset.onClick = [this] { if (onBrowsePresets) onBrowsePresets(); };
    save.setTooltip ("Salvar (Cmd/Ctrl+S)");
    save.onClick = [this] { if (onSave) onSave(); };
    undo.setTooltip ("Desfazer (Cmd/Ctrl+Z)");
    redo.setTooltip ("Refazer (Shift+Cmd/Ctrl+Z)");
    undo.onClick = [this] { if (onUndo) onUndo(); };
    redo.onClick = [this] { if (onRedo) onRedo(); };
    setUndoState (false, false);
    settings.setTooltip ("Configurações: escala da interface, primeira abertura. Áudio: no app, use Options na janela."_u);
    settings.onClick = [this] { if (onSettings) onSettings(); };

    for (auto* c : std::initializer_list<juce::Component*> { &preset, &prevPreset, &nextPreset, &save, &abA, &abB, &undo, &redo, &tuner, &settings })
        addAndMakeVisible (c);
}

void TopBar::resized()
{
    auto r = getLocalBounds().reduced (Space::l, 0);
    const auto centred = [] (juce::Rectangle<int> area, int h) { return area.withSizeKeepingCentre (area.getWidth(), h); };

    // direita: afinador e configurações
    settings.setBounds (centred (r.removeFromRight (Size::iconButton), Size::iconButton));
    r.removeFromRight (Space::l);
    tuner.setBounds (centred (r.removeFromRight (tuner.idealWidth()), 32));

    // esquerda
    wordmarkArea = r.removeFromLeft (juce::GlyphArrangement::getStringWidthInt (font (Type::title), "timbre")
                                     + juce::GlyphArrangement::getStringWidthInt (wordmarkX (font (Type::title)), "x") + 2);
    r.removeFromLeft (Space::l + Space::s);

    presetBox = centred (r.removeFromLeft (Space::xs * 2 + Size::iconButton * 2 + 276), 36);
    {
        auto box = presetBox.reduced (Space::xs, 2);
        prevPreset.setBounds (box.removeFromLeft (Size::iconButton));
        nextPreset.setBounds (box.removeFromRight (Size::iconButton));
        preset.setBounds (box);
    }
    r.removeFromLeft (Space::l);

    save.setBounds (centred (r.removeFromLeft (save.idealWidth()), 32));
    r.removeFromLeft (Space::l);

    auto seg = centred (r.removeFromLeft (68), 32);
    abA.setBounds (seg.removeFromLeft (34));
    abB.setBounds (seg);
    r.removeFromLeft (Space::l);

    separator = centred (r.removeFromLeft (1), 24);
    r.removeFromLeft (Space::l);

    undo.setBounds (centred (r.removeFromLeft (Size::iconButton), Size::iconButton));
    r.removeFromLeft (Space::xs);
    redo.setBounds (centred (r.removeFromLeft (Size::iconButton), Size::iconButton));
}

void TopBar::setPreset (const juce::String& name, bool modified) { preset.set (name, modified); }

void TopBar::setUndoState (bool canUndo, bool canRedo)
{
    undo.setEnabled (canUndo);
    redo.setEnabled (canRedo);
}

void TopBar::setSlot (int slot) { (slot == 1 ? abB : abA).setToggleState (true, juce::dontSendNotification); }

void TopBar::paint (juce::Graphics& g)
{
    using namespace Theme::Colours;

    g.fillAll (bgRaised);
    g.setColour (line);
    g.fillRect (getLocalBounds().removeFromBottom (1));

    // "timbrex" com o "x" em accent e maior (DESIGN.md §9), na mesma linha de base do "timbre"
    {
        const auto f = font (Type::title);
        const auto fx = wordmarkX (f);
        const float baseline = (float) wordmarkArea.getCentreY() + (f.getAscent() - f.getDescent()) * 0.5f;
        const float x0 = (float) wordmarkArea.getX();
        g.setFont (f);
        g.setColour (textPrimary);
        g.drawSingleLineText ("timbre", juce::roundToInt (x0), juce::roundToInt (baseline));
        g.setFont (fx);
        g.setColour (accent);
        g.drawSingleLineText ("x", juce::roundToInt (x0 + juce::GlyphArrangement::getStringWidth (f, "timbre")), juce::roundToInt (baseline));
    }

    // seletor de preset
    g.setColour (bgPanel);
    g.fillRoundedRectangle (presetBox.toFloat(), Radius::control);
    g.setColour (line);
    g.drawRoundedRectangle (presetBox.toFloat().reduced (0.5f), Radius::control, 1.0f);
    g.setColour (line);
    g.fillRect (separator);
}

} // namespace ui
