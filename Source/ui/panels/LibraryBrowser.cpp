#include "LibraryBrowser.h"

#include "../LookAndFeel.h"
#include "../Theme.h"

using namespace Theme;

namespace ui
{

namespace
{
    constexpr int fieldHeight = 34, tabHeight = 26, badgeHeight = 18;

    juce::Path starPath (juce::Rectangle<float> box)
    {
        juce::Path p;
        p.addStar (box.getCentre(), 5, box.getWidth() * 0.21f, box.getWidth() * 0.5f, 0.0f);
        return p;
    }

    void styleTab (juce::TextButton& b)
    {
        b.setClickingTogglesState (false);
        b.setColour (juce::TextButton::buttonColourId, Colours::bgRaised);
        b.setColour (juce::TextButton::buttonOnColourId, Colours::accent);
        b.setColour (juce::TextButton::textColourOffId, Colours::textSecondary);
        b.setColour (juce::TextButton::textColourOnId, Colours::textOnAccent);
    }
}

LibraryBrowser::LibraryBrowser (LibraryIndex& i, LibraryItem::Kind k) : index (i), kind (k), list ({}, this)
{
    const bool captures = kind == LibraryItem::Kind::capture;
    setTitle (captures ? "Biblioteca de capturas" : "Biblioteca de IRs");

    search.setTitle (captures ? "Buscar capturas" : "Buscar IRs");
    search.setFont (font (Type::body));
    search.setIndents (34, 8);
    search.setTextToShowWhenEmpty (captures ? "Buscar capturas…"_u : "Buscar IRs…"_u, Colours::textSecondary);
    search.addListener (this);
    search.addKeyListener (this);

    folderButton.setTooltip ("Escolher a pasta da biblioteca (capturas, IRs e presets). Subpastas entram também."_u);
    folderButton.onClick = [this] { if (onChooseFolder) onChooseFolder(); };

    for (auto* tab : { &allTab, &favoritesTab })
        styleTab (*tab);
    allTab.setToggleState (true, juce::dontSendNotification);
    allTab.onClick = [this] { setFavoritesOnly (false); };
    favoritesTab.onClick = [this] { setFavoritesOnly (true); };

    list.setRowHeight (rowHeight);
    list.setTitle (captures ? "Capturas" : "IRs");
    list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    list.addKeyListener (this);

    for (auto* c : std::initializer_list<juce::Component*> { &search, &folderButton, &allTab, &favoritesTab, &list })
        addAndMakeVisible (c);

    index.addChangeListener (this);
    rebuild();
}

LibraryBrowser::~LibraryBrowser()
{
    index.removeChangeListener (this);
}

// ---------------------------------------------------------------------------
void LibraryBrowser::rebuild()
{
    all = index.getItems (kind);
    shown.clear();
    const auto query = search.getText();
    for (const auto& item : all)
        if ((! favoritesOnly || index.isFavorite (item.file)) && matchesSearch (item, query))
            shown.push_back (item);

    list.updateContent();
    setCurrentFile (current);
}

void LibraryBrowser::setCurrentFile (const juce::File& file)
{
    current = file;
    int row = -1;
    for (size_t i = 0; i < shown.size(); ++i)
        if (shown[i].file == current)
            row = (int) i;
    if (row >= 0 && pending == juce::File())
    {
        list.selectRow (row, true);
        list.scrollToEnsureRowIsOnscreen (row);
    }
    else if (pending == juce::File())
        list.deselectAllRows();
    list.repaint();
    repaint();   // a dica do estado vazio
}

void LibraryBrowser::setSearch (const juce::String& text)
{
    search.setText (text, false);
    rebuild();
}

void LibraryBrowser::setFavoritesOnly (bool only)
{
    favoritesOnly = only;
    allTab.setToggleState (! only, juce::dontSendNotification);
    favoritesTab.setToggleState (only, juce::dontSendNotification);
    rebuild();
}

void LibraryBrowser::toggleFavorite (int row)
{
    if (row < 0 || row >= (int) shown.size())
        return;
    const auto file = shown[(size_t) row].file;
    index.setFavorite (file, ! index.isFavorite (file));
    if (favoritesOnly)
        rebuild();
    else
        list.repaintRow (row);
}

void LibraryBrowser::choose (int row)
{
    if (row < 0 || row >= (int) shown.size())
        return;
    stopTimer();
    pending = juce::File();
    const auto file = shown[(size_t) row].file;
    if (onChoose)
        onChoose (file);   // o painel chama setCurrentFile com o que ficou carregado
    else
        setCurrentFile (file);
}

void LibraryBrowser::step (int delta)
{
    if (shown.empty())
        return;
    const auto from = pending != juce::File() ? pending : current;
    int at = -1;
    for (size_t i = 0; i < shown.size(); ++i)
        if (shown[i].file == from)
            at = (int) i;
    const int next = at < 0 ? (delta > 0 ? 0 : (int) shown.size() - 1) : juce::jlimit (0, (int) shown.size() - 1, at + delta);
    if (next == at)
        return;
    pending = shown[(size_t) next].file;
    list.selectRow (next);   // a seleção anda na hora; a carga espera a tecla parar
    startTimer (120);
}

void LibraryBrowser::timerCallback()
{
    stopTimer();
    const auto file = std::exchange (pending, juce::File());
    if (file == juce::File())
        return;
    if (onChoose)
        onChoose (file);
    else
        setCurrentFile (file);
}

juce::String LibraryBrowser::getNameForRow (int row)
{
    if (row < 0 || row >= (int) shown.size())
        return {};
    const auto& item = shown[(size_t) row];
    juce::StringArray parts { item.name, item.detail, item.badge };
    if (index.isFavorite (item.file)) parts.add ("favorita");
    if (item.file == current)         parts.add ("carregada");
    parts.removeEmptyStrings();
    return parts.joinIntoString (", ");
}

juce::StringArray LibraryBrowser::getVisibleNames() const
{
    juce::StringArray names;
    for (const auto& item : shown)
        names.add (item.name);
    return names;
}

bool LibraryBrowser::keyPressed (const juce::KeyPress& k, juce::Component* from)
{
    if (k == juce::KeyPress::downKey || k == juce::KeyPress::upKey)
    {
        step (k == juce::KeyPress::downKey ? 1 : -1);   // troca e já carrega, para comparar rápido
        return true;
    }
    if (from == &list && k.getTextCharacter() != 0 && juce::CharacterFunctions::toLowerCase (k.getTextCharacter()) == 'f')
    {
        toggleFavorite (list.getSelectedRow());
        return true;
    }
    return false;
}

void LibraryBrowser::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || row < 0 || row >= (int) shown.size())
        return;   // clique direito (Ctrl+clique no Mac) não carrega
    if (e.x < starWidth)
        toggleFavorite (row);
    else if (shown[(size_t) row].file != current)   // clicar no que já está carregado não recarrega
        choose (row);
}

// ---------------------------------------------------------------------------
void LibraryBrowser::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (row < 0 || row >= (int) shown.size())
        return;
    using namespace Theme::Colours;
    const auto& item = shown[(size_t) row];
    TimbrexLookAndFeel::drawListRow (g, w, h, item.file == current);
    if (selected && item.file != current)   // seleção do teclado (setas, Home/End) visível
    {
        g.setColour (bgHover);
        g.fillRoundedRectangle (juce::Rectangle<int> (w, h).toFloat().reduced (2.0f, 1.0f), 8.0f);
    }

    auto area = juce::Rectangle<int> (w, h);
    const auto starBox = area.removeFromLeft (starWidth).toFloat().withSizeKeepingCentre (14.0f, 14.0f).translated (4.0f, 0.0f);
    const auto star = starPath (starBox);
    if (index.isFavorite (item.file))
    {
        g.setColour (accent);
        g.fillPath (star);
    }
    else
    {
        g.setColour (textMuted);
        g.strokePath (star, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved));
    }

    area.removeFromRight (Space::m);
    if (item.badge.isNotEmpty())
    {
        const auto badgeFont = font (Type::label);
        const int bw = juce::GlyphArrangement::getStringWidthInt (badgeFont, item.badge) + 12;
        const auto badge = area.removeFromRight (bw).withSizeKeepingCentre (bw, badgeHeight).toFloat();
        const bool a2 = item.badge == "A2";
        g.setColour (a2 ? accent.withAlpha (0.14f) : bgHover);
        g.fillRoundedRectangle (badge, 4.0f);
        g.setColour (a2 ? accent : textSecondary);
        g.setFont (badgeFont);
        g.drawText (item.badge, badge, juce::Justification::centred, false);
        area.removeFromRight (Space::s);
    }

    area.removeFromLeft (Space::xs);
    auto text = area.withSizeKeepingCentre (area.getWidth(), 34);
    g.setFont (font (Type::body));
    g.setColour (textPrimary);
    g.drawFittedText (item.name, item.detail.isEmpty() ? area : text.removeFromTop (19), juce::Justification::centredLeft, 1);
    g.setFont (font (Type::small));
    g.setColour (item.file == current || selected ? textSecondary : textMuted);   // fundo destacado: 4,5:1 só com o secundário
    g.drawFittedText (item.detail, text, juce::Justification::centredLeft, 1);
}

void LibraryBrowser::paintOverChildren (juce::Graphics& g)
{
    // por cima do campo de busca (filho), como no navegador de presets
    searchIcon.draw (g, Icons::Id::search, Colours::textMuted,
                     juce::Rectangle<float> (16.0f, 16.0f).withCentre ({ (float) searchArea.getX() + 18.0f, (float) searchArea.getCentreY() }));
    if (list.hasKeyboardFocus (true))   // a lista com foco do teclado também mostra o anel (DESIGN.md §7)
        drawFocusRing (g, list.getBounds().toFloat().expanded (2.0f), Radius::control);
}

void LibraryBrowser::paint (juce::Graphics& g)
{
    using namespace Theme::Colours;
    if (! shown.empty())
        return;

    const bool captures = kind == LibraryItem::Kind::capture;
    const auto noun = juce::String (captures ? "captura" : "IR");
    juce::String hint;
    if (index.isScanning() && all.empty())
        hint = "Procurando arquivos na biblioteca…"_u;
    else if (all.empty())
        hint = "Nenhuma " + noun + " em “"_u + index.getFolder().getFileName() + "”. Coloque arquivos "_u
             + (captures ? ".nam" : ".wav ou .aiff") + " nessa pasta (ou em subpastas), ou escolha outra em Pasta…"_u;
    else if (search.getText().isNotEmpty())
        hint = "Nada encontrado para “"_u + search.getText() + "”."_u;
    else
        hint = "Nenhuma favorita ainda. Clique na estrela ao lado de uma " + noun + " para marcar.";

    g.setFont (font (Type::value));
    g.setColour (textSecondary);
    g.drawFittedText (hint, listArea.reduced (Space::m, Space::s).removeFromTop (60), juce::Justification::topLeft, 3);
}

void LibraryBrowser::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (fieldHeight);
    folderButton.setBounds (top.removeFromRight (78));
    top.removeFromRight (Space::s);
    searchArea = top;
    search.setBounds (top);

    r.removeFromTop (10);
    auto tabs = r.removeFromTop (tabHeight);
    for (auto* tab : { &allTab, &favoritesTab })
    {
        const int w = juce::GlyphArrangement::getStringWidthInt (font (Type::value), tab->getButtonText()) + 24;
        tab->setBounds (tabs.removeFromLeft (w));
        tabs.removeFromLeft (6);
    }
    r.removeFromTop (Space::s);
    listArea = r;
    list.setBounds (r);
}

} // namespace ui
