#include "BlockPanel.h"

#include "../components/TempoBox.h"
#include "dsp/Rhythm.h"

#include "dsp/Delay.h"
#include "dsp/DualDelay.h"

using namespace Theme;

namespace ui
{

namespace
{
    constexpr int fileWidth = 360, headerHeight = 52, chipSize = 36, powerSize = Size::footswitch + 8;
    constexpr int footerRow = 28, footerGap = 24, comboWidth = 160;
}

BlockPanel::BlockPanel (TimbrexProcessor& p, const juce::String& instanceId, LibraryIndex& libraryIndex)
    : processor (p), id (instanceId), name (blockDisplayName (instanceId)), style (blockStyle (instanceId)), power (name),
      isMix (instanceId == path::mixId), joined (! isMix || (p.getModel().split && p.getModel().split->joined))
{
    setTitle (name);
    power.setCategory (style.category);
    if (auto* bypass = processor.apvts.getParameter (id + ".bypass"))
    {
        powerAttachment = std::make_unique<juce::ParameterAttachment> (*bypass, [this] (float v) { power.setToggleState (v < 0.5f, juce::dontSendNotification); });
        power.onClick = [this] { powerAttachment->setValueAsCompleteGesture (power.getToggleState() ? 0.0f : 1.0f); };
        powerAttachment->sendInitialUpdate();
    }
    if (! isMix)
        addAndMakeVisible (power);

    auto& state = processor.apvts;
    for (auto* param : blockParameters (processor, id))
    {
        const auto label = shortParameterName (*param);

        if (dynamic_cast<juce::AudioParameterBool*> (param) != nullptr)
        {
            auto* t = toggles.add (new juce::ToggleButton (label));
            t->setTitle (label);
            toggleAttachments.add (new juce::AudioProcessorValueTreeState::ButtonAttachment (state, param->paramID, *t));
            addAndMakeVisible (t);
        }
        else if (param->paramID.startsWith ("dreamercab") && param->paramID == id + ".setup")
        {
            cabView = std::make_unique<CabView> (*param);
            cabView->onChange = [this] { repaint (headerArea); };
            addAndMakeVisible (*cabView);
        }
        else if (typeIdOf (id) == "albuscab" && param->paramID == id + ".setup")
        {
            albusCabView = std::make_unique<AlbusCabView> (*param);
            albusCabView->onChange = [this] { repaint (headerArea); };
            addAndMakeVisible (*albusCabView);
        }
        else if (typeIdOf (id) == "vocarecab" && (param->paramID == id + ".setup" || param->paramID == id + ".voicing"))
        {
            if (vocareView == nullptr)
                if (auto* setup = state.getParameter (id + ".setup"), *voicing = state.getParameter (id + ".voicing"); setup != nullptr && voicing != nullptr)
                {
                    vocareView = std::make_unique<VocareCabView> (*setup, *voicing);
                    vocareView->onChange = [this] { repaint (headerArea); };
                    addAndMakeVisible (*vocareView);
                }
        }
        else if (typeIdOf (id) == "albus" && param->paramID == id + ".voice")
        {
            voiceChoice = std::make_unique<SegmentedChoice> (*param, label, juce::StringArray { "Full tone stack, with the most low end.", "Leaner lows and less gain, with more independent bands.",
                                                                                             "Preamp boost: lifts the tone stack for more gain and mids." }, categoryColour (style.category));
            knobHolder.addAndMakeVisible (*voiceChoice);
        }
        else if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (param))
        {
            auto* c = combos.add (new juce::ComboBox (label));
            c->setTitle (label);
            c->addItemList (choice->choices, 1);
            comboAttachments.add (new juce::AudioProcessorValueTreeState::ComboBoxAttachment (state, param->paramID, *c));
            if (typeIdOf (id) == "vocare")   // é do Timbrex, como o Output: o original não tem a chave
            {
                const juce::String note ("Added by Timbrex: factory drawings of this circuit disagree on where one treble capacitor goes. Bright follows the 1969 drawing, Dark the 1965 one.");
                c->setTooltip (note);
                c->setDescription (note);
            }
            addAndMakeVisible (c);

            auto* l = comboLabels.add (new juce::Label ({}, label));
            l->setFont (font (Type::value));
            l->setColour (juce::Label::textColourId, Colours::textSecondary);
            l->attachToComponent (c, true);
        }
        else
        {
            auto* k = knobs.add (new Knob (label));
            k->setCategory (style.category);
            knobAttachments.add (new juce::AudioProcessorValueTreeState::SliderAttachment (state, param->paramID, *k));
            k->textFromValueFunction = [from = k->textFromValueFunction] (double v) { return decimalPoint (from (v)); };
            k->valueFromTextFunction = [to = k->valueFromTextFunction] (const juce::String& t) { return to (t.replaceCharacter (',', '.')); };
            k->setDoubleClickReturnValue (true, param->convertFrom0to1 (param->getDefaultValue()));
            knobHolder.addAndMakeVisible (k);
            if (param->paramID == id + ".delay")
            {
                delayKnob = k;
                k->textFromValueFunction = [this, from = k->textFromValueFunction] (double v)
                {
                    const double used = delayHi > delayLo ? juce::jlimit (delayLo, delayHi, v) : v;
                    return juce::approximatelyEqual (used, v) ? from (v) : from (used) + " (limit)";
                };
            }
            if (param->paramID == id + ".feedback") feedbackKnob = k;
            if (style.ownParam != nullptr && param->paramID == id + "." + style.ownParam)
            {
                const juce::String note ("Added by Timbrex: sets this block's final level. The original amp has no such control.");
                k->setTooltip (note);
                k->setDescription (note);
                ownKnob = k;
                knobHolder.addAndMakeVisible (ownMark);
            }
            if (isMix && param->paramID.contains (".delay"))
                k->setTooltip ("Delay this path before the Mix. Haas widening can cause comb filtering when the output is summed to mono.");
            if (! joined && param->paramID.contains (".pan"))   // o parâmetro continua na DAW: o motivo de não ter efeito fica à vista
            {
                k->setEnabled (false);
                k->setTooltip ("Without a Mix, path A goes to L and path B to R. Pan has no effect, not even from host automation.");
            }
            if (param->paramID == id + ".tempo") tempoKnob = k;
            if (param->paramID == id + ".tempo" || param->paramID == id + ".time" || param->paramID == id + ".rate") ownSpeedKnob = k;
        }
    }

    if (typeIdOf (id) == "albus")
        setUpAlbus();

    // shortcut: regra do chorus escrita à mão (BlockTypeInfo não descreve dependências entre parâmetros);
    // generalizar quando o segundo bloco precisar.
    if (typeIdOf (id) == "chorus" && delayKnob != nullptr && feedbackKnob != nullptr)
        if (auto* mode = processor.apvts.getParameter (id + ".mode"))
        {
            modeAttachment = std::make_unique<juce::ParameterAttachment> (*mode, [this] (float v) { applyChorusMode (juce::roundToInt (v) == 1); });
            modeAttachment->sendInitialUpdate();
        }

    if (typeIdOf (id) == "delay")
    {
        tapButton.onClick = [this] { tapTempo(); };
        addAndMakeVisible (tapButton);

        // O Time é a batida; o eco real (Time x figura) aparece no rodapé, ao lado do combo Division.
        echoLabel.setFont (font (Type::value));
        echoLabel.setColour (juce::Label::textColourId, Colours::textSecondary);
        addAndMakeVisible (echoLabel);
        for (auto* paramId : { ".time", ".division" })   // na hora, sem esperar o timer
            echoAttachments.add (new juce::ParameterAttachment (*processor.apvts.getParameter (id + paramId), [this] (float) { refreshTempo(); }));
    }

    if (typeIdOf (id) == "dualdelay")
    {
        tapButton.onClick = [this] { tapTempo(); };
        addAndMakeVisible (tapButton);
        combos[0]->setTooltip ("Dual: each side repeats at its own division. Ping-Pong: echoes alternate sides, each one timed from the echo before it.");
    }

    canSync = processor.apvts.getParameter (id + ".sync") != nullptr;
    if (canSync)
    {
        const bool delays = tapButton.isVisible();
        toggles[0]->setTooltip (typeIdOf (id) == "rotary" ? "Follow the tempo in the top bar. It sets the speed, not where each turn starts."
                                : delays                       ? "Follow the tempo in the top bar"
                                                               : "Follow the tempo in the top bar. Each cycle starts on the beat: your DAW's while it plays, or your last tap.");
        if (typeIdOf (id) != "delay")
        {
            echoLabel.setFont (font (Type::value));
            echoLabel.setColour (juce::Label::textColourId, Colours::textSecondary);
            echoLabel.setJustificationType (juce::Justification::centredRight);
            addAndMakeVisible (echoLabel);
        }
        refreshTempo();
    }

    // knobs numa área com rolagem vertical: o EQ (17 knobs) não cabe na janela mínima e não pode invadir título e rodapé
    knobView.setViewedComponent (&knobHolder, false);
    knobView.setScrollBarsShown (true, false);
    knobView.setWantsKeyboardFocus (false);   // só os knobs param no Tab, como na cadeia
    knobView.setTitle ("Controls for " + name);
    addAndMakeVisible (knobView);

    modelButton.onClick = [this] { if (onChangeModel) onChangeModel(); };
    modelButton.setDescription ("Change the model of " + name);
    if (! isMix)
        addAndMakeVisible (modelButton);

    if (style.fileFilter.isNotEmpty())
    {
        loadButton.onClick = [this] { chooseFile(); };
        clearButton.onClick = [this]
        {
            processor.clearBlockFile (id);
            refreshFile();
            if (onMessage) onMessage (capitalised (style.fileNoun) + " removed from " + name, false);
        };
        locateButton.onClick = [this] { locateFile(); };
        locateButton.setTooltip ("Choose where the file the preset used is");
        loadButton.setButtonText ("Other file…"_u);
        loadButton.setTooltip ("Load a file from outside the library");

        library = std::make_unique<LibraryBrowser> (libraryIndex, typeIdOf (id) == "amp" ? LibraryItem::Kind::capture : LibraryItem::Kind::ir);
        library->onChoose = [this] (const juce::File& f) { loadFile (f); };
        library->onChooseFolder = [this] { chooseLibraryFolder(); };
        addAndMakeVisible (*library);
        addAndMakeVisible (loadButton);
        addAndMakeVisible (clearButton);
        addChildComponent (locateButton);

        if (typeIdOf (id) == "amp")   // DESIGN.md §6: estado vazio do amp aponta para o TONE3000
        {
            tone3000 = std::make_unique<juce::HyperlinkButton> ("tone3000.com", juce::URL ("https://www.tone3000.com"));
            tone3000->setFont (font (Type::value), false, juce::Justification::centredLeft);
            tone3000->setColour (juce::HyperlinkButton::textColourId, Colours::accent);
            addChildComponent (*tone3000);
        }
        refreshFile();
    }
}

BlockPanel::~BlockPanel() = default;

BlockPanel::ModelButton::ModelButton() : juce::Button ("Change Model")
{
    setTitle ("Change Model");
    setTooltip ("Change Model");
    setWantsKeyboardFocus (true);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void BlockPanel::ModelButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    const auto c = getLocalBounds().removeFromRight (chevronWidth).toFloat().getCentre();
    juce::Path chev;   // chevron para baixo: clicar abre a troca de modelo
    chev.startNewSubPath (c.x - 5.0f, c.y - 2.5f);
    chev.lineTo (c.x, c.y + 2.5f);
    chev.lineTo (c.x + 5.0f, c.y - 2.5f);
    g.setColour (over || down ? Colours::accent : Colours::textSecondary);
    g.strokePath (chev, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (hasKeyboardFocus (false))
        drawFocusRing (g, getLocalBounds().toFloat(), Radius::control);
}

/** Chorus: o DSP usa o atraso de 5 a 30 ms; flanger: 0,2 a 10 ms, e só ele usa a realimentação. O parâmetro
    guarda 0,2 a 30 ms nos dois modos, então o knob marca a faixa que vale e o texto avisa quando o valor é cortado. */
void BlockPanel::applyChorusMode (bool flanger)
{
    delayLo = flanger ? 0.2 : 5.0;
    delayHi = flanger ? 10.0 : 30.0;
    delayKnob->setUsableRange (delayLo, delayHi);
    feedbackKnob->setEnabled (flanger);
}

/** A média dos últimos toques é a batida: vira o "Time" do Delay (em ms) ou o "Tempo" do Dual Delay (em BPM). */
void BlockPanel::tapTempo()
{
    const bool dual = typeIdOf (id) == "dualdelay";
    auto* param = processor.apvts.getParameter (id + (dual ? ".tempo" : ".time"));
    if (param == nullptr)
        return;

    const auto ms = tap.tap (juce::Time::getMillisecondCounterHiRes(), dual ? 60000.0f / DualDelay::maxBpm : Delay::minTimeMs,
                             dual ? 60000.0f / DualDelay::minBpm : Delay::maxTimeMs);
    if (ms <= 0.0f)
        return;

    param->beginChangeGesture();
    param->setValueNotifyingHost (param->convertTo0to1 (dual ? 60000.0f / ms : ms));
    param->endChangeGesture();
}

/** A mesma regra dos blocos: com Sync vale o BPM da barra, e o controle próprio (Time, Tempo, Rate, Tap) não tem efeito. */
void BlockPanel::refreshTempo()
{
    if (! canSync)
        return;
    // lê o parâmetro, não o valor cru do APVTS: este pode ainda não ter sido atualizado quando o anexo é avisado
    const auto plain = [this] (const char* suffix) { auto* p = processor.apvts.getParameter (id + suffix); return p->convertFrom0to1 (p->getValue()); };
    const auto index = [&] (const char* suffix) { return juce::roundToInt (plain (suffix)); };
    const auto type = typeIdOf (id);
    const auto tempo = processor.getTempo();
    const bool following = plain (".sync") > 0.5f;
    const auto bpm = bpmText (tempo.bpm) + " BPM";
    juce::String text;
    if (type == "delay")
        text = "Echo: " + juce::String (juce::roundToInt (Delay::echoTimeMs (following ? (float) (60000.0 / tempo.bpm) : plain (".time"), (Delay::Division) index (".division")))) + " ms";
    else if (type == "dualdelay")
    {
        const double own = following ? tempo.bpm : (double) plain (".tempo");
        const auto ms = [&] (const char* division) { return juce::String (juce::roundToInt (1000.0 * DualDelay::echoSeconds (own, index (division)))) + " ms"; };
        text = juce::String (! following ? "Manual tempo: " : tempo.isHost() ? "Host tempo: " : "Timbrex tempo: ") + bpmText (own) + " BPM"
             + (following && tempo.source == TimbrexProcessor::Tempo::Source::hostLast ? " (last received)" : "") + "\n"
             + "L " + ms (".divl") + (plain (".mode") > 0.5f ? ", then R +" : juce::String (" · "_u) + "R ") + ms (".divr");
    }
    else if (following)
    {
        const double hz = type != "rotary" ? rhythm::cycleHz (rhythm::figures, tempo.bpm, index (".division"))
                        : plain (".speed") > 0.5f ? rhythm::cycleHz (rhythm::fastRotary, tempo.bpm, index (".fastdiv"))
                                                  : rhythm::cycleHz (rhythm::slowRotary, tempo.bpm, index (".slowdiv"));
        text = bpm + " · "_u + juce::String (hz, 2) + " Hz";
    }
    echoLabel.setText (text, juce::dontSendNotification);

    if (syncShown == following)
        return;
    syncShown = following;
    const juce::String off (type == "dualdelay" ? "Sync follows the tempo in the top bar. Turn it off to use Tap and Tempo."
                          : type == "delay"     ? "Sync follows the tempo in the top bar. Turn it off to use Tap and Time."
                                                : "Sync follows the tempo in the top bar. Turn it off to use Rate.");
    if (ownSpeedKnob != nullptr)
    {
        ownSpeedKnob->setEnabled (! following);
        ownSpeedKnob->setTooltip (following ? off : juce::String());
    }
    tapButton.setEnabled (! following);
    tapButton.setTooltip (following ? off : juce::String (type == "delay" ? "Tap the rhythm to set the time (the beat)" : "Tap the beat to set the Tempo"));
    if (! tapButton.isVisible())   // nas modulações a figura só vale com Sync; nos delays, sempre
        for (auto* c : combos)
            if (c->getName().contains ("Division"))
                c->setEnabled (following);
}

void BlockPanel::refreshFile()
{
    if (style.fileFilter.isEmpty())
        return;

    const auto now = processor.getBlockFile (id), gone = processor.getMissingFile (id);
    if (now == file && gone == missing && fileRefreshed)
        return;
    fileRefreshed = true;

    file = now;
    missing = gone;
    const bool has = file != juce::File(), isMissing = missing != juce::File();
    if (library != nullptr)
        library->setCurrentFile (file);
    locateButton.setColour (juce::TextButton::buttonColourId, Colours::accent);     // e no "arquivo não encontrado"
    locateButton.setVisible (isMissing);
    clearButton.setEnabled (has || isMissing);
    if (tone3000 != nullptr)
        tone3000->setVisible (! has && ! isMissing);
    resized();
    repaint();
}

void BlockPanel::loadFile (const juce::File& f)
{
    bool isError = false;
    const auto text = loadFileIntoBlock (processor, id, f, isError, onConfirm, onMessage);
    refreshFile();
    if (library != nullptr)
        library->setCurrentFile (processor.getBlockFile (id));   // se a carga falhou, o destaque volta ao que ficou
    if (onMessage && text.isNotEmpty())
        onMessage (text, isError);
}

bool BlockPanel::isInterestedInFileDrag (const juce::StringArray& files)
{
    return style.fileFilter.isNotEmpty() && files.size() == 1 && acceptsFile (style, juce::File (files[0]));
}

void BlockPanel::filesDropped (const juce::StringArray& files, int, int)
{
    fileDropHint = false;
    repaint();
    if (isInterestedInFileDrag (files))
        loadFile (juce::File (files[0]));
}

void BlockPanel::chooseLibraryFolder()
{
    chooser = std::make_unique<juce::FileChooser> ("Library folder (captures, IRs and presets)", processor.getLibraryFolder());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe = juce::Component::SafePointer<BlockPanel> (this)] (const juce::FileChooser& fc)
                          {
                              const auto chosen = fc.getResult();
                              if (safe != nullptr && chosen.isDirectory() && safe->onLibraryFolder)
                                  safe->onLibraryFolder (chosen);
                          });
}

void BlockPanel::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a file for " + name,
                                                   file.getParentDirectory(), style.fileFilter);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe = juce::Component::SafePointer<BlockPanel> (this)] (const juce::FileChooser& fc)
                          {
                              const auto chosen = fc.getResult();
                              if (safe != nullptr && chosen != juce::File())
                                  safe->loadFile (chosen);
                          });
}

void BlockPanel::locateFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Locate the " + style.fileNoun + " for " + name, missing.getParentDirectory(), style.fileFilter);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe = juce::Component::SafePointer<BlockPanel> (this)] (const juce::FileChooser& fc)
                          {
                              const auto chosen = fc.getResult();
                              if (safe == nullptr || chosen == juce::File())
                                  return;

                              safe->locate (chosen);
                          });
}

void BlockPanel::locate (const juce::File& chosen)
{
    const auto error = processor.locateMissingFile (id, chosen);
    refreshFile();
    if (onMessage)
        onMessage (error.isNotEmpty() ? error : capitalised (style.fileNoun) + " located: " + chosen.getFileNameWithoutExtension(), error.isNotEmpty());
}

// ---------------------------------------------------------------------------
void BlockPanel::resized()
{
    auto r = getLocalBounds().reduced (Space::l);
    fileArea = {};
    if (style.fileFilter.isNotEmpty())
    {
        fileArea = r.removeFromRight (fileWidth);
        r.removeFromRight (Space::l);
    }
    controlsArea = r;

    auto c = controlsArea.reduced (Space::xl, 20);
    headerArea = c.removeFromTop (headerHeight);
    power.setBounds (headerArea.withTrimmedLeft (headerArea.getWidth() - powerSize).withSizeKeepingCentre (powerSize, powerSize));
    {   // o nome + chevron, onde o paint desenha o nome (chip de 36 e 14 de folga; linha do título de 34)
        const int nameW = juce::GlyphArrangement::getStringWidthInt (font (Type::display), name);
        modelButton.setBounds (headerArea.getX() + chipSize + 14 - 4, headerArea.getY() - 2, nameW + 2 + chevronWidth + 8, 34 + 4);
    }

    const bool dual = tempoKnob != nullptr;
    const bool header = canSync && typeIdOf (id) != "delay";
    if (header)   // duas linhas à esquerda do liga/desliga: no rodapé não sobra largura na janela mínima
        echoLabel.setBounds (headerArea.withTrimmedRight (powerSize + Space::l).removeFromRight (280));

    footerArea = {};
    if (groupMarks.isEmpty() && (! toggles.isEmpty() || ! combos.isEmpty()))   // no Albus as chaves ficam junto dos knobs
    {
        footerArea = c.removeFromBottom (14 + footerRow);
        auto row = footerArea.withTrimmedTop (14);
        if (tapButton.isVisible())
        {
            tapButton.setBounds (row.removeFromLeft (64));
            row.removeFromLeft (footerGap);
        }
        for (auto* t : toggles)
        {
            const int w = 34 + Space::s + 6 + juce::GlyphArrangement::getStringWidthInt (font (Type::value), t->getButtonText());
            t->setBounds (row.removeFromLeft (w));
            row.removeFromLeft (footerGap);
        }
        for (int i = 0; i < combos.size(); ++i)
        {
            row.removeFromLeft (juce::GlyphArrangement::getStringWidthInt (font (Type::value), comboLabels[i]->getText()) + Space::s);
            combos[i]->setBounds (row.removeFromLeft (dual ? 120 : comboWidth));
            row.removeFromLeft (footerGap);
        }
        if (! header)
            echoLabel.setBounds (row);
    }
    emptyHintArea = {};
    if (typeIdOf (id) == "amp" && file == juce::File() && missing == juce::File())   // DESIGN.md §6
    {
        const bool twoLines = juce::GlyphArrangement::getStringWidthInt (font (Type::value), emptyHint) > c.getWidth();
        const int textH = twoLines ? 36 : 20;
        // as folgas do aviso cedem antes do knob: na janela mínima o knob S precisa caber inteiro
        // reserva só a altura do disco+rótulo: as folgas verticais do layout cedem antes de rolar
        const bool tight = c.getHeight() - textH - Space::l - Space::s < (knobs.isEmpty() ? 0 : Knob::preferredHeight (Knob::Size::small));
        emptyHintArea = c.removeFromTop ((tight ? Space::xs : Space::l) + textH).withTrimmedTop (tight ? Space::xs : Space::l);
        c.removeFromTop (tight ? 0 : Space::s);
    }
    if (cabView != nullptr || vocareView != nullptr || albusCabView != nullptr)   // os três knobs numa linha; na janela estreita, numa coluna
    {
        c.removeFromTop (Space::m);
        const auto full = c;
        const int one = Knob (juce::String()).getPreferredSize().x + 12;
        // o Vocare Cab mantém os três knobs em linha. Na janela mínima, o Voicing usa o topo da mesma coluna.
        c = c.removeFromRight (full.getWidth() >= (vocareView != nullptr ? 700 : 1100) ? 3 * one : one);
        const bool compactVocare = vocareView != nullptr && full.getWidth() < 1080;   // 1080: microfones, blends, Voicing e os três knobs lado a lado, inteiros
        if (vocareView != nullptr)
        {
            vocareView->setCompactRightColumn (compactVocare ? c.getWidth() : 0);
            vocareView->setBounds (compactVocare ? full : full.withTrimmedRight (c.getWidth() + Space::l));
            if (compactVocare)
            {
                c.removeFromTop (VocareCabView::compactVoicingHeight);
                vocareView->toFront (false);
            }
        }
        else if (albusCabView != nullptr)
            albusCabView->setBounds (full.withTrimmedRight (c.getWidth() + Space::l));
        else
            cabView->setBounds (full.withTrimmedRight (c.getWidth() + Space::l));
    }
    knobsArea = c;
    layoutKnobs();

    if (! fileArea.isEmpty())
    {
        // de cima para baixo: aviso de arquivo ausente (se houver), biblioteca, link do TONE3000 e botões
        auto f = fileArea.reduced (Space::l);
        fileTextArea = {};
        if (missing != juce::File())
        {
            fileTextArea = f.removeFromTop (16 + Space::s + 24 + 36);   // aviso em até 2 linhas: a instrução não pode ser cortada
            f.removeFromTop (Space::m);
        }
        auto buttons = f.removeFromBottom (32);
        clearButton.setBounds (buttons.removeFromRight (86));
        buttons.removeFromRight (Space::s);
        if (missing != juce::File())
        {
            locateButton.setBounds (buttons.removeFromLeft (108));
            buttons.removeFromLeft (Space::s);
        }
        loadButton.setBounds (buttons);
        f.removeFromBottom (Space::m);
        toneArea = {};
        // o link do TONE3000 só entra se a lista ainda mostra 2 itens (janela mínima de 960x600)
        const int listMin = LibraryBrowser::headerHeight + 2 * LibraryBrowser::rowHeight;
        if (tone3000 != nullptr)
            tone3000->setBounds ({});   // sem lugar: some (não fica onde estava no layout anterior)
        if (tone3000 != nullptr && tone3000->isVisible() && f.getHeight() - 20 - Space::s >= listMin)
        {
            toneArea = f.removeFromBottom (20);
            f.removeFromBottom (Space::s);
            tone3000->setBounds (toneArea.withTrimmedLeft (juce::GlyphArrangement::getStringWidthInt (font (Type::value), toneLabel) + Space::xs));
        }
        if (library != nullptr)
            library->setBounds (f);
    }
}

/** Knobs no painel (TBX-311): L numa linha só, apertando o vão (22 a 6 px); se não cabe, L em várias linhas enquanto
    a altura deixa; senão S, do mesmo jeito; se nem S cabe (EQ na janela mínima), S com rolagem vertical. Antes eles
    quebravam de linha e a 2ª linha invadia o título e o rodapé na janela mínima (960x600). */
void BlockPanel::layoutKnobs()
{
    knobView.setBounds (knobsArea);
    if (knobs.isEmpty())
        return;
    if (! groupMarks.isEmpty())
        return layoutAlbus();
    const int n = knobs.size();
    constexpr int minGap = 6, maxGap = 22, rowGap = knobRowGap;
    auto plan = [&] (Knob::Size s, bool force)
    {
        for (auto* k : knobs)
            k->setKnobSize (s);
        const auto pref = knobs.getFirst()->getPreferredSize();
        const auto rowsFor = [&] (int width) { const int perRowMax = juce::jmax (1, width / (pref.x + 2 * minGap)); return (n + perRowMax - 1) / perRowMax; };
        int width = knobsArea.getWidth(), rows = rowsFor (width);
        // rola só quando o disco+rótulo não cabe; as folgas cedem antes (amp vazio a 960x600: 1 knob sem scrollbar)
        const bool scroll = rows * pref.y > knobsArea.getHeight();
        if (scroll && ! force)
            return false;
        if (scroll)   // a barra de rolagem ocupa a borda direita
            rows = rowsFor (width -= knobView.getScrollBarThickness());
        const int perRow = (n + rows - 1) / rows;   // distribui por igual (7 em 2 linhas: 4 + 3)
        const int gap = juce::jlimit (minGap, maxGap, (width / perRow - pref.x) / 2);
        const int height = scroll ? juce::jmax (knobsArea.getHeight(), rows * (pref.y + 2 * rowGap))
                                  : knobsArea.getHeight();
        const int vGap = scroll ? rowGap
                                : juce::jlimit (0, rowGap, (height - rows * pref.y) / juce::jmax (1, 2 * rows));
        knobHolder.setSize (width, height);

        juce::FlexBox flex;
        flex.flexWrap = juce::FlexBox::Wrap::wrap;
        flex.justifyContent = juce::FlexBox::JustifyContent::center;
        flex.alignContent = juce::FlexBox::AlignContent::center;
        for (auto* k : knobs)
            flex.items.add (juce::FlexItem (*k).withWidth ((float) pref.x).withHeight ((float) pref.y)
                                               .withMargin ({ (float) vGap, (float) gap, (float) vGap, (float) gap }));
        flex.performLayout (juce::Rectangle<int> (width, height).withSizeKeepingCentre (perRow * (pref.x + 2 * gap), height));
        return true;
    };
    if (! plan (Knob::Size::large, false))
        plan (Knob::Size::small, true);

    if (ownKnob != nullptr)   // a linha e a legenda "Timbrex" ficam no vão antes do knob
    {
        const auto k = ownKnob->getBounds();
        const auto before = knobs[knobs.indexOf (ownKnob) - 1]->getBounds();
        const bool sameRow = before.getY() == k.getY();
        ownMark.showsLine = sameRow;
        ownMark.knobWidth = k.getWidth();
        const int left = sameRow ? (before.getRight() + k.getX()) / 2 : k.getX();
        ownMark.setBounds (juce::Rectangle<int>::leftTopRightBottom (left, juce::jmax (0, k.getY() - OwnMark::height), k.getRight(), k.getBottom()));
        ownMark.toBack();
    }
}

/** O painel do Albus (DESIGN.md §4, maquete albus.html): os knobs em quatro grupos, cada um com a legenda em cima e as chaves que o mudam embaixo. */
void BlockPanel::setUpAlbus()
{
    ownMark.setVisible (false);
    for (const auto* caption : { "Clean", "Overdrive", "Power", "Timbrex" })
        knobHolder.addAndMakeVisible (groupMarks.add (new OwnMark (caption)));
    const auto tell = [] (auto& c, const juce::String& text) { c.setTooltip (text); c.setDescription (text); };
    tell (*toggles[0], "Boosts the mids. The original panel calls it Deep.");
    tell (*toggles[1], "Adds treble at low Volume. No effect with Volume at maximum.");
    tell (*toggles[2], "Switches between the clean and overdrive channels.");
    toggles[2]->setButtonText ("On");
    toggles[2]->setTitle ("Overdrive channel");
    for (auto* t : toggles)
        knobHolder.addAndMakeVisible (t);
    voiceChoice->onChange = [this] { refreshAlbus(); };
    channelAttachment = std::make_unique<juce::ParameterAttachment> (*processor.apvts.getParameter (id + ".odon"), [this] (float) { refreshAlbus(); });
    refreshAlbus();
}

void BlockPanel::refreshAlbus()
{
    const bool pab = voiceChoice->getIndex() == 2;
    const auto* channel = processor.apvts.getParameter (id + ".odon");   // o parâmetro, não o interruptor: o anexo dele pode ainda não ter sido avisado
    const bool overdriven = channel != nullptr && channel->getValue() > 0.5f;
    const auto show = [] (Knob& k, bool works, const juce::String& normal, const juce::String& why)
    {
        k.setAlpha (works ? 1.0f : 0.5f);
        k.setTooltip (works ? normal : why);
        k.setDescription (k.getTooltip());
    };
    show (*knobs[3], ! pab, {}, "With PAB, Bass has no effect, as in the original circuit.");
    show (*knobs[4], overdriven, "Gain between the two overdrive stages.", "The overdrive channel is off.");
    show (*knobs[5], overdriven, "Level of the overdrive channel against the clean one.", "The overdrive channel is off.");
}

void BlockPanel::layoutAlbus()
{
    constexpr std::array<int, 4> counts { 4, 2, 2, 1 };
    constexpr int captionGap = 10, switchGap = 14, switchHeight = 30, knobCount = 9;
    const bool wide = knobsArea.getWidth() >= 1100;
    const int side = wide ? 20 : 8, cell = juce::jlimit (80, 114, (knobsArea.getWidth() - (int) (2 * counts.size()) * side) / knobCount);
    const int knobH = Knob::preferredHeight (Knob::Size::large), total = OwnMark::height + captionGap + knobH + switchGap + switchHeight;
    knobHolder.setSize (knobsArea.getWidth(), knobsArea.getHeight());
    int x = (knobHolder.getWidth() - knobCount * cell - (int) (2 * counts.size()) * side) / 2;
    const int top = juce::jmax (0, (knobHolder.getHeight() - total) / 2), knobY = top + OwnMark::height + captionGap, switchY = knobY + knobH + switchGap;

    const auto toggleWidth = [] (const juce::ToggleButton& t) { return 34 + Space::s + 6 + juce::GlyphArrangement::getStringWidthInt (font (Type::value), t.getButtonText()); };
    for (size_t g = 0, k = 0; g < counts.size(); ++g)
    {
        const int width = counts[g] * cell + 2 * side;
        auto* mark = groupMarks[(int) g];
        mark->showsLine = g > 0;
        mark->knobWidth = width;
        mark->setBounds (x, top, width, total);
        mark->toBack();
        for (int n = 0; n < counts[g]; ++n, ++k)
        {
            knobs[(int) k]->setKnobSize (Knob::Size::large);
            knobs[(int) k]->setBounds (x + side + n * cell, knobY, cell, knobH);
        }
        if (g == 0)
        {
            const int gap = wide ? 16 : 10, v = voiceChoice->getPreferredWidth(), d = toggleWidth (*toggles[0]), b = toggleWidth (*toggles[1]);
            juce::Rectangle<int> row (x + (width - v - d - b - 2 * gap) / 2, switchY, v + d + b + 2 * gap, switchHeight);
            voiceChoice->setBounds (row.removeFromLeft (v));
            row.removeFromLeft (gap);
            toggles[0]->setBounds (row.removeFromLeft (d));
            row.removeFromLeft (gap);
            toggles[1]->setBounds (row);
        }
        if (g == 1)
            toggles[2]->setBounds (juce::Rectangle<int> (x, switchY, width, switchHeight).withSizeKeepingCentre (toggleWidth (*toggles[2]), switchHeight));
        x += width;
    }
}

void BlockPanel::OwnMark::paint (juce::Graphics& g)
{
    if (showsLine)
    {
        g.setColour (Colours::line);
        g.fillRect (getLocalBounds().removeFromLeft (1));
    }
    g.setColour (Colours::textMuted);
    g.setFont (font (Type::label));
    g.drawText (labelText (caption), getLocalBounds().removeFromRight (knobWidth).removeFromTop (height), juce::Justification::centredTop, false);
}

void BlockPanel::paint (juce::Graphics& g)
{
    using namespace Theme::Colours;

    const auto cat = categoryColour (style.category);
    const auto panelBox = [&] (juce::Rectangle<int> area)
    {
        g.setColour (bgPanel);
        g.fillRoundedRectangle (area.toFloat(), Radius::panel);
        g.setColour (line);
        g.drawRoundedRectangle (area.toFloat().reduced (0.5f), Radius::panel, 1.0f);
    };

    // controles: cabeçalho com chip da categoria, nome (+ arquivo) e subtítulo
    panelBox (controlsArea);
    auto h = headerArea;
    const auto chip = h.removeFromLeft (chipSize).withSizeKeepingCentre (chipSize, chipSize).toFloat();
    g.setColour (cat.withAlpha (0.14f));
    g.fillRoundedRectangle (chip, 9.0f);
    chipIcon.draw (g, Icons::forCategory (style.category), cat, chip.withSizeKeepingCentre (24.0f, 24.0f));
    h.removeFromLeft (14);
    h.removeFromRight (powerSize + Space::l);

    auto titleRow = h.removeFromTop (34);
    g.setFont (font (Type::display));
    g.setColour (textPrimary);
    const int nameW = juce::GlyphArrangement::getStringWidthInt (font (Type::display), name);
    g.drawText (name, titleRow.removeFromLeft (nameW + 2), juce::Justification::centredLeft, false);
    titleRow.removeFromLeft (chevronWidth + 4);   // o chevron do botão Change Model (TBX-722)
    if (file != juce::File() || missing != juce::File())
    {
        g.setFont (font (Type::title));
        g.setColour (file != juce::File() ? textSecondary : textMuted);
        g.drawFittedText ("  · "_u + (file != juce::File() ? file : missing).getFileNameWithoutExtension(), titleRow, juce::Justification::centredLeft, 1);
    }
    g.setFont (font (Type::value));
    g.setColour (textSecondary);
    g.drawText (joined ? style.subtitle + (style.hint.isEmpty() ? juce::String() : " · "_u + style.hint) : juce::String ("No Mix: path A goes to L and path B to R. A stereo path is summed to mono, and out-of-phase sound can cancel."),
                h.removeFromTop (18), juce::Justification::centredLeft, true);

    if (cabView != nullptr || vocareView != nullptr || albusCabView != nullptr)   // o que está soando, à esquerda do liga/desliga
    {
        auto now = headerArea.withTrimmedRight (powerSize + Space::l).removeFromRight (260);
        g.setFont (font (Type::title));
        g.setColour (cat);
        g.drawText (cabView != nullptr ? cabView->getMic() + " · "_u + cabView->getPosition()
                    : albusCabView != nullptr ? albusCabView->getSpeaker() + " · "_u + albusCabView->getMic()
                                       : vocareView->getSetup() + " · "_u + vocareView->getVoicing(),
                    now.removeFromTop (28), juce::Justification::centredRight, false);
        g.setFont (font (Type::value));
        g.setColour (textSecondary);
        g.drawText (cabView != nullptr ? cabView->getPlacement() : albusCabView != nullptr ? albusCabView->getCabinet() : vocareView->getPlacement(), now.removeFromTop (18), juce::Justification::centredRight, false);
    }

    if (! emptyHintArea.isEmpty())
    {
        g.setFont (font (Type::value));
        g.setColour (textSecondary);
        g.drawFittedText (emptyHint, emptyHintArea, juce::Justification::centred, 2);
    }

    if (knobs.isEmpty())
    {
        g.setFont (font (Type::body));
        g.setColour (textMuted);
        g.drawText (style.fileFilter.isNotEmpty() ? "This block's tone comes from the loaded file." : "This block has no knobs.",
                    knobsArea, juce::Justification::centred, false);
    }

    if (! footerArea.isEmpty())
    {
        g.setColour (line);
        g.fillRect (footerArea.removeFromTop (1));
    }

    // arquivo do bloco (amp: captura .nam; gabinete: IR): a biblioteca é um filho; aqui só a caixa e os avisos
    if (! fileArea.isEmpty())
    {
        panelBox (fileArea);
        if (missing != juce::File())
        {
            auto t = fileTextArea;
            g.setFont (font (Type::label));
            g.setColour (textSecondary);
            g.drawText (labelText (style.fileNoun), t.removeFromTop (16), juce::Justification::centredLeft, false);
            t.removeFromTop (Space::s);
            g.setFont (font (Type::title));
            g.setColour (textPrimary);
            g.drawFittedText (missing.getFileName(), t.removeFromTop (24), juce::Justification::centredLeft, 1);
            g.setFont (font (Type::bodyStrong));
            g.setColour (danger);
            g.drawFittedText ("File not found: locate it or choose another", t, juce::Justification::topLeft, 2);
        }
        if (! toneArea.isEmpty())
        {
            g.setFont (font (Type::value));
            g.setColour (textSecondary);
            g.drawText (toneLabel, toneArea, juce::Justification::centredLeft, false);
        }
    }
}

void BlockPanel::paintOverChildren (juce::Graphics& g)
{
    if (tone3000 != nullptr && tone3000->isVisible() && tone3000->hasKeyboardFocus (false))   // link via Tab: anel de foco
        drawFocusRing (g, tone3000->getBounds().toFloat().expanded (2.0f), Radius::control);
    if (! fileDropHint)
        return;
    // mesmo aviso dos cartões (DESIGN.md §4): borda tracejada em accent enquanto o arquivo passa por cima
    juce::Path border, dashed;
    border.addRoundedRectangle (getLocalBounds().toFloat().reduced (2.0f), Radius::panel);
    const float dashes[] { 6.0f, 4.0f };
    juce::PathStrokeType (2.0f).createDashedStroke (dashed, border, dashes, 2);
    g.setColour (Colours::accent);
    g.fillPath (dashed);
}

} // namespace ui
