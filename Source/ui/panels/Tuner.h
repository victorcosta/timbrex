#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "../Theme.h"
#include "dsp/Tuner.h"
#include "Text.h"

namespace ui
{

/** Afinador em tela cheia (DESIGN.md §4): fundo escurecido, nota grande, desvio em cents e ponteiro,
    verde dentro de ±2 cents. Só mostra a leitura do Tuner; quem abre e fecha (Tuner::setActive) é o editor. */
class TunerOverlay final : public juce::Component
{
public:
    TunerOverlay (Tuner&, juce::AudioProcessorValueTreeState&, const juce::String& muteParamId);

    std::function<void()> onClose;

    void update();   // timer do editor (30 fps)

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

    static constexpr float inTuneCents = 2.0f;

private:
    Tuner& tuner;
    Tuner::Reading reading;
    juce::ToggleButton mute { "Silenciar a saída enquanto afina"_u };
    juce::AudioProcessorValueTreeState::ButtonAttachment muteAttachment;
    juce::TextButton close { "Fechar" };
    juce::Rectangle<int> box;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TunerOverlay)
};

} // namespace ui
