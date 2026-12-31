#include "CabView.h"

#include "Text.h"
#include "dsp/AlbusCab.h"
#include "dsp/DreamerCab.h"

using namespace Theme;

namespace ui
{

namespace
{
    constexpr int labelHeight = 16, labelGap = 6, columnGap = 20, columnGapSmall = 12;
    constexpr float frontW = 252.0f, frontH = 236.0f;
    constexpr int pointLabelWidth = 88;

    juce::Colour cabColour() { return categoryColour (Category::cabinet); }

    struct MicInfo { const char* name; const char* kind; };
    constexpr MicInfo micInfo[] { { "SM57", "Dynamic" }, { "i5", "Dynamic" }, { "MD421", "Dynamic" }, { "SM7B", "Dynamic" }, { "SM94", "Condenser" }, { "C414", "Condenser" }, { "R121", "Ribbon" } };

    // Onde cada posição fica no falante e onde vai o rótulo
    struct PointInfo { const char* position; const char* label; juce::Point<float> dot, text; };
    const PointInfo pointInfo[] {
        { "Cone Edge", "Cone Edge", { 177, 84 }, { 262, 84 } },   { "Cone", "Cone", { 161, 110 }, { 262, 112 } },
        { "Cap Edge", "Cap Edge", { 148, 126 }, { 262, 140 } },   { "Cap", "Cap", { 126, 135 }, { 262, 168 } },
    };

    int find (const juce::String& mic, const juce::String& position)
    {
        const auto& all = DreamerCab::setups();
        for (size_t i = 0; i < all.size(); ++i)
            if (mic == all[i].mic && position == all[i].position)
                return (int) i;
        return -1;
    }

    /** O que o pacote não confirma fica dito aqui, em vez de suposto no desenho. */
    juce::String help (const juce::String&)
    {
        return "Close to the speaker. The exact distance is not confirmed.";
    }
}

/** Uma opção de um grupo em que só uma vale. Setas passam às vizinhas; Espaço e Enter escolhem. */
class CabView::Choice : public juce::Button
{
public:
    Choice (const juce::String& id, const juce::String& title) : juce::Button (title), choice (id)
    {
        setTitle (title);
        setWantsKeyboardFocus (true);
        setMouseClickGrabsKeyboardFocus (false);   // tocando, Espaço segue ligando e desligando o bloco
    }

    const juce::String choice;
    std::function<void (int)> onArrow;

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::spaceKey)
        {
            triggerClick();
            return true;
        }
        // as quatro setas ficam no grupo: soltas, ← e → trocariam o preset
        const bool back = k == juce::KeyPress::upKey || k == juce::KeyPress::leftKey, on = k == juce::KeyPress::downKey || k == juce::KeyPress::rightKey;
        if (back || on)
        {
            if (onArrow) onArrow (back ? -1 : 1);
            return true;
        }
        return juce::Button::keyPressed (k);
    }

    void focusGained (FocusChangeType cause) override { focusVisible = cause != focusChangedByMouseClick; repaint(); }
    void focusLost (FocusChangeType) override         { focusVisible = false; repaint(); }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        struct Handler final : juce::AccessibilityHandler
        {
            explicit Handler (Choice& c)
                : juce::AccessibilityHandler (c, juce::AccessibilityRole::radioButton, juce::AccessibilityActions().addAction (juce::AccessibilityActionType::press, [&c] { c.triggerClick(); })), button (c) {}
            juce::AccessibleState getCurrentState() const override
            {
                const auto state = juce::AccessibilityHandler::getCurrentState().withCheckable();
                return button.getToggleState() ? state.withChecked() : state;
            }
            juce::String getTitle() const override { return button.getTitle(); }
            juce::String getHelp() const override  { return button.getTooltip(); }
            Choice& button;
        };
        return std::make_unique<Handler> (*this);
    }

protected:
    bool focusVisible = false;
};

class CabView::MicButton final : public Choice
{
public:
    explicit MicButton (const MicInfo& m) : Choice (m.name, juce::String ("Microphone ") + m.name + ", " + juce::String (m.kind).toLowerCase()), kind (m.kind) {}

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const bool on = getToggleState();
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (down ? Colours::bgSunken : over || on ? Colours::bgHover : Colours::bgPanel);
        g.fillRoundedRectangle (r, Radius::control);
        g.setColour (on ? cabColour() : Colours::lineStrong);
        g.drawRoundedRectangle (r, Radius::control, 1.0f);
        auto text = getLocalBounds().reduced (10, 0);
        g.setFont (font (Type::bodyStrong));
        g.setColour (on ? cabColour() : Colours::textPrimary);
        g.drawText (choice, text, juce::Justification::centredLeft, false);
        if (getWidth() >= 150)
        {
            g.setFont (font (Type::small));
            g.setColour (Colours::textSecondary);
            g.drawText (kind, text, juce::Justification::centredRight, false);
        }
        if (focusVisible)
            drawFocusRing (g, getLocalBounds().toFloat(), Radius::control);
    }

private:
    const juce::String kind;
};

class CabView::PointButton final : public Choice
{
public:
    explicit PointButton (const PointInfo& p) : Choice (p.position, juce::String ("Position ") + juce::String (p.position)), info (p) { setTooltip (help (p.position)); }

    const PointInfo& info;

    /** Coordenadas da CabView: o ponto e o centro do rótulo (nos da frente, a borda esquerda). */
    void place (juce::Point<float> dot, juce::Point<float> text)
    {
        const auto labelBox = juce::Rectangle<float> (text.x, text.y - 13.0f, (float) pointLabelWidth, 26.0f);
        const auto box = labelBox.getUnion (juce::Rectangle<float> (24.0f, 24.0f).withCentre (dot)).getSmallestIntegerContainer();
        setBounds (box);
        at = dot - box.getPosition().toFloat();
        label = labelBox - box.getPosition().toFloat();
        repaint();
    }

    bool hitTest (int x, int y) override
    {
        const juce::Point<float> p ((float) x, (float) y);
        return p.getDistanceFrom (at) <= 9.0f || label.contains (p);   // evita os pontos vizinhos se sobreporem na janela estreita; o rótulo mantém a área grande
    }

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const bool on = getToggleState();
        const auto to = label.getPosition().translated (-2.0f, label.getHeight() * 0.5f);
        g.setColour (on ? cabColour() : Colours::lineStrong);
        g.drawLine ({ at, to }, 1.0f);
        const float r = on ? 7.0f : 5.0f;
        const auto dot = juce::Rectangle<float> (2.0f * r, 2.0f * r).withCentre (at);
        g.setColour (on ? cabColour() : Colours::bgPanel);
        g.fillEllipse (dot);
        g.setColour (on || over ? Colours::textPrimary : Colours::textSecondary);
        g.drawEllipse (dot, 1.5f);
        g.setFont (font (on ? Type::bodyStrong : Type::value));
        g.setColour (on ? cabColour() : over ? Colours::textPrimary : Colours::textSecondary);
        g.drawText (info.label, label.reduced (4.0f, 0.0f), juce::Justification::centredLeft, false);
        if (focusVisible)
            drawFocusRing (g, label, Radius::control);
    }

private:
    juce::Point<float> at;
    juce::Rectangle<float> label;
};

// ---------------------------------------------------------------------------
CabView::CabView (juce::RangedAudioParameter& setup)
{
    setTitle ("Microphone and position");
    for (const auto& m : micInfo)
    {
        auto* b = mics.add (new MicButton (m));
        b->onClick = [this, b] { pickMic (b->choice); };
        b->onArrow = [this] (int by) { step (true, by); };
        addAndMakeVisible (b);
    }
    for (const auto& p : pointInfo)
    {
        auto* b = points.add (new PointButton (p));
        b->onClick = [this, b] { pickPosition (b->choice); };
        b->onArrow = [this] (int by) { step (false, by); };
        addChildComponent (b);
    }
    attachment = std::make_unique<juce::ParameterAttachment> (setup, [this] (float v) { show (juce::roundToInt (v)); });
    attachment->sendInitialUpdate();
}

CabView::~CabView() = default;

juce::String CabView::getMic() const      { return DreamerCab::setups()[(size_t) index].mic; }
juce::String CabView::getPosition() const { return DreamerCab::setups()[(size_t) index].position; }
juce::String CabView::getPlacement() const { return "Close mic"; }

void CabView::show (int newIndex)
{
    index = juce::jlimit (0, DreamerCab::numIrs - 1, newIndex);
    for (auto* b : mics)
        b->setToggleState (b->choice == getMic(), juce::dontSendNotification);
    for (auto* b : points)
    {
        b->setVisible (find (getMic(), b->choice) >= 0);
        b->setToggleState (b->choice == getPosition(), juce::dontSendNotification);
        if (b->getToggleState()) b->toFront (false);
    }
    repaint();
    if (onChange) onChange();
}

void CabView::set (int newIndex)
{
    if (newIndex >= 0 && newIndex != index)
        attachment->setValueAsCompleteGesture ((float) newIndex);   // um gesto: um desfazer, e entra na cena atual
}

void CabView::pickPosition (const juce::String& position) { set (find (getMic(), position)); }

void CabView::pickMic (const juce::String& mic)
{
    for (const auto& position : { getPosition(), juce::String ("Cap Edge") })
        if (const int i = find (mic, position); i >= 0)
            return set (i);
    const auto& all = DreamerCab::setups();
    set ((int) (std::find_if (all.begin(), all.end(), [&] (const auto& s) { return mic == s.mic; }) - all.begin()));
}

void CabView::step (bool forMics, int by)
{
    std::vector<Choice*> shown;
    for (auto* b : forMics ? mics : points)
        if (b->isVisible())
            shown.push_back (b);
    const auto now = std::find_if (shown.begin(), shown.end(), [] (auto* b) { return b->getToggleState(); });
    const int to = juce::jlimit (0, (int) shown.size() - 1, (int) (now - shown.begin()) + by);
    auto* target = shown[(size_t) to];
    forMics ? pickMic (target->choice) : pickPosition (target->choice);
    target->grabKeyboardFocus();
}

void CabView::resized()
{
    auto r = getLocalBounds();
    const bool narrow = getWidth() < 650;
    const int gap = narrow ? columnGapSmall : columnGap;
    auto list = r.removeFromLeft (narrow ? 104 : 190).withTrimmedTop (labelHeight + labelGap);
    const int rowGap = 4, rowHeight = juce::jmin (30, (list.getHeight() - 6 * rowGap) / 7);
    for (auto* b : mics)
    {
        b->setBounds (list.removeFromTop (rowHeight));
        list.removeFromTop (rowGap);
    }
    r.removeFromLeft (gap);
    r.removeFromTop (labelHeight + labelGap);

    const float scale = juce::jlimit (0.5f, 1.25f, juce::jmin ((float) r.getHeight() / frontH, ((float) r.getWidth() - pointLabelWidth - 10.0f) / frontW));
    frontScale = scale;
    frontArea = juce::Rectangle<float> (frontW * scale, frontH * scale).withCentre (r.toFloat().getCentre());
    for (auto* c : points)
    {
        auto* b = static_cast<PointButton*> (c);
        const auto dot = frontArea.getPosition() + b->info.dot * scale;
        const auto text = juce::Point<float> (frontArea.getRight() + 8.0f,
                                              frontArea.getY() + 135.0f * scale + (b->info.text.y - 126.0f) * juce::jmax (scale, 0.93f));
        b->place (dot, text);
    }
}

void CabView::paint (juce::Graphics& g)
{
    using namespace Theme::Colours;
    const auto cone = cabColour().withMultipliedBrightness (0.42f).withMultipliedSaturation (0.8f), cap = cabColour().withMultipliedBrightness (0.58f).withMultipliedSaturation (0.8f);
    g.setFont (font (Type::label));
    g.setColour (textSecondary);
    const auto heading = [&] (const char* text, float x) { g.drawText (labelText (text), juce::Rectangle<float> (x, 0.0f, 160.0f, (float) labelHeight), juce::Justification::centredLeft, false); };
    heading ("Microphone", 0.0f);
    heading ("Position", frontArea.getX());

    // de frente: o combo, a tela e o falante
    {
        juce::Graphics::ScopedSaveState save (g);
        g.addTransform (juce::AffineTransform::scale (frontScale).translated (frontArea.getPosition()));
        const auto box = [&] (juce::Rectangle<float> r, float radius, juce::Colour fill, juce::Colour edge) { g.setColour (fill); g.fillRoundedRectangle (r, radius); g.setColour (edge); g.drawRoundedRectangle (r, radius, 1.0f); };
        const auto disc = [&] (float radius) { return juce::Rectangle<float> (2.0f * radius, 2.0f * radius).withCentre ({ 126.0f, 135.0f }); };
        box ({ 1.0f, 1.0f, 250.0f, 234.0f }, 10.0f, bgRaised, lineStrong);
        box ({ 14.0f, 14.0f, 224.0f, 26.0f }, 4.0f, bgSunken, line);
        g.setColour (lineStrong);
        for (int i = 0; i < 6; ++i) g.fillEllipse (29.0f + 22.0f * (float) i, 22.0f, 10.0f, 10.0f);
        box ({ 14.0f, 48.0f, 224.0f, 176.0f }, 4.0f, bgBase, line);
        g.setColour (bgRaised);   g.fillEllipse (disc (82.0f));
        g.setColour (lineStrong); g.drawEllipse (disc (82.0f), 2.0f);
        g.setColour (cone);       g.fillEllipse (disc (74.0f));
        g.setColour (cap.withAlpha (0.6f));
        for (const float radius : { 66.0f, 58.0f, 50.0f, 42.0f }) g.drawEllipse (disc (radius), 1.0f);
        g.setColour (cap);        g.fillEllipse (disc (24.0f));
    }

}

// ---------------------------------------------------------------------------
// Vocare Cab (TBX-753)

namespace
{
    constexpr int vocareLabelH = 16, vocareLabelGap = 6, vocareRowGap = 4, vocareColGap = 12;
    constexpr int vocareMicH = 28, vocareMicHSmall = 26, vocareVoiceH = 36, vocareVoiceW = 200, vocareVoiceWSmall = 160;

    juce::String micKind (const juce::String& name)
    {
        if (name == "SM57") return "Dynamic";
        if (name == "121" || name == "160") return "Ribbon";
        if (name == "SR25" || name == "TF51") return "Condenser";
        return {};
    }

    bool isBlend (const juce::String& name) { return name.contains (" + "); }

    juce::StringArray choiceNames (juce::RangedAudioParameter& p)
    {
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (&p))
            return c->choices;
        return {};
    }
}

VocareCabView::VocareCabView (juce::RangedAudioParameter& setup, juce::RangedAudioParameter& voicing)
    : setupNames (choiceNames (setup)), voicingNames (choiceNames (voicing))
{
    setTitle ("Microphone, blend and voicing");
    setInterceptsMouseClicks (false, true);   // no compacto, a área vazia cobre a coluna dos knobs; só os botões recebem clique
    for (int i = 0; i < setupNames.size(); ++i)
    {
        const auto& name = setupNames[i];
        const bool blend = isBlend (name);
        const auto kind = blend ? juce::String() : micKind (name);
        const auto title = blend ? "Blend " + name
                                 : "Microphone " + name + (kind.isEmpty() ? juce::String() : ", " + kind.toLowerCase());
        auto* b = (blend ? blends : mics).add (new OptionButton (title, name, kind, cabColour()));
        b->onClick = [this, i] { pickSetup (i); };
        b->onArrow = [this, blend] (int by) { OptionButton::step (blend ? blends : mics, by); };
        addAndMakeVisible (b);
    }
    for (int i = 0; i < voicingNames.size(); ++i)
    {
        const auto& name = voicingNames[i];
        auto* b = voices.add (new OptionButton ("Voicing " + name, name, {}, cabColour()));
        if (name == "EQ")
            b->setTooltip ("EQ is brighter and more polished.");
        b->onClick = [this, i] { pickVoicing (i); };
        b->onArrow = [this] (int by) { OptionButton::step (voices, by); };
        addAndMakeVisible (b);
    }
    note.setText ("EQ is brighter and more polished.", juce::dontSendNotification);
    note.setFont (font (Type::small));
    note.setColour (juce::Label::textColourId, Colours::textMuted);
    note.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (note);

    setupAttachment = std::make_unique<juce::ParameterAttachment> (setup, [this] (float v) { showSetup (juce::roundToInt (v)); });
    voicingAttachment = std::make_unique<juce::ParameterAttachment> (voicing, [this] (float v) { showVoicing (juce::roundToInt (v)); });
    setupAttachment->sendInitialUpdate();
    voicingAttachment->sendInitialUpdate();
}

VocareCabView::~VocareCabView() = default;

void VocareCabView::setCompactRightColumn (int width)
{
    if (compactRightWidth != width)
    {
        compactRightWidth = width;
        resized();
        repaint();
    }
}

juce::String VocareCabView::getSetup() const
{
    return juce::isPositiveAndBelow (setupIndex, setupNames.size()) ? setupNames[setupIndex] : juce::String();
}

juce::String VocareCabView::getVoicing() const
{
    return juce::isPositiveAndBelow (voicingIndex, voicingNames.size()) ? voicingNames[voicingIndex] : juce::String();
}

juce::String VocareCabView::getPlacement() const { return isBlend (getSetup()) ? "Blend" : "Single mic"; }

void VocareCabView::showSetup (int newIndex)
{
    setupIndex = juce::jlimit (0, juce::jmax (0, setupNames.size() - 1), newIndex);
    const auto name = getSetup();
    for (auto* b : mics)   b->setToggleState (b->face == name, juce::dontSendNotification);
    for (auto* b : blends) b->setToggleState (b->face == name, juce::dontSendNotification);
    repaint();
    if (onChange) onChange();
}

void VocareCabView::showVoicing (int newIndex)
{
    voicingIndex = juce::jlimit (0, juce::jmax (0, voicingNames.size() - 1), newIndex);
    const auto name = getVoicing();
    for (auto* b : voices)
        b->setToggleState (b->face == name, juce::dontSendNotification);
    if (onChange) onChange();
}

void VocareCabView::pickSetup (int index)
{
    if (index >= 0 && index != setupIndex)
        setupAttachment->setValueAsCompleteGesture ((float) index);
}

void VocareCabView::pickVoicing (int index)
{
    if (index >= 0 && index != voicingIndex)
        voicingAttachment->setValueAsCompleteGesture ((float) index);
}

void VocareCabView::resized()
{
    auto r = getLocalBounds();
    auto voiceArea = compactRightWidth > 0 ? r.removeFromRight (compactRightWidth) : juce::Rectangle<int>();
    if (compactRightWidth > 0)
        r.removeFromRight (Space::l);

    const bool narrow = r.getWidth() < 520;
    const int rowH = narrow ? vocareMicHSmall : vocareMicH;
    auto caps = r.removeFromLeft (juce::jmin (r.getWidth(), narrow ? 280 : 520));
    const int colW = (caps.getWidth() - vocareColGap) / 2;
    auto left = caps.removeFromLeft (colW).withTrimmedTop (vocareLabelH + vocareLabelGap);
    caps.removeFromLeft (vocareColGap);
    auto right = caps.withTrimmedTop (vocareLabelH + vocareLabelGap);
    for (auto* b : mics)
    {
        b->setBounds (left.removeFromTop (rowH));
        left.removeFromTop (vocareRowGap);
    }
    for (auto* b : blends)
    {
        b->setBounds (right.removeFromTop (rowH));
        right.removeFromTop (vocareRowGap);
    }

    if (compactRightWidth > 0)
    {
        voiceArea.removeFromTop (vocareLabelH + vocareLabelGap);
        const int gap = Space::s, width = (voiceArea.getWidth() - gap) / 2;
        for (int i = 0; i < voices.size(); ++i)
        {
            voices[i]->setBounds (voiceArea.removeFromLeft (width).removeFromTop (vocareVoiceH));
            if (i == 0) voiceArea.removeFromLeft (gap);
        }
        note.setVisible (false);
        note.setBounds ({});
    }
    else
    {
        r.removeFromLeft (narrow ? vocareColGap : 20);
        auto eq = r.removeFromLeft (juce::jmin (r.getWidth(), narrow ? vocareVoiceWSmall : vocareVoiceW));
        eq.removeFromTop (vocareLabelH + vocareLabelGap);
        for (auto* b : voices)
        {
            b->setBounds (eq.removeFromTop (vocareVoiceH).withWidth (eq.getWidth()));
            eq.removeFromTop (Space::s);
        }
        note.setVisible (true);
        note.setBounds (eq.removeFromTop (32));
    }
}

void VocareCabView::paint (juce::Graphics& g)
{
    g.setFont (font (Type::label));
    g.setColour (Colours::textSecondary);
    const auto heading = [&] (const char* text, juce::Component* first)
    {
        if (first == nullptr) return;
        g.drawText (labelText (text), juce::Rectangle<int> (first->getX(), 0, first->getWidth(), vocareLabelH), juce::Justification::centredLeft, false);
    };
    heading ("Microphone", mics.isEmpty() ? nullptr : mics.getFirst());
    heading ("Blend", blends.isEmpty() ? nullptr : blends.getFirst());
    heading ("Voicing", voices.isEmpty() ? nullptr : voices.getFirst());
}

// ---------------------------------------------------------------------------
// Albus Cab (TBX-754)

const std::array<AlbusCabView::Card, 2> AlbusCabView::cards { { { "G12-65", "4x12 closed back", "Celestion", 4, 0, 1 }, { "EVM12L", "1x12 ported", "Electro-Voice", 1, 1, 3 } } };

namespace
{
    constexpr int albusCardGap = 16, albusPad = 14, albusMicH = 32, albusMicGap = 5;

    struct CardAreas { juce::Rectangle<int> picture, name, kind, label, mics; };
    CardAreas areasOf (juce::Rectangle<int> card)
    {
        CardAreas a;
        auto r = card.reduced (albusPad);
        const int side = juce::jmin (r.getHeight(), r.getWidth() * 178 / 364);
        a.picture = r.removeFromLeft (side).withSizeKeepingCentre (side, side);
        r.removeFromLeft (albusPad);
        a.name = r.removeFromTop (20);
        a.kind = r.removeFromTop (18);
        r.removeFromTop (12);
        a.label = r.removeFromTop (16);
        r.removeFromTop (6);
        a.mics = r;
        return a;
    }
}

AlbusCabView::AlbusCabView (juce::RangedAudioParameter& setup)
{
    setTitle ("Speaker and microphone");
    jassert (choiceNames (setup).size() == AlbusCab::numIrs);
    for (int i = 0; i < AlbusCab::numIrs; ++i)
    {
        const auto& s = AlbusCab::setups[(size_t) i];
        const juce::String mic (s.mic), kind (mic == "N22" ? "Ribbon" : mic == "Both mics" ? "SM57 + N22" : "Dynamic");
        auto* b = options.add (new OptionButton (juce::String (s.speaker) + ", " + mic + ", " + kind, mic, kind, cabColour()));
        b->onClick = [this, i] { pick (i); };
        b->onArrow = [this] (int by) { OptionButton::step (options, by); };
        addAndMakeVisible (b);
    }
    attachment = std::make_unique<juce::ParameterAttachment> (setup, [this] (float v)
    {
        index = juce::jlimit (0, AlbusCab::numIrs - 1, juce::roundToInt (v));
        lastMic[(size_t) card()] = index;
        for (int i = 0; i < options.size(); ++i)
            options[i]->setToggleState (i == index, juce::dontSendNotification);
        repaint();
        if (onChange) onChange();
    });
    attachment->sendInitialUpdate();
}

AlbusCabView::~AlbusCabView() = default;

juce::String AlbusCabView::getMic() const { return AlbusCab::setups[(size_t) index].mic; }

void AlbusCabView::pick (int setup)
{
    if (setup != index)
        attachment->setValueAsCompleteGesture ((float) setup);
}

void AlbusCabView::pickSpeaker (int which)
{
    if (which != card())
        pick (lastMic[(size_t) which]);
}

void AlbusCabView::mouseUp (const juce::MouseEvent& e)
{
    for (size_t c = 0; c < cards.size(); ++c)
        if (cardBounds[c].contains (e.getPosition()) && e.mouseWasClicked() && ! e.mods.isPopupMenu())
            pickSpeaker ((int) c);
}

void AlbusCabView::resized()
{
    const int width = juce::jmin (392, (getWidth() - albusCardGap) / 2), height = juce::jmin (276, getHeight());
    juce::Rectangle<int> row (0, (getHeight() - height) / 2, 2 * width + albusCardGap, height);
    for (size_t c = 0; c < cards.size(); ++c)
    {
        cardBounds[c] = row.removeFromLeft (width);
        row.removeFromLeft (albusCardGap);
        auto mics = areasOf (cardBounds[c]).mics;
        for (int i = 0; i < cards[c].count; ++i)
        {
            options[cards[c].first + i]->setBounds (mics.removeFromTop (albusMicH));
            mics.removeFromTop (albusMicGap);
        }
    }
}

void AlbusCabView::paint (juce::Graphics& g)
{
    const auto cone = cabColour().withMultipliedBrightness (0.42f).withMultipliedSaturation (0.8f), cap = cabColour().withMultipliedBrightness (0.58f).withMultipliedSaturation (0.8f);
    for (size_t c = 0; c < cards.size(); ++c)
    {
        const bool on = (int) c == card();
        const auto box = cardBounds[c].toFloat().reduced (0.5f);
        g.setColour (Colours::bgRaised);
        g.fillRoundedRectangle (box, Radius::card);
        g.setColour (on ? cabColour() : Colours::line);
        g.drawRoundedRectangle (box, Radius::card, 1.0f);

        const auto a = areasOf (cardBounds[c]);
        {   // a caixa de frente, na escala do desenho da maquete (178 x 178); apagada quando não é a que soa
            const juce::Graphics::ScopedSaveState saved (g);
            g.addTransform (juce::AffineTransform::scale ((float) a.picture.getWidth() / 178.0f).translated (a.picture.getTopLeft().toFloat()));
            g.setOpacity (1.0f);
            const float alpha = on ? 1.0f : 0.55f;
            const auto ink = [&] (juce::Colour colour) { g.setColour (colour.withMultipliedAlpha (alpha)); };
            ink (Colours::bgPanel);    g.fillRoundedRectangle (2.0f, 2.0f, 174.0f, 174.0f, 9.0f);
            ink (Colours::lineStrong); g.drawRoundedRectangle (2.0f, 2.0f, 174.0f, 174.0f, 9.0f, 2.0f);
            ink (Colours::bgBase);     g.fillRoundedRectangle (10.0f, 10.0f, 158.0f, 158.0f, 4.0f);
            const auto speaker = [&] (juce::Point<float> at, float radius)
            {
                const auto disc = [&] (float k) { return juce::Rectangle<float> (2.0f * k * radius, 2.0f * k * radius).withCentre (at); };
                ink (Colours::bgRaised);   g.fillEllipse (disc (1.0f));
                ink (Colours::lineStrong); g.drawEllipse (disc (1.0f), 2.0f);
                ink (cone);                g.fillEllipse (disc (0.88f));
                ink (cap.withAlpha (0.6f));
                for (const float k : { 0.74f, 0.6f, 0.46f }) g.drawEllipse (disc (k), 1.0f);
                ink (cap);                 g.fillEllipse (disc (0.3f));
            };
            if (cards[c].speakers == 4)
                for (const auto at : { juce::Point<float> (50.0f, 50.0f), { 128.0f, 50.0f }, { 50.0f, 128.0f }, { 128.0f, 128.0f } }) speaker (at, 35.0f);
            else
            {
                speaker ({ 89.0f, 75.0f }, 58.0f);
                ink (Colours::bgSunken); g.fillRoundedRectangle (24.0f, 142.0f, 130.0f, 16.0f, 3.0f);
                ink (Colours::line);     g.drawRoundedRectangle (24.0f, 142.0f, 130.0f, 16.0f, 3.0f, 1.0f);
            }
        }
        g.setFont (font (Type::bodyStrong));
        g.setColour (Colours::textPrimary);
        g.drawText (cards[c].name, a.name, juce::Justification::centredLeft, false);
        g.setFont (font (Type::small));
        g.setColour (Colours::textSecondary);
        const auto full = juce::String (cards[c].cabinet) + " · "_u + cards[c].maker;
        g.drawText (juce::GlyphArrangement::getStringWidthInt (font (Type::small), full) <= a.kind.getWidth() ? full : juce::String (cards[c].cabinet), a.kind, juce::Justification::centredLeft, false);
        g.setFont (font (Type::label));
        g.drawText (labelText ("Microphone"), a.label, juce::Justification::centredLeft, false);
    }
}

} // namespace ui
