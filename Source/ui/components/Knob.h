#pragma once

#include "../Theme.h"
#include "Fade.h"

namespace ui
{

/** Knob de arco de 270° (DESIGN.md §4). É um juce::Slider rotativo, então ganha de graça ligação a
    parâmetros (SliderAttachment), rolagem, duplo clique para o padrão, setas do teclado e o handler
    de acessibilidade (nome + valor lido pelo leitor de tela).

    Extras: rótulo que vira valor com mouse/foco/arraste, Shift para ajuste fino, tique do valor padrão no
    trilho, clique direito para digitar o valor, anel de foco do teclado.

    Texto do valor: o JUCE usa `textFromValueFunction` (um SliderAttachment já configura isso) e o
    sufixo de `setTextValueSuffix()`. */
class Knob final : public juce::Slider
{
public:
    enum class Size { large, small };

    /** `name` é o rótulo visível e o nome acessível. */
    explicit Knob (const juce::String& name, Size size = Size::large);

    void setCategory (Theme::Category);

    /** Faixa em que o valor tem efeito (o resto do trilho fica tracejado e o arco apagado). Para parâmetros cujo
        limite real depende de outro (ex.: o atraso do chorus muda com o modo). `clearUsableRange` volta ao normal. */
    void setUsableRange (double lo, double hi);
    void clearUsableRange();

    /** Largura x altura para o layout (corpo + rótulo). */
    juce::Point<int> getPreferredSize() const;
    /** Troca entre L e S (o painel usa S quando os knobs L não cabem, ex.: janela mínima). */
    void setKnobSize (Size newSize) { if (size != newSize) { size = newSize; resized(); repaint(); } }
    Size getKnobSize() const { return size; }
    /** Altura de um knob do tamanho dado, com rótulo (para reservar espaço sem criar um). */
    static int preferredHeight (Size s) { return dialTop + (s == Size::large ? Theme::Size::knobLarge : Theme::Size::knobSmall) + labelGap + labelHeight; }

    juce::String getValueText() { return getTextFromValue (getValue()); }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void focusGained (FocusChangeType) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void focusLost (FocusChangeType) override;
    void enablementChanged() override { repaint(); }

    bool isShowingValue() const;

private:
    void showValueEditor();
    void hideValueEditor();
    float dialDiameter() const { return (float) (size == Size::large ? Theme::Size::knobLarge : Theme::Size::knobSmall); }

    Size size;
    Theme::Category category = Theme::Category::amp;
    bool hasUsableRange = false;
    double usableLo = 0.0, usableHi = 0.0;
    bool focusVisible = false;
    juce::Point<float> rawLast, virtualPos;
    juce::TextEditor editor;

    static constexpr float fineAdjust = 0.1f;   // Shift: 10x mais devagar
    static constexpr int labelHeight = 16, labelGap = 10, dialTop = 3;   // dialTop: folga para o anel de foco

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Knob)
};

} // namespace ui
