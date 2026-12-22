#pragma once

#include "../BlockStyle.h"
#include "../Icons.h"
#include "../components/IconButton.h"
#include "PluginProcessor.h"

namespace ui
{

/** Seletor de blocos (TBX-722, mockup em docs/design/block-selector.html): ocupa a área do painel do bloco, no lugar dos
    controles. Dois modos com o mesmo componente:
    - Add Block (aberto pelo ＋): escolher um modelo adiciona o bloco no fim da cadeia;
    - Change Model (aberto pelo nome do bloco no painel): escolher outro modelo troca o bloco na mesma posição.
    Categorias à esquerda, modelos em cartões à direita, busca global no topo. Categorias e modelos vêm de blockTypes() e do
    BlockStyle (sem lista própria). Quem abre decide o que fazer com a escolha (onChoose) e fecha (onClose). */
class BlockSelector final : public juce::Component
{
public:
    struct Model
    {
        juce::String typeId, name, subtitle;
        Theme::Category category;
        int used = 0, max = 0;
        budget::Check budget {};      // o que a escolha faria com a carga (ADR-008 §2)
    };

    /** Modelos na ordem de blockTypes(), com as instâncias em uso na cadeia atual e o orçamento de acrescentar (ou de trocar `currentInstance`). */
    static std::vector<Model> catalog (TimbrexProcessor&, const juce::String& currentInstance = {});
    /** Busca: o texto aparece (sem diferenciar maiúsculas) no nome, na categoria ou no subtítulo. */
    static bool matches (const Model&, const juce::String& query);

    /** `currentInstance` vazio = Add Block; senão Change Model para esse bloco. `initialCategory`: a última usada no Add Block
        (o editor guarda); sem ela, a primeira categoria. */
    BlockSelector (TimbrexProcessor&, const juce::String& currentInstance = {}, std::optional<Theme::Category> initialCategory = {});
    ~BlockSelector() override;

    std::function<void (const juce::String& typeId)> onChoose;
    std::function<void()> onClose;

    bool isChangeMode() const { return current.isNotEmpty(); }
    void refresh();                                   // relê as instâncias em uso (o timer do editor chama)
    void selectCategory (Theme::Category);
    Theme::Category getSelectedCategory() const { return category; }
    void setQuery (const juce::String&);
    bool isShowingSearchResults() const { return query.isNotEmpty(); }
    juce::StringArray getVisibleModels() const;       // typeIds na ordem mostrada
    bool isModelEnabled (const juce::String& typeId) const;
    bool isCurrent (const juce::String& typeId) const;
    juce::String getUsageText (const juce::String& typeId) const;   // "1 of 4 in use"; vazio se nenhuma em uso
    juce::String getBudgetText (const juce::String& typeId) const;  // "May cause dropouts", "Likely dropouts"...; vazio se couber
    /** Trava opcional das preferências: com ela, o que passa de 100 % não pode ser escolhido. */
    void setBlockOverload (bool);
    juce::String getEmptyText() const { return "No matching effects"; }
    void choose (const juce::String& typeId);         // como clicar no cartão

    juce::TextEditor& getSearchField() { return search; }
    juce::Component* getTile (const juce::String& typeId) const;
    juce::Button& getCloseButton() { return closeButton; }

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void visibilityChanged() override;
    void focusOfChildComponentChanged (FocusChangeType) override;

    static constexpr int tileHeight = 58, tileMinWidth = 220, gap = 10;

private:
    struct CategoryRow;
    struct Tile;

    const Model* find (const juce::String& typeId) const;
    void rebuild();
    void layoutTiles();
    void close();
    bool moveFocus (juce::Component& from, const juce::KeyPress&);   // setas nas categorias e nos cartões

    TimbrexProcessor& processor;
    const juce::String current;                       // instância trocada (Change Model); vazio no Add Block
    std::vector<Model> models;
    std::pair<double, int> config;                    // taxa e buffer com que o orçamento dos modelos foi calculado
    bool blockOverload = false;
    Theme::Category category;
    juce::String query;

    juce::TextEditor search;
    IconButton closeButton { Icons::Id::close, "Close" };
    juce::Viewport categoryView, tileView;
    juce::Component categoryHolder, tileHolder;
    juce::OwnedArray<CategoryRow> categoryRows;
    juce::OwnedArray<Tile> tiles;
    juce::Rectangle<int> headerArea, searchArea, bodyArea;
    int columns = 1;
    Icons::Cached headerIcon, searchIcon;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BlockSelector)
};

} // namespace ui
