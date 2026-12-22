#pragma once

#include "../Theme.h"

namespace ui
{

/** Barra de status (DESIGN.md §2): taxa, buffer, latência, CPU (média, pico e folga) e mensagens não bloqueantes.
    Mensagem comum some em 4 s; erro fica, com um ×, até ser fechado (clique) ou trocado por outra mensagem. */
class StatusBar final : public juce::Component,
                        private juce::Timer
{
public:
    StatusBar();

    /** Carga em fração do prazo de cada callback (1 = 100 %). */
    struct Cpu
    {
        float average = 0.0f, peak = 0.0f;   // medidos no último segundo
        float estimated = 0.0f;              // pico estimado da cadeia (ADR-008); a folga é o que falta para 100 %
        int dropouts = 0;                    // estouros desde que o áudio começou
    };

    /** sampleRate <= 0: sem áudio. latencySamples = buffer + atraso informado ao host. */
    void update (double sampleRate, int bufferSize, int latencySamples, const Cpu&);
    void showMessage (const juce::String& text, bool isError);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    const juce::String& getMessage() const { return message; }
    bool hasError() const { return messageIsError && message.isNotEmpty(); }

private:
    void timerCallback() override;

    juce::String rate, buffer, latency, cpu, cpuPeak, headroom, dropouts, message;
    Cpu shown;
    int lastDropouts = 0;
    double dropoutsUntil = 0.0;   // ms; o aviso de estouro fica na tela por 10 s
    bool audioOn = false, messageIsError = false;
    juce::Rectangle<int> messageArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StatusBar)
};

} // namespace ui
