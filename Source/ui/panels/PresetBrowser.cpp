#include "PresetBrowser.h"

#include <map>

#include "../LookAndFeel.h"
#include "Text.h"

using namespace Theme;

namespace ui
{

namespace
{
    constexpr int panelWidth = 440, maxPanelHeight = 600, fieldHeight = 34, bannerHeight = 92;
    constexpr int saveBlockHeight = 20 + Space::s + fieldHeight + 6 + 16 + Space::m;   // rodapé, linha, rótulo e respiro

    juce::String folderTitle (const juce::String& folder) { return folder.replace ("/", " / "); }

    /** A lixeira da linha selecionada; o resto da linha continua clicável. */
    struct RowActions final : juce::Component
    {
        RowActions()
        {
            setInterceptsMouseClicks (false, true);
            addAndMakeVisible (trash);
        }

        void resized() override
        {
            trash.setBounds (getLocalBounds().withTrimmedRight (Space::xs).removeFromRight (Size::iconButton).withSizeKeepingCentre (Size::iconButton, Size::iconButton));
        }

        IconButton trash { Icons::Id::trash, "Delete preset" };
    };
}

PresetBrowser::PresetBrowser (PresetSession& s) : session (s), list ("presets", this)
{
    setTitle ("Preset browser");
    setWantsKeyboardFocus (true);
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);   // Tab não sai para o editor por baixo

    search.setTitle ("Search presets");
    search.setFont (font (Type::body));
    search.setIndents (34, 8);
    search.setTextToShowWhenEmpty ("Search presets…"_u, Colours::textSecondary);
    search.addListener (this);
    search.addKeyListener (this);

    nameField.setTitle ("Preset name");
    nameField.setFont (font (Type::body));
    nameField.setIndents (10, 8);
    nameField.setTextToShowWhenEmpty ("Preset name", Colours::textSecondary);
    nameField.addListener (this);

    folderBox.setTitle ("Preset folder");
    folderBox.onChange = [this] { updateSaveButton(); };

    list.setRowHeight (TimbrexLookAndFeel::listRowHeight);
    list.setTitle ("Presets");
    list.addMouseListener (this, true);   // a seleção acompanha o mouse, como num menu

    newButton.setTitle ("New preset");
    newButton.setTooltip ("New preset with an empty chain (Cmd/Ctrl+N)");
    newButton.onClick = [this] { if (onNew) onNew(); };
    saveButton.setColour (juce::TextButton::buttonColourId, Colours::accent);   // botão primário
    saveButton.onClick = [this] { submitSave(); };
    discardButton.setColour (juce::TextButton::buttonColourId, Colours::danger);
    discardButton.setColour (juce::TextButton::textColourOffId, Colours::textOnAccent);
    discardButton.onClick = [this]
    {
        if (const auto entry = pending)
        {
            setPending (std::nullopt);
            if (onConfirmDiscard) onConfirmDiscard (*entry);
        }
    };
    cancelButton.onClick = [this] { setPending (std::nullopt); };
    openFolderButton.setTooltip ("Open your presets folder in Finder/Explorer. Create subfolders there: they show up here.");
    openFolderButton.onClick = [this]
    {
        const auto dir = session.getFolder();
        dir.createDirectory();
        dir.revealToUser();
    };

    for (auto* c : std::initializer_list<juce::Component*> { &search, &newButton, &list, &nameField, &folderBox, &saveButton, &openFolderButton })
        addAndMakeVisible (c);
    addChildComponent (discardButton);
    addChildComponent (cancelButton);
    setVisible (false);
}

// ---------------------------------------------------------------------------
void PresetBrowser::open (juce::Rectangle<int> anchor, bool saveMode)
{
    lastPointer = juce::Desktop::getMousePosition();
    session.scan();
    search.setText ({}, false);
    pending.reset();
    discardButton.setVisible (false);
    cancelButton.setVisible (false);
    fillFolders();

    const auto current = session.getCurrent();
    nameField.setText (current && ! current->isFactory() ? current->name
                       : session.getName() == juce::String::fromUTF8 (PresetSession::untitled) ? juce::String() : session.getName(), false);
    folderBox.setText (current && ! current->isFactory() && current->folder.isNotEmpty() ? current->folder : "My presets", juce::dontSendNotification);
    if (folderBox.getSelectedId() == 0)
        folderBox.setSelectedId (1, juce::dontSendNotification);

    anchorBox = anchor;
    if (getParentComponent() != nullptr)
        setBounds (getParentComponent()->getLocalBounds());
    resized();
    rebuild();
    updateSaveButton();

    setVisible (true);
    toFront (false);
    if (saveMode)
    {
        nameField.grabKeyboardFocus();
        nameField.selectAll();
    }
    else
        search.grabKeyboardFocus();
}

void PresetBrowser::close()
{
    if (! isVisible())
        return;
    setVisible (false);
    pending.reset();
    if (onClose) onClose();
}

void PresetBrowser::setPending (const std::optional<PresetSession::Entry>& entry)
{
    pending = entry;
    discardButton.setVisible (pending.has_value());
    cancelButton.setVisible (pending.has_value());
    resized();
    repaint();
    if (pending)
        cancelButton.grabKeyboardFocus();
}

void PresetBrowser::refresh()
{
    const int row = list.getSelectedRow();
    session.scan();
    fillFolders();
    rebuild();
    updateSaveButton();
    for (int r = juce::jmin (row, (int) rows.size() - 1); r >= 0; --r)   // o que subiu para o lugar, ou o de cima
        if (rows[(size_t) r].kind == Row::item)
            return list.selectRow (r);
}

void PresetBrowser::fillFolders()
{
    const auto keep = folderBox.getText();
    folderBox.clear (juce::dontSendNotification);
    folderBox.addItem ("My presets", 1);
    int id = 2;
    for (const auto& f : session.getUserFolders())
        folderBox.addItem (f, id++);
    folderBox.setText (folderBox.indexOfItemId (1) >= 0 && keep.isNotEmpty() ? keep : "My presets", juce::dontSendNotification);
    if (folderBox.getSelectedId() == 0)
        folderBox.setSelectedId (1, juce::dontSendNotification);
}

// ---------------------------------------------------------------------------
bool PresetBrowser::isCurrent (int entryIndex) const
{
    const auto& cur = session.getCurrent();
    return cur && entryIndex >= 0 && session.getEntries()[(size_t) entryIndex].sameAs (*cur);
}

void PresetBrowser::rebuild()
{
    rows.clear();
    const auto& all = session.getEntries();
    const auto q = search.getText().trim();
    const auto matches = [&] (const PresetSession::Entry& e) { return q.isEmpty() || e.name.containsIgnoreCase (q) || e.folder.containsIgnoreCase (q); };

    std::map<juce::String, std::vector<int>> user;   // pasta -> presets ("" = raiz, vem primeiro)
    std::vector<int> factory;
    bool anyUser = false;
    for (int i = 0; i < (int) all.size(); ++i)
    {
        anyUser = anyUser || ! all[(size_t) i].isFactory();
        if (matches (all[(size_t) i]))
            (all[(size_t) i].isFactory() ? factory : user[all[(size_t) i].folder]).push_back (i);
    }

    const auto listedFactory = std::count_if (all.begin(), all.end(), [] (const PresetSession::Entry& e) { return e.isFactory(); });
    const bool canRestore = q.isEmpty() && listedFactory < PresetSession::numFactory();
    if (! factory.empty() || canRestore)
    {
        rows.push_back ({ Row::header, "Factory" });
        for (int i : factory)
            rows.push_back ({ Row::item, {}, i });
        if (canRestore)
        {
            if (listedFactory == 0)
                rows.push_back ({ Row::hint, "All factory presets were deleted." });
            rows.push_back ({ Row::restore, "Restore factory presets" });
        }
    }
    for (const auto& [folder, items] : user)
    {
        rows.push_back ({ Row::header, folder.isEmpty() ? juce::String ("My presets") : folderTitle (folder) });
        for (int i : items)
            rows.push_back ({ Row::item, {}, i });
    }
    if (q.isEmpty() && ! anyUser)
    {
        rows.push_back ({ Row::header, "My presets" });
        rows.push_back ({ Row::hint, "Your saved presets show up here." });
    }
    if (rows.empty())
        rows.push_back ({ Row::hint, "No presets found." });

    lastSelected = -1;
    list.updateContent();
    list.deselectAllRows();
    int select = -1;
    for (int r = 0; r < (int) rows.size() && select < 0; ++r)   // o atual, ou (na busca) o primeiro resultado
        if (rows[(size_t) r].kind == Row::item && (isCurrent (rows[(size_t) r].entry) || q.isNotEmpty()))
            select = r;
    if (select >= 0)
        list.selectRow (select);
    list.repaint();
}

juce::StringArray PresetBrowser::getVisibleNames() const
{
    juce::StringArray out;
    for (const auto& r : rows)
        if (r.kind == Row::item)
            out.add (session.getEntries()[(size_t) r.entry].name);
    return out;
}

void PresetBrowser::setSearch (const juce::String& text)
{
    search.setText (text, false);   // com notificação o JUCE avisa de forma assíncrona: filtra já
    rebuild();
}

bool PresetBrowser::isSelectable (int row) const
{
    return row >= 0 && row < (int) rows.size() && (rows[(size_t) row].kind == Row::item || rows[(size_t) row].kind == Row::restore);
}

void PresetBrowser::activate (int row)
{
    if (! isSelectable (row))
        return;
    if (rows[(size_t) row].kind == Row::restore)
    {
        if (onRestoreFactory) onRestoreFactory();
        return;
    }
    const auto entry = session.getEntries()[(size_t) rows[(size_t) row].entry];
    if (onOpenEntry)
        onOpenEntry (entry);
}

// ---------------------------------------------------------------------------
// Excluir (TBX-726)
void PresetBrowser::askDelete (const PresetSession::Entry& entry)
{
    list.grabKeyboardFocus();   // a lista é o que sobra depois da pergunta: a linha com a lixeira pode sumir
    if (onDelete)
        onDelete (entry);
}

juce::PopupMenu PresetBrowser::buildPresetMenu (const PresetSession::Entry& entry)
{
    juce::PopupMenu::Item item ("Delete");
    item.setImage (Icons::create (Icons::Id::trash, Colours::textSecondary));
    item.setAction ([safe = juce::Component::SafePointer<PresetBrowser> (this), entry] { if (safe != nullptr) safe->askDelete (entry); });
    juce::PopupMenu menu;
    menu.addItem (std::move (item));
    return menu;
}

void PresetBrowser::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
        return activate (row);
    if (isSelectable (row) && rows[(size_t) row].kind == Row::item)
        buildPresetMenu (session.getEntries()[(size_t) rows[(size_t) row].entry]).showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void PresetBrowser::deleteKeyPressed (int row)
{
    if (isSelectable (row) && rows[(size_t) row].kind == Row::item)
        askDelete (session.getEntries()[(size_t) rows[(size_t) row].entry]);
}

juce::Component* PresetBrowser::refreshComponentForRow (int row, bool selected, juce::Component* existing)
{
    std::unique_ptr<juce::Component> owned (existing);
    if (! selected || row < 0 || row >= (int) rows.size() || rows[(size_t) row].kind != Row::item)
        return nullptr;
    if (owned == nullptr)
        owned = std::make_unique<RowActions>();

    const auto entry = session.getEntries()[(size_t) rows[(size_t) row].entry];
    auto& trash = static_cast<RowActions*> (owned.get())->trash;
    trash.setTitle ("Delete preset " + entry.name);
    trash.setTooltip ("Delete preset (Delete/Backspace)");
    trash.onClick = [this, entry] { askDelete (entry); };
    return owned.release();
}

juce::String PresetBrowser::getNameForRow (int row)
{
    if (row < 0 || row >= (int) rows.size())
        return {};
    const auto& r = rows[(size_t) row];
    return r.kind == Row::item ? session.getEntries()[(size_t) r.entry].name : r.text;
}

void PresetBrowser::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (row < 0 || row >= (int) rows.size())
        return;
    const auto& r = rows[(size_t) row];
    using namespace Theme::Colours;

    if (r.kind == Row::header)
    {
        g.setFont (font (Type::label));
        g.setColour (textSecondary);
        g.drawText (labelText (r.text), Space::m, 6, w - 2 * Space::m, h - 6, juce::Justification::centredLeft, false);
        return;
    }
    if (r.kind == Row::hint)
    {
        g.setFont (font (Type::body));
        g.setColour (textMuted);
        g.drawText (r.text, Space::m, 0, w - 2 * Space::m, h, juce::Justification::centredLeft, false);
        return;
    }
    if (r.kind == Row::restore)
    {
        if (selected)
        {
            g.setColour (bgHover);
            g.fillRoundedRectangle (juce::Rectangle<int> (w, h).toFloat().reduced (2.0f, 1.0f), 8.0f);
        }
        g.setFont (font (Type::value));
        g.setColour (accent);
        g.drawText (r.text, Space::m, 0, w - 2 * Space::m, h, juce::Justification::centredLeft, false);
        return;
    }

    const auto& e = session.getEntries()[(size_t) r.entry];
    const bool highlighted = isCurrent (r.entry) || selected;   // fundo mais claro: texto secundário, não o apagado
    if (isCurrent (r.entry))
        TimbrexLookAndFeel::drawListRow (g, w, h, true);
    else if (selected)
    {
        g.setColour (bgHover);
        g.fillRoundedRectangle (juce::Rectangle<int> (w, h).toFloat().reduced (2.0f, 1.0f), 8.0f);
    }

    auto area = juce::Rectangle<int> (w, h).reduced (Space::m, 0);
    if (selected)
        area.removeFromRight (Size::iconButton);   // a lixeira
    if (search.getText().isNotEmpty())   // resultado de busca: diz de onde veio
    {
        g.setFont (font (Type::small));
        g.setColour (highlighted ? textSecondary : textMuted);
        const auto where = e.isFactory() ? juce::String ("Factory") : e.folder.isEmpty() ? juce::String ("My presets") : folderTitle (e.folder);
        const int tw = juce::GlyphArrangement::getStringWidthInt (font (Type::small), where);
        g.drawText (where, area.removeFromRight (tw), juce::Justification::centredRight, false);
        area.removeFromRight (Space::s);
    }
    g.setFont (font (Type::body));
    g.setColour (textPrimary);
    g.drawFittedText (e.name, area, juce::Justification::centredLeft, 1);
}

void PresetBrowser::selectedRowsChanged (int last)
{
    if (last >= 0 && last < (int) rows.size() && ! isSelectable (last))
    {
        // cabeçalho e dica não são presets: a seleção pula para o próximo (ou anterior, subindo)
        const int dir = last >= lastSelected ? 1 : -1;
        int r = last;
        while (r >= 0 && r < (int) rows.size() && ! isSelectable (r))
            r += dir;
        if (r >= 0 && r < (int) rows.size())
            list.selectRow (r);
        else if (lastSelected >= 0)
            list.selectRow (lastSelected);
        else
            list.deselectAllRows();
        return;
    }
    lastSelected = last;
}

// ---------------------------------------------------------------------------
void PresetBrowser::textEditorTextChanged (juce::TextEditor& te)
{
    if (&te == &search)
        rebuild();
    else
        updateSaveButton();
}

void PresetBrowser::textEditorReturnKeyPressed (juce::TextEditor& te)
{
    if (&te == &nameField)
        submitSave();
    else
        activate (list.getSelectedRow());
}

bool PresetBrowser::keyPressed (const juce::KeyPress& k, juce::Component*)
{
    if (k == juce::KeyPress::downKey || k == juce::KeyPress::upKey)
    {
        list.grabKeyboardFocus();
        if (list.getSelectedRow() < 0)
            for (int r = 0; r < (int) rows.size(); ++r)
                if (isSelectable (r)) { list.selectRow (r); break; }
        return true;
    }
    return false;
}

bool PresetBrowser::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey)
        return close(), true;
    // consumidas: senão sobem ao editor, que excluiria o bloco por baixo do navegador
    return k.isKeyCode (juce::KeyPress::deleteKey) || k.isKeyCode (juce::KeyPress::backspaceKey);
}

void PresetBrowser::updateSaveButton()
{
    const auto folder = folderBox.getSelectedId() <= 1 ? juce::String() : folderBox.getText();
    const auto file = session.targetFile (nameField.getText(), folder);
    saveButton.setEnabled (file != juce::File());
    saveButton.setButtonText (file.existsAsFile() ? "Replace" : "Save");
}

void PresetBrowser::submitSave()
{
    if (! saveButton.isEnabled())
        return;
    const auto folder = folderBox.getSelectedId() <= 1 ? juce::String() : folderBox.getText();
    if (onSave)
        onSave (nameField.getText(), folder);
}

void PresetBrowser::mouseDown (const juce::MouseEvent& e)
{
    if (e.eventComponent == this && ! panel.contains (e.getPosition()))
        close();
}

void PresetBrowser::mouseMove (const juce::MouseEvent& e)
{
    if (e.getScreenPosition() == lastPointer)   // só o ponteiro que anda escolhe: parado, desfaria a seleção do teclado
        return;
    lastPointer = e.getScreenPosition();
    const auto p = e.getEventRelativeTo (&list).getPosition();
    const int row = list.getRowContainingPosition (p.x, p.y);
    if (isSelectable (row) && row != list.getSelectedRow())
        list.selectRow (row, true);
}

// ---------------------------------------------------------------------------
void PresetBrowser::resized()
{
    const int w = juce::jmin (panelWidth, getWidth() - 2 * Space::l);
    const int y = anchorBox.getBottom() + 6;
    panel = { juce::jlimit (Space::l, juce::jmax (Space::l, getWidth() - w - Space::l), anchorBox.getX()), y, w,
              juce::jmax (260, juce::jmin (maxPanelHeight, getHeight() - y - Space::xl)) };

    auto r = panel.reduced (Space::m);
    searchArea = r.removeFromTop (fieldHeight);
    newButton.setBounds (searchArea.removeFromRight (64));
    searchArea.removeFromRight (Space::s);
    search.setBounds (searchArea);
    r.removeFromTop (Space::s);

    bannerArea = {};
    if (pending)
    {
        bannerArea = r.removeFromTop (bannerHeight);
        r.removeFromTop (Space::s);
        auto buttons = bannerArea.reduced (Space::m).removeFromBottom (32);
        discardButton.setBounds (buttons.removeFromLeft (150));
        buttons.removeFromLeft (Space::s);
        cancelButton.setBounds (buttons.removeFromLeft (96));
    }

    auto bottom = r.removeFromBottom (saveBlockHeight);
    auto footer = bottom.removeFromBottom (20);
    bottom.removeFromBottom (Space::s);
    auto row = bottom.removeFromBottom (fieldHeight);
    bottom.removeFromBottom (6);
    saveLabelArea = bottom.removeFromBottom (16);
    dividerArea = juce::Rectangle<int> (panel.getX() + 1, bottom.getBottom() - Space::s, panel.getWidth() - 2, 1);

    saveButton.setBounds (row.removeFromRight (92));
    row.removeFromRight (Space::s);
    folderBox.setBounds (row.removeFromRight (140));
    row.removeFromRight (Space::s);
    nameField.setBounds (row);

    openFolderButton.setBounds (footer.removeFromLeft (juce::GlyphArrangement::getStringWidthInt (font (Type::value), openFolderButton.getButtonText()) + 2 * Space::m + Space::s));
    pathArea = footer.withTrimmedLeft (Space::s);

    list.setBounds (r.withTrimmedBottom (Space::xs));
}

void PresetBrowser::paint (juce::Graphics& g)
{
    using namespace Theme::Colours;

    drawShadow (g, panel.toFloat(), Radius::panel, 0.6f);
    g.setColour (bgRaised);
    g.fillRoundedRectangle (panel.toFloat(), Radius::panel);
    g.setColour (line);
    g.drawRoundedRectangle (panel.toFloat().reduced (0.5f), Radius::panel, 1.0f);

    if (pending)
    {
        g.setColour (bgPanel);
        g.fillRoundedRectangle (bannerArea.toFloat(), Radius::control);
        g.setColour (accent);
        g.drawRoundedRectangle (bannerArea.toFloat().reduced (0.5f), Radius::control, 1.0f);
        g.setFont (font (Type::body));
        g.setColour (textPrimary);
        g.drawFittedText ("“"_u + session.getName() + "” has unsaved changes. Opening “"_u + pending->name + "” discards them."_u,
                          bannerArea.reduced (Space::m).withTrimmedBottom (32 + Space::s), juce::Justification::topLeft, 2);
    }

    g.setColour (line);
    g.fillRect (dividerArea);
    g.setFont (font (Type::label));
    g.setColour (textSecondary);
    g.drawText (labelText ("Save as"), saveLabelArea, juce::Justification::centredLeft, false);

    g.setFont (font (Type::small));
    g.setColour (textMuted);
    g.drawFittedText (session.getFolder().getFullPathName(), pathArea, juce::Justification::centredLeft, 1);
}

void PresetBrowser::paintOverChildren (juce::Graphics& g)
{
    searchIcon.draw (g, Icons::Id::search, Colours::textMuted, juce::Rectangle<float> (16.0f, 16.0f).withCentre ({ (float) searchArea.getX() + 18.0f, (float) searchArea.getCentreY() }));
    if (list.hasKeyboardFocus (true))   // a lista com foco do teclado também mostra o anel (DESIGN.md §7)
        drawFocusRing (g, list.getBounds().toFloat().expanded (2.0f), Radius::control);
}

} // namespace ui
