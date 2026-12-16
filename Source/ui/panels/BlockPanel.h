#pragma once

#include "../BlockStyle.h"
#include "../components/Footswitch.h"
#include "../components/Knob.h"
#include "PluginProcessor.h"
#include "dsp/TapTempo.h"

namespace ui
{

/** Painel do bloco selecionado (DESIGN.md §2). Genérico: monta os controles a partir do grupo de parâmetros
    da instância ("delay1.*"), sem o "<id>.bypass", que vira o footswitch do cabeçalho:
    float/int -> Knob L; bool -> interruptor no rodapé; escolha -> combo no rodapé.
    Blocos com arquivo (amp, gabinete) ganham à direita o painel do arquivo, onde o TBX-306 põe a biblioteca.
    Se o preset aponta para um arquivo que não existe mais, o painel mostra o nome dele, o aviso e "Localizar…". */
class BlockPanel final : public juce::Component
{
public:
    BlockPanel (TimbrexProcessor&, const juce::String& instanceId);
    ~BlockPanel() override;

    std::function<void (const juce::String& text, bool isError)> onMessage;

    const juce::String& getInstanceId() const { return id; }
    void refreshFile();   // timer do editor e depois de carregar/remover
    /** "Localizar…": usa `file` no lugar do arquivo que o preset aponta e não existe mais. */
    void locate (const juce::File& file);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void chooseFile();
    void locateFile();
    void applyChorusMode (bool flanger);
    void tapTempo();

    TimbrexProcessor& processor;
    const juce::String id, name;
    const BlockStyle style;
    juce::File file, missing;   // missing: o arquivo que o preset aponta e não existe mais (ADR-005 §9)

    Footswitch power;
    std::unique_ptr<juce::ParameterAttachment> powerAttachment;

    juce::OwnedArray<Knob> knobs;
    Knob* delayKnob = nullptr;      // só no chorus: a faixa do atraso e a realimentação dependem do modo
    Knob* feedbackKnob = nullptr;
    std::unique_ptr<juce::ParameterAttachment> modeAttachment;
    double delayLo = 0.0, delayHi = 0.0;
    juce::TextButton tapButton { "Tap" };   // só no delay: escreve o tempo nos parâmetros (desfazer inclui)
    TapTempo tap;
    juce::Label echoLabel;   // só no delay: "Eco: 375 ms" (Time x Division)
    juce::OwnedArray<juce::ParameterAttachment> echoAttachments;
    juce::OwnedArray<juce::ToggleButton> toggles;
    juce::OwnedArray<juce::ComboBox> combos;
    juce::OwnedArray<juce::Label> comboLabels;
    // depois dos controles: são destruídos antes deles
    juce::OwnedArray<juce::AudioProcessorValueTreeState::SliderAttachment> knobAttachments;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::ButtonAttachment> toggleAttachments;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::ComboBoxAttachment> comboAttachments;

    juce::TextButton loadButton, clearButton { "Remover" }, locateButton { "Localizar…"_u };
    std::unique_ptr<juce::HyperlinkButton> tone3000;
    std::unique_ptr<juce::FileChooser> chooser;

    Icons::Cached chipIcon;
    juce::Rectangle<int> controlsArea, fileArea, headerArea, knobsArea, footerArea, fileTextArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BlockPanel)
};

} // namespace ui
