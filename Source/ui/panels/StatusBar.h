#pragma once

#include "CpuMeter.h"

namespace ui
{

/** Barra de status (DESIGN.md §2): taxa, buffer, latência, medidor de CPU e mensagens não bloqueantes.
    Mensagem comum some em 4 s; erro fica, com um ×, até ser fechado (clique) ou trocado por outra mensagem. */
class StatusBar final : public juce::Component,
                        private juce::Timer
{
public:
    StatusBar();

    /** sampleRate <= 0 (em `cpu`): sem áudio. latencySamples = buffer + atraso informado ao host. */
    void update (int bufferSize, int latencySamples, const CpuReading& cpu);
    void showMessage (const juce::String& text, bool isError);

    CpuMeter& getCpuMeter() { return meter; }
    juce::Rectangle<int> getMessageArea() const;   // o que sobra à direita do medidor

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    const juce::String& getMessage() const { return message; }
    bool hasError() const { return messageIsError && message.isNotEmpty(); }

private:
    void timerCallback() override;

    struct Item { juce::String label, value; };
    std::vector<Item> items() const;   // os dados fixos à esquerda do medidor

    juce::String rate, buffer, latency, message;
    CpuMeter meter;
    bool audioOn = false, messageIsError = false;
    juce::Rectangle<int> messageArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StatusBar)
};

} // namespace ui
