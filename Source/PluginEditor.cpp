#include "PluginEditor.h"
#include "Text.h"

namespace
{
    constexpr int topHeight = 56, chainHeight = 240, statusHeight = 28;   // DESIGN.md §2

    juce::String defaultSelection (const juce::StringArray& ids) { return ids.contains ("amp1") ? juce::String ("amp1") : ids[0]; }
}

TimbrexEditor::TimbrexEditor (TimbrexProcessor& p)
    : AudioProcessorEditor (&p),
      processor (p),
      chain (p),
      tuner (p.getTuner(), p.apvts, ParamIDs::tunerMute)
{
    setLookAndFeel (&lookAndFeel);
    setOpaque (true);
    setWantsKeyboardFocus (true);

    const auto message = [this] (const juce::String& text, bool isError) { showMessage (text, isError); };
    topBar.onTuner = [this] { setTunerOpen (! processor.getTuner().isActive()); };
    chain.onSelect = [this] (const juce::String& id) { selectBlock (id); };
    chain.onMessage = message;
    tuner.onClose = [this] { setTunerOpen (false); };

    addAndMakeVisible (topBar);
    addAndMakeVisible (chain);
    addAndMakeVisible (status);
    addChildComponent (tuner);

    selectBlock (defaultSelection (chain.refresh()));
    const bool tunerOn = processor.getTuner().isActive();   // outro editor pode ter deixado aberto
    tuner.setVisible (tunerOn);
    topBar.setTunerOpen (tunerOn);

    setResizable (true, true);
    setResizeLimits (960, 600, 2560, 1600);
    setSize (1280, 800);
    timerCallback();
    startTimerHz (30);
}

TimbrexEditor::~TimbrexEditor()
{
    if (openedTuner)
        processor.getTuner().setActive (false);   // editor fechado não pode deixar a saída muda
    stopTimer();
    panel.reset();
    setLookAndFeel (nullptr);
}

void TimbrexEditor::selectBlock (const juce::String& id)
{
    selected = id;
    chain.setSelected (id);
    if (panel != nullptr && panel->getInstanceId() == id)
        return;

    panel.reset();
    if (id.isNotEmpty())
    {
        panel = std::make_unique<ui::BlockPanel> (processor, id);
        panel->onMessage = [this] (const juce::String& text, bool isError) { showMessage (text, isError); };
        addAndMakeVisible (*panel);
        tuner.toFront (false);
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

void TimbrexEditor::timerCallback()
{
    chain.setLevels (processor.getInputPeak(), processor.getOutputPeak());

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
        // Latência de processamento: um buffer + o atraso informado ao host (reamostragem). Não inclui o conversor/driver.
        const int buffer = processor.getBlockSize();
        status.update (processor.getCurrentSampleRate(), buffer, buffer + processor.getLatencySamples(), processor.getCpuLoad());
    }
}

bool TimbrexEditor::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey && tuner.isVisible())
        return setTunerOpen (false), true;

    if (const auto c = k.getTextCharacter(); c == 't' || c == 'T')
        return setTunerOpen (! tuner.isVisible()), true;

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
            showMessage ("Bloco removido: " + ui::blockDisplayName (id), false);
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
        g.drawText ("Cadeia vazia. Use o botão + para adicionar um bloco."_u,
                    getLocalBounds().withTrimmedTop (topHeight + chainHeight).withTrimmedBottom (statusHeight),
                    juce::Justification::centred, false);
    }
}

void TimbrexEditor::resized()
{
    auto r = getLocalBounds();
    topBar.setBounds (r.removeFromTop (topHeight));
    status.setBounds (r.removeFromBottom (statusHeight));
    chain.setBounds (r.removeFromTop (chainHeight));
    if (panel != nullptr)
        panel->setBounds (r);
    tuner.setBounds (getLocalBounds());
}
