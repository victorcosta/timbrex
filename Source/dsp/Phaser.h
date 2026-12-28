#pragma once

#include <juce_dsp/juce_dsp.h>

#include "Rhythm.h"

/** Phaser: cascata de filtros all-pass de 1ª ordem com a frequência varrida por um LFO senoidal
    (em escala exponencial), feedback e mistura com o seco. Os dois canais ficam defasados em 90
    graus no LFO. Parâmetros contínuos são suavizados; o número de estágios é discreto e a troca é
    um crossfade de 15 ms entre as saídas com o número antigo e o novo (uma troca no meio
    de outra recomeça o crossfade a partir do número que estava de destino).

    O JUCE tem juce::dsp::Phaser, mas ele tem 6 estágios fixos e não suaviza os parâmetros.
    Cada par de estágios gera um notch; com 4 estágios os notches ficam em ~0,41x e ~2,4x a
    frequência central (a central é a média geométrica dos dois).

    Mesma forma de um Block do ADR-004 (sem herdar). */
class Phaser
{
public:
    void prepare (const juce::dsp::ProcessSpec& spec);
    void process (juce::dsp::ProcessContextReplacing<float>& context) noexcept;
    void reset() noexcept;
    int getLatencySamples() const noexcept { return 0; }

    void setRate (float hz) noexcept;         // 0,05 a 10 Hz
    /** Com Sync: a velocidade da figura, que pode passar da faixa do knob. Menor ou igual a 0 = vale o setRate. */
    void setSyncedRate (float hz) noexcept { syncedHz = hz; }
    /** Onde o ciclo deve estar na primeira amostra do próximo process(), de 0 a 1; negativo = roda livre (TBX-743). */
    void setBeatPhase (double target) noexcept { beat.setPhase (target); }
    void setDepth (float amount) noexcept;    // 0 a 1; 1 varre +-2 oitavas ao redor da central
    void setCentre (float hz) noexcept;       // 100 a 4000 Hz
    void setFeedback (float amount) noexcept; // -0,9 a 0,9
    void setMix (float mix) noexcept;         // 0 = seco; 0,5 = notches mais fundos
    void setStages (int stages) noexcept;     // 2 a 12 (arredondado para par); padrão 4; troca com crossfade de 15 ms

private:
    static constexpr int maxStages = 12;
    static constexpr int updateInterval = 8;   // amostras entre cálculos do tan()

    juce::SmoothedValue<float> rateSm, depthSm, feedbackSm, mixSm;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> centreSm;

    float syncedHz = 0.0f, rateHz = 0.5f, depth = 0.6f, centreHz = 800.0f, feedback = 0.3f, mix = 0.5f;
    int stages = 4, fromStages = 4;        // fromStages: de onde vem o crossfade ao trocar os estágios
    int preparedChannels = 2;
    juce::SmoothedValue<float> stageFadeSm;   // 0 = saída com fromStages, 1 = saída com stages
    double sampleRate = 48000.0;
    double phase = 0.0;
    rhythm::BeatLock beat;

    std::array<std::array<float, maxStages>, 2> state {};
    std::array<float, 2> lastWet {};
};
