#include "Tuner.h"

using namespace Theme;

namespace ui
{

namespace
{
    constexpr int boxWidth = 520, scaleHeight = 40;
}

TunerOverlay::TunerOverlay (Tuner& t, juce::AudioProcessorValueTreeState& state, const juce::String& muteParamId)
    : tuner (t), muteAttachment (state, muteParamId, mute)
{
    setTitle ("Afinador");
    setWantsKeyboardFocus (true);
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);   // Tab não sai para o editor por baixo
    close.setTooltip ("Fechar o afinador (Esc ou T)");
    close.onClick = [this] { if (onClose) onClose(); };
    mute.onClick = [this] { repaint(); };
    addAndMakeVisible (mute);
    addAndMakeVisible (close);
}

void TunerOverlay::update()
{
    const auto r = tuner.getReading();
    if (r.valid == reading.valid && r.midiNote == reading.midiNote && juce::roundToInt (r.cents) == juce::roundToInt (reading.cents))
        return;

    reading = r;
    setDescription (r.valid ? juce::String (r.noteName) + juce::String (r.octave) + ", " + juce::String (juce::roundToInt (r.cents)) + " cents"
                            : "Toque uma corda");
    repaint();
}

void TunerOverlay::resized()
{
    box = juce::Rectangle<int> (boxWidth, 330).withCentre (getLocalBounds().getCentre());
    auto row = box.withTrimmedTop (box.getHeight() - 56).removeFromTop (32);
    close.setBounds (row.removeFromRight (88));
    mute.setBounds (row.removeFromLeft (300));
}

void TunerOverlay::paint (juce::Graphics& g)
{
    using namespace Theme::Colours;

    g.fillAll (bgSunken.withAlpha (0.9f));

    auto r = box;
    const bool inTune = reading.valid && std::abs (reading.cents) <= inTuneCents;
    const auto needleColour = inTune ? success : accent;

    g.setFont (font (Type::label));
    g.setColour (textSecondary);
    g.drawText (labelText (mute.getToggleState() ? "Afinador · saída silenciada"_u : "Afinador"), r.removeFromTop (16),
                juce::Justification::centred, false);

    g.setFont (font (Type::tunerNote));
    g.setColour (! reading.valid ? textMuted : inTune ? success : textPrimary);
    g.drawText (reading.valid ? juce::String (reading.noteName) : juce::String ("–"_u), r.removeFromTop (130), juce::Justification::centred, false);

    r.removeFromTop (Space::s);
    g.setFont (font (Type::body));
    g.setColour (textSecondary);
    const int cents = juce::roundToInt (reading.cents);
    const auto centsText = cents > 0 ? "+" + juce::String (cents) : cents < 0 ? "−"_u + juce::String (-cents) : juce::String ("0");
    g.drawText (reading.valid ? centsText + " cents" : "Toque uma corda", r.removeFromTop (20), juce::Justification::centred, false);

    // escala: tiques a cada 26 px, centro e ponteiro (±50 cents = meia escala)
    r.removeFromTop (28);
    const auto scale = r.removeFromTop (scaleHeight).toFloat();
    g.setColour (lineStrong);
    for (float x = scale.getX(); x <= scale.getRight(); x += 26.0f)
        g.fillRect (juce::Rectangle<float> (x, scale.getY() + 14.0f, 1.0f, scale.getHeight() - 28.0f));
    g.setColour (textSecondary);
    g.fillRect (juce::Rectangle<float> (2.0f, scale.getHeight() - 8.0f).withCentre (scale.getCentre()));
    if (reading.valid)
    {
        const float x = scale.getX() + scale.getWidth() * (0.5f + juce::jlimit (-50.0f, 50.0f, reading.cents) / 100.0f);
        g.setColour (needleColour);
        g.fillRoundedRectangle (juce::Rectangle<float> (4.0f, scale.getHeight()).withCentre ({ x, scale.getCentreY() }), 2.0f);
    }

    g.setFont (font (Type::small));
    g.setColour (textMuted);
    g.drawText ("Esc ou T para fechar", box.withTrimmedTop (box.getHeight() - 16), juce::Justification::centred, false);
}

void TunerOverlay::mouseUp (const juce::MouseEvent& e)
{
    if (! box.contains (e.getPosition()) && onClose)   // clique fora da caixa fecha
        onClose();
}

bool TunerOverlay::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey || k.getTextCharacter() == 't' || k.getTextCharacter() == 'T')
    {
        if (onClose) onClose();
        return true;
    }
    return false;
}

} // namespace ui
