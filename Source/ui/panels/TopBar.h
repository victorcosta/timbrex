#pragma once

#include "../components/IconButton.h"
#include "Text.h"

namespace ui
{

/** Barra superior (DESIGN.md §2): marca, seletor de preset, salvar, A/B, desfazer/refazer, afinador e
    configurações. Presets, A/B, desfazer e configurações ainda não existem (TBX-206/207/307): os controles
    aparecem desabilitados, no lugar certo, para o layout não mudar quando chegarem. */
class TopBar final : public juce::Component
{
public:
    TopBar();

    std::function<void()> onTuner;
    void setTunerOpen (bool open) { tuner.setToggleState (open, juce::dontSendNotification); }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    /** TextButton com ícone de 14 px à esquerda do texto (Salvar, Afinador). */
    struct IconTextButton final : juce::TextButton
    {
        IconTextButton (const juce::String& text, Icons::Id icon);
        void paintButton (juce::Graphics&, bool over, bool down) override;
        int idealWidth() const;

        Icons::Id icon;
        Icons::Cached cache;
    };

    IconButton prevPreset { Icons::Id::chevronLeft, "Preset anterior" };
    IconButton nextPreset { Icons::Id::chevronRight, "Próximo preset"_u };
    IconTextButton save { "Salvar", Icons::Id::save };
    juce::TextButton abA { "A" }, abB { "B" };
    IconButton undo { Icons::Id::undo, "Desfazer" }, redo { Icons::Id::redo, "Refazer" };
    IconTextButton tuner { "Afinador", Icons::Id::tuner };
    IconButton settings { Icons::Id::settings, "Configurações de áudio"_u };

    juce::String presetName { "Sem título"_u };
    juce::Rectangle<int> wordmarkArea, presetBox, presetNameArea, separator;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TopBar)
};

} // namespace ui
