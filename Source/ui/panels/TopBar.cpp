#include "TopBar.h"

using namespace Theme;

namespace ui
{

namespace
{
    constexpr int iconSize = 14, iconGap = 6;

    /** O "x" da marca: 50% maior que o resto do wordmark (pedido do usuário, DESIGN.md §9). */
    juce::Font wordmarkX (const juce::Font& f) { return f.withHeight (f.getHeight() * 1.5f); }
    const juce::String comingSoon = "Chega com os presets (em breve)";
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
        b->setColour (juce::TextButton::textColourOffId, Colours::textMuted);
        b->setRadioGroupId (1);
        b->setClickingTogglesState (true);
        b->setTooltip ("Comparar A/B. " + comingSoon);
    }
    abA.setToggleState (true, juce::dontSendNotification);
    abA.setConnectedEdges (juce::Button::ConnectedOnRight);
    abB.setConnectedEdges (juce::Button::ConnectedOnLeft);

    // Ainda sem presets, desfazer nem janela de configurações: desabilitados, com a dica de quando chegam.
    for (auto* c : std::initializer_list<juce::Component*> { &prevPreset, &nextPreset, &save, &abA, &abB, &undo, &redo, &settings })
        c->setEnabled (false);
    for (auto* b : { &prevPreset, &nextPreset, &undo, &redo })
        b->setTooltip (b->getTitle() + ". " + comingSoon);
    save.setTooltip ("Salvar (Cmd/Ctrl+S). " + comingSoon);
    settings.setTooltip ("Configurações de áudio. No app, use o botão Options da janela."_u);

    for (auto* c : std::initializer_list<juce::Component*> { &prevPreset, &nextPreset, &save, &abA, &abB, &undo, &redo, &tuner, &settings })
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
        presetNameArea = box;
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
    g.setFont (font (Type::title));
    g.setColour (textPrimary);
    g.drawFittedText (presetName, presetNameArea.reduced (Space::s, 0), juce::Justification::centred, 1);

    g.setColour (line);
    g.fillRect (separator);
}

} // namespace ui
