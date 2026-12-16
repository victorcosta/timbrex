#pragma once

#include "Tremolo.h"

#include <juce_dsp/juce_dsp.h>

/** Delay digital estéreo (até 2 canais) com feedback e mix, mais, tudo opcional e neutro por padrão:
    - sync: o tempo vem de uma divisão de nota e do bpm do host (as mesmas divisões do Tremolo). Se a divisão
      não cabe nos 2 s da linha (ex.: 1/1 a 60 bpm = 4 s), o tempo é dividido por 2 até caber;
    - ping-pong: a entrada vira mono e as repetições alternam L, R, L, R... em pares de mesmo nível
      (1, 1, fb, fb, fb², fb²...): a passagem L -> R não leva o feedback, a R -> L leva. Com Feedback 0 saem
      duas repetições (uma em L e uma em R), e a cauda tem o dobro de repetições até sumir;
    - filtro passa-baixas e passa-altas de um polo no laço de feedback, então a 1ª repetição sai limpa e
      cada repetição seguinte perde mais agudos/graves;
    - modulação (wow/flutter): um LFO senoidal sobre o atraso, até +-2,5 ms, que também desafina as repetições.
    Mix: lei de MixLaw.h (0-50% efeito sobe em curva até ficar igual ao original; 50-100% o original some). Com
    feedback 0 e mix 50% a 1ª repetição tem o nível do original.
    O bpm vem em cada process(); a mesma assinatura vale para o BlockContext do ADR-004. */
class Delay
{
public:
    using Division = Tremolo::Division;

    static constexpr float minTimeMs = 10.0f, maxTimeMs = 1500.0f;   // faixa do parâmetro "Time"
    static constexpr float lowpassOffHz = 20000.0f, highpassOffHz = 20.0f;   // neutros: filtro desligado
    static constexpr float maxModDepthMs = 2.5f;

    void prepare (const juce::dsp::ProcessSpec& spec);
    void reset();

    void setParameters (float timeMs, float feedback, float mix) noexcept;
    void setSync (bool on) noexcept { sync = on; }
    void setDivision (Division newDivision) noexcept { division = newDivision; }
    void setPingPong (bool on) noexcept { pingPong = on; }
    void setFilter (float lowpassHz, float highpassHz) noexcept { lowpassCutoff = lowpassHz; highpassCutoff = highpassHz; }
    void setModulation (float rateHz, float depth) noexcept { modRate = rateHz; modDepth = depth; }   // depth 0 a 1

    void process (const juce::dsp::AudioBlock<float>& block, double bpm = 120.0) noexcept;

    /** Tempo (ms) de uma divisão de nota no bpm dado (bpm inválido = 120), dividido por 2 até caber em `maxMs`. */
    static float syncedTimeMs (Division division, double bpm, float maxMs) noexcept;

private:
    static constexpr int maxChannels = 2;

    float onePoleCoef (float hz) const noexcept;

    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> line { 1 };
    juce::SmoothedValue<float> delaySamples, feedbackSmoothed, mixSmoothed, pingPongSmoothed, lowpassCoef, highpassCoef, highpassAmount, modDepthSamples;
    double sampleRate = 48000.0;

    float timeMs = 380.0f, lowpassCutoff = lowpassOffHz, highpassCutoff = highpassOffHz, modRate = 0.8f, modDepth = 0.0f;
    bool sync = false, pingPong = false;
    Division division = Division::dottedEighth;

    float lowpassState[maxChannels] {}, highpassState[maxChannels] {};
    double modPhase = 0.0;

    static constexpr float maxDelaySeconds = 2.0f;
};
