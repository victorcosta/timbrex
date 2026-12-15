#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "ui/LookAndFeel.h"
#include "ui/panels/BlockPanel.h"
#include "ui/panels/ChainView.h"
#include "ui/panels/StatusBar.h"
#include "ui/panels/TopBar.h"
#include "ui/panels/Tuner.h"

/** Tela principal (DESIGN.md §2): barra superior, cadeia, painel do bloco selecionado e status;
    o afinador cobre tudo quando aberto. */
class TimbrexEditor final : public juce::AudioProcessorEditor,
                              private juce::Timer
{
public:
    explicit TimbrexEditor (TimbrexProcessor&);
    ~TimbrexEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    /** Seleciona o bloco e monta o painel dele (vazio = nenhum). */
    void selectBlock (const juce::String& instanceId);
    const juce::String& getSelectedBlock() const { return selected; }
    void setTunerOpen (bool open);

private:
    void timerCallback() override;
    void syncChain();
    void showMessage (const juce::String& text, bool isError) { status.showMessage (text, isError); }

    TimbrexLookAndFeel lookAndFeel;   // antes dos filhos: é destruído depois deles
    TimbrexProcessor& processor;

    ui::TopBar topBar;
    ui::ChainView chain;
    std::unique_ptr<ui::BlockPanel> panel;
    ui::StatusBar status;
    ui::TunerOverlay tuner;

    juce::String selected;
    bool openedTuner = false;   // só fecha o afinador ao sair se foi este editor que abriu
    int ticks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TimbrexEditor)
};
