#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "../Calibration.h"
#include "../Theme.h"
#include "Text.h"

namespace ui
{

/** Primeira abertura (DESIGN.md §6), em tela cheia sobre o editor: 1) interface e canal de entrada, com o nível
    ao vivo; 2) calibrar a entrada (pico perto de -12 dBFS, só mexe no parâmetro global de ganho de entrada);
    3) preset inicial. "Pular" (ou Esc) fecha em qualquer passo. O editor chama `feedInput` a cada tick do
    medidor enquanto estiver visível, e `onFinished` ao concluir ou pular. */
class OnboardingOverlay final : public juce::Component
{
public:
    OnboardingOverlay (juce::AudioProcessorValueTreeState&, const juce::String& inputGainId);

    std::function<void()> onFinished;
    /** Passo 3: o usuário escolheu o preset de fábrica `index` (a ordem de `setPresets`). */
    std::function<void (int index)> onPickPreset;
    /** Passo 3: falso = não dá para trocar de preset agora (há mudanças não salvas); os botões ficam desabilitados e o texto explica. */
    std::function<bool()> canPickPreset;
    void setPresets (const juce::StringArray& names);
    int getPickedPreset() const { return picked; }
    juce::TextButton* getPresetButton (int index) { return presetButtons[index]; }

    /** Volta ao passo 1 e toma o foco do teclado. */
    void start();
    void goTo (int step);
    int getStep() const { return step; }
    static constexpr int numSteps = 3;

    /** Pico linear do intervalo (o mesmo que vai ao medidor de entrada) e a duração dele. */
    void feedInput (float peak, double dtSeconds);

    void startMeasuring();
    bool isMeasuring() const { return session.isRunning(); }
    const std::optional<calibration::Result>& getResult() const { return result; }
    bool hasMeasured() const { return measured; }
    /** Texto do resultado (ou do erro) da última medição; vazio antes da primeira. */
    juce::String getResultText() const { return resultText; }

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void finishMeasuring();
    void layoutButtons();
    void updateDescription();
    void drawBar (juce::Graphics&, juce::Rectangle<float>, bool withTarget) const;

    juce::AudioProcessorValueTreeState& state;
    const juce::String gainId;

    int step = 0;
    calibration::Session session;
    std::optional<calibration::Result> result;
    bool measured = false;
    juce::String resultText;
    float shownDb = -100.0f;   // pico mostrado, com queda suave

    juce::OwnedArray<juce::TextButton> presetButtons;
    int picked = -1;
    bool canPick = true;
    juce::TextButton skip { "Pular" }, back { "Voltar" }, next { "Continuar" }, measure { "Começar a medir"_u };
    juce::Rectangle<int> box, body, barArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OnboardingOverlay)
};

} // namespace ui
