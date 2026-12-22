#include "BlockSelector.h"
#include "../Preferences.h"
#include "../components/PanelKeys.h"

using namespace Theme;

namespace ui
{

namespace
{
    constexpr int headerHeight = 64, categoryWidth = 200, categoryRowHeight = 30, searchMaxWidth = 420;

    bool isArrow (const juce::KeyPress& k)
    {
        return k == juce::KeyPress::leftKey || k == juce::KeyPress::rightKey || k == juce::KeyPress::upKey || k == juce::KeyPress::downKey;
    }
}

// ---------------------------------------------------------------------------
struct BlockSelector::CategoryRow final : juce::Button
{
    CategoryRow (Category c) : juce::Button (categoryName (c)), category (c)
    {
        setTitle (categoryName (c));
        setToggleable (true);   // o leitor de tela anuncia a categoria selecionada
        setWantsKeyboardFocus (true);
    }

    bool keyPressed (const juce::KeyPress& k) override { return (onArrow && isArrow (k) && onArrow (k)) || juce::Button::keyPressed (k); }
    std::function<bool (const juce::KeyPress&)> onArrow;

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.0f, 1.0f);
        if (getToggleState() || over)
        {
            g.setColour (Colours::bgHover);
            g.fillRoundedRectangle (r, Radius::control);
        }
        const auto cat = categoryColour (category);
        auto chip = juce::Rectangle<float> (18.0f, 18.0f).withCentre ({ r.getX() + 10.0f + 9.0f, r.getCentreY() });
        g.setColour (cat.withAlpha (0.16f));
        g.fillRoundedRectangle (chip, 5.0f);
        icon.draw (g, Icons::forCategory (category), cat, chip.reduced (2.0f));

        g.setFont (font (getToggleState() ? Type::bodyStrong : Type::body));
        g.setColour (getToggleState() ? Colours::textPrimary : Colours::textSecondary);
        g.drawText (getButtonText(), getLocalBounds().withTrimmedLeft (10 + 18 + 10), juce::Justification::centredLeft, true);
        if (hasKeyboardFocus (false))
            drawFocusRing (g, r, Radius::control);
    }

    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }

    const Category category;
    Icons::Cached icon;
};

// ---------------------------------------------------------------------------
struct BlockSelector::Tile final : juce::Button
{
    Tile (const Model& m, bool isCurrentModel, bool isAvailable, bool showCategory, const juce::String& usage, const juce::String& budgetText)
        : juce::Button (m.name), model (m), current (isCurrentModel), available (isAvailable), withCategory (showCategory), usageText (usage), warning (budgetText)
    {
        setTitle (m.name + ", " + m.subtitle + ", " + categoryName (m.category));
        // no limite continua alcançável pelo Tab e pelo leitor de tela, que diz por que não dá para escolher
        const bool full = m.used >= m.max;
        const auto note = full ? usageText + ". Delete one to free a slot."
                               : juce::StringArray { usageText, warning.isEmpty() ? warning : warning + " (estimated peak " + estimated (m.budget.peak) + ")" }.joinIntoString (". ").trimCharactersAtStart (". ");
        setDescription (current ? juce::String ("Current") : note);
        setTooltip (available ? juce::String() : note);
        setWantsKeyboardFocus (true);
        setAlpha (available ? 1.0f : 0.45f);
    }

    bool keyPressed (const juce::KeyPress& k) override { return (onArrow && isArrow (k) && onArrow (k)) || juce::Button::keyPressed (k); }
    std::function<bool (const juce::KeyPress&)> onArrow;

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto card = getLocalBounds().toFloat().reduced (0.5f);
        const auto cat = categoryColour (model.category);
        g.setColour (current || over ? Colours::bgHover : (down ? Colours::bgSunken : Colours::bgRaised));
        g.fillRoundedRectangle (card, 8.0f);
        g.setColour (current ? Colours::accent : (over ? Colours::lineStrong : Colours::line));
        g.drawRoundedRectangle (card, 8.0f, current ? 1.5f : 1.0f);

        juce::Path stripe;   // faixa da categoria no topo, como no cartão da cadeia
        stripe.addRoundedRectangle (card.getX() + 1.0f, card.getY() + 1.0f, card.getWidth() - 2.0f, 3.0f, 3.0f, 3.0f, true, true, false, false);
        g.setColour (cat);
        g.fillPath (stripe);

        auto text = getLocalBounds().reduced (12, 0).withTrimmedTop (11);
        g.setFont (font (Type::bodyStrong));
        g.setColour (Colours::textPrimary);
        g.drawText (model.name, text.removeFromTop (19), juce::Justification::centredLeft, true);
        g.setFont (font (Type::small));
        g.setColour (Colours::textMuted);
        auto subtitle = text.removeFromTop (16);
        if (warning.isNotEmpty())   // o aviso divide a altura com o subtítulo, que cede o espaço
            subtitle.removeFromRight (juce::GlyphArrangement::getStringWidthInt (font (Type::small), warning) + Space::s);
        g.drawText (model.subtitle, subtitle, juce::Justification::centredLeft, true);

        const auto corner = getLocalBounds().reduced (12, 8).removeFromBottom (16);
        if (current)
        {
            g.setColour (Colours::accent);
            g.setFont (font (Type::small).boldened());
            g.drawText (juce::String::fromUTF8 ("\xe2\x9c\x93 Current"), corner, juce::Justification::centredRight, false);
        }
        else if (warning.isNotEmpty() && model.used < model.max)
        {
            g.setColour (model.budget.level == budget::Level::warn ? Colours::accent : Colours::danger);
            g.setFont (font (Type::small));
            g.drawText (warning, corner, juce::Justification::centredRight, false);
        }
        else if (withCategory && available)
        {
            g.setColour (cat);
            g.setFont (font (Type::small));
            g.drawText (categoryName (model.category), corner, juce::Justification::centredRight, false);
        }
        else if (usageText.isNotEmpty())
        {
            g.setColour (Colours::textMuted);
            g.setFont (font (Type::small));
            g.drawText (usageText, corner, juce::Justification::centredRight, false);
        }

        if (hasKeyboardFocus (false))
            drawFocusRing (g, card.expanded (2.0f), 10.0f);
    }

    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }

    const Model model;
    const bool current, available, withCategory;
    const juce::String usageText, warning;
};

// ---------------------------------------------------------------------------
std::vector<BlockSelector::Model> BlockSelector::catalog (TimbrexProcessor& processor, const juce::String& currentInstance)
{
    const auto chain = processor.getChain();
    std::vector<Model> out;
    for (const auto& type : blockTypes())
    {
        const auto style = blockStyle (type.id);
        int used = 0;
        for (const auto& id : chain)
            used += typeIdOf (id) == type.id ? 1 : 0;
        out.push_back ({ type.id, juce::String::fromUTF8 (type.displayName), style.subtitle, style.category, used, type.maxInstances,
                        currentInstance.isEmpty() ? processor.checkAdd (type.id) : processor.checkReplace (currentInstance, type.id) });
    }
    return out;
}

bool BlockSelector::matches (const Model& m, const juce::String& q)
{
    const auto t = q.trim();
    return t.isEmpty() || m.name.containsIgnoreCase (t) || categoryName (m.category).containsIgnoreCase (t) || m.subtitle.containsIgnoreCase (t);
}

BlockSelector::BlockSelector (TimbrexProcessor& p, const juce::String& currentInstance, std::optional<Category> initialCategory)
    : processor (p), current (currentInstance), models (catalog (p, currentInstance)), config (p.getCurrentSampleRate(), p.getBlockSize())
{
    blockOverload = Preferences::getBlockOverload();
    setTitle (isChangeMode() ? "Change Model" : "Add Block");
    setWantsKeyboardFocus (true);

    category = isChangeMode() ? blockStyle (current).category : initialCategory.value_or (models.empty() ? Category::dynamics : models.front().category);

    search.setTitle ("Search effects");
    search.setFont (font (Type::body));
    search.setIndents (34, 8);
    search.setTextToShowWhenEmpty ("Search effects...", Colours::textSecondary);
    search.onTextChange = [this] { setQuery (search.getText()); };
    search.onEscapeKey = [this] { close(); };
    search.onReturnKey = [this]   // Enter escolhe o primeiro modelo disponível dos resultados da busca
    {
        if (query.isEmpty())   // sem busca, Enter não adiciona nada (abrir pelo ＋ com Enter e repetir não pode criar bloco)
            return;
        for (const auto& id : getVisibleModels())
            if (isModelEnabled (id)) { choose (id); return; }
    };
    addAndMakeVisible (search);

    closeButton.onClick = [this] { close(); };
    addAndMakeVisible (closeButton);

    categoryView.setViewedComponent (&categoryHolder, false);
    categoryView.setScrollBarsShown (true, false);
    tileView.setViewedComponent (&tileHolder, false);
    tileView.setScrollBarsShown (true, false);
    addAndMakeVisible (categoryView);
    addAndMakeVisible (tileView);

    std::vector<Category> seen;
    for (const auto& m : models)
        if (std::find (seen.begin(), seen.end(), m.category) == seen.end())
            seen.push_back (m.category);
    std::sort (seen.begin(), seen.end());   // na ordem das categorias do tema, como no menu antigo
    for (auto c : seen)
    {
        auto* row = categoryRows.add (new CategoryRow (c));
        row->onClick = [this, c] { selectCategory (c); };
        row->onArrow = [this, row] (const juce::KeyPress& k) { return moveFocus (*row, k); };
        categoryHolder.addAndMakeVisible (row);
    }
    rebuild();
}

BlockSelector::~BlockSelector()
{
    categoryView.setViewedComponent (nullptr, false);
    tileView.setViewedComponent (nullptr, false);
}

const BlockSelector::Model* BlockSelector::find (const juce::String& typeId) const
{
    for (const auto& m : models)
        if (m.typeId == typeId)
            return &m;
    return nullptr;
}

void BlockSelector::refresh()
{
    // O orçamento oscila com a medição: só é refeito quando a cadeia ou o áudio mudam, para os cartões não piscarem nem perderem o foco.
    auto now = catalog (processor, current);
    const std::pair nowConfig { processor.getCurrentSampleRate(), processor.getBlockSize() };
    bool changed = now.size() != models.size() || nowConfig != config;
    for (size_t i = 0; ! changed && i < now.size(); ++i)
        changed = now[i].used != models[i].used;
    if (changed)
    {
        models = std::move (now);
        config = nowConfig;
        rebuild();
    }
}

void BlockSelector::setBlockOverload (bool shouldBlock)
{
    blockOverload = shouldBlock;
    rebuild();
}

void BlockSelector::selectCategory (Category c)
{
    category = c;
    if (query.isNotEmpty())
        search.setText ({}, juce::dontSendNotification);
    query = {};
    rebuild();
}

void BlockSelector::setQuery (const juce::String& q)
{
    query = q.trim();
    if (search.getText().trim() != query)
        search.setText (q, juce::dontSendNotification);
    rebuild();
}

juce::StringArray BlockSelector::getVisibleModels() const
{
    juce::StringArray ids;
    for (const auto& m : models)
        if (query.isNotEmpty() ? matches (m, query) : m.category == category)
            ids.add (m.typeId);
    return ids;
}

bool BlockSelector::isCurrent (const juce::String& typeId) const { return isChangeMode() && typeIdOf (current) == typeId; }

bool BlockSelector::isModelEnabled (const juce::String& typeId) const
{
    const auto* m = find (typeId);
    return m != nullptr && (isCurrent (typeId) || (m->used < m->max && ! (blockOverload && m->budget.level == budget::Level::over)));
}

juce::String BlockSelector::getUsageText (const juce::String& typeId) const
{
    const auto* m = find (typeId);
    return m == nullptr || m->used == 0 ? juce::String() : juce::String (m->used) + " of " + juce::String (m->max) + " in use";
}

juce::String BlockSelector::getBudgetText (const juce::String& typeId) const
{
    const auto* m = find (typeId);
    if (m == nullptr || isCurrent (typeId))
        return {};
    switch (m->budget.level)
    {
        case budget::Level::ok:      return {};
        case budget::Level::warn:    return "Near the CPU limit";
        case budget::Level::confirm: return "May cause dropouts";
        case budget::Level::over:    return blockOverload ? "Blocked above 100%" : "Likely dropouts";
    }
    return {};
}

void BlockSelector::choose (const juce::String& typeId)
{
    if (find (typeId) == nullptr)
        return;
    if (isCurrent (typeId))   // o mesmo modelo: nada muda
    {
        close();
        return;
    }
    if (onChoose)   // também no que não pode ser escolhido: quem abriu diz por quê
        onChoose (typeId);
}

void BlockSelector::close()
{
    if (onClose)
        onClose();
}

void BlockSelector::rebuild()
{
    for (auto* row : categoryRows)
        row->setToggleState (query.isEmpty() && row->category == category, juce::dontSendNotification);

    tiles.clear();
    const bool searching = query.isNotEmpty();
    for (const auto& id : getVisibleModels())
    {
        const auto* m = find (id);
        auto* tile = tiles.add (new Tile (*m, isCurrent (id), isModelEnabled (id), searching, getUsageText (id), getBudgetText (id)));
        tile->onClick = [this, id] { choose (id); };
        tile->onArrow = [this, tile] (const juce::KeyPress& k) { return moveFocus (*tile, k); };
        tileHolder.addAndMakeVisible (tile);
    }
    resized();
    repaint();
}

void BlockSelector::layoutTiles()
{
    const int width = tileView.getWidth() - tileView.getScrollBarThickness();
    columns = juce::jmax (1, (width - 2 * Space::m + gap) / (tileMinWidth + gap));
    const int tileW = (width - 2 * Space::m - (columns - 1) * gap) / columns;
    const int rows = ((int) tiles.size() + columns - 1) / columns;
    tileHolder.setSize (width, juce::jmax (tileView.getHeight(), 2 * Space::m + rows * tileHeight + juce::jmax (0, rows - 1) * gap));
    for (int i = 0; i < tiles.size(); ++i)
        tiles[i]->setBounds (Space::m + (i % columns) * (tileW + gap), Space::m + (i / columns) * (tileHeight + gap), tileW, tileHeight);
}

void BlockSelector::resized()
{
    auto r = getLocalBounds();
    headerArea = r.removeFromTop (headerHeight);
    bodyArea = r;

    auto h = headerArea.reduced (20, 0);
    closeButton.setBounds (h.removeFromRight (Size::iconButton).withSizeKeepingCentre (Size::iconButton, Size::iconButton));
    h.removeFromRight (Space::m);
    searchArea = h.removeFromRight (juce::jmin (searchMaxWidth, h.getWidth() / 2)).withSizeKeepingCentre (juce::jmin (searchMaxWidth, h.getWidth() / 2), 34);
    search.setBounds (searchArea);

    auto body = bodyArea;
    const bool searching = query.isNotEmpty();
    categoryView.setVisible (! searching);
    if (! searching)
    {
        auto col = body.removeFromLeft (categoryWidth);
        categoryView.setBounds (col);
        const int w = col.getWidth() - categoryView.getScrollBarThickness();
        categoryHolder.setSize (w, juce::jmax (col.getHeight(), 2 * Space::s + categoryRows.size() * categoryRowHeight));
        for (int i = 0; i < categoryRows.size(); ++i)
            categoryRows[i]->setBounds (Space::s, Space::s + i * categoryRowHeight, w - 2 * Space::s, categoryRowHeight);
    }
    tileView.setBounds (body);
    layoutTiles();
}

void BlockSelector::paint (juce::Graphics& g)
{
    const auto box = getLocalBounds().toFloat();
    g.setColour (Colours::bgPanel);
    g.fillRoundedRectangle (box, Radius::panel);
    g.setColour (Colours::line);
    g.drawRoundedRectangle (box.reduced (0.5f), Radius::panel, 1.0f);
    g.fillRect (juce::Rectangle<int> (0, headerArea.getBottom(), getWidth(), 1));
    if (query.isEmpty())
        g.fillRect (juce::Rectangle<int> (categoryWidth, bodyArea.getY(), 1, bodyArea.getHeight()));

    auto h = headerArea.reduced (20, 0).withRight (searchArea.getX() - Space::m);
    if (isChangeMode())
    {
        // o cabeçalho do bloco continua (TBX-722): chip da categoria, nome com o chevron virado e a operação embaixo
        const auto style = blockStyle (current);
        const auto cat = categoryColour (style.category);
        const auto chip = h.removeFromLeft (36).withSizeKeepingCentre (36, 36).toFloat();
        g.setColour (cat.withAlpha (0.14f));
        g.fillRoundedRectangle (chip, 9.0f);
        headerIcon.draw (g, Icons::forCategory (style.category), cat, chip.withSizeKeepingCentre (24.0f, 24.0f));
        h.removeFromLeft (14);
        auto text = h.withSizeKeepingCentre (h.getWidth(), 44);
        auto nameRow = text.removeFromTop (26);
        const auto name = blockDisplayName (current);
        g.setFont (font (Type::title));
        g.setColour (Colours::textPrimary);
        const int w = juce::GlyphArrangement::getStringWidthInt (font (Type::title), name);
        g.drawText (name, nameRow.removeFromLeft (w + 2), juce::Justification::centredLeft, false);
        juce::Path chev;   // chevron para cima: o seletor está aberto
        const auto c = nameRow.removeFromLeft (20).toFloat().getCentre();
        chev.startNewSubPath (c.x - 5.0f, c.y + 2.5f);
        chev.lineTo (c.x, c.y - 2.5f);
        chev.lineTo (c.x + 5.0f, c.y + 2.5f);
        g.setColour (Colours::textSecondary);
        g.strokePath (chev, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setFont (font (Type::small));
        g.setColour (Colours::textMuted);
        g.drawText ("Change Model", text, juce::Justification::centredLeft, false);
    }
    else
    {
        g.setFont (font (Type::title));
        g.setColour (Colours::textPrimary);
        g.drawText ("Add Block", h, juce::Justification::centredLeft, false);
    }

    if (tiles.isEmpty())
    {
        g.setFont (font (Type::body));
        g.setColour (Colours::textSecondary);
        g.drawText (getEmptyText(), bodyArea, juce::Justification::centred, false);
    }
}

void BlockSelector::paintOverChildren (juce::Graphics& g)
{
    // por cima do campo de busca (filho), como na biblioteca
    searchIcon.draw (g, Icons::Id::search, Colours::textMuted,
                     juce::Rectangle<float> (16.0f, 16.0f).withCentre ({ (float) searchArea.getX() + 18.0f, (float) searchArea.getCentreY() }));
    // o JUCE esconde o texto do campo vazio quando ele tem o foco; aqui o campo abre com o foco, então o texto vem daqui
    if (search.isEmpty() && search.hasKeyboardFocus (false))
    {
        g.setFont (font (Type::body));
        g.setColour (Colours::textSecondary);
        g.drawText (search.getTextToShowWhenEmpty(), searchArea.withTrimmedLeft (36), juce::Justification::centredLeft, true);
    }
}

void BlockSelector::focusOfChildComponentChanged (FocusChangeType) { repaint(); }

juce::Component* BlockSelector::getTile (const juce::String& typeId) const
{
    for (auto* t : tiles)
        if (t->model.typeId == typeId)
            return t;
    return nullptr;
}

// Setas: ↑/↓ nas categorias (e escolhem a categoria); nos cartões, ←/→/↑/↓ pela grade; ← na 1ª coluna volta às categorias e
// → numa categoria vai ao 1º cartão.
bool BlockSelector::moveFocus (juce::Component& from, const juce::KeyPress& k)
{
    const bool left = k == juce::KeyPress::leftKey, right = k == juce::KeyPress::rightKey, up = k == juce::KeyPress::upKey;
    if (auto* row = dynamic_cast<CategoryRow*> (&from))
    {
        const int i = categoryRows.indexOf (row);
        if (right)
        {
            if (! tiles.isEmpty()) tiles[0]->grabKeyboardFocus();
            return true;
        }
        if (left)
            return true;
        const int next = juce::jlimit (0, categoryRows.size() - 1, i + (up ? -1 : 1));
        auto* target = categoryRows[next];
        selectCategory (target->category);
        target->grabKeyboardFocus();
        return true;
    }
    const int i = tiles.indexOf (dynamic_cast<Tile*> (&from));
    if (i < 0)
        return false;
    if (left && i % columns == 0)
    {
        for (auto* row : categoryRows)
            if (row->getToggleState() && row->isShowing()) { row->grabKeyboardFocus(); return true; }
        return true;
    }
    const int step = left ? -1 : right ? 1 : up ? -columns : columns;
    const int next = i + step;
    if (next >= 0 && next < tiles.size())
    {
        tiles[next]->grabKeyboardFocus();
        tileView.setViewPosition (0, juce::jlimit (0, juce::jmax (0, tileHolder.getHeight() - tileView.getHeight()),
                                                   tiles[next]->getY() - Space::m - juce::jmax (0, tileView.getHeight() - tileHeight - 2 * Space::m) / 2));
    }
    return true;
}

// Escape fecha. As outras teclas sem Cmd/Ctrl param aqui: com o seletor aberto, os atalhos do editor (setas trocam o preset,
// Delete exclui o bloco escondido, T abre o afinador, Espaço liga e desliga) não podem agir por baixo dele.
bool BlockSelector::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        close();
        return true;
    }
    return keepKeysInPanel (*this, key);
}

void BlockSelector::visibilityChanged()
{
    if (isShowing())
        search.grabKeyboardFocus();
}

} // namespace ui
