#pragma once

#include "../Icons.h"

namespace ui
{

/** O que a barra e o painel do tempo mostram (ADR-012). Montado pelo editor a partir do processador. */
struct TempoView
{
    juce::String bpm { "120" }, source { "Preset" };   // "Preset", "Global", "Host" ou "Host (last)"
    bool locked = false;    // a DAW manda: nada de digitar nem de tocar
    bool lost = false;      // a DAW parou de informar, e vale o último valor
    juce::String refused;   // a DAW manda um valor que não vale: qual
    bool plugin = false, followHost = true, global = false;
    juce::String saved;     // o BPM salvo no preset, se é outro; vazio = nada a oferecer

    bool operator== (const TempoView&) const = default;
};

inline juce::String bpmText (double bpm) { const juce::String s (bpm, 1); return s.endsWith (".0") ? s.dropLastCharacters (2) : s; }

inline juce::String refusedTempoText (const juce::String& bpm) { return "Your DAW is sending " + (bpm == "invalid" ? juce::String ("an invalid tempo") : bpm + " BPM") + ". Timbrex follows 20 to 999 BPM, so it is ignored."; }

/** O tempo na barra superior: o BPM com a origem (abre o painel) e o Tap. */
class TempoBox final : public juce::Component,
                       private juce::Timer
{
public:
    static constexpr int width = 134;

    TempoBox();

    std::function<void()> onOpen;
    std::function<void()> onTap;   // no momento em que o botão desce

    void set (const TempoView&);
    const TempoView& getView() const { return view; }
    /** Um toque que contou: o Tap acende por um instante (também pela tecla B). */
    void flash();

    juce::Button& getValueButton() { return value; }
    juce::Button& getTapButton() { return tap; }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    struct Part final : juce::Button
    {
        Part (TempoBox& o, const juce::String& name) : juce::Button (name), owner (o) {}
        void paintButton (juce::Graphics&, bool over, bool down) override;
        void focusGained (FocusChangeType cause) override { focusVisible = cause != focusChangedByMouseClick; repaint(); }
        void focusLost (FocusChangeType) override { focusVisible = false; repaint(); }

        TempoBox& owner;
        bool focusVisible = false;
    };

    TempoView view;
    Part value { *this, "Tempo" }, tap { *this, "Tap" };
    Icons::Cached link;
    bool lit = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TempoBox)
};

} // namespace ui
