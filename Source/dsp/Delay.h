#pragma once

#include "Tremolo.h"

#include <juce_dsp/juce_dsp.h>

/** Delay digital estéreo (até 2 canais) com feedback e mix, mais, tudo opcional e neutro por padrão:
    - figura rítmica (Division): o tempo do parâmetro (ou do Tap) é a batida (semínima) e a figura vale sempre
      sobre ela, com os fatores do Tremolo (1/4 = 1x, 1/8 pontuada = 0,75x, 1/8 = 0,5x, 1/8T = 1/3x, 1/16 = 0,25x,
      1/1 = 4x). Se o resultado não cabe nos 2 s da linha (ex.: 1500 ms em 1/1 = 6 s), é dividido por 2 até caber;
    - filtro passa-baixas e passa-altas de um polo no laço de feedback, então a 1ª repetição sai limpa e
      cada repetição seguinte perde mais agudos/graves;
    - modulação (wow/flutter): um LFO senoidal sobre o atraso, até +-2,5 ms, que também desafina as repetições.
    Mix: lei de MixLaw.h (0-50% efeito sobe em curva até ficar igual ao original; 50-100% o original some). Com
    feedback 0 e mix 50% a 1ª repetição tem o nível do original.
    Sem Sync por enquanto: ele volta com o tempo global (TBX-506). */
class Delay
{
public:
    using Division = Tremolo::Division;

    static constexpr float minTimeMs = 10.0f, maxTimeMs = 1500.0f;   // faixa do parâmetro "Time"
    static constexpr float lowpassOffHz = 20000.0f, highpassOffHz = 20.0f;   // neutros: filtro desligado
    static constexpr float maxModDepthMs = 2.5f;
    static constexpr float maxEchoMs = 1999.0f;   // limite do eco: cabe na linha de 2 s a qualquer taxa

    void prepare (const juce::dsp::ProcessSpec& spec);
    void reset();

    void setParameters (float timeMs, float feedback, float mix) noexcept;
    void setDivision (Division newDivision) noexcept { division = newDivision; }
    void setFilter (float lowpassHz, float highpassHz) noexcept { lowpassCutoff = lowpassHz; highpassCutoff = highpassHz; }
    void setModulation (float rateHz, float depth) noexcept { modRate = rateHz; modDepth = depth; }   // depth 0 a 1

    void process (const juce::dsp::AudioBlock<float>& block) noexcept;

    /** Tempo do eco (ms): a batida `beatMs` vezes a figura, dividido por 2 até caber em `maxMs`. */
    static float echoTimeMs (float beatMs, Division division, float maxMs = maxEchoMs) noexcept;

private:
    static constexpr int maxChannels = 2;

    float onePoleCoef (float hz) const noexcept;

    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> line { 1 };
    juce::SmoothedValue<float> delaySamples, feedbackSmoothed, mixSmoothed, lowpassCoef, highpassCoef, highpassAmount, modDepthSamples;
    double sampleRate = 48000.0;

    float timeMs = 380.0f, lowpassCutoff = lowpassOffHz, highpassCutoff = highpassOffHz, modRate = 0.8f, modDepth = 0.0f;
    Division division = Division::quarter;

    float lowpassState[maxChannels] {}, highpassState[maxChannels] {};
    double modPhase = 0.0;

    static constexpr float maxDelaySeconds = 2.0f;
};
