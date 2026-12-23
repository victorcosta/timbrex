#pragma once

#include "../Icons.h"
#include "../components/IconButton.h"
#include "../PresetSession.h"

namespace ui
{

/** Navegador de presets (DESIGN.md §2 e §4): painel que abre embaixo do seletor da barra superior, sobre toda a janela.
    Busca no topo, lista agrupada (Fábrica, Meus presets e uma seção por subpasta de Presets/), "Salvar como" embaixo.
    Clique ou Enter abre o preset; Esc ou clique fora fecha. A linha selecionada tem a lixeira (também Delete/Backspace
    na lista e clique direito). Quem carrega, salva, exclui e confirma é o editor (callbacks). */
class PresetBrowser final : public juce::Component,
                              private juce::ListBoxModel,
                              private juce::TextEditor::Listener,
                              private juce::KeyListener
{
public:
    explicit PresetBrowser (PresetSession&);

    std::function<void (const PresetSession::Entry&)> onOpenEntry;      // clique ou Enter num preset
    std::function<void (const PresetSession::Entry&)> onConfirmDiscard; // "Descartar e abrir"
    std::function<void (const juce::String& name, const juce::String& folder)> onSave;
    std::function<void()> onNew;
    std::function<void (const PresetSession::Entry&)> onDelete;          // pedido de excluir (o editor confirma)
    std::function<void()> onRestoreFactory;
    std::function<void()> onClose;

    /** Abre embaixo de `anchor` (coordenadas do pai). `saveMode`: o foco vai para o campo do nome. */
    void open (juce::Rectangle<int> anchor, bool saveMode);
    /** Menu do clique direito num preset: "Delete" com ícone de lixeira, como o do cartão do bloco. */
    juce::PopupMenu buildPresetMenu (const PresetSession::Entry&);
    void close();
    bool isOpen() const { return isVisible(); }

    /** Pede confirmação antes de descartar as mudanças e abrir `entry` (nullopt = sem pedido). */
    void setPending (const std::optional<PresetSession::Entry>& entry);
    bool hasPending() const { return pending.has_value(); }
    /** Relê a pasta e refaz a lista (depois de salvar ou excluir), com a seleção no mesmo lugar. */
    void refresh();

    void setSearch (const juce::String& text);
    juce::StringArray getVisibleNames() const;   // só os presets da lista, na ordem
    juce::TextEditor& getNameField() { return nameField; }
    juce::ComboBox& getFolderBox() { return folderBox; }
    juce::TextButton& getSaveButton() { return saveButton; }
    juce::ListBox& getList() { return list; }

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void focusOfChildComponentChanged (FocusChangeType) override { repaint(); }   // o anel da lista é desenhado aqui
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    struct Row { enum Kind { header, item, hint, restore } kind; juce::String text; int entry = -1; };

    bool isSelectable (int row) const;
    void askDelete (const PresetSession::Entry&);

    void rebuild();
    void activate (int row);
    void updateSaveButton();
    void submitSave();
    void fillFolders();
    bool isCurrent (int entryIndex) const;

    // ListBoxModel
    int getNumRows() override { return (int) rows.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void deleteKeyPressed (int row) override;
    juce::Component* refreshComponentForRow (int row, bool selected, juce::Component* existing) override;
    juce::String getNameForRow (int row) override;
    void returnKeyPressed (int row) override { activate (row); }
    void selectedRowsChanged (int lastRowSelected) override;
    // TextEditor::Listener
    void textEditorTextChanged (juce::TextEditor&) override;
    void textEditorReturnKeyPressed (juce::TextEditor&) override;
    void textEditorEscapeKeyPressed (juce::TextEditor&) override { close(); }
    // KeyListener (setas na busca)
    bool keyPressed (const juce::KeyPress&, juce::Component*) override;

    PresetSession& session;
    std::vector<Row> rows;
    std::optional<PresetSession::Entry> pending;
    juce::Point<int> lastPointer;   // na tela: a lista mudar embaixo do ponteiro parado também gera mouseMove
    int lastSelected = -1;

    juce::TextEditor search, nameField;
    juce::ListBox list;
    juce::ComboBox folderBox;
    juce::TextButton newButton { "New" }, saveButton { "Save" }, discardButton { "Discard and open" }, cancelButton { "Cancel" }, openFolderButton { "Open folder" };

    juce::Rectangle<int> anchorBox, panel, searchArea, bannerArea, saveLabelArea, dividerArea, pathArea;
    Icons::Cached searchIcon;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PresetBrowser)
};

} // namespace ui
