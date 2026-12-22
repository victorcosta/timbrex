#include "StatusBar.h"
#include "../BlockStyle.h"
#include "Text.h"

using namespace Theme;

namespace ui
{

namespace
{
    constexpr int cpuBarWidth = 56;
    const juce::String hints = "Space on/off · T tuner"_u;
}

StatusBar::StatusBar()
{
    setTitle ("Status");
    setAccessible (true);
}

void StatusBar::update (double sampleRate, int bufferSize, int latencySamples, const Cpu& now)
{
    const bool on = sampleRate > 0.0;
    const auto newRate    = on ? juce::String (sampleRate / 1000.0, sampleRate == std::floor (sampleRate / 1000.0) * 1000.0 ? 0 : 1) + " kHz" : juce::String();
    const auto newBuffer  = on ? juce::String (bufferSize) + " samples" : juce::String();
    const auto newLatency = on ? juce::String (1000.0 * latencySamples / sampleRate, 1) + " ms" : juce::String();
    const auto newCpu      = on ? percent (now.average) : juce::String();
    const auto newPeak     = on ? percent (now.peak) : juce::String();
    const auto newHeadroom = on ? percent (juce::jmax (0.0f, 1.0f - now.estimated)) : juce::String();

    const double ms = juce::Time::getMillisecondCounterHiRes();
    if (now.dropouts > lastDropouts)
        dropoutsUntil = ms + 10000.0;
    lastDropouts = now.dropouts;
    const auto newDropouts = on && ms < dropoutsUntil ? juce::String (now.dropouts) : juce::String();

    if (on == audioOn && newRate == rate && newBuffer == buffer && newLatency == latency && newCpu == cpu && newPeak == cpuPeak
        && newHeadroom == headroom && newDropouts == dropouts)
        return;

    audioOn = on;
    rate = newRate; buffer = newBuffer; latency = newLatency; cpu = newCpu; cpuPeak = newPeak; headroom = newHeadroom; dropouts = newDropouts;
    shown = now;
    setDescription (on ? "Audio on, " + rate + ", " + buffer + ", latency " + latency + ", CPU " + cpu + ", peak " + cpuPeak + ", headroom "
                             + headroom + " (blocks that are off count as on)" + (dropouts.isEmpty() ? juce::String() : ", dropouts " + dropouts)
                       : "No audio");
    repaint();
}

void StatusBar::showMessage (const juce::String& text, bool isError)
{
    message = text;
    messageIsError = isError;
    if (isError || text.isEmpty())
        stopTimer();
    else
        startTimer (4000);
    repaint();
}

void StatusBar::timerCallback() { showMessage ({}, false); }

void StatusBar::paint (juce::Graphics& g)
{
    using namespace Theme::Colours;

    g.fillAll (bgRaised);
    g.setColour (line);
    g.fillRect (getLocalBounds().removeFromTop (1));

    auto r = getLocalBounds().reduced (Space::l, 0);
    const auto f = font (Type::small);
    g.setFont (f);

    // um trecho: texto apagado + valor em destaque, 18 px de distância do próximo
    const auto item = [&] (const juce::String& label, const juce::String& value, juce::Colour valueColour = textSecondary)
    {
        const int lw = label.isEmpty() ? 0 : juce::GlyphArrangement::getStringWidthInt (f, label + " ");
        const int vw = juce::GlyphArrangement::getStringWidthInt (f, value);
        auto a = r.removeFromLeft (lw + vw);
        g.setColour (textMuted);
        g.drawText (label, a.removeFromLeft (lw), juce::Justification::centredLeft, false);
        g.setColour (valueColour);
        g.drawText (value, a, juce::Justification::centredLeft, false);
        r.removeFromLeft (18);
    };

    // ponto verde = áudio rodando
    g.setColour (audioOn ? success : textMuted);
    g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ (float) r.getX() + 3.0f, (float) r.getCentreY() }));
    r.removeFromLeft (12);
    item ({}, audioOn ? "Audio on" : "No audio");

    if (audioOn)
    {
        // com mensagem numa janela estreita, os dados fixos do áudio dão lugar a ela
        if (message.isEmpty() || getWidth() >= 1200)
        {
            item (rate, {});
            item (buffer, {});
            item ("Latency", latency);
        }

        // barra: a parte cheia é a média, o traço é o pico; a cor é a do nível estimado da cadeia (ADR-008 §2)
        const auto level = budget::levelFor (juce::jmax (shown.estimated, shown.average));
        const auto colour = level == budget::Level::ok ? success : level == budget::Level::warn ? accent : danger;
        const auto bar = r.removeFromLeft (cpuBarWidth).toFloat().withSizeKeepingCentre ((float) cpuBarWidth, 6.0f);
        g.setColour (bgSunken);
        g.fillRoundedRectangle (bar, 3.0f);
        g.setColour (colour);
        g.fillRoundedRectangle (bar.withWidth (juce::jmax (6.0f, bar.getWidth() * juce::jlimit (0.0f, 1.0f, shown.average))), 3.0f);
        g.setColour (textPrimary);
        g.fillRect (bar.withWidth (2.0f).translated ((bar.getWidth() - 2.0f) * juce::jlimit (0.0f, 1.0f, shown.peak), 0.0f));
        r.removeFromLeft (Space::s);

        item ("CPU", cpu);
        item ("Peak", cpuPeak, shown.peak >= 1.0f ? danger : textSecondary);
        item ("Headroom", headroom, level == budget::Level::ok ? textSecondary : colour);
        if (dropouts.isNotEmpty())
            item ("Dropouts", dropouts, danger);
    }

    messageArea = {};
    if (hasError())   // erro fica até ser fechado: × no fim, clique na mensagem fecha
    {
        messageArea = r.withTrimmedLeft (juce::jmax (0, r.getWidth() - juce::GlyphArrangement::getStringWidthInt (f, message) - 24))
                       .withRight (getWidth());   // até a borda: a margem ao lado do × também fecha
        g.setColour (textSecondary);
        g.drawText (juce::String::fromUTF8 ("\xc3\x97"), r.removeFromRight (12), juce::Justification::centredRight, false);
        r.removeFromRight (Space::s);
    }
    g.setColour (message.isEmpty() ? textMuted : messageIsError ? danger : textSecondary);
    g.drawFittedText (message.isEmpty() ? hints : message, r, juce::Justification::centredRight, 1);
}

void StatusBar::mouseDown (const juce::MouseEvent& e)
{
    if (hasError() && messageArea.contains (e.getPosition()))
        showMessage ({}, false);
}

} // namespace ui
