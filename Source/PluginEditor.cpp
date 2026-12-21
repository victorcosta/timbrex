#include "PluginEditor.h"
#include "Text.h"
#include "ui/Preferences.h"

namespace
{
    constexpr int topHeight = 56, chainHeight = 240, statusHeight = 28;   // DESIGN.md §2
    constexpr int compactBelowHeight = 700, compactChainHeight = 104;      // cadeia compacta na janela baixa (TBX-724)

    juce::String defaultSelection (const juce::StringArray& ids) { return ids.contains ("amp1") ? juce::String ("amp1") : ids[0]; }
}

TimbrexEditor::TimbrexEditor (TimbrexProcessor& p)
    : AudioProcessorEditor (&p),
      processor (p),
      session (p),
      chain (p),
      browser (session),
      tuner (p.getTuner(), p.apvts, ParamIDs::tunerMute),
      onboarding (p.apvts, ParamIDs::inputGain)
{
    setLookAndFeel (&lookAndFeel);
    setOpaque (true);
    setWantsKeyboardFocus (true);

    const auto message = [this] (const juce::String& text, bool isError) { showMessage (text, isError); };
    topBar.onTuner = [this] { setTunerOpen (! processor.getTuner().isActive()); };
    chain.onSelect = [this] (const juce::String& id) { selectBlock (id); };
    chain.onAddRequested = [this] { openBlockSelector(); };
    chain.onMessage = message;
    tuner.onClose = [this] { setTunerOpen (false); };
    topBar.onSettings = [this]
    {
        buildSettingsMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (topBar.getSettingsButton()));
    };
    onboarding.onFinished = [this] { closeOnboarding(); };
    onboarding.setPresets (ui::PresetSession::factoryNames());
    onboarding.onPickPreset = [this] (int index) { loadPresetNow (ui::PresetSession::factoryEntry (index)); };
    onboarding.canPickPreset = [this] { return ! (ui::Preferences::isOnboardingDone() && session.isModified()); };   // a calibração mexe no ganho: na 1ª vez não conta

    topBar.onStepPreset = [this] (int direction) { stepPreset (direction); };
    topBar.onBrowsePresets = [this] { if (browser.isOpen()) browser.close(); else openPresetBrowser (false); };
    topBar.onSave = [this] { saveRequested(); };
    topBar.onUndo = [this] { undoRequested(); };
    topBar.onRedo = [this] { redoRequested(); };
    topBar.onSlot = [this] (int slot)
    {
        const auto result = session.selectSlot (slot);
        if (! result.ok)
            showMessage (result.error, true);
        syncChain();
        syncPresetBar();
    };
    browser.onOpenEntry = [this] (const ui::PresetSession::Entry& e) { requestLoadPreset (e); };
    browser.onConfirmDiscard = [this] (const ui::PresetSession::Entry& e) { loadPresetNow (e); };
    browser.onSave = [this] (const juce::String& name, const juce::String& folder) { saveAs (name, folder); };
    browser.onClose = [this] { grabKeyboardFocus(); };
    processor.getUndoManager().addChangeListener (this);

    addAndMakeVisible (topBar);
    addAndMakeVisible (chain);
    addAndMakeVisible (status);
    addChildComponent (browser);
    addChildComponent (tuner);
    addChildComponent (onboarding);

    selectBlock (defaultSelection (chain.refresh()));
    const bool tunerOn = processor.getTuner().isActive();   // outro editor pode ter deixado aberto
    tuner.setVisible (tunerOn);
    topBar.setTunerOpen (tunerOn);

    // Escala do usuário: o tamanho padrão (1280×800) vale para a janela na tela, então a área lógica encolhe com a escala.
    uiScale = ui::Preferences::getUiScale();
    if (ui::Preferences::getReducedMotion())
        Theme::reducedMotion() = true;
    setResizable (true, true);
    setResizeLimits (minWidth, minHeight, maxWidth, maxHeight);
    setScaleFactor (uiScale);   // shortcut: sobrescreve a escala que um host Windows/Linux aplicaria ao editor; revisar ao validar o plugin lá
    setSize (juce::jlimit (minWidth, maxWidth, juce::roundToInt (1280.0f / uiScale)),
             juce::jlimit (minHeight, maxHeight, juce::roundToInt (800.0f / uiScale)));
    if (! ui::Preferences::isOnboardingDone())
        openOnboarding();
    syncPresetBar();
    timerCallback();
    startTimerHz (30);
}

TimbrexEditor::~TimbrexEditor()
{
    if (openedTuner)
        processor.getTuner().setActive (false);   // editor fechado não pode deixar a saída muda
    stopTimer();
    processor.getUndoManager().removeChangeListener (this);
    panel.reset();
    setLookAndFeel (nullptr);
}

void TimbrexEditor::setLibraryFolder (const juce::File& folder)
{
    processor.setLibraryFolder (folder);
    library.rescan (folder);
    showMessage ("Library folder: " + folder.getFullPathName(), false);
}

void TimbrexEditor::openBlockSelector (const juce::String& changeId)
{
    closeBlockSelector (false);
    selectorOpener = juce::Component::getCurrentlyFocusedComponent();
    selector = std::make_unique<ui::BlockSelector> (processor, changeId, changeId.isEmpty() ? lastAddCategory : std::nullopt);
    selector->onClose = [this] { closeBlockSelector(); };
    selector->onChoose = [this, changeId] (const juce::String& typeId)
    {
        if (changeId.isEmpty())
        {
            lastAddCategory = ui::blockStyle (typeId).category;
            closeBlockSelector (false);
            chain.addBlock (typeId);   // rola até o bloco novo, seleciona e avisa
            return;
        }
        const auto oldName = ui::blockDisplayName (changeId);
        const auto newId = processor.replaceBlock (changeId, typeId);
        closeBlockSelector (false);
        if (newId.isEmpty())
        {
            showMessage (processor.getChain().contains (changeId) ? "Couldn't change the model: all instances of it are in use."
                                                                  : "Couldn't change the model: the block is no longer in the chain.", true);
            return;
        }
        chain.refresh();
        selectBlock (newId);
        showMessage ("Model changed: " + oldName + " → "_u + ui::blockDisplayName (newId), false);
    };
    if (panel != nullptr)
        panel->setVisible (false);
    addAndMakeVisible (*selector);
    browser.toFront (false);
    tuner.toFront (false);
    onboarding.toFront (false);
    resized();
    selector->getSearchField().grabKeyboardFocus();
}

void TimbrexEditor::closeBlockSelector (bool restoreFocus)
{
    if (selector == nullptr)
        return;
    selector->setVisible (false);
    retiredSelectors.push_back (std::move (selector));   // pode estar no meio do clique do próprio seletor: some depois
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<TimbrexEditor> (this)] { if (safe != nullptr) safe->retiredSelectors.clear(); });
    if (panel != nullptr)
        panel->setVisible (true);
    if (restoreFocus && selectorOpener != nullptr && selectorOpener->isShowing())
        selectorOpener->grabKeyboardFocus();
    selectorOpener = nullptr;
}

void TimbrexEditor::selectBlock (const juce::String& id)
{
    closeBlockSelector (false);   // clicar num bloco da cadeia fecha o seletor (o foco fica com o bloco)
    selected = id;
    chain.setSelected (id);
    if (panel != nullptr && panel->getInstanceId() == id)
        return;

    panel.reset();
    if (id.isNotEmpty())
    {
        panel = std::make_unique<ui::BlockPanel> (processor, id, library);
        panel->onMessage = [this] (const juce::String& text, bool isError) { showMessage (text, isError); };
        panel->onLibraryFolder = [this] (const juce::File& folder) { setLibraryFolder (folder); };
        panel->onChangeModel = [this, id] { openBlockSelector (id); };
        if (panel->getLibraryBrowser() != nullptr)
            library.rescan (processor.getLibraryFolder());   // acha arquivos novos; o cache só relê o que mudou
        addAndMakeVisible (*panel);
        browser.toFront (false);
        tuner.toFront (false);
        onboarding.toFront (false);
    }
    resized();
    repaint();
}

void TimbrexEditor::setTunerOpen (bool open)
{
    openedTuner = open;
    processor.getTuner().setActive (open);
    tuner.setVisible (open);
    topBar.setTunerOpen (open);
    if (open && tuner.isShowing())
        tuner.grabKeyboardFocus();
}

void TimbrexEditor::syncChain()
{
    const auto& ids = chain.refresh();
    if (selected.isEmpty() ? ! ids.isEmpty() : ! ids.contains (selected))   // bloco removido (aqui, pelo host ou por preset)
        selectBlock (ids.isEmpty() ? juce::String() : defaultSelection (ids));
    if (panel != nullptr)
        panel->refreshFile();
}

// ---------------------------------------------------------------------------
// Presets, A/B e desfazer (TBX-307)
// ---------------------------------------------------------------------------
void TimbrexEditor::syncPresetBar()
{
    topBar.setPreset (session.getName(), session.isModified());
    topBar.setSlot (session.getSlot());
    topBar.setUndoState (processor.canUndo(), processor.canRedo());
}

void TimbrexEditor::changeListenerCallback (juce::ChangeBroadcaster*) { syncPresetBar(); }

void TimbrexEditor::openPresetBrowser (bool saveMode)
{
    browser.open (topBar.getPresetBox().translated (topBar.getX(), topBar.getY()), saveMode);
}

void TimbrexEditor::requestLoadPreset (const ui::PresetSession::Entry& entry)
{
    if (session.isModified())   // DESIGN.md §1: confirmação antes de descartar
    {
        if (! browser.isOpen())
            openPresetBrowser (false);
        browser.setPending (entry);
        return;
    }
    loadPresetNow (entry);
}

void TimbrexEditor::loadPresetNow (const ui::PresetSession::Entry& entry)
{
    const auto result = session.load (entry);
    if (! result.ok)
        showMessage (result.error, true);
    else
    {
        showMessage ("Preset loaded: " + entry.name + (result.warnings.isEmpty() ? juce::String() : ". " + result.warnings.joinIntoString ("; ")), false);
        browser.close();
    }
    syncChain();
    syncPresetBar();
}

void TimbrexEditor::stepPreset (int direction)
{
    session.scan();
    if (const auto next = session.neighbour (direction))
        requestLoadPreset (*next);
    else
        showMessage ("No other preset in this folder.", false);
}

void TimbrexEditor::saveRequested()
{
    if (! session.canSaveInPlace())
        return openPresetBrowser (true);

    const auto error = session.save();
    showMessage (error.isEmpty() ? "Preset saved: " + session.getName() : error, error.isNotEmpty());
    syncPresetBar();
}

void TimbrexEditor::saveAs (const juce::String& name, const juce::String& folder)
{
    const auto error = session.saveAs (name, folder);
    showMessage (error.isEmpty() ? "Preset saved: " + session.getName() : error, error.isNotEmpty());
    if (error.isEmpty())
        browser.close();
    syncPresetBar();
}

void TimbrexEditor::undoRequested()
{
    if (processor.undo())
        showMessage ("Undone", false);
    syncChain();
    syncPresetBar();
}

void TimbrexEditor::redoRequested()
{
    if (processor.redo())
        showMessage ("Redone", false);
    syncChain();
    syncPresetBar();
}

void TimbrexEditor::setUiScale (float s)
{
    s = juce::jlimit (ui::Preferences::minScale, ui::Preferences::maxScale, s);
    if (juce::approximatelyEqual (s, uiScale))
        return;

    const int w = juce::roundToInt ((float) getWidth() * uiScale / s), h = juce::roundToInt ((float) getHeight() * uiScale / s);
    uiScale = s;
    ui::Preferences::setUiScale (s);
    setScaleFactor (s);
    setSize (juce::jlimit (minWidth, maxWidth, w), juce::jlimit (minHeight, maxHeight, h));
}

void TimbrexEditor::stepScale (int direction)
{
    int nearest = 0;
    for (int i = 1; i < (int) scaleSteps.size(); ++i)
        if (std::abs (scaleSteps[(size_t) i] - uiScale) < std::abs (scaleSteps[(size_t) nearest] - uiScale))
            nearest = i;
    setUiScale (scaleSteps[(size_t) juce::jlimit (0, (int) scaleSteps.size() - 1, nearest + direction)]);
}

juce::PopupMenu TimbrexEditor::buildSettingsMenu()
{
    juce::PopupMenu scaleMenu;
    for (const auto step : scaleSteps)
        scaleMenu.addItem (juce::String (juce::roundToInt (step * 100.0f)) + "%", true, std::abs (step - uiScale) < 0.001f,
                           [safe = SafePointer<TimbrexEditor> (this), step] { if (safe != nullptr) safe->setUiScale (step); });

    // Limitador de saída (ParamIDs::limiter): sem gesto, para não virar ação de desfazer (é ajuste do app, não do som)
    auto* limiterOn = processor.apvts.getParameter (ParamIDs::limiter);
    auto* limiterMode = processor.apvts.getParameter (ParamIDs::limiterMode);
    const bool limiting = limiterOn->getValue() > 0.5f, instant = limiterMode->getValue() > 0.5f;
    juce::PopupMenu limiterMenu;
    limiterMenu.addItem ("On", true, limiting, [limiterOn, limiting] { limiterOn->setValueNotifyingHost (limiting ? 0.0f : 1.0f); });
    limiterMenu.addSeparator();
    limiterMenu.addItem ("Lookahead (more transparent, +1 ms)", limiting, limiting && ! instant, [limiterMode] { limiterMode->setValueNotifyingHost (0.0f); });
    limiterMenu.addItem ("Zero latency (distorts a little on peaks)", limiting, limiting && instant, [limiterMode] { limiterMode->setValueNotifyingHost (1.0f); });

    juce::PopupMenu menu;
    menu.addSubMenu ("Output limiter (ceiling -1 dBFS)", limiterMenu);
    menu.addSeparator();
    menu.addSubMenu ("Interface scale", scaleMenu);
    menu.addItem ("Reduce motion", true, Theme::reducedMotion().load(),
                  [] { const bool on = ! Theme::reducedMotion().load(); Theme::reducedMotion() = on; ui::Preferences::setReducedMotion (on); });
    menu.addSeparator();
    menu.addItem ("Calibrate the input and redo the first run", true, false,
                  [safe = SafePointer<TimbrexEditor> (this)] { if (safe != nullptr) safe->openOnboarding(); });
    return menu;
}

void TimbrexEditor::openOnboarding()
{
    if (processor.getTuner().isActive())
        setTunerOpen (false);
    onboarding.start();
}

void TimbrexEditor::closeOnboarding()
{
    ui::Preferences::setOnboardingDone (true);
    onboarding.setVisible (false);
    grabKeyboardFocus();
}

void TimbrexEditor::timerCallback()
{
    const float inPeak = processor.getInputPeak();
    chain.setLevels (inPeak, processor.getOutputPeak());

    const double now = juce::Time::getMillisecondCounterHiRes();
    if (onboarding.isVisible())
        onboarding.feedInput (inPeak, juce::jlimit (0.0, 0.2, (now - lastTickMs) * 0.001));   // dt limitado: um engasgo da UI não encerra a medição
    lastTickMs = now;

    if (const bool tunerOn = processor.getTuner().isActive(); tunerOn != tuner.isVisible())
    {
        tuner.setVisible (tunerOn);
        topBar.setTunerOpen (tunerOn);
    }
    if (tuner.isVisible())
        tuner.update();

    if (ticks++ % 3 == 0)   // 10 Hz: cadeia, valores dos cartões, arquivo e status
    {
        syncChain();
        if (selector != nullptr)
            selector->refresh();   // instâncias em uso mudam por fora (desfazer, preset, host)
        syncPresetBar();   // "modificado" também muda por fora (automação do host)
        // Latência de processamento: um buffer + o atraso informado ao host (reamostragem). Não inclui o conversor/driver.
        const int buffer = processor.getBlockSize();
        status.update (processor.getCurrentSampleRate(), buffer, buffer + processor.getLatencySamples(), processor.getCpuLoad());
    }
}

bool TimbrexEditor::keyPressed (const juce::KeyPress& k)
{
    if (onboarding.isVisible())
        return false;   // o overlay cuida das próprias teclas; os atalhos do editor ficam parados por baixo
    if (selector != nullptr)   // TBX-722: o seletor fecha com Escape; os outros atalhos sem Cmd/Ctrl não agem por baixo dele
    {
        if (k == juce::KeyPress::escapeKey)
            return closeBlockSelector(), true;
        if (! k.getModifiers().isCommandDown())
            return true;
    }

    if (k == juce::KeyPress::escapeKey && tuner.isVisible())
        return setTunerOpen (false), true;
    if (k == juce::KeyPress::escapeKey && status.hasError())   // o erro do status também fecha pelo teclado
        return showMessage ({}, false), true;

    const auto mods = k.getModifiers();
    if (mods.isCommandDown())   // Cmd/Ctrl + / - / 0: escala
    {
        const int code = k.getKeyCode();
        if (code == '=' || code == '+' || code == juce::KeyPress::numberPadAdd)         return stepScale (+1), true;
        if (code == '-' || code == juce::KeyPress::numberPadSubtract)                   return stepScale (-1), true;
        if (code == '0' || code == juce::KeyPress::numberPad0)                          return setUiScale (1.0f), true;
        const auto letter = juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) code);
        if (letter == 's')                                                              return saveRequested(), true;
        if (letter == 'z')                                                              return mods.isShiftDown() ? redoRequested() : undoRequested(), true;
        return false;
    }

    if (const auto c = k.getTextCharacter (); (c == 't' || c == 'T') && ! mods.isAltDown() && ! mods.isCtrlDown())
        return setTunerOpen (! tuner.isVisible()), true;

    if (mods.isAltDown() && (k.isKeyCode (juce::KeyPress::leftKey) || k.isKeyCode (juce::KeyPress::rightKey)))   // Alt+←/→: reordena o bloco
    {
        const auto ids = processor.getChain();
        const int from = ids.indexOf (selected);
        const int to = juce::jlimit (0, ids.size() - 1, from + (k.isKeyCode (juce::KeyPress::rightKey) ? 1 : -1));
        if (from >= 0 && to != from && processor.moveBlock (selected, to))
        {
            syncChain();
            showMessage (ui::blockDisplayName (selected) + ": position " + juce::String (to + 1) + " of " + juce::String (ids.size()), false);
        }
        return from >= 0;
    }

    if (! mods.isAnyModifierKeyDown() && ! tuner.isVisible() && (k.isKeyCode (juce::KeyPress::leftKey) || k.isKeyCode (juce::KeyPress::rightKey)))
        return stepPreset (k.isKeyCode (juce::KeyPress::rightKey) ? 1 : -1), true;   // ← →: preset anterior e próximo

    if (selected.isEmpty())
        return false;

    if (k == juce::KeyPress::spaceKey)
    {
        const auto* bypass = processor.apvts.getParameter (selected + ".bypass");
        processor.setBlockEnabled (selected, bypass != nullptr && bypass->getValue() >= 0.5f);
        return true;
    }

    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey)
    {
        const auto id = selected;
        if (processor.removeBlock (id))
            showMessage ("Block deleted: " + ui::blockDisplayName (id), false);
        syncChain();
        return true;
    }
    return false;
}

void TimbrexEditor::paint (juce::Graphics& g)
{
    g.fillAll (Theme::Colours::bgBase);

    if (panel == nullptr)
    {
        g.setFont (Theme::font (Theme::Type::body));
        g.setColour (Theme::Colours::textMuted);
        g.drawText ("Empty chain. Use the + button to add a block.",
                    getLocalBounds().withTrimmedTop (topHeight + chain.getHeight()).withTrimmedBottom (statusHeight),
                    juce::Justification::centred, false);
    }
}

void TimbrexEditor::resized()
{
    auto r = getLocalBounds();
    topBar.setBounds (r.removeFromTop (topHeight));
    status.setBounds (r.removeFromBottom (statusHeight));
    const bool compact = getHeight() < compactBelowHeight;
    chain.setCompact (compact);
    chain.setBounds (r.removeFromTop (compact ? compactChainHeight : chainHeight));
    if (panel != nullptr)
        panel->setBounds (r);
    if (selector != nullptr)
        selector->setBounds (r.reduced (Theme::Space::l));   // a área do painel (o painel deixa a mesma margem)
    browser.setBounds (getLocalBounds());
    tuner.setBounds (getLocalBounds());
    onboarding.setBounds (getLocalBounds());
}
