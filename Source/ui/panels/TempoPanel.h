#pragma once

#include "../components/TempoBox.h"

namespace ui
{

/** Painel do tempo (TBX-506, ADR-012): digitar ou tocar o BPM, seguir a DAW, e o que acontece ao trocar de preset.
    Cobre o editor, mas só a caixa aparece, sob o BPM da barra; clicar fora ou Escape fecha. */
class TempoPanel final : public juce::Component
{
public:
    TempoPanel();

    std::function<bool (double bpm)> onType;   // falso: não vale, e o campo volta ao que era. NaN = texto que não é número
    std::function<void()> onTap, onTapKey, onUseSaved, onClose;
    std::function<void (bool)> onFollowHost, onGlobal;

    /** `anchor`: o tempo na barra, nas coordenadas do editor. */
    void open (juce::Rectangle<int> anchor);
    void close();
    void setAnchor (juce::Rectangle<int>);   // a janela mudou de tamanho: só reposiciona
    void set (const TempoView&);

    juce::Rectangle<int> getBox() const { return box; }
    juce::TextEditor& getField() { return field; }
    juce::Button& getTapButton() { return tap; }
    juce::Button& getActionButton() { return action; }
    juce::Button& getFollowButton() { return follow; }
    juce::Button& getPresetButton() { return usePreset; }
    juce::Button& getGlobalButton() { return keep; }
    juce::String getNote() const;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    /** Uma escolha com a explicação embaixo; redonda para uma entre várias, quadrada para liga/desliga. */
    struct Option final : juce::ToggleButton
    {
        Option (const juce::String& text, const juce::String& hint, bool isRound);
        void paintButton (juce::Graphics&, bool over, bool down) override;
        static constexpr int height = 40;
        const juce::String hint;
        const bool round;
    };

    bool commit();   // o texto do campo vira o BPM; falso se não valeu

    TempoView view;
    juce::Rectangle<int> anchorBox, box, noteArea, unitArea, lineArea, headingArea;
    struct Field final : juce::TextEditor
    {
        void insertTextAtCaret (const juce::String&) override;
        std::function<void()> onBeat;   // a letra B
    };
    Field field;
    juce::TextButton tap { "Tap (B)" }, action;
    Option follow { "Follow host tempo", "Your DAW sets the BPM. Turn this off to set it here.", false };
    Option usePreset { "Use each preset's BPM", "Saved with the preset. Without one, the BPM stays.", true };
    Option keep { "Keep this BPM (Global)", "Presets don't change the tempo.", true };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TempoPanel)
};

} // namespace ui
