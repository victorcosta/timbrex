#include "StatusBar.h"
#include "Text.h"

using namespace Theme;

namespace ui
{

namespace
{
    juce::String decimal (double v, int places) { return juce::String (v, places).replace (".", ","); }
    const juce::String hints = "Espaço liga/desliga · T afinador"_u;
}

StatusBar::StatusBar()
{
    setTitle ("Status");
    setAccessible (true);
}

void StatusBar::update (double sampleRate, int bufferSize, int latencySamples, float cpuLoad)
{
    const bool on = sampleRate > 0.0;
    const auto newRate    = on ? decimal (sampleRate / 1000.0, sampleRate == std::floor (sampleRate / 1000.0) * 1000.0 ? 0 : 1) + " kHz" : juce::String();
    const auto newBuffer  = on ? juce::String (bufferSize) + " amostras" : juce::String();
    const auto newLatency = on ? decimal (1000.0 * latencySamples / sampleRate, 1) + " ms" : juce::String();
    const auto newCpu     = on ? juce::String (juce::roundToInt (cpuLoad * 100.0f)) + "%" : juce::String();

    if (on == audioOn && newRate == rate && newBuffer == buffer && newLatency == latency && newCpu == cpu)
        return;

    audioOn = on;
    rate = newRate; buffer = newBuffer; latency = newLatency; cpu = newCpu;
    setDescription (on ? "Áudio ativo, "_u + rate + ", " + buffer + ", latência "_u + latency + ", CPU " + cpu : "Sem áudio"_u);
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
    const auto item = [&] (const juce::String& label, const juce::String& value)
    {
        const int lw = label.isEmpty() ? 0 : juce::GlyphArrangement::getStringWidthInt (f, label + " ");
        const int vw = juce::GlyphArrangement::getStringWidthInt (f, value);
        auto a = r.removeFromLeft (lw + vw);
        g.setColour (textMuted);
        g.drawText (label, a.removeFromLeft (lw), juce::Justification::centredLeft, false);
        g.setColour (textSecondary);
        g.drawText (value, a, juce::Justification::centredLeft, false);
        r.removeFromLeft (18);
    };

    // ponto verde = áudio rodando
    g.setColour (audioOn ? success : textMuted);
    g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ (float) r.getX() + 3.0f, (float) r.getCentreY() }));
    r.removeFromLeft (12);
    item ({}, audioOn ? "Áudio ativo"_u : "Sem áudio"_u);

    if (audioOn)
    {
        item (rate, {});
        item (buffer, {});
        item ("Latência"_u, latency);
        item ("CPU", cpu);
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
