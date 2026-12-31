#pragma once

#include "OptionButton.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace ui
{

/** Microfone e posição do Dreamer Cab (TBX-751, DESIGN.md §4): a lista de microfones e o falante de frente, com um ponto em cada lugar medido.
    Tudo é um parâmetro só ("setup"). */
class CabView final : public juce::Component
{
public:
    explicit CabView (juce::RangedAudioParameter& setup);
    ~CabView() override;

    juce::String getMic() const;
    juce::String getPosition() const;
    /** "Close mic". */
    juce::String getPlacement() const;
    std::function<void()> onChange;

    void pickMic (const juce::String&);        // mantém a posição, se o microfone a tem; senão Cap Edge, ou a primeira que ele tem
    void pickPosition (const juce::String&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Choice;
    class MicButton;
    class PointButton;

    void show (int newIndex);
    void set (int newIndex);
    void step (bool mics, int by);

    int index = 0;
    juce::OwnedArray<Choice> mics, points;
    juce::Rectangle<float> frontArea;
    float frontScale = 1.0f;
    std::unique_ptr<juce::ParameterAttachment> attachment;   // por último: chama show()

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CabView)
};

/** Painel do Vocare Cab (TBX-753): microfones e misturas em duas colunas, e Regular/EQ.
    Os nomes vêm das choices de "setup" e "voicing"; mistura é a choice com " + ". */
class VocareCabView final : public juce::Component
{
public:
    VocareCabView (juce::RangedAudioParameter& setup, juce::RangedAudioParameter& voicing);
    ~VocareCabView() override;

    juce::String getSetup() const;
    juce::String getVoicing() const;
    /** "Single mic" ou "Blend". */
    juce::String getPlacement() const;
    std::function<void()> onChange;

    void pickSetup (int index);
    void pickVoicing (int index);
    /** Em janela compacta, reserva o topo da coluna dos knobs para Regular/EQ. Zero mantém o layout lateral. */
    void setCompactRightColumn (int width);
    static constexpr int compactVoicingHeight = 68;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void showSetup (int newIndex);
    void showVoicing (int newIndex);

    int setupIndex = 0, voicingIndex = 0, compactRightWidth = 0;
    juce::StringArray setupNames, voicingNames;
    juce::OwnedArray<OptionButton> mics, blends, voices;
    juce::Label note;
    std::unique_ptr<juce::ParameterAttachment> setupAttachment, voicingAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocareCabView)
};

/** Painel do Albus Cab (TBX-754, maquete albus-cab.html): um cartão por falante, com o desenho da caixa e os microfones dele. Tudo é um parâmetro só ("setup"), com as opções
    "falante - microfone". */
class AlbusCabView final : public juce::Component
{
public:
    explicit AlbusCabView (juce::RangedAudioParameter&);
    ~AlbusCabView() override;

    juce::String getSpeaker() const { return cards[(size_t) card()].name; }
    juce::String getMic() const;
    /** "4x12 closed back" ou "1x12 ported". */
    juce::String getCabinet() const { return cards[(size_t) card()].cabinet; }
    std::function<void()> onChange;

    /** Escolhe o falante e volta ao último microfone usado nele. */
    void pickSpeaker (int index);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    struct Card { const char* name; const char* cabinet; const char* maker; int speakers; int first, count; };   // first e count: as opções dele no parâmetro
    static const std::array<Card, 2> cards;
    int card() const { return index >= cards[1].first ? 1 : 0; }
    void pick (int setup);

    int index = 0;
    std::array<int, 2> lastMic { 0, 3 };
    std::array<juce::Rectangle<int>, 2> cardBounds;
    juce::OwnedArray<OptionButton> options;
    std::unique_ptr<juce::ParameterAttachment> attachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AlbusCabView)
};

} // namespace ui
