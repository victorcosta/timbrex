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
    // Caminhos paralelos
    constexpr int pathGap = 16, laneGap = 12, laneLabel = 18, pathAddSize = 28, compactPathsHeight = 176;
    constexpr int lanesHeight = 2 * Size::cardHeightCompact + laneGap;
}

// ---------------------------------------------------------------------------
void ChainView::Strip::paint (juce::Graphics& g)
{
    for (auto* child : getChildren())   // o cabo passa por trás dos cartões: não aparece no cartão desligado (50%)
        if (dynamic_cast<BlockCard*> (child) != nullptr)
            g.excludeClipRegion (child->getBounds().reduced (BlockCard::padding));

    if (! cables.empty())
    {
        g.setColour (Colours::lineStrong);
        for (const auto& c : cables)
            g.fillRect (juce::Rectangle<int> (c.getStart(), c.getEnd()).expanded (0, 1).withHeight (juce::jmax (2, std::abs (c.getEndY() - c.getStartY()))));
        g.setFont (font (Type::value));
        for (const auto& [area, text] : labels)
        {
            if (text == "Dry")
            {
                juce::Path box, dashed;
                box.addRoundedRectangle (area.toFloat().reduced (0.75f), Radius::card);
                const float dashes[] = { 5.0f, 4.0f };
                juce::PathStrokeType (1.0f).createDashedStroke (dashed, box, dashes, 2);
                g.setColour (Colours::bgBase);
                g.fillRoundedRectangle (area.toFloat(), Radius::card);
                g.setColour (Colours::textMuted);
                g.fillPath (dashed);
            }
            g.setColour (Colours::textSecondary);
            g.drawText (text, area, juce::Justification::centred, false);
        }
        return;
    }

    // o "cabo": linha de 2 px no meio, sumindo nas pontas
    const float y = (float) getHeight() * 0.5f - 1.0f;
    juce::ColourGradient cable (Colours::lineStrong.withAlpha (0.0f), 0.0f, y, Colours::lineStrong.withAlpha (0.0f), (float) getWidth(), y, false);
    cable.addColour (0.04, Colours::lineStrong);
    cable.addColour (0.96, Colours::lineStrong);
    g.setGradientFill (cable);
    g.fillRect (0.0f, y, (float) getWidth(), 2.0f);
}

void ChainView::Strip::paintOverChildren (juce::Graphics& g)
{
    if (! dropLine.isEmpty())   // destino do arraste (DESIGN.md §4); por cima, senão o cartão arrastado o cobre
    {
        g.setColour (Colours::accent);
        g.fillRoundedRectangle (dropLine.toFloat(), 1.5f);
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
    const float size = juce::jmin (18.0f, circle.getWidth() * 0.5f);
    plus->drawWithin (g, juce::Rectangle<float> (size, size).withCentre (circle.getCentre()), juce::RectanglePlacement::centred, 1.0f);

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

    add.onClick = [this] { if (onAddRequested) onAddRequested (-1, -1); };
    addMix.setTooltip ("Join the paths to add blocks after them. It starts with path A on the left and path B on the right, so the sound doesn't change.");
    addMix.onClick = [this] { run (path::addMix (processor.getLayout(), processor.apvts)); };
    strip.addChildComponent (addMix);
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
    if (dragging || pointDragged != nullptr)   // o que está sendo arrastado não pode sumir no meio do gesto
        return chain.order;

    if (const auto now = processor.getModel(); ! (now == chain))
    {
        const bool samePaths = now.split.has_value() == chain.split.has_value();
        const bool sameCards = now.order == chain.order;
        chain = now;
        if (! sameCards)
            rebuild();
        rebuildPoints();
        layoutStrip();
        strip.repaint();
        if (! samePaths && onLayoutChanged)
            onLayoutChanged();
    }

    for (auto& e : entries)
        if (const auto kv = keyValueFor (e.id); kv != e.keyValue)
        {
            e.keyValue = kv;
            e.card->setKeyValue (kv);
        }

    PathFlow paths;
    const auto flows = signalFlow (processor.apvts, chain, processor.getTotalNumOutputChannels() == 1, &paths);
    for (size_t i = 0; i < entries.size() && i < flows.size(); ++i)
        if (entries[i].flow != flows[i])
        {
            entries[i].flow = flows[i];
            entries[i].card->setSignalFlow (flows[i]);
        }
    refreshPoints (paths);
    return chain.order;
}

// ---------------------------------------------------------------------------
// Caminhos paralelos (TBX-708)
// ---------------------------------------------------------------------------
void ChainView::rebuildPoints()
{
    const bool paths = chain.split.has_value(), joined = paths && chain.split->joined;
    const auto make = [this] (std::unique_ptr<PathPoint>& p, bool wanted, PathPoint::Kind kind)
    {
        if (! wanted)
            return p.reset();
        if (p != nullptr)
            return;
        p = std::make_unique<PathPoint> (kind);
        p->addMouseListener (this, false);
        if (kind != PathPoint::Kind::split)
        {
            p->onClick = [this] { if (! dragging && onSelect) onSelect (path::mixId); };
            p->onMenu = [this, target = p.get()] { buildMixMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (*target).withDeletionCheck (*this)); };
        }
        if (kind == PathPoint::Kind::split || kind == PathPoint::Kind::mix)
            p->onStep = [this, which = kind == PathPoint::Kind::split ? path::Point::split : path::Point::mix] (int direction) { run (planPoint (which, direction)); };
        strip.addAndMakeVisible (*p);
    };
    make (splitPoint, paths, PathPoint::Kind::split);
    make (mixPoint, joined, PathPoint::Kind::mix);
    make (leftOut, paths && ! joined, PathPoint::Kind::left);
    make (rightOut, paths && ! joined, PathPoint::Kind::right);
    addMix.setVisible (paths && ! joined);
    add.setVisible (! paths || joined);
    for (size_t p = 0; p < 2; ++p)
    {
        if (! paths)
        {
            pathAdd[p].reset();
            continue;
        }
        if (pathAdd[p] != nullptr)
            continue;
        const juce::String name = juce::String ("Add Block to Path ") + (p == 0 ? "A" : "B");
        pathAdd[p] = std::make_unique<AddButton>();
        pathAdd[p]->setTitle (name);
        pathAdd[p]->setTooltip (name);
        pathAdd[p]->onClick = [this, p]
        {
            if (chain.split && onAddRequested)
                onAddRequested (p == 0 ? chain.split->middle : chain.split->to, p == 0 ? ChainModel::pathA : ChainModel::pathB);
        };
        strip.addAndMakeVisible (*pathAdd[p]);
    }
    setSelected (selected);
}

void ChainView::refreshPoints (const PathFlow& flow)
{
    if (! chain.split)
        return;
    const auto text = [this] (const char* suffix) { return decimalPoint (processor.apvts.getParameter (juce::String (path::mixId) + suffix)->getCurrentValueAsText()); };
    const auto levelA = text (".levela"), levelB = text (".levelb"), panA = text (".pana"), panB = text (".panb"), delayA = text (".delaya"), delayB = text (".delayb");
    const auto delayed = [this] (const char* suffix, const juce::String& delay)
    {
        return std::abs (processor.apvts.getRawParameterValue (juce::String (path::mixId) + suffix)->load()) < 0.05f ? juce::String() : " " + delay;
    };
    const bool inverted = processor.apvts.getRawParameterValue (juce::String (path::mixId) + ".invertb")->load() > 0.5f;
    splitPoint->set ({}, false, "Paths A and B get the same signal from here");
    if (mixPoint != nullptr)
    {
        juce::StringArray lines { "A " + levelA, panA, "B " + levelB + (inverted ? " inv" : ""), panB };
        if (delayed (".delaya", delayA).isNotEmpty()) lines.insert (2, "Dly " + delayA);
        if (delayed (".delayb", delayB).isNotEmpty()) lines.add ("Dly " + delayB);
        mixPoint->set (lines, flow.joined,
                       "Path A " + levelA + delayed (".delaya", delayA) + ", " + panA + ". Path B " + levelB + (inverted ? ", inverted" : "") + delayed (".delayb", delayB) + ", " + panB + ". " + (flow.joined ? "Stereo Out" : "Mono Out"));
    }
    // Só cabem duas linhas embaixo do nome: o aviso de mono e o atraso dividem a segunda.
    const auto outLines = [&] (const juce::String& level, bool stereo, const juce::String& delay)
    {
        juce::StringArray lines { level };
        if (stereo || delay.isNotEmpty()) lines.add (delay.isEmpty() ? "to mono" : (stereo ? "mono · "_u : juce::String()) + delay.trim());
        return lines;
    };
    if (leftOut != nullptr)
    {
        leftOut->set (outLines (levelA, flow.a, delayed (".delaya", delayA)), false, "Level " + levelA + delayed (".delaya", delayA) + (flow.a ? ". Stereo path, summed to mono" : ""));
        rightOut->set (outLines (levelB + (inverted ? " inv" : ""), flow.b, delayed (".delayb", delayB)), false, "Level " + levelB + (inverted ? ", inverted" : "") + delayed (".delayb", delayB) + (flow.b ? ". Stereo path, summed to mono" : ""));
    }
}

PathEdit ChainView::planPoint (path::Point point, int steps) const
{
    return path::movePoint (processor.getLayout(), processor.apvts, processor.getScene(), point, steps);
}

void ChainView::run (const PathEdit& planned)
{
    const auto say = [this] (const juce::String& text, bool isError) { if (text.isNotEmpty() && onMessage) onMessage (text, isError); };
    const auto e = processor.withCpu (planned);
    if (! e.changes())
        return say (e.blocked, true);

    const auto go = [this, e, say]
    {
        const auto keep = selected;
        if (! processor.perform (e))
            return say ("The chain changed in the meantime. Try again.", true);
        refresh();
        if (chain.order.contains (keep) || (keep == path::mixId && chain.split))
            setSelected (keep);
        say (e.done + (e.blocked.isNotEmpty() ? (e.done.isEmpty() || e.done.endsWithChar ('.') ? "" : ". ") + e.blocked : juce::String()), false);
    };
    const auto cpu = [this, e, go]
    {
        if (e.cpu.level < budget::Level::confirm || onConfirm == nullptr)
            return go();
        onConfirm (e.cpu, "This change", "Do It Anyway", go);
    };
    if (onMessage)
        onMessage ({}, false);   // a mensagem de antes era sobre outra coisa
    if (e.question.isEmpty() || onAsk == nullptr)
        return cpu();
    onAsk (e.title, e.question.joinIntoString (" "), e.action, cpu);
}

juce::PopupMenu ChainView::buildMixMenu()
{
    juce::PopupMenu menu;
    if (! chain.split)
        return menu;
    const auto act = [this] (PathEdit (*plan) (const ChainLayout&, const path::State&)) { return [this, plan] { run (plan (processor.getLayout(), processor.apvts)); }; };
    if (chain.split->joined)
        menu.addItem ("Remove Mix (A to L, B to R)", act (path::removeMix));
    else
        menu.addItem ("Add Mix", act (path::addMix));
    menu.addSeparator();
    for (const int p : { 0, 1 })
        menu.addItem (juce::String ("Remove Path ") + (p == 0 ? "A" : "B"), [this, p] { run (path::removePath (processor.getLayout(), processor.apvts, p)); });
    return menu;
}

bool ChainView::stepBlock (const juce::String& id, int dx, int dy)
{
    const auto model = processor.getModel();
    const int at = model.order.indexOf (id);
    if (at < 0 || ! model.split)
        return false;
    int segment = model.segmentOf (at);
    const auto size = [&] (int s) { return model.segment (s).size(); };
    int index = model.segment (segment).indexOf (id);
    const bool inPath = segment == ChainModel::pathA || segment == ChainModel::pathB;
    if (dy != 0)
    {
        if (! inPath || (dy < 0) != (segment == ChainModel::pathB))
            return false;
        segment = segment == ChainModel::pathA ? ChainModel::pathB : ChainModel::pathA;
        index = juce::jmin (index, size (segment));
    }
    else if (dx < 0 && index == 0)
    {
        if (segment == ChainModel::before)
            return false;
        segment = segment == ChainModel::after ? ChainModel::pathA : ChainModel::before;
        index = size (segment);
    }
    else if (dx > 0 && index == size (segment) - 1)
    {
        if (segment == ChainModel::after || (inPath && ! model.split->joined))
            return false;
        segment = segment == ChainModel::before ? ChainModel::pathA : ChainModel::after;
        index = 0;
    }
    else
        index += dx;
    auto e = path::moveBlock (processor.getLayout(), processor.apvts, id, segment, index);
    if (e.done.isEmpty())
        e.done = blockDisplayName (id) + ": position " + juce::String (index + 1);
    run (e);
    return true;
}

int ChainView::getWantedHeight() const { return compact ? (chain.split ? compactPathsHeight : 104) : 240; }   // DESIGN.md §2

void ChainView::rebuild()
{
    entries.clear();
    pressed = fileHint = -1;

    for (const auto& id : chain.order)
    {
        Entry e;
        e.id = id;
        e.card = std::make_unique<BlockCard> (blockDisplayName (id), blockStyle (id).category);
        auto* card = e.card.get();
        card->setCompact (compact);
        card->setSelected (id == selected);
        card->onSelect = [this, id] { if (onSelect) onSelect (id); };
        card->onMenu = [this, id, card] { buildBlockMenu (id).showMenuAsync (juce::PopupMenu::Options().withTargetComponent (*card).withDeletionCheck (*this)); };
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
}

void ChainView::setSelected (const juce::String& id)
{
    selected = id;
    for (auto& e : entries)
        e.card->setSelected (e.id == id);
    for (auto* p : { mixPoint.get(), leftOut.get(), rightOut.get() })
        if (p != nullptr)
            p->setSelected (id == path::mixId);
}

void ChainView::setCompact (bool c)
{
    if (c == compact)
        return;
    compact = c;
    strip.cardHeight = compact ? Size::cardHeightCompact : Size::cardHeight;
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
    // com Sync, a figura no lugar do Time ou do Rate, que não valem ("1/4 · 22%")
    const auto* sync = processor.apvts.getParameter (id + ".sync");
    const auto* division = sync != nullptr && sync->getValue() >= 0.5f ? processor.apvts.getParameter (id + ".division") : nullptr;
    juce::StringArray parts;
    for (auto* p : blockParameters (processor, id))
        if (dynamic_cast<juce::AudioParameterBool*> (p) == nullptr && (parts.isEmpty() || p->paramID.endsWith (".mix")))
        {
            const bool replaced = division != nullptr && (p->paramID == id + ".time" || p->paramID == id + ".rate");
            parts.add (decimalPoint ((replaced ? division : p)->getCurrentValueAsText()));
        }
    const auto text = parts.joinIntoString (" · "_u);
    if (typeIdOf (id) == "dreamercab" || typeIdOf (id) == "albuscab") return text.replace (" - ", " · "_u);   // "SM57 · Cap Edge"
    if (typeIdOf (id) == "vocarecab")
        return processor.apvts.getParameter (id + ".setup")->getCurrentValueAsText() + " · "_u
             + processor.apvts.getParameter (id + ".voicing")->getCurrentValueAsText();
    return text;
}

// ---------------------------------------------------------------------------
// "Delete" já é o nome da tecla que exclui o bloco selecionado: o atalho ao lado só repetiria.
juce::PopupMenu ChainView::buildBlockMenu (const juce::String& instanceId)
{
    juce::PopupMenu menu;
    // Uma ação que não dá aparece desativada, com o motivo curto.
    const auto offer = [&] (const juce::String& text, const PathEdit& plan, std::function<PathEdit()> again)
    {
        const bool full = plan.blocked.contains ("in use");
        menu.addItem (text + (full ? " (all " + juce::String (findBlockType (typeIdOf (instanceId))->maxInstances) + " in use)" : juce::String()), plan.changes(), false,
                      [this, again] { run (again()); });
    };
    const auto layout = processor.getLayout();
    const auto& state = processor.apvts;
    const auto id = instanceId;
    const int at = layout.model.order.indexOf (id);
    if (! layout.model.split)
    {
        offer ("Add Parallel Path", path::addPath (layout, state, id, processor.getScene()), [this, id] { return path::addPath (processor.getLayout(), processor.apvts, id, processor.getScene()); });
        offer ("Split to L and R", path::splitToOutputs (layout, state, id, processor.getScene()), [this, id] { return path::splitToOutputs (processor.getLayout(), processor.apvts, id, processor.getScene()); });
        if (at > 0)
            offer ("Run in Parallel with " + blockDisplayName (layout.model.order[at - 1]), path::runInParallel (layout, state, id), [this, id] { return path::runInParallel (processor.getLayout(), processor.apvts, id); });
        menu.addSeparator();
    }
    else if (const int segment = layout.model.segmentOf (at); segment == ChainModel::pathA || segment == ChainModel::pathB)
    {
        const bool inA = segment == ChainModel::pathA;
        const int target = inA ? ChainModel::pathB : ChainModel::pathA;
        const auto move = [this, id, target] { const auto now = processor.getLayout(); return path::moveBlock (now, processor.apvts, id, target, now.model.segment (target).size()); };
        offer (juce::String ("Move to Path ") + (inA ? "B" : "A"), move(), move);
        const auto remove = [this, inA] { return path::removePath (processor.getLayout(), processor.apvts, inA ? 0 : 1); };
        offer (juce::String ("Remove Path ") + (inA ? "A" : "B"), remove(), remove);
        menu.addSeparator();
    }

    juce::PopupMenu::Item item ("Delete");
    item.setImage (Icons::create (Icons::Id::trash, Theme::Colours::textSecondary));
    item.setAction ([this, id] { run (path::removeBlock (processor.getLayout(), processor.apvts, id)); });
    menu.addItem (std::move (item));
    return menu;
}

juce::String ChainView::addBlock (const juce::String& typeId, int index, int segment)
{
    const auto id = processor.addBlock (typeId, index, segment);
    if (id.isEmpty())
    {
        if (onMessage) onMessage ("Couldn't add the block: all instances of this model are in use.", true);
        return {};
    }

    refresh();
    if (chain.split)
        for (const auto& e : entries)
            if (e.id == id)
                viewport.setViewPosition (juce::jmax (0, e.card->getRight() + Space::l - viewport.getWidth()), 0);
    if (! chain.split)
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
    if (! e.mods.isPopupMenu() && (e.originalComponent == splitPoint.get() || e.originalComponent == mixPoint.get()) && e.originalComponent != nullptr)
    {
        pointDragged = static_cast<PathPoint*> (e.originalComponent);
        pointSteps = 0;
        return;
    }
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
    if (pointDragged != nullptr)
    {
        if (! dragging && e.getDistanceFromDragStart() < dragThreshold)
            return;
        dragging = true;
        // Quantos blocos o ponto atravessa: os de fora numa direção, os dos caminhos na outra (de par em par).
        const int x = e.getEventRelativeTo (&strip).x;
        const bool isSplit = pointDragged == splitPoint.get();
        const auto passed = [&] (int segment, bool toLeft)
        {
            int n = 0;
            for (int i = 0; i < chain.order.size(); ++i)
                if (const int centre = entries[(size_t) i].card->getBounds().getCentreX(); chain.segmentOf (i) == segment && (toLeft ? centre > x : centre < x))
                    ++n;
            return n;
        };
        const int left = isSplit ? passed (ChainModel::before, true) : juce::jmax (passed (ChainModel::pathA, true), passed (ChainModel::pathB, true));
        const int right = isSplit ? juce::jmax (passed (ChainModel::pathA, false), passed (ChainModel::pathB, false)) : passed (ChainModel::after, false);
        markSwept (left > 0 ? -left : right);
        return;
    }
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
    if (chain.split)
    {
        const auto at = e.getEventRelativeTo (&strip).getPosition() - grab;
        card.setTopLeftPosition (x, juce::jlimit (0, juce::jmax (0, strip.getHeight() - card.getHeight()), at.y));
        return updatePathDrag();
    }

    // destino: o lugar mais próximo do centro do cartão; a linha fica no vão antes (ou depois) dele
    const int step = Size::cardWidth + cardGap, n = (int) entries.size();
    dragTarget = juce::jlimit (0, n - 1, juce::roundToInt ((float) (card.getBounds().getCentreX() - stripPadding - Size::cardWidth / 2) / (float) step));
    const int slot = dragTarget <= pressed ? dragTarget : dragTarget + 1;
    strip.dropLine = dragTarget == pressed ? juce::Rectangle<int>()
                                           : juce::Rectangle<int> (3, strip.cardHeight - 16).withCentre ({ stripPadding + slot * step - cardGap / 2, strip.getHeight() / 2 });
    strip.repaint();
}

std::pair<int, int> ChainView::placeAt (juce::Point<int> p) const
{
    int segment = ChainModel::before;
    if (p.x > splitPoint->getBounds().getCentreX())
        segment = mixPoint != nullptr && p.x > mixPoint->getBounds().getCentreX() ? ChainModel::after : p.y < strip.getHeight() / 2 ? ChainModel::pathA : ChainModel::pathB;
    int index = 0;
    for (int i = 0; i < chain.order.size(); ++i)
        if (i != pressed && chain.segmentOf (i) == segment && entries[(size_t) i].card->getBounds().getCentreX() < p.x)
            ++index;
    return { segment, index };
}

juce::Rectangle<int> ChainView::dropLineFor (int segment, int index) const
{
    const bool lane = segment == ChainModel::pathA || segment == ChainModel::pathB;
    const int y = strip.getHeight() / 2 + (lane ? (segment == ChainModel::pathA ? -1 : 1) * (Size::cardHeightCompact + laneGap) / 2 : 0);
    // Entre o vizinho da esquerda e o da direita; nas pontas, junto do Split ou do Mix.
    int x = lane ? splitPoint->getRight() + laneLabel : segment == ChainModel::after ? mixPoint->getRight() + pathGap / 2 : stripPadding - pathGap / 2, seen = 0;
    for (int i = 0; i < chain.order.size(); ++i)
        if (i != pressed && chain.segmentOf (i) == segment && seen++ < index)
            x = entries[(size_t) i].card->getRight() - BlockCard::padding + pathGap / 2;
    return juce::Rectangle<int> (3, (lane ? Size::cardHeightCompact : strip.cardHeight) - 16).withCentre ({ x, y });
}

void ChainView::updatePathDrag()
{
    place = placeAt (entries[(size_t) pressed].card->getBounds().getCentre());
    const bool same = place.first == chain.segmentOf (pressed) && place.second == chain.segment (place.first).indexOf (entries[(size_t) pressed].id);
    strip.dropLine = same ? juce::Rectangle<int>() : dropLineFor (place.first, place.second);
    strip.repaint();
}

void ChainView::markSwept (int steps)
{
    if (steps == pointSteps)
        return;
    pointSteps = steps;
    const bool isSplit = pointDragged == splitPoint.get(), outward = isSplit ? steps < 0 : steps > 0;
    const int count = std::abs (steps);
    for (int i = 0; i < chain.order.size(); ++i)
    {
        const int segment = chain.segmentOf (i);
        const bool side = outward ? segment == (isSplit ? ChainModel::before : ChainModel::after) : segment == ChainModel::pathA || segment == ChainModel::pathB;
        const auto line = chain.segment (segment);
        const int at = line.indexOf (chain.order[i]);
        const bool fromEnd = isSplit == outward;   // o Split vem pela direita dos de fora, e pela esquerda dos caminhos
        entries[(size_t) i].card->setFileDropHint (count > 0 && side && (fromEnd ? at >= line.size() - count : at < count));
    }
    if (onMessage && steps != 0)
        onMessage (outward ? "Drop to give each path its own copy" : "Drop to join the matching blocks of both paths", false);
}

void ChainView::mouseUp (const juce::MouseEvent&)
{
    if (pointDragged != nullptr)
    {
        const auto which = pointDragged == splitPoint.get() ? path::Point::split : path::Point::mix;
        const int steps = pointSteps;
        const bool dragged = dragging;
        markSwept (0);
        pointDragged = nullptr;
        // Depois do mouseUp do próprio botão, que ainda pode virar clique.
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<ChainView> (this), which, steps, dragged]
        {
            if (safe == nullptr)
                return;
            if (dragged)
                safe->dragging = false;
            if (dragged && steps != 0)
                safe->run (safe->planPoint (which, steps));
        });
        return;
    }
    if (dragging)
        finishDrag();
    pressed = -1;
}

void ChainView::finishDrag()
{
    const int from = pressed, to = dragTarget;
    dragging = false;
    strip.dropLine = {};
    entries[(size_t) from].card->setDragging (false);
    if (chain.split)
    {
        const auto id = entries[(size_t) from].id;
        layoutStrip();
        strip.repaint();
        auto e = path::moveBlock (processor.getLayout(), processor.apvts, id, place.first, place.second);
        if (e.changes() || e.blocked.isNotEmpty())
            run (e);
        return;
    }

    if (to != from)
    {
        const auto id = entries[(size_t) from].id;
        if (processor.moveBlock (id, to))
        {
            auto moved = std::move (entries[(size_t) from]);
            entries.erase (entries.begin() + from);
            entries.insert (entries.begin() + to, std::move (moved));
            chain.order.move (from, to);   // sem reconstruir os cartões: o refresh seguinte já vê a cadeia igual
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
    strip.cables.clear();
    strip.labels.clear();
    for (size_t i = 0; i < entries.size(); ++i)   // nos caminhos os cartões são sempre os baixos
    {
        const int segment = chain.segmentOf ((int) i);
        entries[i].card->setCompact (compact || segment == ChainModel::pathA || segment == ChainModel::pathB);
    }
    if (chain.split)
        return layoutPaths (viewport.getHeight());

    for (auto& e : entries)
        e.card->setExplicitFocusOrder (0);
    add.setExplicitFocusOrder (0);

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

void ChainView::layoutPaths (int height)
{
    // Duas passadas: a barra de rolagem só tira altura se o conteúdo passar da largura.
    for (int pass = 0, h = height; pass < 2; ++pass)
    {
        strip.cables.clear();
        strip.labels.clear();
        const int middle = h / 2;
        const int laneY[2] { middle - (Size::cardHeightCompact + laneGap) / 2, middle + (Size::cardHeightCompact + laneGap) / 2 };
        int order = 1;   // o Tab segue o sinal: antes, caminho A, caminho B, depois
        const auto place = [&] (juce::Component& c, juce::Rectangle<int> bounds) { c.setBounds (bounds); c.setExplicitFocusOrder (order++); };
        const auto line = [&] (int from, int to, int y) { strip.cables.push_back ({ from, y - 1, to, y - 1 }); };
        const auto card = [&] (int i, int x, int y)
        {
            const auto size = BlockCard::getPreferredSize (compact || y != middle);
            place (*entries[(size_t) i].card, juce::Rectangle<int> (size.x, size.y).withPosition (x - BlockCard::padding, y - size.y / 2));
            return x + Size::cardWidth + pathGap;
        };
        const auto& split = *chain.split;
        int x = stripPadding;
        for (int i = 0; i < split.from; ++i)
            x = card (i, x, middle);
        place (*splitPoint, { x, middle - lanesHeight / 2 - 3, PathPoint::splitWidth, lanesHeight + 6 });
        line (0, x, middle);

        const int lanesFrom = x + PathPoint::splitWidth;
        int ends[2];
        for (int p = 0; p < 2; ++p)
        {
            const int first = p == 0 ? split.from : split.middle, last = p == 0 ? split.middle : split.to;
            strip.labels.push_back ({ { lanesFrom, laneY[p] - 10 - 14, laneLabel, 20 }, p == 0 ? "A" : "B" });
            int at = lanesFrom + laneLabel + Space::xs;
            for (int i = first; i < last; ++i)
                at = card (i, at, laneY[p]);
            if (first == last)
            {
                strip.labels.push_back ({ juce::Rectangle<int> (Size::cardWidth, Size::cardHeightCompact).withPosition (at, laneY[p] - Size::cardHeightCompact / 2), "Dry" });
                at += Size::cardWidth + pathGap;
            }
            place (*pathAdd[(size_t) p], { at - Space::xs, laneY[p] - pathAddSize / 2, pathAddSize, pathAddSize });
            ends[p] = at - Space::xs + pathAddSize + pathGap;
        }
        x = juce::jmax (ends[0], ends[1]);
        line (lanesFrom, x, laneY[0]);
        line (lanesFrom, x, laneY[1]);

        if (split.joined)
        {
            place (*mixPoint, { x, middle - lanesHeight / 2 - 3, PathPoint::mixWidth, lanesHeight + 6 });
            const int from = x + PathPoint::mixWidth;
            x = from + pathGap;
            for (int i = split.to; i < chain.order.size(); ++i)
                x = card (i, x, middle);
            place (add, { x, middle - addSize / 2, addSize, addSize });
            x += addSize;
            line (from, x + stripPadding, middle);
        }
        else
        {
            place (*leftOut, { x, laneY[0] - Size::cardHeightCompact / 2, PathPoint::outWidth, Size::cardHeightCompact });
            place (*rightOut, { x, laneY[1] - Size::cardHeightCompact / 2, PathPoint::outWidth, Size::cardHeightCompact });
            x += PathPoint::outWidth + pathGap;
            place (addMix, { x, middle - 16, 88, 32 });
            x += 88;
        }
        const int width = x + stripPadding;
        strip.setSize (juce::jmax (viewport.getWidth(), width), h);
        if (width <= viewport.getWidth() || h != height)
            break;
        h = height - viewport.getScrollBarThickness();
    }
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
