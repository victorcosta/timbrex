#include "Meter.h"
#include "Text.h"

using namespace Theme;

namespace
{
    float toDb (float gain) { return 20.0f * std::log10 (juce::jmax (gain, 1.0e-5f)); }   // piso -100 dB
}

namespace ui
{

Meter::Meter (const juce::String& name) : juce::Component (name)
{
    setWantsKeyboardFocus (true);
    setTitle (name);
    setDescription ("Medidor de nível. Enter zera o indicador de clip."_u);
    setSize (Size::meterWidth + 2 * padding, 150 + 2 * padding);
}

void Meter::setLevels (float peak, float rms)
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double dt = lastUpdateMs > 0.0 ? juce::jlimit (0.0, 0.25, (now - lastUpdateMs) / 1000.0) : 0.0;
    lastUpdateMs = now;
    update (peak, rms, dt, now);
}

void Meter::update (float peak, float rms, double dtSeconds, double nowMs)
{
    const float fall = fallDbPerSecond * (float) dtSeconds;
    peakDb = juce::jmax (toDb (peak), peakDb - fall);
    rmsDb  = juce::jmax (toDb (rms), rmsDb  - fall);

    if (peak >= 1.0f)
        clipUntilMs = nowMs + clipHoldMs;

    repaint();
}

bool Meter::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::returnKey || k == juce::KeyPress::spaceKey)
    {
        resetClip();
        return true;
    }
    return false;
}

void Meter::focusGained (FocusChangeType cause) { focusVisible = cause != focusChangedByMouseClick; repaint(); }
void Meter::focusLost (FocusChangeType)         { focusVisible = false; repaint(); }

void Meter::paint (juce::Graphics& g)
{
    using namespace Theme::Colours;

    const auto bar = getLocalBounds().toFloat().reduced ((float) padding);
    const float h = bar.getHeight();
    const auto yFor = [&] (float db) { return bar.getBottom() - dbToProportion (db) * h; };

    g.setColour (bgSunken);
    g.fillRoundedRectangle (bar, 3.0f);

    // Verde-âmbar até -6 dBFS, âmbar até -1, danger a partir daí
    juce::ColourGradient levels (success, 0.0f, bar.getBottom(), danger, 0.0f, bar.getY(), false);
    levels.addColour (dbToProportion (-6.0f),  accent);
    levels.addColour (dbToProportion (-1.0f),  accent);
    levels.addColour (dbToProportion (-0.5f),  danger);

    {
        juce::Graphics::ScopedSaveState state (g);
        juce::Path clipShape;
        clipShape.addRoundedRectangle (bar, 3.0f);
        g.reduceClipRegion (clipShape);
        g.setGradientFill (levels);

        g.setOpacity (0.3f);                                                  // pico: mais transparente
        g.fillRect (bar.withTop (yFor (peakDb)));
        g.setGradientFill (levels);
        g.setOpacity (0.9f);                                                  // RMS: mais opaco
        g.fillRect (bar.withTop (yFor (rmsDb)));

        const bool clipped = isClipHeld (juce::Time::getMillisecondCounterHiRes());
        g.setColour (clipped ? danger : textPrimary);
        g.fillRect (juce::Rectangle<float> (bar.getX(), yFor (peakDb) - 1.0f, bar.getWidth(), 2.0f));
        if (clipped)
            g.fillRect (bar.withHeight (3.0f));
    }

    // marcas
    g.setColour (textMuted.withAlpha (0.8f));
    for (float db : { 0.0f, -6.0f, -12.0f, -24.0f, -48.0f })
        g.fillRect (juce::Rectangle<float> (bar.getRight() - 4.0f, juce::jlimit (bar.getY(), bar.getBottom() - 1.0f, yFor (db) - 0.5f), 4.0f, 1.0f));

    if (focusVisible)
        drawFocusRing (g, bar.expanded (3.0f), 5.0f);
}

} // namespace ui
