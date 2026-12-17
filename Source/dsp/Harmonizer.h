#pragma once

#include "Tuner.h"   // YinDetector

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <cstdint>
#include <vector>

/**
    Harmonizador PSOLA (TBX-409, ADR-006): 2 vozes com intervalo fixo em semitons, para notas isoladas.

    - O YIN do afinador (janela curta, a cada 5 ms) mede o período da média dos canais. Marcas de análise são postas
      a cada período, no pico positivo da onda; cada voz copia grãos de 2 períodos (janela de Hann) em passos de
      período ÷ razão. Sem tom (silêncio, ruído, acorde), os grãos usam 5 ms, o que vira um shifter granular simples.
    - O seco não atrasa. A voz chega entre getVoiceLatencySamples() (2 períodos de 70 Hz, ~29 ms, o necessário para
      o grão mais grave já ter entrado inteiro) e isso mais 1 período da nota. O bloco informa latência 0 ao host.
    - Acordes saem com falhas (o período é de uma nota só); para eles existem o Pitch e o Octaver.
    - Aloca só em prepare(); process() e os setters servem na thread de áudio.
*/
class Harmonizer
{
public:
    static constexpr int numVoices = 2;

    void prepare (double sampleRate, int maxBlockSize);
    void reset() noexcept;

    void setVoice (int index, float semitones, float gain) noexcept;   // ganho linear
    void setDryGain (float gain) noexcept;

    void process (juce::dsp::AudioBlock<float> block) noexcept;

    int getVoiceLatencySamples() const noexcept { return latency; }

    /** Ganho dos grãos para a voz sair no nível da entrada: 1 subindo; descendo, o que iguala a energia da soma
        das janelas de Hann (largura 2 períodos, passo período ÷ razão). */
    static float windowNorm (float ratio) noexcept;

private:
    struct Mark { double pos = 0.0; float period = 0.0f; };
    struct Voice
    {
        double next = 0.0;   // centro do próximo grão, no tempo de saída (amostras)
        float semitones = 0.0f, ratio = 1.0f, norm = 1.0f;
        juce::SmoothedValue<float> gain { 0.0f };
        std::vector<float> out;   // acumulador circular dos grãos
    };

    void analyse() noexcept;
    void addGrains (Voice&) noexcept;
    const Mark* latestMarkAtOrBefore (double t) const noexcept;

    YinDetector yin;
    double sr = 48000.0;
    int hop = 240, maxPeriod = 686, latency = 1372, holdHops = 20, misses = 0;
    float defaultPeriod = 240.0f, period = 240.0f;
    int64_t written = 0;       // amostras de entrada já recebidas
    int sinceAnalysis = 0;
    double nextMark = 0.0;

    std::vector<float> in, frame;
    int inMask = 0, outMask = 0;

    static constexpr int maxMarks = 512;   // cobre a latência + 1 período com o período mais curto (1,4 kHz)
    std::array<Mark, maxMarks> marks {};
    int markCount = 0, markNewest = -1;

    std::array<Voice, numVoices> voices;
    juce::SmoothedValue<float> dry { 1.0f };
};
