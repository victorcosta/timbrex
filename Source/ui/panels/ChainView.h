#pragma once

#include "../BlockStyle.h"
#include "../components/BlockCard.h"
#include "../components/Knob.h"
#include "../components/Meter.h"
#include "../components/PathPoint.h"
#include "PluginProcessor.h"

namespace ui
{

/** Faixa da cadeia (DESIGN.md §2): medidor de entrada, cartões ligados pelo cabo, botão ＋, o knob de volume
    de saída (`ParamIDs::outputGain`, TBX-312) e o medidor de saída. O volume fica aqui, sempre visível, porque
    é o último controle que o sinal passa antes de sair, sem precisar selecionar um bloco.
    Lê a cadeia do processor (refresh, no timer do editor) e manda adicionar/remover/ligar por ele.
    Arrastar o cartão reordena (processor.moveBlock) e soltar um arquivo no amp (.nam) ou no gabinete (IR) o carrega.
    Com caminhos paralelos (TBX-708) há duas linhas entre o Split e o Mix; sem Mix, elas vão até as saídas L e R. */
class ChainView final : public juce::Component,
                          public juce::FileDragAndDropTarget,
                          private juce::FocusChangeListener
{
public:
    explicit ChainView (TimbrexProcessor&);
    ~ChainView() override;

    std::function<void (const juce::String& instanceId)> onSelect;
    std::function<void (const juce::String& text, bool isError)> onMessage;
    AskConfirm onConfirm;                   // arquivo solto que pode passar do orçamento (ADR-008)
    std::function<void (int index, int segment)> onAddRequested;   // um ＋ pede o seletor de blocos (TBX-722), para aquele lugar da cadeia
    std::function<void (const juce::String& title, const juce::String& detail, const juce::String& action, std::function<void()> yes)> onAsk;   // uma ação dos caminhos muda o som ou perde algo
    std::function<void()> onLayoutChanged;   // a divisão apareceu ou sumiu: a altura desejada é outra

    /** Relê cadeia, valores-chave e arquivos. Devolve a cadeia mostrada. */
    const juce::StringArray& refresh();
    void setSelected (const juce::String& instanceId);
    void setLevels (float inputPeak, float outputPeak);

    /** Adiciona o tipo (-1 = no fim da cadeia), rola até ele, seleciona e avisa no status. Devolve o id (vazio se não coube). */
    juce::String addBlock (const juce::String& typeId, int index = -1, int segment = -1);

    /** Faz uma ação dos caminhos: diz por que não dá, pergunta se o som muda, passa pela regra de CPU, executa e avisa. */
    void run (const PathEdit&);
    /** Alt+setas no bloco selecionado: anda na linha e atravessa o Split e o Mix (dx), ou troca de caminho (dy). false = não há para onde. */
    bool stepBlock (const juce::String& instanceId, int dx, int dy);
    /** Clique direito no Mix, ou nas saídas (sem Mix). */
    juce::PopupMenu buildMixMenu();
    /** Altura da faixa: a compacta cresce com as duas linhas. */
    int getWantedHeight() const;

    /** Cadeia compacta (TBX-724): cartões baixos e medidores menores, para a janela baixa. */
    void setCompact (bool);
    bool isCompact() const { return compact; }

    /** Menu do clique direito no cartão (TBX-721): "Delete" com ícone de lixeira. */
    juce::PopupMenu buildBlockMenu (const juce::String& instanceId);

    // arrastar e soltar arquivo (posições relativas a este componente)
    bool isInterestedInFileDrag (const juce::StringArray& files) override { return ! files.isEmpty(); }
    void fileDragEnter (const juce::StringArray& files, int x, int y) override { fileDragMove (files, x, y); }
    void fileDragMove (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override { setFileHint (-1); }
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    void paint (juce::Graphics&) override;
    void resized() override;
    // eventos dos cartões (addMouseListener): clique direito abre o menu; arrastar reordena
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    /** Foco do teclado num cartão fora da vista: rola até ele. */
    void globalFocusChanged (juce::Component*) override;

    struct Strip final : juce::Component   // conteúdo rolável: o cabo atrás dos cartões
    {
        void paint (juce::Graphics&) override;
        void paintOverChildren (juce::Graphics&) override;
        juce::Rectangle<int> dropLine;     // linha âmbar do destino do arraste; vazia = nenhuma
        std::vector<juce::Line<int>> cables;                             // só com caminhos
        std::vector<std::pair<juce::Rectangle<int>, juce::String>> labels;   // "A", "B" e "Dry"
        int cardHeight = Theme::Size::cardHeight;
    };

    struct AddButton final : juce::Button
    {
        AddButton();
        void paintButton (juce::Graphics&, bool over, bool down) override;
    };

    struct Entry
    {
        juce::String id, keyValue;
        std::optional<SignalFlow> flow;
        std::unique_ptr<BlockCard> card;
        std::unique_ptr<juce::ParameterAttachment> bypass;
    };

    void rebuild();
    void rebuildPoints();
    void refreshPoints (const PathFlow&);
    void layoutPaths (int height);
    void updatePathDrag();
    PathEdit planPoint (path::Point, int steps) const;
    void markSwept (int steps);            // os cartões por cima dos quais o ponto vai passar
    /** Onde o cartão arrastado cairia: trecho e posição nele. */
    std::pair<int, int> placeAt (juce::Point<int> inStrip) const;
    juce::Rectangle<int> dropLineFor (int segment, int index) const;
    int indexOf (const juce::Component*) const;
    int cardAt (juce::Point<int> inThis) const;
    void updateDrag (const juce::MouseEvent&);
    void finishDrag();
    void setFileHint (int index);
    void layoutStrip();
    juce::String keyValueFor (const juce::String& instanceId) const;

    TimbrexProcessor& processor;
    ChainModel chain;
    juce::String selected;
    std::vector<Entry> entries;

    // arraste de reordenação: `pressed` é o cartão sob o mouse; `dragging` só depois de passar do limiar
    int pressed = -1, dragTarget = -1, fileHint = -1;
    bool dragging = false, compact = false;
    juce::Point<int> grab;

    Meter inMeter { "Input" }, outMeter { "Output" };
    // ParamIDs::outputGain, sempre visível (TBX-312). Knob S com rótulo curto numa coluna estreita (DESIGN.md §2; pedido do
    // usuário no TBX-311); no host o parâmetro continua "Output Volume".
    Knob outGainKnob { "Volume", Knob::Size::small };
    juce::Viewport viewport;
    Strip strip;
    AddButton add;
    // Caminhos paralelos; vazios numa cadeia simples
    std::unique_ptr<PathPoint> splitPoint, mixPoint, leftOut, rightOut;
    std::array<std::unique_ptr<AddButton>, 2> pathAdd;
    juce::TextButton addMix { "Add Mix" };
    PathPoint* pointDragged = nullptr;     // Split ou Mix sob o mouse
    int pointSteps = 0;
    std::pair<int, int> place { -1, 0 };   // destino do cartão arrastado, com caminhos

    // depois do knob: o attachment é destruído antes dele
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> outGainAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChainView)
};

} // namespace ui
