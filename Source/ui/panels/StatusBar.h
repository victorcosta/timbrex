#pragma once

#include "../Theme.h"

namespace ui
{

/** Barra de status (DESIGN.md §2): taxa, buffer, latência, CPU e mensagens não bloqueantes.
    Mensagem comum some em 4 s; erro fica, com um ×, até ser fechado (clique) ou trocado por outra mensagem. */
class StatusBar final : public juce::Component,
                        private juce::Timer
{
public:
    StatusBar();

    /** sampleRate <= 0: sem áudio. latencySamples = buffer + atraso informado ao host. */
    void update (double sampleRate, int bufferSize, int latencySamples, float cpuLoad);
    void showMessage (const juce::String& text, bool isError);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    bool hasError() const { return messageIsError && message.isNotEmpty(); }

private:
    void timerCallback() override;

    juce::String rate, buffer, latency, cpu, message;
    bool audioOn = false, messageIsError = false;
    juce::Rectangle<int> messageArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StatusBar)
};

} // namespace ui
