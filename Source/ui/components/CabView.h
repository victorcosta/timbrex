#pragma once

#include "../Theme.h"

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

} // namespace ui
