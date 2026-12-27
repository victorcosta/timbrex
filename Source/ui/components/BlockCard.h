#pragma once

#include "../BlockStyle.h"
#include "Fade.h"
#include "Footswitch.h"

namespace ui
{

/** Indicador mono/estéreo do cartão (DESIGN.md §4): uma ou duas linhas de cada lado da seta. Só mostra e dá a dica:
    o clique nele vale como no cartão, e o leitor de tela lê o texto na descrição do cartão. */
class SignalBadge final : public juce::Component, public juce::SettableTooltipClient
{
public:
    SignalBadge() { setAccessible (false); }

    void setFlow (const SignalFlow&);
    const SignalFlow& getFlow() const { return flow; }
    juce::Rectangle<int> getGlyphBounds() const { return getLocalBounds().withSizeKeepingCentre (28, 10); }   // a área em volta também mostra a dica
    void paint (juce::Graphics&) override;

private:
    SignalFlow flow;
};

/** Cartão de bloco da cadeia (DESIGN.md §4): faixa da categoria, ícone, nome, valor-chave, indicador mono/estéreo e footswitch.
    Estados: normal, hover, selecionado, desligado (50%), arrastando, destino de reordenação, arquivo
    arrastado por cima. O cartão só mostra o estado: quem decide (seleção, arraste, soltar arquivo) é o painel
    da cadeia, via os setters e callbacks abaixo.

    O componente é maior que o cartão: `padding` px de cada lado para a sombra, o halo e a linha de destino. */
class BlockCard final : public juce::Component
{
public:
    static constexpr int padding = 12;

    BlockCard (const juce::String& name, Theme::Category);

    static juce::Point<int> getPreferredSize (bool compact = false)
    {
        return { Theme::Size::cardWidth + 2 * padding, (compact ? Theme::Size::cardHeightCompact : Theme::Size::cardHeight) + 2 * padding };
    }

    void setKeyValue (const juce::String&);                 // "JCM800 Crunch", "380 ms"
    void setSignalFlow (const SignalFlow&);                 // o sinal que chega e o que sai (TBX-735)
    void setSelected (bool);
    void setDragging (bool);                                // sombra maior, rotação de 3°, 85%
    void setDropBefore (bool);                              // linha âmbar do lugar de destino
    void setFileDropHint (bool);                            // borda tracejada em accent (arquivo por cima)
    void setCompact (bool);                                 // cadeia compacta (TBX-724): ícone e nome numa linha, footswitch à direita

    bool isSelected() const { return selected; }
    bool isFileDropHint() const { return fileHint; }
    bool isBlockOn() const { return footswitch.getToggleState(); }
    Footswitch& getFootswitch() { return footswitch; }
    SignalBadge& getSignalBadge() { return signal; }
    juce::Rectangle<int> getTextBounds() const;             // nome e valor-chave

    std::function<void()> onSelect;                         // clique, Enter
    std::function<void()> onMenu;                           // clique direito, Shift+F10 e leitor de tela

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void focusGained (FocusChangeType) override;
    void focusLost (FocusChangeType) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    void refreshAccessibility();
    void updateAlpha();
    juce::Rectangle<float> cardBounds() const;

    const juce::String blockName;
    const Theme::Category category;
    juce::String keyValue;
    bool selected = false, dragging = false, dropBefore = false, fileHint = false, focusVisible = false, compact = false;
    Footswitch footswitch;
    SignalBadge signal;
    Icons::Cached icon;
    Fade hover { [this] { repaint(); } };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BlockCard)
};

} // namespace ui
