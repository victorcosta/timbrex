#include "PluginEditor.h"
#include "Text.h"
#include "ui/Preferences.h"

#if JucePlugin_Build_Standalone
 #include <juce_audio_utils/juce_audio_utils.h>
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif

namespace
{
    constexpr int topHeight = 56, statusHeight = 28;   // DESIGN.md §2
    constexpr int compactBelowHeight = 700;      // cadeia compacta na janela baixa (TBX-724)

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
    chain.onAddRequested = [this] (int index, int segment) { openBlockSelector ({}, index, segment); };
    chain.onLayoutChanged = [this] { resized(); };
    chain.onAsk = [this] (const juce::String& title, const juce::String& detail, const juce::String& action, std::function<void()> yes)
    {
        confirmState = editState();
        confirm.ask (title, detail, action, false, std::move (yes));
    };
    chain.onMessage = message;
    chain.onConfirm = [this] (const budget::Check& check, const juce::String& what, const juce::String& action, std::function<void()> yes)
    {
        askConfirm (check, what, action, std::move (yes));
    };
    status.getCpuMeter().onClick = [this] { setCpuPanelOpen (! cpuPanel.isVisible()); };
    cpuPanel.onClose = [this] { status.getCpuMeter().setToggleState (false, juce::dontSendNotification); status.getCpuMeter().grabKeyboardFocus(); };
    cpuPanel.onReset = [this]
    {
        processor.resetLateBlocks();
        deviceDropouts.reset();
        cpuPanel.set (readCpu());
    };
    topBar.onTempo = [this] { openTempoPanel(); };
    topBar.onTap = [this] { tapTempo(); };
    tempoPanel.onTap = [this] { tapTempo(); };
    tempoPanel.onTapKey = [this] { tapKey(); };
    tempoPanel.onClose = [this] { topBar.getTempo().getValueButton().grabKeyboardFocus(); };
    tempoPanel.onType = [this] (double bpm)
    {
        const bool ok = processor.setTempo (bpm);
        if (! ok)
            showMessage ("Enter 40 to 240 BPM", true);
        syncTempo();
        return ok;
    };
    tempoPanel.onUseSaved = [this] { if (const auto saved = processor.getPresetBpm()) processor.setTempo (*saved); syncTempo(); };
    tempoPanel.onFollowHost = [this] (bool on) { processor.setFollowHost (on); syncTempo(); };
    tempoPanel.onGlobal = [this] (bool on) { session.setTempoGlobal (on); syncTempo(); syncPresetBar(); };
    updatePanel.onClose = [this] { topBar.getSettingsButton().grabKeyboardFocus(); };
    updatePanel.onCheck = [this] { checkForUpdates(); };
    updatePanel.onOpenPage = [] (const juce::String& page) { juce::URL (page).launchInDefaultBrowser(); };
    updates.onResult = [this] (const update::Result& r)
    {
        using State = update::Result::State;
        if (r.state == State::available || r.state == State::upToDate || r.state == State::noRelease)   // uma falha não apaga o que já se sabia
            ui::Preferences::setUpdateFound (r.state == State::available ? r.latest.toString() : juce::String());
        syncUpdate();
        updatePanel.showResult (r);
    };
    tuner.onClose = [this] { setTunerOpen (false); };
    topBar.onSettings = [this]
    {
        buildSettingsMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (topBar.getSettingsButton()));
    };
    onboarding.onFinished = [this] { closeOnboarding(); };
    onboarding.onPickPreset = [this] (int index)
    {
        if (juce::isPositiveAndBelow (index, (int) onboardingPresets.size()))
            loadPresetNow (onboardingPresets[(size_t) index]);
    };
    onboarding.canPickPreset = [this] { return ! (ui::Preferences::isOnboardingDone() && session.isModified()); };   // a calibração mexe no ganho: na 1ª vez não conta

    topBar.onStepPreset = [this] (int direction) { stepPreset (direction); };
    topBar.onBrowsePresets = [this] { if (browser.isOpen()) browser.close(); else openPresetBrowser (false); };
    topBar.onNew = [this] { newPresetRequested(); };
    browser.onNew = [this] { newPresetRequested(); };
    topBar.onSave = [this] { saveRequested(); };
    topBar.onUndo = [this] { undoRequested(); };
    topBar.onRedo = [this] { redoRequested(); };
    topBar.onScene = [this] (int scene) { selectScene (scene); };
    topBar.onSceneMenu = [this] (int scene)
    {
        buildSceneMenu (scene).showMenuAsync (juce::PopupMenu::Options().withTargetComponent (topBar.getSceneButton (scene)).withDeletionCheck (*this));
    };
    browser.onOpenEntry = [this] (const ui::PresetSession::Entry& e) { requestLoadPreset (e); };
    browser.onConfirmDiscard = [this] (const ui::PresetSession::Entry& e) { loadPresetNow (e); };
    browser.onSave = [this] (const juce::String& name, const juce::String& folder) { saveAs (name, folder); };
    browser.onDelete = [this] (const ui::PresetSession::Entry& e) { deletePresetRequested (e); };
    browser.onRestoreFactory = [this]
    {
        ui::PresetSession::restoreFactory();
        browser.refresh();
        showMessage ("Factory presets restored", false);
    };
    browser.onClose = [this]
    {
        confirm.dismiss();   // a pergunta de excluir era sobre a lista que está saindo
        grabKeyboardFocus();
    };
    processor.getUndoManager().addChangeListener (this);

    addAndMakeVisible (topBar);
    addAndMakeVisible (chain);
    addAndMakeVisible (status);
    addChildComponent (confirm);
    addChildComponent (cpuPanel);
    addChildComponent (updatePanel);
    addChildComponent (tempoPanel);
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
    syncUpdate();
    if (processor.isPresetFromNewerVersion())   // a sessão da DAW, por exemplo
        showMessage ("Made in a newer Timbrex: only what this version understands was loaded.", true);
    else if (const auto skipped = processor.getSkippedBlocks(); skipped.isNotEmpty())   // o host não mostra os avisos da carga
        showMessage (skipped, true);
    timerCallback();
    startTimerHz (30);
    // depois de abrir, para não disputar com a carga do preset e do áudio
    juce::Timer::callAfterDelay (5000, [safe = SafePointer<TimbrexEditor> (this)] { if (safe != nullptr) safe->checkForUpdatesIfDue(); });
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

void TimbrexEditor::openBlockSelector (const juce::String& changeId, int index, int segment)
{
    closeBlockSelector (false);
    addPlace = { index, segment };
    selectorOpener = juce::Component::getCurrentlyFocusedComponent();
    selector = std::make_unique<ui::BlockSelector> (processor, changeId, changeId.isEmpty() ? lastAddCategory : std::nullopt);
    selector->onClose = [this] { closeBlockSelector(); };
    selector->onChoose = [this, changeId] (const juce::String& typeId) { chooseModel (changeId, typeId); };
    if (panel != nullptr)
        panel->setVisible (false);
    addAndMakeVisible (*selector);
    cpuPanel.toFront (false);
    browser.toFront (false);
    tuner.toFront (false);
    onboarding.toFront (false);
    resized();
    selector->getSearchField().grabKeyboardFocus();
}

void TimbrexEditor::chooseModel (const juce::String& changeId, const juce::String& typeId)
{
    const auto* type = findBlockType (typeId);
    const auto name = juce::String::fromUTF8 (type->displayName);
    int used = 0;
    for (const auto& id : processor.getChain())
        used += preset::typeOf (id) == typeId ? 1 : 0;
    if (used >= type->maxInstances)
        return showMessage (name + ": all " + juce::String (type->maxInstances) + " are in use. Delete one to add another.", true);

    const auto check = changeId.isEmpty() ? processor.checkAdd (typeId) : processor.checkReplace (changeId, typeId);
    const auto doIt = [this, changeId, typeId] { changeId.isEmpty() ? addModel (typeId) : changeModel (changeId, typeId); };
    if (check.level < budget::Level::confirm)
        return doIt();
    askConfirm (check, name, changeId.isEmpty() ? "Add Anyway" : "Change Anyway", doIt);
}

void TimbrexEditor::askConfirm (const budget::Check& check, const juce::String& what, const juce::String& action, std::function<void()> yes)
{
    if (check.level == budget::Level::over && ui::Preferences::getBlockOverload())
        return showMessage ("Blocked: " + what + " would take the estimated peak to " + ui::estimated (check.peak) + ". You can turn this off in Settings.", true);
    if (processor.getEstimatedPeak() < 0.80f)   // a cadeia tem folga: um "sim" antigo não encobre o salto de volta
        acceptedPeak = 0.0f;
    if (! budget::needsConfirm (check, acceptedPeak))
        return yes();

    confirmState = editState();
    confirm.ask (ui::budgetQuestion (check, what), ui::budgetAdvice (check, processor.getCurrentSampleRate(), ui::isPlugin (processor)), action,
                 check.level == budget::Level::over, [this, state = confirmState, peak = check.peak, yes = std::move (yes)]
    {
        if (state != editState())
            return showMessage ("The chain changed in the meantime. Try again.", true);
        acceptedPeak = peak;
        acceptedSession = sessionState();
        acceptedState = state;
        yes();
    });
}

juce::String TimbrexEditor::sessionState() const
{
    return processor.getPresetName() + "\n" + juce::String (processor.getCurrentSampleRate()) + "\n" + juce::String (processor.getBlockSize());
}

juce::String TimbrexEditor::editState() const
{
    juce::StringArray parts { sessionState() };
    if (const auto split = processor.getModel().split)
        parts.add (juce::String (split->from) + "/" + juce::String (split->middle) + "/" + juce::String (split->to) + (split->joined ? "" : " LR"));
    for (const auto& id : processor.getChain())
        parts.add (id + "=" + processor.getBlockFile (id).getFullPathName());
    return parts.joinIntoString ("\n");
}

void TimbrexEditor::addModel (const juce::String& typeId)
{
    lastAddCategory = ui::blockStyle (typeId).category;
    closeBlockSelector (false);
    if (const auto id = chain.addBlock (typeId, addPlace.first, addPlace.second); id.isNotEmpty())   // rola até o bloco novo, seleciona e avisa
        showMessage (withBudgetNote ("Block added: " + ui::blockDisplayName (id)), false);
}

void TimbrexEditor::changeModel (const juce::String& changeId, const juce::String& typeId)
{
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
    showMessage (withBudgetNote ("Model changed: " + oldName + " → "_u + ui::blockDisplayName (newId)), false);
}

juce::String TimbrexEditor::withBudgetNote (const juce::String& text)
{
    const auto estimate = processor.getEstimate();
    announced = estimate.level;
    const auto note = ui::budgetNote (estimate);
    return note.isEmpty() ? text : text + ". " + note;
}

void TimbrexEditor::announceBudget()
{
    const auto estimate = processor.getEstimate();
    if (acceptedPeak > 0.0f)
    {
        if (sessionState() != acceptedSession)
            acceptedPeak = 0.0f;   // outro preset ou outro áudio: o "sim" não vale mais
        else if (const auto state = editState(); state != acceptedState)
        {   // desce com a cadeia (tirar um bloco não deixa crédito para outro), mas não com a oscilação da medida
            acceptedState = state;
            acceptedPeak = juce::jmin (acceptedPeak, estimate.peak);
        }
    }

    if (estimate.level > announced)
    {
        announced = estimate.level;
        const bool over = estimate.level == budget::Level::over;
        showMessage (ui::budgetNote (estimate) + (over ? " Click the CPU meter for details." : ""), over);
    }
    else if (estimate.peak < 0.65f)   // com folga abaixo do limite, para a oscilação da medida não repetir o aviso
        announced = budget::Level::ok;
}

ui::CpuReading TimbrexEditor::readCpu()
{
    ui::CpuReading r;
    r.sampleRate = processor.getCurrentSampleRate();
    r.average = processor.getCpuLoad();
    r.peak = processor.getCpuPeak();
    r.estimate = processor.getEstimate();
    r.calibrating = processor.isCalibrating();
    r.misses = processor.getLateBlocks();
    r.plugin = ui::isPlugin (processor);
   #if JucePlugin_Build_Standalone
    if (auto* holder = juce::StandalonePluginHolder::getInstance())   // o do dispositivo conta também o que acontece fora do processBlock
        if (auto* device = holder->deviceManager.getCurrentAudioDevice(); device != nullptr && device->getXRunCount() >= 0)   // -1: não informa
        {
            r.misses = deviceDropouts.read (device->getName(), device->getXRunCount());
            r.fromDevice = true;
        }
   #endif
    return r;
}

void TimbrexEditor::setCpuPanelOpen (bool open)
{
    if (! open)
        return cpuPanel.close();
    auto& meter = status.getCpuMeter();
    cpuPanel.set (readCpu());
    cpuPanel.open (getLocalArea (&meter, meter.getLocalBounds()));
    meter.setToggleState (true, juce::dontSendNotification);
}

void TimbrexEditor::closeBlockSelector (bool restoreFocus)
{
    confirm.dismiss();   // a pergunta era sobre a tela que está saindo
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
    const auto split = processor.getModel().split;
    const bool joined = ! split || split->joined;
    if (panel != nullptr && panel->getInstanceId() == id && (id != path::mixId || joined == panelJoined))
        return;
    panelJoined = joined;

    panel.reset();
    if (id.isNotEmpty())
    {
        panel = std::make_unique<ui::BlockPanel> (processor, id, library);
        panel->onMessage = [this] (const juce::String& text, bool isError) { showMessage (text, isError); };
        panel->onConfirm = chain.onConfirm;
        panel->onLibraryFolder = [this] (const juce::File& folder) { setLibraryFolder (folder); };
        panel->onChangeModel = [this, id] { openBlockSelector (id); };
        if (panel->getLibraryBrowser() != nullptr)
            library.rescan (processor.getLibraryFolder());   // acha arquivos novos; o cache só relê o que mudou
        addAndMakeVisible (*panel);
        cpuPanel.toFront (false);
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
    if (const auto split = processor.getModel().split; selected == path::mixId && split)
    {
        if (split->joined != panelJoined)   // o Mix entrou ou saiu: o painel é outro
            selectBlock (selected);
    }
    else if (selected.isEmpty() ? ! ids.isEmpty() : ! ids.contains (selected))   // bloco removido (aqui, pelo host ou por preset)
        selectBlock (ids.isEmpty() ? juce::String() : defaultSelection (ids));
    if (panel != nullptr)
    {
        panel->refreshFile();
        panel->refreshTempo();
    }
}

// ---------------------------------------------------------------------------
// Presets e desfazer (TBX-307)
// ---------------------------------------------------------------------------
void TimbrexEditor::syncPresetBar()
{
    topBar.setPreset (session.getName(), session.isModified());
    std::array<bool, Scenes::count> follows {};
    for (int i = 0; i < Scenes::count; ++i)
        follows[(size_t) i] = processor.sceneFollowsA (i);
    topBar.setScenes (processor.getScene(), follows);
    topBar.setUndoState (processor.canUndo(), processor.canRedo());
}

void TimbrexEditor::changeListenerCallback (juce::ChangeBroadcaster*) { syncPresetBar(); }

void TimbrexEditor::openPresetBrowser (bool saveMode)
{
    confirm.dismiss();   // o navegador abre por cima: a pergunta ficaria por baixo
    browser.open (topBar.getPresetBox().translated (topBar.getX(), topBar.getY()), saveMode);
}

void TimbrexEditor::requestLoadPreset (const ui::PresetSession::Entry& entry)
{
    confirm.dismiss();   // pergunta aberta (excluir, New): o usuário escolheu outra coisa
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
    acceptedPeak = 0.0f;   // o "sim" era para a cadeia anterior
    if (! result.ok)
        showMessage (result.error, true);
    else
    {
        showMessage (withBudgetNote ("Preset loaded: " + entry.name + (result.warnings.isEmpty() ? juce::String() : ". " + result.warnings.joinIntoString ("; "))), false);
        browser.close();
    }
    syncChain();
    syncPresetBar();
}

void TimbrexEditor::stepPreset (int direction)
{
    if (browser.isOpen())
        browser.refresh();   // relê a pasta e a lista juntas: ela guarda a posição de cada preset, e um arquivo pode ter saído do disco
    else
        session.scan();
    if (const auto next = session.neighbour (direction))
        requestLoadPreset (*next);
    else
        showMessage ("No other preset in this folder.", false);
}

void TimbrexEditor::newPresetRequested()
{
    browser.close();
    if (! session.isModified())
        return startNewPreset();
    confirmState = editState();
    confirm.ask ("“"_u + session.getName() + "” has unsaved changes."_u, "Starting a new preset discards them. Undo brings them back.", "Discard Changes", false, [this] { startNewPreset(); });
}

void TimbrexEditor::startNewPreset()
{
    closeBlockSelector (false);
    session.newPreset();
    acceptedPeak = 0.0f;   // o "sim" era para a cadeia anterior
    syncChain();
    syncPresetBar();
    showMessage ("New preset. Use the + button to add a block.", false);
}

void TimbrexEditor::deletePresetRequested (const ui::PresetSession::Entry& entry)
{
    browser.setPending (std::nullopt);
    juce::String advice (entry.isFactory() ? "“Restore factory presets” brings it back."_u : juce::String ("The file goes to the Trash."));
    if (session.isOpen (entry))
        advice += " The sound stays, as Untitled.";
    confirmState = editState();
    confirm.ask ("Delete “"_u + entry.name + "”?"_u, advice, "Delete", false, [this, entry] { deletePreset (entry); });
}

void TimbrexEditor::deletePreset (const ui::PresetSession::Entry& entry)
{
    const bool wasOpen = session.isOpen (entry);
    const bool gone = ! entry.isFactory() && ! entry.file.existsAsFile();
    if (const auto error = session.remove (entry); error.isNotEmpty())
        showMessage (error, true);
    else
    {
        if (wasOpen)
            browser.getNameField().setText ({}, false);
        showMessage ((gone ? "Preset was already gone from disk: " : entry.isFactory() ? "Factory preset deleted: " : "Preset moved to the Trash: ") + entry.name, false);
    }
    browser.refresh();
    syncPresetBar();
}

void TimbrexEditor::saveRequested()
{
    if (! session.canSaveInPlace())
        return openPresetBrowser (true);
    if (const bool newer = processor.isPresetFromNewerVersion(); newer || processor.getSkippedBlocks().isNotEmpty())   // ADR-005, regra 3: nunca por cima sem perguntar
    {
        confirmState = editState();
        return confirm.ask ("“"_u + session.getName() + (newer ? "” was made in a newer Timbrex."_u : "” opened without some of its blocks."_u),
                            newer ? "Saving over it loses what this version can't open." : "Saving over it removes them from the file.", "Save a Copy", false, [this]
        {
            openPresetBrowser (true);
            browser.getNameField().setText (session.getName() + " (copy)", true);
        });
    }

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

void TimbrexEditor::syncUpdate()
{
    const auto found = update::Version::parse (ui::Preferences::getUpdateFound());
    topBar.setUpdate (found && *found > update::installed() ? found->toString() : juce::String());   // já instalada: some
}

void TimbrexEditor::checkForUpdates()
{
    updatePanel.showChecking();
    if (! updatePanel.isVisible())   // "Check Again" não tira o foco do botão
        updatePanel.open (getLocalArea (&topBar.getSettingsButton(), topBar.getSettingsButton().getLocalBounds()));
    updates.start();
}

void TimbrexEditor::checkForUpdatesIfDue()
{
    const auto now = juce::Time::currentTimeMillis();
    if (processor.wrapperType != juce::AudioProcessor::wrapperType_Standalone || ! ui::Preferences::getUpdateChecks() || ! update::isDue (now, ui::Preferences::getLastUpdateCheck()))
        return;
    ui::Preferences::setLastUpdateCheck (now);   // antes: uma falha também conta como a do dia
    updates.start();
}

void TimbrexEditor::showUndone (const juce::String& text, int sceneBefore)
{
    const int scene = processor.getScene();
    showMessage (scene == sceneBefore ? text : text + " in Scene " + ui::SceneButton::letter (scene), false);
}

void TimbrexEditor::undoRequested()
{
    const int scene = processor.getScene();
    if (processor.undo())
        showUndone ("Undone", scene);
    syncChain();
    syncPresetBar();
}

void TimbrexEditor::redoRequested()
{
    const int scene = processor.getScene();
    if (processor.redo())
        showUndone ("Redone", scene);
    syncChain();
    syncPresetBar();
}

// ---------------------------------------------------------------------------
// Cenas (TBX-503, ADR-010 §8 e §9)
// ---------------------------------------------------------------------------
void TimbrexEditor::selectScene (int scene)
{
    if (scene != processor.getScene())
    {
        if (dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) != nullptr)
            grabKeyboardFocus();   // fecha o campo de valor de um knob: o texto dele é da cena de antes
        processor.selectScene (scene);
        showMessage ("Scene " + ui::SceneButton::letter (scene) + (processor.sceneFollowsA (scene) ? ": same as A until you edit it" : ""), false);
    }
    syncChain();
    syncPresetBar();
}

juce::PopupMenu TimbrexEditor::buildSceneMenu (int scene)
{
    const auto from = "Copy " + ui::SceneButton::letter (scene) + " to ";
    const bool follows = processor.sceneFollowsA (scene);
    juce::PopupMenu menu;
    std::vector<int> others;
    for (int to = 0; to < Scenes::count; ++to)
        if (to != scene && ! (to == 0 && follows))   // quem segue a A já é igual a ela
        {
            others.push_back (to);
            menu.addItem (from + ui::SceneButton::letter (to), [this, scene, to] { copySceneRequested (scene, { to }); });
        }
    if (others.size() == 3)
        menu.addItem (from + "all scenes", [this, scene, others] { copySceneRequested (scene, others); });
    menu.addSeparator();
    menu.addItem ("Reset Scene", scene > 0 && ! follows, false, [this, scene] { resetSceneRequested (scene); });
    return menu;
}

void TimbrexEditor::askAboutScenes (const juce::String& question, const juce::String& action, std::function<void()> yes)
{
    confirmState = editState();
    confirm.ask (question, "The current settings will be replaced. You can undo this.", action, false,
                 [this, asked = processor.getPresetJsonInSceneA(), yes = std::move (yes)]
    {
        if (asked != processor.getPresetJsonInSceneA())   // a pergunta era sobre outros ajustes
            return showMessage ("The scenes changed in the meantime. Try again.", true);
        yes();
    });
}

void TimbrexEditor::copySceneRequested (int from, const std::vector<int>& to)
{
    const auto names = [] (const std::vector<int>& list)   // "B, C and D"
    {
        juce::String text;
        for (size_t i = 0; i < list.size(); ++i)
            text << (i == 0 ? "" : i + 1 == list.size() ? " and " : ", ") << ui::SceneButton::letter (list[i]);
        return text;
    };
    std::vector<int> lost;   // já editadas, com ajustes diferentes
    for (const int scene : to)
        if (! processor.sceneFollowsA (scene) && processor.scenesDiffer (from, scene))
            lost.push_back (scene);

    const auto copy = [this, from, to, names]
    {
        std::vector<int> followers;   // a A leva junto quem a segue
        if (std::find (to.begin(), to.end(), 0) != to.end() && processor.scenesDiffer (from, 0))
            for (int scene = 1; scene < Scenes::count; ++scene)
                if (processor.sceneFollowsA (scene) && std::find (to.begin(), to.end(), scene) == to.end())
                    followers.push_back (scene);
        processor.copyScene (from, to);
        syncChain();
        syncPresetBar();
        showMessage ("Scene " + ui::SceneButton::letter (from) + " copied to " + (to.size() == 3 ? "all scenes" : names (to))
                         + (followers.empty() ? "" : ". Also changed: " + names (followers) + ", same as A"), false);
    };
    if (lost.empty())
        return copy();
    askAboutScenes ((lost.size() == 1 ? "Replace Scene " : "Replace Scenes ") + names (lost) + " with a copy of Scene " + ui::SceneButton::letter (from) + "?", "Replace", copy);
}

void TimbrexEditor::resetSceneRequested (int scene)
{
    const auto name = "Scene " + ui::SceneButton::letter (scene);
    askAboutScenes ("Reset " + name + " to match Scene A?", "Reset Scene", [this, scene, name]
    {
        processor.resetScene (scene);
        syncChain();
        syncPresetBar();
        showMessage (name + " reset to match Scene A", false);
    });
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
    menu.addItem ("Block edits above 100% estimated CPU", true, ui::Preferences::getBlockOverload(), [safe = SafePointer<TimbrexEditor> (this)]
    {
        const bool on = ! ui::Preferences::getBlockOverload();
        ui::Preferences::setBlockOverload (on);
        if (safe != nullptr && safe->selector != nullptr)
            safe->selector->setBlockOverload (on);
    });
    menu.addSeparator();
    menu.addSubMenu ("Interface scale", scaleMenu);
    menu.addItem ("Reduce motion", true, Theme::reducedMotion().load(),
                  [] { const bool on = ! Theme::reducedMotion().load(); Theme::reducedMotion() = on; ui::Preferences::setReducedMotion (on); });
    menu.addSeparator();
    menu.addItem ("Calibrate the input and redo the first run", true, false,
                  [safe = SafePointer<TimbrexEditor> (this)] { if (safe != nullptr) safe->openOnboarding(); });
    menu.addSeparator();
    menu.addItem ("Timbrex " + update::installed().toString(), false, false, nullptr);
    menu.addItem ("Check for updates...", [safe = SafePointer<TimbrexEditor> (this)] { if (safe != nullptr) safe->checkForUpdates(); });
    if (! ui::isPlugin (processor))   // o plugin só consulta a pedido
        menu.addItem ("Check for updates automatically", true, ui::Preferences::getUpdateChecks(),
                      [] { ui::Preferences::setUpdateChecks (! ui::Preferences::getUpdateChecks()); });
    return menu;
}

void TimbrexEditor::openOnboarding()
{
    if (processor.getTuner().isActive())
        setTunerOpen (false);
    onboardingPresets = ui::PresetSession::visibleFactory();
    juce::StringArray names;
    for (const auto& e : onboardingPresets)
        names.add (e.name);
    onboarding.setPresets (names);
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
        if (confirm.isVisible() && confirmState != editState())
        {
            confirm.dismiss();   // a pergunta era sobre outra cadeia
            showMessage ("The chain changed in the meantime. Try again.", false);
        }
        if (selector != nullptr)
            selector->refresh();   // instâncias em uso mudam por fora (desfazer, preset, host)
        syncPresetBar();   // "modificado" também muda por fora (automação do host)
        syncTempo();
        // Latência de processamento: um buffer + o atraso informado ao host (reamostragem). Não inclui o conversor/driver.
        const int buffer = processor.getBlockSize();
        const auto cpu = readCpu();
        status.update (buffer, buffer + processor.getLatencySamples(), cpu);
        if (cpuPanel.isVisible())
            cpuPanel.set (cpu);
        announceBudget();
    }
}

// ---------------------------------------------------------------------------
// Tempo (TBX-506, ADR-012)
// ---------------------------------------------------------------------------
void TimbrexEditor::syncTempo()
{
    using Source = TimbrexProcessor::Tempo::Source;
    const auto tempo = processor.getTempo();
    ui::TempoView v;
    v.bpm = ui::bpmText (tempo.bpm);
    v.source = tempo.source == Source::preset ? "Preset" : tempo.source == Source::global ? "Global" : tempo.source == Source::host ? "Host" : "Host (last)";
    v.locked = tempo.isHost();
    v.lost = tempo.source == Source::hostLast;
    v.plugin = ui::isPlugin (processor);
    v.followHost = processor.isFollowingHost();
    if (v.plugin && v.followHost && processor.isHostTempoRefused())
        v.refused = std::isfinite (processor.getRefusedHostTempo()) ? ui::bpmText (processor.getRefusedHostTempo()) : juce::String ("invalid");
    v.global = processor.isTempoGlobal();
    if (const auto saved = processor.getPresetBpm(); saved && tempo.source == Source::preset && ui::bpmText (*saved) != v.bpm)
        v.saved = ui::bpmText (*saved);
    topBar.getTempo().set (v);
    tempoPanel.set (v);
    if (v.lost && ! toldTempoLost)
        showMessage ("Your DAW stopped sending the tempo. Keeping " + v.bpm + " BPM.", false);
    toldTempoLost = v.lost;
}

void TimbrexEditor::openTempoPanel()
{
    syncTempo();
    tempoPanel.open (getLocalArea (&topBar.getTempo(), topBar.getTempo().getLocalBounds()));
}

void TimbrexEditor::tapTempo()
{
    const double now = juce::Time::getMillisecondCounterHiRes();   // antes de tudo: é o momento do toque
    if (processor.getTempo().isHost())
        return showMessage ("Your DAW sets the tempo. Click the BPM to change that.", false);
    processor.tapTempo (now);
    topBar.getTempo().flash();
    syncTempo();
}

void TimbrexEditor::tapKey()
{
    if (! std::exchange (beatKeyHeld, juce::KeyPress::isKeyCurrentlyDown ('B')))
        tapTempo();
}

bool TimbrexEditor::keyStateChanged (bool)
{
    if (beatKeyHeld)
        beatKeyHeld = juce::KeyPress::isKeyCurrentlyDown ('B');
    return false;
}

bool TimbrexEditor::keyPressed (const juce::KeyPress& k)
{
    if (onboarding.isVisible())
        return false;   // o overlay cuida das próprias teclas; os atalhos do editor ficam parados por baixo
    if (k == juce::KeyPress::escapeKey && confirm.isVisible())
        return confirm.dismiss(), true;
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
        if (letter == 'n')                                                              return newPresetRequested(), true;
        if (letter == 's')                                                              return saveRequested(), true;
        if (letter == 'z')                                                              return mods.isShiftDown() ? redoRequested() : undoRequested(), true;
        return false;
    }

    if (const auto c = k.getTextCharacter(); c >= '1' && c <= '4' && ! mods.isAltDown() && ! mods.isCtrlDown() && ! browser.isOpen() && ! tuner.isVisible())
        return selectScene ((int) (c - '1')), true;
    if (const auto c = k.getTextCharacter(); (c == 'b' || c == 'B') && ! mods.isAltDown() && ! mods.isCtrlDown() && ! browser.isOpen())
        return tapKey(), true;
    if (const auto c = k.getTextCharacter (); (c == 't' || c == 'T') && ! mods.isAltDown() && ! mods.isCtrlDown())
        return setTunerOpen (! tuner.isVisible()), true;

    if (mods.isAltDown() && processor.getModel().split)   // com caminhos: Alt+setas anda na linha, atravessa os pontos e troca de caminho
    {
        const int dx = k.isKeyCode (juce::KeyPress::leftKey) ? -1 : k.isKeyCode (juce::KeyPress::rightKey) ? 1 : 0;
        const int dy = k.isKeyCode (juce::KeyPress::upKey) ? -1 : k.isKeyCode (juce::KeyPress::downKey) ? 1 : 0;
        if (dx != 0 || dy != 0)
        {
            if (selected == path::mixId && dx != 0)
                chain.run (path::movePoint (processor.getLayout(), processor.apvts, processor.getScene(), path::Point::mix, dx));
            else
                chain.stepBlock (selected, dx, dy);
            syncChain();
            return true;
        }
    }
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
        if (browser.isOpen())
            return true;   // clicar no fundo da faixa de confirmação leva o foco ao editor: o bloco por baixo do navegador fica
        const auto id = selected;
        if (id == path::mixId)
        {
            chain.run (path::removeMix (processor.getLayout(), processor.apvts));
            return true;
        }
        chain.run (path::removeBlock (processor.getLayout(), processor.apvts, id));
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
    chain.setBounds (r.removeFromTop (chain.getWantedHeight()));
    if (panel != nullptr)
        panel->setBounds (r);
    if (selector != nullptr)
        selector->setBounds (r.reduced (Theme::Space::l));   // a área do painel (o painel deixa a mesma margem)
    confirm.setBounds (r.reduced (Theme::Space::xxl, Theme::Space::xl).removeFromBottom (confirm.isVisible() ? confirm.getWantedHeight() : ui::ConfirmBanner::height));
    if (cpuPanel.isVisible())
        cpuPanel.setAnchor (getLocalArea (&status.getCpuMeter(), status.getCpuMeter().getLocalBounds()));
    if (tempoPanel.isVisible())
        tempoPanel.setAnchor (getLocalArea (&topBar.getTempo(), topBar.getTempo().getLocalBounds()));
    if (updatePanel.isVisible())
        updatePanel.setAnchor (getLocalArea (&topBar.getSettingsButton(), topBar.getSettingsButton().getLocalBounds()));
    browser.setBounds (getLocalBounds());
    tuner.setBounds (getLocalBounds());
    onboarding.setBounds (getLocalBounds());
}
