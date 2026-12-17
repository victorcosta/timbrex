#pragma once

#include "../BlockStyle.h"
#include "../components/Footswitch.h"
#include "../components/Knob.h"
#include "LibraryBrowser.h"
#include "PluginProcessor.h"
#include "dsp/TapTempo.h"

namespace ui
{

/** Painel do bloco selecionado (DESIGN.md §2). Genérico: monta os controles a partir do grupo de parâmetros
    da instância ("delay1.*"), sem o "<id>.bypass", que vira o footswitch do cabeçalho:
    float/int -> Knob L; bool -> interruptor no rodapé; escolha -> combo no rodapé.
    Blocos com arquivo (amp, gabinete) ganham à direita a biblioteca (TBX-306): lista de capturas ou IRs da pasta de
    biblioteca, com "Outro arquivo…" (de qualquer lugar) e "Remover" embaixo; aceitam o arquivo solto sobre o painel.
    Se o preset aponta para um arquivo que não existe mais, o painel mostra o nome dele, o aviso e "Localizar…". */
class BlockPanel final : public juce::Component,
                         public juce::FileDragAndDropTarget
{
public:
    BlockPanel (TimbrexProcessor&, const juce::String& instanceId, LibraryIndex&);
    ~BlockPanel() override;

    std::function<void (const juce::String& text, bool isError)> onMessage;
    std::function<void (const juce::File& folder)> onLibraryFolder;   // "Pasta…" da biblioteca: o editor troca e reindexa
    LibraryBrowser* getLibraryBrowser() { return library.get(); }

    const juce::String& getInstanceId() const { return id; }
    void refreshFile();   // timer do editor e depois de carregar/remover
    /** "Localizar…": usa `file` no lugar do arquivo que o preset aponta e não existe mais. */
    void locate (const juce::File& file);

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    // arquivo solto sobre o painel (amp: .nam; gabinete: IR)
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { fileDropHint = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { fileDropHint = false; repaint(); }
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    void loadFile (const juce::File&);
    void chooseFile();
    void chooseLibraryFolder();
    void locateFile();
    void applyChorusMode (bool flanger);
    void layoutKnobs();
    static constexpr int knobRowGap = 8;   // folga em cima e embaixo de cada linha de knobs
    void focusOfChildComponentChanged (FocusChangeType) override { repaint(); }   // anel do link do TONE3000, desenhado aqui
    void tapTempo();

    TimbrexProcessor& processor;
    const juce::String id, name;
    const BlockStyle style;
    juce::File file, missing;   // missing: o arquivo que o preset aponta e não existe mais (ADR-005 §9)

    Footswitch power;
    std::unique_ptr<juce::ParameterAttachment> powerAttachment;

    juce::Viewport knobView;     // antes dos knobs: é destruído depois deles
    juce::Component knobHolder;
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
    std::unique_ptr<LibraryBrowser> library;
    bool fileDropHint = false, fileRefreshed = false;

    Icons::Cached chipIcon;
    juce::Rectangle<int> controlsArea, fileArea, headerArea, knobsArea, footerArea, fileTextArea, toneArea, emptyHintArea;
    const juce::String toneLabel { "Capturas gratuitas em" };
    const juce::String emptyHint { "Sem captura, o amp deixa o som passar limpo. Arraste um arquivo .nam aqui ou escolha na biblioteca."_u };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BlockPanel)
};

} // namespace ui
