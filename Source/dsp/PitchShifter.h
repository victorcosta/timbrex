#pragma once

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <memory>
#include <vector>

/**
    Transposição polifônica pelo Signalsmith Stretch (TBX-409, ADR-006), usada pelos blocos Pitch e Octaver.

    - Até 2 vozes. Cada uma transpõe a média dos canais e entra igual em L e R; o seco segue estéreo.
    - O seco não atrasa. A voz chega getVoiceLatencySamples() depois (bloco de análise de ~43 ms), e o bloco
      informa latência 0 ao host, como um delay.
    - Ganhos (seco e vozes) suavizados em 20 ms. Aloca só em prepare(); process() e os setters servem na thread de áudio.
*/
class PitchShifter
{
public:
    static constexpr int maxVoices = 2;

    PitchShifter();
    ~PitchShifter();

    void prepare (double sampleRate, int maxBlockSize, int numVoices);
    void reset() noexcept;

    void setVoice (int index, float semitones, float gain) noexcept;   // ganho linear
    void setDryGain (float gain) noexcept;

    void process (juce::dsp::AudioBlock<float> block) noexcept;

    int getVoiceLatencySamples() const noexcept { return latency; }

private:
    struct Voice;
    std::array<std::unique_ptr<Voice>, maxVoices> voices;   // o Stretch fica no .cpp (cabeçalho pesado)
    int numVoices = 1, latency = 0;
    std::vector<float> mono, voiceOut, wet;
    juce::SmoothedValue<float> dry { 1.0f };

    JUCE_DECLARE_NON_COPYABLE (PitchShifter)
};
