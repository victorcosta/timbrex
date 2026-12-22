#include "StatusBar.h"
#include "../BlockStyle.h"
#include "Text.h"

using namespace Theme;

namespace ui
{

namespace
{
    constexpr int itemGap = 18, dotWidth = 12;
    int widthOf (const juce::String& text) { return text.isEmpty() ? 0 : juce::GlyphArrangement::getStringWidthInt (font (Type::small), text); }
    const juce::String hints = "Space on/off · T tuner"_u;
}

StatusBar::StatusBar()
{
    setTitle ("Status");
    setAccessible (true);
    addChildComponent (meter);
}

void StatusBar::update (int bufferSize, int latencySamples, const CpuReading& cpu)
{
    const double sampleRate = cpu.sampleRate;
    const bool on = cpu.isOn();
    const auto newRate    = on ? juce::String (sampleRate / 1000.0, sampleRate == std::floor (sampleRate / 1000.0) * 1000.0 ? 0 : 1) + " kHz" : juce::String();
    const auto newBuffer  = on ? juce::String (bufferSize) + " samples" : juce::String();
    const auto newLatency = on ? juce::String (1000.0 * latencySamples / sampleRate, 1) + " ms" : juce::String();

    meter.set (cpu);
    if (on != audioOn || newRate != rate || newBuffer != buffer || newLatency != latency)
    {
        audioOn = on;
        rate = newRate; buffer = newBuffer; latency = newLatency;
        meter.setVisible (on);
        repaint();
    }
    setDescription (on ? "Audio on, " + rate + ", " + buffer + ", latency " + latency + ". " + meter.getDescription() : "No audio");
    resized();
}

std::vector<StatusBar::Item> StatusBar::items() const
{
    std::vector<Item> out { { {}, audioOn ? "Audio on" : "No audio" } };
    if (audioOn && (message.isEmpty() || getWidth() >= 1200))   // com mensagem numa janela estreita, os dados fixos dão lugar a ela
    {
        out.push_back ({ rate, {} });
        out.push_back ({ buffer, {} });
        out.push_back ({ "Latency ", latency });
    }
    return out;
}

void StatusBar::resized()
{
    int x = Space::l + dotWidth;
    for (const auto& i : items())
        x += widthOf (i.label) + widthOf (i.value) + itemGap;
    const juce::Rectangle<int> area (x - Space::xs, 1, meter.getPreferredWidth(), getHeight() - 1);
    if (area != meter.getBounds())
    {
        meter.setBounds (area);
        repaint();
    }
}

juce::Rectangle<int> StatusBar::getMessageArea() const
{
    auto r = getLocalBounds().reduced (Space::l, 0);
    return r.withLeft (juce::jmin (r.getRight(), (audioOn ? meter.getRight() : Space::l + dotWidth + widthOf ("No audio")) + itemGap));
}

void StatusBar::showMessage (const juce::String& text, bool isError)
{
    message = text;
    messageIsError = isError;
    if (isError || text.isEmpty())
        stopTimer();
    else
        startTimer (4000);
    resized();   // a mensagem pode tirar os dados fixos da frente do medidor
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

    // ponto verde = áudio rodando
    g.setColour (audioOn ? success : textMuted);
    g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ (float) r.getX() + 3.0f, (float) r.getCentreY() }));
    r.removeFromLeft (dotWidth);
    for (const auto& i : items())   // texto apagado + valor em destaque
    {
        g.setColour (textMuted);
        g.drawText (i.label, r.removeFromLeft (widthOf (i.label)), juce::Justification::centredLeft, false);
        g.setColour (textSecondary);
        g.drawText (i.value, r.removeFromLeft (widthOf (i.value)), juce::Justification::centredLeft, false);
        r.removeFromLeft (itemGap);
    }
    r = getMessageArea();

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
