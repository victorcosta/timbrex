#pragma once

#include "../Theme.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace ui
{

/** Uma escolha entre poucas, sempre à vista (DESIGN.md §4): microfones dos gabinetes, a chave Voice do Albus. Para o leitor de tela é um botão de opção com estado.
    Espaço ou clique escolhe; as setas andam no grupo, por `onArrow`. O estado (`setToggleState`) é de quem usa. Encostado no vizinho (`setConnectedEdges`), o canto fica reto. */
class OptionButton final : public juce::Button
{
public:
    /** `title` = o nome acessível; `face` = o texto; `kind` = uma nota curta à direita, se couber. */
    OptionButton (const juce::String& title, const juce::String& faceText, const juce::String& kindToShow, juce::Colour chosen);

    const juce::String face, kind;
    std::function<void (int)> onArrow;

    bool keyPressed (const juce::KeyPress&) override;
    void focusGained (FocusChangeType) override;
    void focusLost (FocusChangeType) override { focusVisible = false; repaint(); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void paintButton (juce::Graphics&, bool over, bool down) override;

    /** Escolhe o vizinho do que está escolhido em `group` e leva o foco a ele. */
    static void step (const juce::OwnedArray<OptionButton>& group, int by);

private:
    const juce::Colour colour;
    bool focusVisible = false;
};

/** Um parâmetro de escolha como botões lado a lado, encostados. */
class SegmentedChoice final : public juce::Component
{
public:
    /** `tips` = uma dica por opção. */
    SegmentedChoice (juce::RangedAudioParameter&, const juce::String& title, const juce::StringArray& tips, juce::Colour chosen);

    int getPreferredWidth() const;
    void resized() override;
    std::function<void()> onChange;   // também na troca vinda do host, do preset ou da cena
    int getIndex() const { return index; }

private:
    int index = 0;
    juce::OwnedArray<OptionButton> options;
    std::unique_ptr<juce::ParameterAttachment> attachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SegmentedChoice)
};

} // namespace ui
