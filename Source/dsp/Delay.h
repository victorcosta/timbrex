#pragma once

#include "Tremolo.h"

#include <juce_dsp/juce_dsp.h>

#include <vector>

/** Delay digital estéreo (até 2 canais) com feedback e mix, mais, tudo opcional e neutro por padrão:
    - figura rítmica (Division): o tempo do parâmetro (ou do Tap) é a batida (semínima) e a figura vale sempre
      sobre ela, com os fatores do Tremolo (1/4 = 1x, 1/8 pontuada = 0,75x, 1/8 = 0,5x, 1/8T = 1/3x, 1/16 = 0,25x,
      1/1 = 4x). A linha tem 12 s, e toda combinação cabe: a figura nunca é reduzida (ADR-012);
    - Sync: com setTempo (bpm > 0) a batida é o BPM, e mudar de tempo é um crossfade de 40 ms, sem deslizar a afinação.
      Sem ele, girar o Time desliza, como numa fita;
    - filtro passa-baixas e passa-altas de um polo no laço de feedback, então a 1ª repetição sai limpa e
      cada repetição seguinte perde mais agudos/graves;
    - modulação (wow/flutter): um LFO senoidal sobre o atraso, até +-2,5 ms, que também desafina as repetições.
    Mix: lei de MixLaw.h (0-50% efeito sobe em curva até ficar igual ao original; 50-100% o original some). Com
    feedback 0 e mix 50% a 1ª repetição tem o nível do original. */
class Delay
{
public:
    using Division = Tremolo::Division;

    static constexpr float minTimeMs = 10.0f, maxTimeMs = 1500.0f;   // faixa do parâmetro "Time"
    static constexpr float lowpassOffHz = 20000.0f, highpassOffHz = 20.0f;   // neutros: filtro desligado
    static constexpr float maxModDepthMs = 2.5f;
    static constexpr float maxEchoMs = 12000.0f;   // 1/1 a 20 BPM

    void prepare (const juce::dsp::ProcessSpec& spec);
    /** Instantâneo: a linha não é zerada (seriam megabytes na thread de áudio); o que foi gravado antes deixa de ser lido. */
    void reset() noexcept;

    void setParameters (float timeMs, float feedback, float mix) noexcept;
    void setDivision (Division newDivision) noexcept { division = newDivision; }
    /** > 0: Sync, com a batida neste BPM em vez do Time. 0 = sem Sync. */
    void setTempo (double newBpm) noexcept { bpm = std::isfinite (newBpm) && newBpm > 0.0 ? newBpm : 0.0; }
    void setFilter (float lowpassHz, float highpassHz) noexcept { lowpassCutoff = lowpassHz; highpassCutoff = highpassHz; }
    void setModulation (float rateHz, float depth) noexcept { modRate = rateHz; modDepth = depth; }   // depth 0 a 1

    void process (const juce::dsp::AudioBlock<float>& block) noexcept;

    /** Tempo do eco (ms): a batida `beatMs` vezes a figura. */
    static float echoTimeMs (float beatMs, Division division) noexcept;

private:
    static constexpr int maxChannels = 2;

    float onePoleCoef (float hz) const noexcept;

    float read (int channel, float delay) const noexcept;
    void push (int channel, float x) noexcept { line[2 * (size_t) writePos + (size_t) channel] = x; }
    void advance() noexcept;
    /** O eco do canal agora, com os dois tempos enquanto um crossfade passa de um ao outro. */
    float tap (int channel, float delay, float from) const noexcept;
    float nextDelay (float wanted) noexcept;   // uma amostra: anda o deslize ou o crossfade

    std::vector<float> line;                  // L e R intercalados
    int writePos = 0, size = 0, written = 0;  // written: amostras gravadas desde o reset, até encher a linha
    float fadeFrom = 0.0f, fadeWeight = 1.0f;
    int fadePos = 0, fadeLength = 1;
    bool fading = false;
    double bpm = 0.0;
    juce::SmoothedValue<float> delaySamples, feedbackSmoothed, mixSmoothed, lowpassCoef, highpassCoef, highpassAmount, modDepthSamples;
    double sampleRate = 48000.0;

    float timeMs = 380.0f, lowpassCutoff = lowpassOffHz, highpassCutoff = highpassOffHz, modRate = 0.8f, modDepth = 0.0f;
    Division division = Division::quarter;

    float lowpassState[maxChannels] {}, highpassState[maxChannels] {};
    double modPhase = 0.0;
};
