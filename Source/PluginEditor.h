#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "ui/LibraryIndex.h"
#include "ui/LookAndFeel.h"
#include "ui/PresetSession.h"
#include "ui/panels/BlockPanel.h"
#include "ui/panels/BlockSelector.h"
#include "ui/panels/ChainView.h"
#include "ui/panels/Onboarding.h"
#include "ui/panels/PresetBrowser.h"
#include "ui/panels/StatusBar.h"
#include "ui/panels/TopBar.h"
#include "ui/panels/Tuner.h"

/** Tela principal (DESIGN.md §2): barra superior, cadeia, painel do bloco selecionado e status;
    o afinador cobre tudo quando aberto. */
class TimbrexEditor final : public juce::AudioProcessorEditor,
                              private juce::Timer,
                              private juce::ChangeListener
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

    /** Seletor de blocos no lugar do painel (TBX-722): vazio = Add Block; senão Change Model desse bloco. */
    void openBlockSelector (const juce::String& changeInstanceId = {});
    /** `restoreFocus`: devolve o foco a quem abriu (fechar sem escolher); depois de uma escolha o foco vai para o bloco. */
    void closeBlockSelector (bool restoreFocus = true);
    ui::BlockSelector* getBlockSelector() const { return selector.get(); }
    void setTunerOpen (bool open);

    // --- Escala e tamanho (DESIGN.md §2): 75% a 200%, salva nas preferências; o tamanho mínimo é de 960×600 na escala ---
    static constexpr int minWidth = 960, minHeight = 600, maxWidth = 2560, maxHeight = 1600;
    static constexpr std::array<float, 6> scaleSteps { 0.75f, 1.0f, 1.25f, 1.5f, 1.75f, 2.0f };
    /** Muda a escala (limitada a 75%-200%) mantendo o tamanho da janela na tela, até o mínimo. */
    void setUiScale (float);
    float getUiScale() const { return uiScale; }

    /** Menu da engrenagem: escala, reduzir movimento e refazer a primeira abertura. */
    juce::PopupMenu buildSettingsMenu();
    void openOnboarding();
    bool isOnboardingOpen() const { return onboarding.isVisible(); }

    // --- Presets, A/B e desfazer (TBX-307) ---
    ui::PresetSession& getPresetSession() { return session; }
    ui::PresetBrowser& getPresetBrowser() { return browser; }
    void openPresetBrowser (bool saveMode);
    bool isPresetBrowserOpen() const { return browser.isOpen(); }
    /** Carrega o preset; com mudanças não salvas abre o navegador pedindo confirmação antes de descartar. */
    void requestLoadPreset (const ui::PresetSession::Entry&);
    void stepPreset (int direction);
    /** Cmd/Ctrl+S e o botão Salvar: grava por cima do preset atual, ou abre o "Salvar como" se ele não tem arquivo. */
    void saveRequested();
    void undoRequested();
    void redoRequested();

    // --- Biblioteca de capturas e IRs (TBX-306) ---
    ui::LibraryIndex& getLibrary() { return library; }
    /** Troca a pasta de biblioteca (também a dos presets do usuário, <pasta>/Presets) e reindexa. */
    void setLibraryFolder (const juce::File&);

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;   // histórico de desfazer mudou
    void loadPresetNow (const ui::PresetSession::Entry&);
    void saveAs (const juce::String& name, const juce::String& folder);
    void syncPresetBar();
    void syncChain();
    void stepScale (int direction);
    void closeOnboarding();
    void showMessage (const juce::String& text, bool isError) { status.showMessage (text, isError); }

    TimbrexLookAndFeel lookAndFeel;   // antes dos filhos: é destruído depois deles
    TimbrexProcessor& processor;
    ui::PresetSession session;

    ui::LibraryIndex library;   // antes do painel: o navegador do painel o escuta
    ui::TopBar topBar;
    ui::ChainView chain;
    std::unique_ptr<ui::BlockPanel> panel;
    std::unique_ptr<ui::BlockSelector> selector;
    std::vector<std::unique_ptr<ui::BlockSelector>> retiredSelectors;   // os fechados saem depois do callback que os fechou
    juce::Component::SafePointer<juce::Component> selectorOpener;      // quem tinha o foco ao abrir (o ＋ ou o nome do bloco)
    std::optional<Theme::Category> lastAddCategory;                    // a última categoria do Add Block, nesta janela
    ui::StatusBar status;
    ui::PresetBrowser browser;
    ui::TunerOverlay tuner;
    ui::OnboardingOverlay onboarding;

    juce::String selected;
    bool openedTuner = false;   // só fecha o afinador ao sair se foi este editor que abriu
    int ticks = 0;
    float uiScale = 1.0f;
    double lastTickMs = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TimbrexEditor)
};
