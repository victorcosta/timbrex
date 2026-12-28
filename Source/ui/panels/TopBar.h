#pragma once

#include "../components/IconButton.h"
#include "../components/SceneButton.h"
#include "../components/TempoBox.h"
#include "Text.h"

namespace ui
{

/** Barra superior (DESIGN.md §2): marca, seletor de preset (nome com ponto âmbar de "modificado", setas para
    anterior e próximo), salvar, as quatro cenas, desfazer/refazer, tempo, afinador e configurações (escala, reduzir movimento,
    primeira abertura). Só mostra e avisa: quem sabe de presets e desfazer é o editor. */
class TopBar final : public juce::Component
{
public:
    TopBar();

    std::function<void()> onTuner;
    std::function<void()> onSettings;   // o editor abre o menu sob o botão
    std::function<void (int direction)> onStepPreset;   // -1 anterior, +1 próximo
    std::function<void()> onBrowsePresets;               // clique no nome
    std::function<void()> onNew;
    std::function<void()> onSave;
    std::function<void (int scene)> onScene;             // 0 = A
    std::function<void (int scene)> onSceneMenu;         // o editor abre o menu sob o botão
    std::function<void()> onUndo, onRedo;
    std::function<void()> onTempo, onTap;                // clique no BPM (abre o painel) e no Tap

    /** Nome do preset e o ponto de "modificado". */
    void setPreset (const juce::String& name, bool modified);
    void setUndoState (bool canUndo, bool canRedo);
    /** A cena atual, e quais ainda seguem a A. */
    void setScenes (int current, const std::array<bool, 4>& followsA);
    TempoBox& getTempo() { return tempo; }
    SceneButton& getSceneButton (int scene) { return scenes[(size_t) scene]; }
    /** Caixa do seletor de preset, em coordenadas da barra (o navegador abre embaixo dela). */
    juce::Rectangle<int> getPresetBox() const { return presetBox; }
    juce::String getPresetName() const { return preset.getButtonText(); }
    bool isModified() const { return preset.modified; }
    void setTunerOpen (bool open) { tuner.setToggleState (open, juce::dontSendNotification); }
    IconButton& getSettingsButton() { return settings; }
    /** Ponto no Settings: há uma versão nova ("0.3.0"; vazio = nenhuma). */
    void setUpdate (const juce::String& version);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    /** TextButton com ícone de 14 px à esquerda do texto (Salvar, Afinador); `compact`: só o ícone, com 16 px. */
    struct IconTextButton final : juce::TextButton
    {
        IconTextButton (const juce::String& text, Icons::Id icon, Icons::Id compactIcon);
        void paintButton (juce::Graphics&, bool over, bool down) override;
        int idealWidth() const;

        Icons::Id icon, compactIcon;   // sozinho, o ícone precisa dizer mais: o ＋ do New é o mesmo de acrescentar bloco
        bool compact = false;
        Icons::Cached cache;
    };

    /** Nome do preset como botão (Enter/Espaço abrem o navegador), com o ponto âmbar quando há mudança não salva. */
    struct PresetButton final : juce::Button
    {
        PresetButton();
        void set (const juce::String& name, bool isModified);
        void paintButton (juce::Graphics&, bool over, bool down) override;
        void focusGained (FocusChangeType) override;
        void focusLost (FocusChangeType) override;

        bool modified = false;
        bool focusVisible = false;
    };

    PresetButton preset;
    IconButton prevPreset { Icons::Id::chevronLeft, "Previous preset" };
    IconButton nextPreset { Icons::Id::chevronRight, "Next preset" };
    IconTextButton newPreset { "New", Icons::Id::plus, Icons::Id::newDocument };
    IconTextButton save { "Save", Icons::Id::save, Icons::Id::save };
    std::array<SceneButton, 4> scenes { SceneButton (0), SceneButton (1), SceneButton (2), SceneButton (3) };
    IconButton undo { Icons::Id::undo, "Undo" }, redo { Icons::Id::redo, "Redo" };
    IconTextButton tuner { "Tuner", Icons::Id::tuner, Icons::Id::tuningFork };
    TempoBox tempo;
    IconButton settings { Icons::Id::settings, "Settings" };

    juce::Rectangle<int> wordmarkArea, presetBox, separator;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TopBar)
};

} // namespace ui
