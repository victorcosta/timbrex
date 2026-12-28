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
    setTooltip ("Open the preset browser");
    set ("Untitled", false);
}

void TopBar::PresetButton::set (const juce::String& name, bool isModified)
{
    if (name == getButtonText() && isModified == modified)
        return;
    modified = isModified;
    setButtonText (name);
    setTitle ("Preset " + name + (modified ? ", modified" : ""));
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

TopBar::IconTextButton::IconTextButton (const juce::String& text, Icons::Id i, Icons::Id small) : juce::TextButton (text), icon (i), compactIcon (small)
{
    setTooltip (text);
}

int TopBar::IconTextButton::idealWidth() const
{
    if (compact)
        return Size::iconButton;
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

    if (compact)
        return cache.draw (g, compactIcon, colour, getLocalBounds().withSizeKeepingCentre (Size::iconGlyph, Size::iconGlyph).toFloat());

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
    tuner.setTooltip ("Tuner (T)");
    tuner.onClick = [this] { if (onTuner) onTuner(); };

    for (size_t i = 0; i < scenes.size(); ++i)
    {
        scenes[i].onClick = [this, i] { if (onScene) onScene ((int) i); };
        scenes[i].onMenu = [this, i] { if (onSceneMenu) onSceneMenu ((int) i); };
    }

    prevPreset.setTooltip ("Previous preset (←)"_u);
    nextPreset.setTooltip ("Next preset (→)"_u);
    prevPreset.onClick = [this] { if (onStepPreset) onStepPreset (-1); };
    nextPreset.onClick = [this] { if (onStepPreset) onStepPreset (+1); };
    preset.onClick = [this] { if (onBrowsePresets) onBrowsePresets(); };
    newPreset.setTitle ("New preset");
    newPreset.setTooltip ("New preset with an empty chain (Cmd/Ctrl+N)");
    newPreset.onClick = [this] { if (onNew) onNew(); };
    save.setTooltip ("Save (Cmd/Ctrl+S)");
    save.onClick = [this] { if (onSave) onSave(); };
    undo.setTooltip ("Undo (Cmd/Ctrl+Z)");
    redo.setTooltip ("Redo (Shift+Cmd/Ctrl+Z)");
    undo.onClick = [this] { if (onUndo) onUndo(); };
    redo.onClick = [this] { if (onRedo) onRedo(); };
    tempo.onOpen = [this] { if (onTempo) onTempo(); };
    tempo.onTap = [this] { if (onTap) onTap(); };
    setUndoState (false, false);
    setUpdate ({});
    settings.onClick = [this] { if (onSettings) onSettings(); };

    for (auto* c : std::initializer_list<juce::Component*> { &preset, &prevPreset, &nextPreset, &newPreset, &save, &scenes[0], &scenes[1], &scenes[2], &scenes[3], &undo, &redo, &tempo, &tuner, &settings })
        addAndMakeVisible (c);
}

void TopBar::resized()
{
    auto r = getLocalBounds().reduced (Space::l, 0);
    const auto centred = [] (juce::Rectangle<int> area, int h) { return area.withSizeKeepingCentre (area.getWidth(), h); };

    // direita: afinador e configurações
    settings.setBounds (centred (r.removeFromRight (Size::iconButton), Size::iconButton));
    r.removeFromRight (Space::l);

    // esquerda
    wordmarkArea = r.removeFromLeft (juce::GlyphArrangement::getStringWidthInt (font (Type::title), "timbre")
                                     + juce::GlyphArrangement::getStringWidthInt (wordmarkX (font (Type::title)), "x") + 2);
    r.removeFromLeft (Space::l + Space::s);

    // o que vem depois da caixa do preset, para o nome ceder largura na janela estreita; antes dele, New e Tuner viram só ícone (ADR-012)
    const auto rest = [this] { return Space::l + newPreset.idealWidth() + Space::s + save.idealWidth() + Space::l + 4 * SceneButton::width + Space::l + 1 + Space::l + Size::iconButton * 2 + Space::xs + Space::l + TempoBox::width + Space::m + tuner.idealWidth(); };
    newPreset.compact = tuner.compact = false;
    newPreset.compact = tuner.compact = r.getWidth() - rest() < 260;
    const int after = rest();
    tuner.setBounds (centred (r.removeFromRight (tuner.idealWidth()), 32));
    r.removeFromRight (Space::m);
    tempo.setBounds (centred (r.removeFromRight (TempoBox::width), 32));   // a altura dos botões: o Tab segue a posição
    presetBox = centred (r.removeFromLeft (juce::jmin (Space::xs * 2 + Size::iconButton * 2 + 276, r.getWidth() - (after - TempoBox::width - Space::m - tuner.idealWidth()))), 36);
    {
        auto box = presetBox.reduced (Space::xs, 2);
        prevPreset.setBounds (box.removeFromLeft (Size::iconButton));
        nextPreset.setBounds (box.removeFromRight (Size::iconButton));
        preset.setBounds (box);
    }
    r.removeFromLeft (Space::l);

    newPreset.setBounds (centred (r.removeFromLeft (newPreset.idealWidth()), 32));
    r.removeFromLeft (Space::s);
    save.setBounds (centred (r.removeFromLeft (save.idealWidth()), 32));
    r.removeFromLeft (Space::l);

    auto seg = centred (r.removeFromLeft (4 * SceneButton::width), 32);
    for (auto& b : scenes)
        b.setBounds (seg.removeFromLeft (SceneButton::width));
    r.removeFromLeft (Space::l);

    separator = centred (r.removeFromLeft (1), 24);
    r.removeFromLeft (Space::l);

    undo.setBounds (centred (r.removeFromLeft (Size::iconButton), Size::iconButton));
    r.removeFromLeft (Space::xs);
    redo.setBounds (centred (r.removeFromLeft (Size::iconButton), Size::iconButton));
}

void TopBar::setUpdate (const juce::String& version)
{
    const auto news = version.isEmpty() ? juce::String() : "Version " + version + " is available";
    settings.setDot (version.isNotEmpty());
    settings.setTitle (version.isEmpty() ? juce::String ("Settings") : "Settings, " + news);
    settings.setTooltip ((version.isEmpty() ? juce::String() : news + ". ") + "Settings: interface scale, updates, first run. Audio: in the app, use Options in the window bar.");
}

void TopBar::setPreset (const juce::String& name, bool modified) { preset.set (name, modified); }

void TopBar::setUndoState (bool canUndo, bool canRedo)
{
    undo.setEnabled (canUndo);
    redo.setEnabled (canRedo);
}

void TopBar::setScenes (int current, const std::array<bool, 4>& followsA)
{
    for (int i = 0; i < 4; ++i)
        if (auto& b = scenes[(size_t) i]; b.getToggleState() != (i == current) || b.followsA() != followsA[(size_t) i])
            b.set (i == current, followsA[(size_t) i]);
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
    g.setColour (line);
    g.fillRect (separator);
}

} // namespace ui
