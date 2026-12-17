#pragma once

#include "../Icons.h"
#include "../LibraryIndex.h"
#include "Text.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace ui
{

/** Navegador de capturas ou IRs no painel do amp e do gabinete (DESIGN.md §4, TBX-306).
    Busca e botão da pasta no topo, abas Todas e Favoritas, lista com estrela, nome, metadados e selo (A1/A2/IR).
    Clique no nome ou Enter carrega; ↑ ↓ trocam e carregam 120 ms depois da última tecla (segurar a seta não empilha
    cargas); clique na estrela ou F (na lista) marca favorito. Quem carrega é o painel (onChoose), que depois diz qual
    arquivo ficou de fato (setCurrentFile): se a carga falha, o destaque volta ao anterior. A lista acompanha o índice. */
class LibraryBrowser final : public juce::Component,
                               private juce::ListBoxModel,
                               private juce::TextEditor::Listener,
                               private juce::KeyListener,
                               private juce::ChangeListener,
                               private juce::Timer
{
public:
    LibraryBrowser (LibraryIndex&, LibraryItem::Kind);
    ~LibraryBrowser() override;

    std::function<void (const juce::File&)> onChoose;
    std::function<void()> onChooseFolder;

    /** O arquivo carregado no bloco: destacado na lista e ponto de partida das setas. */
    void setCurrentFile (const juce::File&);

    void setSearch (const juce::String&);
    void setFavoritesOnly (bool);
    void toggleFavorite (int row);
    /** Seta para baixo (+1) ou para cima (-1) a partir do arquivo atual: seleciona e carrega. */
    void step (int delta);

    juce::StringArray getVisibleNames() const;
    /** KeyListener da busca e da lista: ↑ ↓ trocam e carregam. */
    bool keyPressed (const juce::KeyPress&, juce::Component*) override;
    using juce::Component::keyPressed;
    juce::ListBox& getList() { return list; }

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void focusOfChildComponentChanged (FocusChangeType) override { repaint(); }   // o anel da lista é desenhado aqui
    void resized() override;

    static constexpr int starWidth = 30, rowHeight = 44;
    static constexpr int headerHeight = 34 + 10 + 26 + 8;   // busca, respiro, abas e respiro antes da lista

private:
    void rebuild();
    void choose (int row);

    // ListBoxModel
    int getNumRows() override { return (int) shown.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void returnKeyPressed (int row) override { choose (row); }
    juce::String getNameForRow (int row) override;   // leitor de tela
    // TextEditor::Listener
    void textEditorTextChanged (juce::TextEditor&) override { rebuild(); }
    // ChangeListener (índice terminou de varrer)
    void changeListenerCallback (juce::ChangeBroadcaster*) override { rebuild(); }
    // Timer: carga atrasada das setas
    void timerCallback() override;

    LibraryIndex& index;
    const LibraryItem::Kind kind;
    std::vector<LibraryItem> all, shown;
    juce::File current, pending;   // pending: escolhido pelas setas, carrega no timer
    bool favoritesOnly = false;

    juce::TextEditor search;
    juce::TextButton folderButton { "Pasta…"_u }, allTab { "Todas" }, favoritesTab { "Favoritas" };
    juce::ListBox list;
    Icons::Cached searchIcon;
    juce::Rectangle<int> searchArea, listArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LibraryBrowser)
};

} // namespace ui
