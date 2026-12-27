#include "ChainView.h"

using namespace Theme;

namespace ui
{

namespace
{
    constexpr int sideColumn = 44;                   // coluna do medidor de entrada; e a do medidor dentro da coluna de saída
    constexpr int outGainGap = Space::m;             // vão entre o knob de volume de saída e o medidor OUT (TBX-312)
    constexpr int cardGap = 28, stripPadding = 24;   // entre cartões e nas pontas (mockup)
    constexpr int addSize = 44;
    constexpr int meterLabelGap = 8, meterLabelHeight = 12;
    constexpr int dragThreshold = 6;                 // px antes de o clique virar arraste
}

// ---------------------------------------------------------------------------
void ChainView::Strip::paint (juce::Graphics& g)
{
    // o "cabo": linha de 2 px no meio, sumindo nas pontas
    const float y = (float) getHeight() * 0.5f - 1.0f;
    juce::ColourGradient cable (Colours::lineStrong.withAlpha (0.0f), 0.0f, y, Colours::lineStrong.withAlpha (0.0f), (float) getWidth(), y, false);
    cable.addColour (0.04, Colours::lineStrong);
    cable.addColour (0.96, Colours::lineStrong);
    g.setGradientFill (cable);
    for (auto* child : getChildren())   // o cabo passa por trás dos cartões: não aparece no cartão desligado (50%)
        if (dynamic_cast<BlockCard*> (child) != nullptr)
            g.excludeClipRegion (child->getBounds().reduced (BlockCard::padding));
    g.fillRect (0.0f, y, (float) getWidth(), 2.0f);
}

void ChainView::Strip::paintOverChildren (juce::Graphics& g)
{
    if (dropLineX >= 0)   // destino do arraste (DESIGN.md §4); por cima, senão o cartão arrastado o cobre
    {
        g.setColour (Colours::accent);
        g.fillRoundedRectangle (juce::Rectangle<float> (3.0f, (float) cardHeight - 16.0f).withCentre ({ (float) dropLineX, (float) getHeight() * 0.5f }), 1.5f);
    }
}

ChainView::AddButton::AddButton() : juce::Button ("Add Block")
{
    setTitle ("Add Block");
    setTooltip ("Add Block");
    setWantsKeyboardFocus (true);
}

void ChainView::AddButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    using namespace Theme::Colours;

    const auto circle = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (down ? bgSunken : bgBase);
    g.fillEllipse (circle);

    juce::Path ring, dashed;
    ring.addEllipse (circle);
    const float dashes[] = { 4.0f, 3.0f };
    juce::PathStrokeType (1.5f).createDashedStroke (dashed, ring, dashes, 2);
    g.setColour (over ? accent : lineStrong);
    g.fillPath (dashed);

    auto plus = Icons::create (Icons::Id::plus, over ? accent : textSecondary);
    plus->drawWithin (g, juce::Rectangle<float> (18.0f, 18.0f).withCentre (circle.getCentre()), juce::RectanglePlacement::centred, 1.0f);

    if (hasKeyboardFocus (false))
        drawFocusRing (g, getLocalBounds().toFloat(), (float) getWidth() * 0.5f);
}

// ---------------------------------------------------------------------------
ChainView::ChainView (TimbrexProcessor& p) : processor (p)
{
    setTitle ("Effects chain");
    viewport.setViewedComponent (&strip, false);
    viewport.setScrollBarsShown (false, true);
    viewport.setWantsKeyboardFocus (false);   // a parada de Tab é cada cartão
    addAndMakeVisible (viewport);
    addAndMakeVisible (inMeter);
    addAndMakeVisible (outMeter);

    // Volume de saída (ParamIDs::outputGain): sempre visível, ao lado do medidor OUT (DESIGN.md §2).
    outGainKnob.setCategory (Category::dynamics);
    if (auto* param = processor.apvts.getParameter (ParamIDs::outputGain))
    {
        outGainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, ParamIDs::outputGain, outGainKnob);
        outGainKnob.textFromValueFunction = [from = outGainKnob.textFromValueFunction] (double v) { return decimalPoint (from (v)); };
        outGainKnob.valueFromTextFunction = [to = outGainKnob.valueFromTextFunction] (const juce::String& t) { return to (t.replaceCharacter (',', '.')); };
        outGainKnob.setDoubleClickReturnValue (true, param->convertFrom0to1 (param->getDefaultValue()));
    }
    addAndMakeVisible (outGainKnob);

    // Tab: medidor de entrada, cartões e ＋, volume de saída, medidor de saída (esquerda para a direita, como o sinal anda)
    inMeter.setExplicitFocusOrder (1);
    viewport.setExplicitFocusOrder (2);
    outGainKnob.setExplicitFocusOrder (3);
    outMeter.setExplicitFocusOrder (4);
    juce::Desktop::getInstance().addFocusChangeListener (this);

    add.onClick = [this] { if (onAddRequested) onAddRequested(); };
    strip.addAndMakeVisible (add);
}

ChainView::~ChainView()
{
    juce::Desktop::getInstance().removeFocusChangeListener (this);
    entries.clear();
    viewport.setViewedComponent (nullptr, false);
}

void ChainView::globalFocusChanged (juce::Component* focused)
{
    if (focused == nullptr || ! strip.isParentOf (focused))
        return;

    const auto r = strip.getLocalArea (focused, focused->getLocalBounds()).expanded (Theme::Space::l, 0);
    auto view = viewport.getViewArea();
    if (r.getX() < view.getX())
        viewport.setViewPosition (r.getX(), 0);
    else if (r.getRight() > view.getRight())
        viewport.setViewPosition (r.getRight() - view.getWidth(), 0);
}

const juce::StringArray& ChainView::refresh()
{
    if (const auto now = processor.getChain(); now != chain && ! dragging)   // o cartão arrastado não pode sumir no meio do gesto
    {
        chain = now;
        rebuild();
    }

    for (auto& e : entries)
        if (const auto kv = keyValueFor (e.id); kv != e.keyValue)
        {
            e.keyValue = kv;
            e.card->setKeyValue (kv);
        }

    if (! dragging)   // no meio do gesto, `entries` ainda está na ordem antiga
    {
        const auto flows = signalFlow (processor.apvts, chain, processor.getTotalNumOutputChannels() == 1);
        for (size_t i = 0; i < entries.size() && i < flows.size(); ++i)
            if (entries[i].flow != flows[i])
            {
                entries[i].flow = flows[i];
                entries[i].card->setSignalFlow (flows[i]);
            }
    }

    return chain;
}

void ChainView::rebuild()
{
    entries.clear();
    pressed = fileHint = -1;

    for (const auto& id : chain)
    {
        Entry e;
        e.id = id;
        e.card = std::make_unique<BlockCard> (blockDisplayName (id), blockStyle (id).category);
        auto* card = e.card.get();
        card->setCompact (compact);
        card->setSelected (id == selected);
        card->onSelect = [this, id] { if (onSelect) onSelect (id); };
        card->addMouseListener (this, true);

        // footswitch <-> "<id>.bypass" (ligado = bypass 0); o parâmetro também muda por automação
        if (auto* param = processor.apvts.getParameter (id + ".bypass"))
        {
            auto& fs = card->getFootswitch();
            e.bypass = std::make_unique<juce::ParameterAttachment> (*param, [&fs] (float v) { fs.setToggleState (v < 0.5f, juce::sendNotificationSync); });
            auto previous = fs.onClick;   // o cartão usa o onClick para a opacidade de desligado
            fs.onClick = [previous, att = e.bypass.get(), &fs]
            {
                if (previous) previous();
                att->setValueAsCompleteGesture (fs.getToggleState() ? 0.0f : 1.0f);
            };
            e.bypass->sendInitialUpdate();
        }

        strip.addAndMakeVisible (card);
        entries.push_back (std::move (e));
    }

    layoutStrip();
}

void ChainView::setSelected (const juce::String& id)
{
    selected = id;
    for (auto& e : entries)
        e.card->setSelected (e.id == id);
}

void ChainView::setCompact (bool c)
{
    if (c == compact)
        return;
    compact = c;
    strip.cardHeight = compact ? Size::cardHeightCompact : Size::cardHeight;
    for (auto& e : entries)
        e.card->setCompact (compact);
    const int meterH = (compact ? 56 : 150) + 2 * Meter::padding;   // 150: a altura padrão do Meter
    inMeter.setSize (inMeter.getWidth(), meterH);
    outMeter.setSize (outMeter.getWidth(), meterH);
    resized();
}

void ChainView::setLevels (float inputPeak, float outputPeak)
{
    // shortcut: o processor só publica pico; o RMS do medidor usa o pico até existir um getter de RMS.
    inMeter.setLevels (inputPeak, inputPeak);
    outMeter.setLevels (outputPeak, outputPeak);
}

juce::String ChainView::keyValueFor (const juce::String& id) const
{
    const auto style = blockStyle (id);
    if (style.fileFilter.isNotEmpty())
    {
        const auto file = processor.getBlockFile (id);
        if (file == juce::File() && processor.getMissingFile (id) != juce::File())
            return "Missing file";   // ADR-005 §9
        return file == juce::File() ? "No " + style.fileNoun : file.getFileNameWithoutExtension();
    }

    // valor do primeiro parâmetro, mais o mix quando houver ("380 ms · 22%")
    juce::StringArray parts;
    for (auto* p : blockParameters (processor, id))
        if (dynamic_cast<juce::AudioParameterBool*> (p) == nullptr && (parts.isEmpty() || p->paramID.endsWith (".mix")))
            parts.add (decimalPoint (p->getCurrentValueAsText()));
    return parts.joinIntoString (" · "_u);
}

// ---------------------------------------------------------------------------
// O texto já é o nome da tecla que exclui o bloco selecionado (Delete/Backspace): o atalho ao lado só repetiria.
juce::PopupMenu ChainView::buildBlockMenu (const juce::String& instanceId)
{
    juce::PopupMenu::Item item ("Delete");
    item.setImage (Icons::create (Icons::Id::trash, Theme::Colours::textSecondary));
    item.setAction ([this, id = instanceId]
    {
        const auto name = blockDisplayName (id);
        if (processor.removeBlock (id) && onMessage)
            onMessage ("Block deleted: " + name, false);
        refresh();
    });
    juce::PopupMenu menu;
    menu.addItem (std::move (item));
    return menu;
}

juce::String ChainView::addBlock (const juce::String& typeId)
{
    const auto id = processor.addBlock (typeId);
    if (id.isEmpty())
    {
        if (onMessage) onMessage ("Couldn't add the block: all instances of this model are in use.", true);
        return {};
    }

    refresh();
    viewport.setViewPosition (strip.getWidth(), 0);   // o novo fica no fim
    if (onSelect) onSelect (id);
    if (onMessage) onMessage ("Block added: " + blockDisplayName (id), false);
    return id;
}

int ChainView::indexOf (const juce::Component* c) const
{
    for (size_t i = 0; i < entries.size(); ++i)
        if (entries[i].card.get() == c || entries[i].card->isParentOf (c))
            return (int) i;
    return -1;
}

void ChainView::mouseDown (const juce::MouseEvent& e)
{
    pressed = -1;
    const int i = indexOf (e.originalComponent);
    if (i < 0)
        return;

    auto& entry = entries[(size_t) i];
    if (e.mods.isPopupMenu())
    {
        // no ponto do clique, como todo menu de contexto: ancorado no cartão, ele saía da folga da sombra (12 px), desalinhado
        buildBlockMenu (entry.id).showMenuAsync (juce::PopupMenu::Options().withMousePosition());
        return;
    }

    if (e.originalComponent != &entry.card->getFootswitch())   // o footswitch só liga/desliga
    {
        pressed = i;
        grab = e.getEventRelativeTo (&strip).getPosition() - entry.card->getPosition();
    }
}

void ChainView::mouseDrag (const juce::MouseEvent& e)
{
    if (pressed < 0 || (! dragging && e.getDistanceFromDragStart() < dragThreshold))
        return;

    if (! dragging)
    {
        dragging = true;
        entries[(size_t) pressed].card->toFront (false);
        juce::Desktop::getInstance().beginDragAutoRepeat (30);   // segue rolando com o mouse parado na borda
    }
    updateDrag (e);
}

void ChainView::updateDrag (const juce::MouseEvent& e)
{
    viewport.autoScroll (e.getEventRelativeTo (&viewport).x, 0, 40, 14);

    auto& card = *entries[(size_t) pressed].card;
    const int x = juce::jlimit (0, juce::jmax (0, strip.getWidth() - card.getWidth()), e.getEventRelativeTo (&strip).x - grab.x);
    card.setTopLeftPosition (x, card.getY());
    card.setDragging (true);   // de novo: o pivô da rotação acompanha o cartão

    // destino: o lugar mais próximo do centro do cartão; a linha fica no vão antes (ou depois) dele
    const int step = Size::cardWidth + cardGap, n = (int) entries.size();
    dragTarget = juce::jlimit (0, n - 1, juce::roundToInt ((float) (card.getBounds().getCentreX() - stripPadding - Size::cardWidth / 2) / (float) step));
    const int slot = dragTarget <= pressed ? dragTarget : dragTarget + 1;
    strip.dropLineX = dragTarget == pressed ? -1 : stripPadding + slot * step - cardGap / 2;
    strip.repaint();
}

void ChainView::mouseUp (const juce::MouseEvent&)
{
    if (dragging)
        finishDrag();
    pressed = -1;
}

void ChainView::finishDrag()
{
    const int from = pressed, to = dragTarget;
    dragging = false;
    strip.dropLineX = -1;
    entries[(size_t) from].card->setDragging (false);

    if (to != from)
    {
        const auto id = entries[(size_t) from].id;
        if (processor.moveBlock (id, to))
        {
            auto moved = std::move (entries[(size_t) from]);
            entries.erase (entries.begin() + from);
            entries.insert (entries.begin() + to, std::move (moved));
            chain.move (from, to);   // sem reconstruir os cartões: o refresh seguinte já vê a cadeia igual
            if (onMessage) onMessage (blockDisplayName (id) + " moved to position " + juce::String (to + 1), false);
        }
        else if (onMessage)
            onMessage ("Couldn't move the block: " + blockDisplayName (id), true);
    }
    layoutStrip();
    strip.repaint();
}

// ---------------------------------------------------------------------------
int ChainView::cardAt (juce::Point<int> inThis) const
{
    const auto p = strip.getLocalPoint (this, inThis);
    for (size_t i = 0; i < entries.size(); ++i)
        if (entries[i].card->getBounds().reduced (BlockCard::padding).contains (p))
            return (int) i;
    return -1;
}

void ChainView::setFileHint (int index)
{
    if (index == fileHint)
        return;
    if (fileHint >= 0 && fileHint < (int) entries.size())
        entries[(size_t) fileHint].card->setFileDropHint (false);
    fileHint = index;
    if (fileHint >= 0)
        entries[(size_t) fileHint].card->setFileDropHint (true);
}

void ChainView::fileDragMove (const juce::StringArray& files, int x, int y)
{
    int hint = cardAt ({ x, y });
    if (hint >= 0)
    {
        const auto style = blockStyle (entries[(size_t) hint].id);
        const bool ok = std::any_of (files.begin(), files.end(), [&] (const auto& f) { return acceptsFile (style, juce::File (f)); });
        if (! ok)
            hint = -1;   // o cartão não aceita este arquivo: sem borda tracejada
    }
    setFileHint (hint);
}

void ChainView::filesDropped (const juce::StringArray& files, int x, int y)
{
    setFileHint (-1);
    const auto say = [this] (const juce::String& text, bool isError) { if (onMessage) onMessage (text, isError); };

    const int i = cardAt ({ x, y });
    if (i < 0)
        return say ("Drop the file onto the Amp (.nam) or the Cab (IR).", true);

    const auto id = entries[(size_t) i].id;
    const auto style = blockStyle (id);
    if (style.fileFilter.isEmpty())
        return say (blockDisplayName (id) + " doesn't take files. Drop a .nam capture on the Amp or an IR on the Cab.", true);

    for (const auto& f : files)
        if (const juce::File file (f); acceptsFile (style, file))
        {
            if (onSelect)
                onSelect (id);   // antes: selecionar fecha a pergunta que estiver aberta
            bool isError = false;
            const auto text = loadFileIntoBlock (processor, id, file, isError, onConfirm, onMessage);
            refresh();
            if (text.isNotEmpty())
                say (text, isError);
            return;
        }

    say (blockDisplayName (id) + " doesn't accept \"" + juce::File (files[0]).getFileName() + "\". Use a "
             + style.fileFilter.replace ("*", {}).replace (";", " or ") + " file.",
        true);
}

// ---------------------------------------------------------------------------
void ChainView::resized()
{
    auto r = getLocalBounds().withTrimmedBottom (1);

    const auto placeMeter = [] (Meter& m, juce::Rectangle<int> column)
    {
        const int h = m.getHeight() + meterLabelGap + meterLabelHeight;
        m.setBounds (juce::Rectangle<int> (m.getWidth(), m.getHeight())
                         .withCentre ({ column.getCentreX(), column.getCentreY() - h / 2 + m.getHeight() / 2 }));
    };
    placeMeter (inMeter, r.removeFromLeft (sideColumn));

    // ponta direita: o knob de volume antes do medidor de saída, na ordem em que o sinal passa por eles
    // coluna estreita: só o disco S e o rótulo "VOLUME" (mais espaço para os cartões; pedido do usuário, TBX-311)
    auto knobSize = outGainKnob.getPreferredSize();
    knobSize.x = juce::jmax (Theme::Size::knobSmall + 2 * Space::m,
                             juce::GlyphArrangement::getStringWidthInt (font (Type::label), labelText (outGainKnob.getName())) + Space::s);
    auto rightColumn = r.removeFromRight (2 * outGainGap + knobSize.x + sideColumn);
    placeMeter (outMeter, rightColumn.removeFromRight (sideColumn));
    outGainKnob.setBounds (juce::Rectangle<int> (knobSize.x, knobSize.y).withCentre (rightColumn.getCentre()));

    viewport.setBounds (r);
    layoutStrip();
}

void ChainView::layoutStrip()
{
    const auto cardSize = BlockCard::getPreferredSize (compact);
    const int step = Size::cardWidth + cardGap;
    const int contentW = stripPadding * 2 + (int) entries.size() * step + addSize;
    const bool scrolls = contentW > viewport.getWidth();
    const int h = viewport.getHeight() - (scrolls ? viewport.getScrollBarThickness() : 0);

    strip.setSize (juce::jmax (viewport.getWidth(), contentW), h);

    int x = stripPadding;
    for (auto& e : entries)
    {
        e.card->setBounds (x - BlockCard::padding, (h - cardSize.y) / 2, cardSize.x, cardSize.y);
        x += step;
    }
    add.setBounds (x, (h - addSize) / 2, addSize, addSize);
}

void ChainView::paint (juce::Graphics& g)
{
    using namespace Theme::Colours;

    g.fillAll (bgBase);

    // brilho âmbar de 6% vindo de baixo (mockup: radial 1200x200 em 50% 120%)
    {
        const auto centre = juce::Point<float> ((float) getWidth() * 0.5f, (float) getHeight() * 1.2f);
        juce::ColourGradient glow (accent.withAlpha (0.06f), centre, accent.withAlpha (0.0f), centre.translated (600.0f * 0.6f, 0.0f), true);
        g.setFillType (juce::FillType (glow).transformed (juce::AffineTransform::scale (1.0f, 200.0f / 1200.0f, centre.x, centre.y)));
        g.fillRect (getLocalBounds());
    }

    g.setColour (line);
    g.fillRect (getLocalBounds().removeFromBottom (1));

    g.setFont (font (Type::label));
    g.setColour (textMuted);
    for (auto [meter, text] : { std::pair { &inMeter, "IN" }, std::pair { &outMeter, "OUT" } })
        g.drawText (text, juce::Rectangle<int> (sideColumn, meterLabelHeight)
                              .withCentre ({ meter->getBounds().getCentreX(), meter->getBottom() + meterLabelGap + meterLabelHeight / 2 }),
                    juce::Justification::centred, false);
}

} // namespace ui
