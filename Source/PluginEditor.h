#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "ui/LibraryIndex.h"
#include "ui/LookAndFeel.h"
#include "ui/PresetSession.h"
#include "ui/components/ConfirmBanner.h"
#include "ui/panels/BlockPanel.h"
#include "ui/panels/BlockSelector.h"
#include "ui/panels/ChainView.h"
#include "ui/panels/Onboarding.h"
#include "ui/panels/PresetBrowser.h"
#include "ui/panels/StatusBar.h"
#include "ui/panels/TopBar.h"
#include "ui/panels/Tuner.h"
#include "ui/panels/TempoPanel.h"
#include "ui/panels/UpdatePanel.h"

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
    bool keyStateChanged (bool isKeyDown) override;

    /** Seleciona o bloco e monta o painel dele (vazio = nenhum). */
    void selectBlock (const juce::String& instanceId);
    const juce::String& getSelectedBlock() const { return selected; }

    /** Seletor de blocos no lugar do painel (TBX-722): vazio = Add Block; senão Change Model desse bloco. */
    void openBlockSelector (const juce::String& changeInstanceId = {}, int index = -1, int segment = -1);
    /** `restoreFocus`: devolve o foco a quem abriu (fechar sem escolher); depois de uma escolha o foco vai para o bloco. */
    void closeBlockSelector (bool restoreFocus = true);
    ui::BlockSelector* getBlockSelector() const { return selector.get(); }
    /** A escolha do seletor, pela regra de CPU (ADR-008): faz ou pergunta antes. `changeId` vazio = acrescentar. */
    void chooseModel (const juce::String& changeId, const juce::String& typeId);
    ui::ConfirmBanner& getConfirmBanner() { return confirm; }
    ui::CpuPanel& getCpuPanel() { return cpuPanel; }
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

    // --- Versão nova (TBX-736) ---
    /** "Check for updates..." do menu: abre o painel e consulta. */
    void checkForUpdates();
    /** A automática, silenciosa: só no app, no máximo uma por dia, se ligada. */
    void checkForUpdatesIfDue();
    ui::UpdatePanel& getUpdatePanel() { return updatePanel; }

    // --- Tempo (TBX-506, ADR-012) ---
    void openTempoPanel();
    ui::TempoPanel& getTempoPanel() { return tempoPanel; }

    // --- Cenas (TBX-503, ADR-010 §8 e §9) ---
    void selectScene (int scene);
    /** Clique direito numa cena: Copy para as outras e Reset Scene. */
    juce::PopupMenu buildSceneMenu (int scene);

    // --- Presets e desfazer (TBX-307) ---
    ui::PresetSession& getPresetSession() { return session; }
    ui::PresetBrowser& getPresetBrowser() { return browser; }
    void openPresetBrowser (bool saveMode);
    bool isPresetBrowserOpen() const { return browser.isOpen(); }
    /** Carrega o preset; com mudanças não salvas abre o navegador pedindo confirmação antes de descartar. */
    void requestLoadPreset (const ui::PresetSession::Entry&);
    void stepPreset (int direction);
    /** Cmd/Ctrl+N e os botões New: cadeia vazia, "Untitled". Com mudanças não salvas, pergunta antes na faixa de confirmação. */
    void newPresetRequested();
    /** Lixeira, Delete/Backspace ou clique direito no navegador (TBX-726): pergunta na faixa de confirmação e exclui. */
    void deletePresetRequested (const ui::PresetSession::Entry&);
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
    void startNewPreset();
    void deletePreset (const ui::PresetSession::Entry&);
    void saveAs (const juce::String& name, const juce::String& folder);
    void syncPresetBar();
    void syncUpdate();   // o ponto no Settings
    void syncTempo();
    void tapTempo();
    void tapKey();       // a tecla B: segurada, a repetição não conta
    /** Pergunta antes de substituir ajustes de cena; se eles mudarem com a faixa aberta, o "sim" não vale. */
    void askAboutScenes (const juce::String& question, const juce::String& action, std::function<void()> yes);
    void copySceneRequested (int from, const std::vector<int>& to);
    void resetSceneRequested (int scene);
    /** "Undone", e a cena em que foi, se o desfazer trocou de cena. */
    void showUndone (const juce::String& text, int sceneBefore);
    void syncChain();
    void stepScale (int direction);
    void closeOnboarding();
    void addModel (const juce::String& typeId);
    void changeModel (const juce::String& changeId, const juce::String& typeId);
    /** Acrescenta a uma mensagem o aviso de que a cadeia está perto do limite, se estiver. */
    juce::String withBudgetNote (const juce::String& text);
    /** O pico estimado subiu de nível por fora (preset, sessão, automação, buffer): avisa uma vez. */
    void announceBudget();
    /** Uma edição da interface acima de 85 % estimados (ADR-008): pergunta, faz direto se já houve um "sim" para essa carga, ou recusa se a
        trava das preferências estiver ligada e passar de 100 %. A pergunta só vale enquanto a cadeia, os arquivos, o preset e o áudio forem os mesmos. */
    void askConfirm (const budget::Check&, const juce::String& what, const juce::String& action, std::function<void()> yes);
    juce::String sessionState() const;   // preset, taxa e buffer
    juce::String editState() const;      // o mesmo, com a cadeia e os arquivos
    ui::CpuReading readCpu();
    void setCpuPanelOpen (bool);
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
    std::pair<int, int> addPlace { -1, -1 };                           // onde o Add Block põe o bloco: posição e trecho
    bool panelJoined = true;                                           // o painel do Mix foi montado com Mix, ou para as saídas L e R
    std::optional<Theme::Category> lastAddCategory;                    // a última categoria do Add Block, nesta janela
    ui::StatusBar status;
    ui::ConfirmBanner confirm;
    ui::CpuPanel cpuPanel;
    ui::UpdatePanel updatePanel;
    ui::TempoPanel tempoPanel;
    bool toldTempoLost = false, beatKeyHeld = false;
    update::Checker updates;
    float acceptedPeak = 0.0f;                      // o pico estimado do último "sim" (desce com a cadeia); 0 = nenhum em vigor
    juce::String acceptedSession, acceptedState;    // preset e áudio dele; e a cadeia da última conferência
    ui::DeviceMisses deviceDropouts;
    juce::String confirmState;   // editState() de quando a pergunta abriu
    std::vector<ui::PresetSession::Entry> onboardingPresets;   // os botões do passo 3, na ordem (os excluídos ficam de fora)
    budget::Level announced = budget::Level::ok;   // o último nível avisado
    ui::PresetBrowser browser;
    ui::TunerOverlay tuner;
    ui::OnboardingOverlay onboarding;
    juce::TooltipWindow tooltips { this };   // sem ela nenhuma dica (setTooltip) aparece

    juce::String selected;
    bool openedTuner = false;   // só fecha o afinador ao sair se foi este editor que abriu
    int ticks = 0;
    float uiScale = 1.0f;
    double lastTickMs = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TimbrexEditor)
};
