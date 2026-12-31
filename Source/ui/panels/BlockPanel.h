#pragma once

#include "../BlockStyle.h"
#include "../components/Footswitch.h"
#include "../components/CabView.h"
#include "../components/Knob.h"
#include "../components/OptionButton.h"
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
    AskConfirm onConfirm;   // carregar um arquivo que pode passar do orçamento (ADR-008)
    std::function<void (const juce::File& folder)> onLibraryFolder;   // "Pasta…" da biblioteca: o editor troca e reindexa
    std::function<void()> onChangeModel;   // nome do bloco com o chevron: abre o seletor em Change Model (TBX-722)
    LibraryBrowser* getLibraryBrowser() { return library.get(); }

    const juce::String& getInstanceId() const { return id; }
    void refreshFile();   // timer do editor e depois de carregar/remover
    void refreshTempo();   // timer do editor: com Sync, o andamento que vale e o que ele dá neste bloco; o controle que o Sync substitui se apaga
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
    void setUpAlbus();
    void layoutAlbus();
    void refreshAlbus();   // o que a chave Voice e o canal overdrive deixam sem efeito se apaga, mas continua girando
    static constexpr int knobRowGap = 8;   // folga em cima e embaixo de cada linha de knobs
    void focusOfChildComponentChanged (FocusChangeType) override { repaint(); }   // anel do link do TONE3000, desenhado aqui
    void tapTempo();

    /** O nome do bloco no cabeçalho é este botão (TBX-722): desenha só o chevron e o foco; o nome é do paint do painel. */
    struct ModelButton final : juce::Button
    {
        ModelButton();
        void paintButton (juce::Graphics&, bool over, bool down) override;
        void focusGained (FocusChangeType) override { repaint(); }
        void focusLost (FocusChangeType) override { repaint(); }
    };
    static constexpr int chevronWidth = 22;

    TimbrexProcessor& processor;
    const juce::String id, name;
    const BlockStyle style;
    juce::File file, missing;   // missing: o arquivo que o preset aponta e não existe mais (ADR-005 §9)

    Footswitch power;
    std::unique_ptr<juce::ParameterAttachment> powerAttachment;
    ModelButton modelButton;

    juce::Viewport knobView;     // antes dos knobs: é destruído depois deles
    juce::Component knobHolder;
    juce::OwnedArray<Knob> knobs;
    Knob* delayKnob = nullptr;      // só no chorus: a faixa do atraso e a realimentação dependem do modo
    Knob* feedbackKnob = nullptr;

    /** Separa o knob que é do Timbrex dos que o amp original tem (BlockStyle::ownParam); no Albus, também os grupos do amp. */
    struct OwnMark final : juce::Component
    {
        explicit OwnMark (const juce::String& text = "Timbrex") : caption (text) { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics&) override;
        const juce::String caption;
        static constexpr int height = 16;
        bool showsLine = true;
        int knobWidth = 0;
    };
    OwnMark ownMark;
    Knob* ownKnob = nullptr;
    juce::OwnedArray<OwnMark> groupMarks;   // só no Albus: Clean, Overdrive, Power e Timbrex
    std::unique_ptr<SegmentedChoice> voiceChoice;
    std::unique_ptr<juce::ParameterAttachment> channelAttachment;
    std::unique_ptr<CabView> cabView;   // só no Dreamer Cab, no lugar do combo de microfone e posição
    std::unique_ptr<VocareCabView> vocareView;   // só no Vocare Cab: duas colunas e Regular/EQ
    std::unique_ptr<AlbusCabView> albusCabView;   // só no Albus Cab: um cartão por falante
    std::unique_ptr<juce::ParameterAttachment> modeAttachment;
    double delayLo = 0.0, delayHi = 0.0;
    juce::TextButton tapButton { "Tap" };   // só nos delays: escreve o Time ou o Tempo (desfazer inclui)
    TapTempo tap;
    juce::Label echoLabel;   // Delay: "Echo: 375 ms" no rodapé (Time x Division); Dual Delay: refreshTempo, no cabeçalho
    Knob* tempoKnob = nullptr;   // só no Dual Delay
    Knob* ownSpeedKnob = nullptr;   // o que o Sync substitui: Tempo (Dual Delay), Time (Delay) ou Rate; o Rotary não tem
    bool canSync = false;
    std::optional<bool> syncShown;   // o estado que os controles mostram
    juce::OwnedArray<juce::ParameterAttachment> echoAttachments;
    juce::OwnedArray<juce::ToggleButton> toggles;
    juce::OwnedArray<juce::ComboBox> combos;
    juce::OwnedArray<juce::Label> comboLabels;
    // depois dos controles: são destruídos antes deles
    juce::OwnedArray<juce::AudioProcessorValueTreeState::SliderAttachment> knobAttachments;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::ButtonAttachment> toggleAttachments;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::ComboBoxAttachment> comboAttachments;

    juce::TextButton loadButton, clearButton { "Remove" }, locateButton { "Locate…"_u };
    std::unique_ptr<juce::HyperlinkButton> tone3000;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<LibraryBrowser> library;
    bool fileDropHint = false, fileRefreshed = false;
    const bool isMix, joined;   // a união dos caminhos (TBX-708): sem liga/desliga nem Change Model; sem Mix, o Pan não vale

    Icons::Cached chipIcon;
    juce::Rectangle<int> controlsArea, fileArea, headerArea, knobsArea, footerArea, fileTextArea, toneArea, emptyHintArea;
    const juce::String toneLabel { "Free captures at" };
    const juce::String emptyHint { "With no capture, the amp passes the sound through clean. Drag a .nam file here or choose one from the library." };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BlockPanel)
};

} // namespace ui
