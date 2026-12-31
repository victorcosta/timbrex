#pragma once

#include <juce_dsp/juce_dsp.h>

#include "Rhythm.h"

/** Tremolo: modulação de amplitude por LFO (senoidal ou triangular). A taxa vem em Hz ou, com
    o sync ligado, de uma divisão de nota e do bpm do host.

    O ganho vai de 1 (início do ciclo) até 1 - depth. O bpm é passado em cada process(); a
    mesma assinatura vale para o BlockContext do ADR-004 (o adaptador passa ctx.bpm). A fase
    do LFO roda livre, a não ser que setBeatPhase diga onde a batida está (TBX-743).
    O bloco da cadeia usa setSyncedRate, com as figuras de Rhythm.h (TBX-506). */
class Tremolo
{
public:
    enum class Wave { sine, triangle };
    enum class Division { whole, half, quarter, dottedEighth, eighth, tripletEighth, sixteenth };

    void prepare (const juce::dsp::ProcessSpec& spec);
    void process (juce::dsp::ProcessContextReplacing<float>& context, double bpm = 120.0) noexcept;
    void reset() noexcept;
    int getLatencySamples() const noexcept { return 0; }

    void setRate (float hz) noexcept;        // 0,1 a 20 Hz (sem sync)
    /** Com Sync: a velocidade da figura, que pode passar da faixa do knob. Menor ou igual a 0 = vale o setRate. */
    void setSyncedRate (float hz) noexcept { syncedHz = hz; }
    /** Onde o ciclo deve estar na primeira amostra do próximo process(), de 0 a 1; negativo = roda livre (TBX-743). */
    void setBeatPhase (double target) noexcept { beat.setPhase (target); }
    void setDepth (float amount) noexcept;   // 0 a 1
    void setWave (Wave newWave) noexcept { wave = newWave; }
    void setSync (bool on) noexcept { sync = on; }
    void setDivision (Division newDivision) noexcept { division = newDivision; }

    /** Quantas semínimas dura um ciclo do LFO na divisão dada. */
    static float beatsPerCycle (Division division) noexcept;

private:
    juce::SmoothedValue<float> rateSm, depthSm;

    Wave wave = Wave::sine;
    Division division = Division::eighth;
    bool sync = false;
    float syncedHz = 0.0f, rateHz = 4.0f, depth = 0.5f;
    double sampleRate = 48000.0;
    double phase = 0.0;
    rhythm::BeatLock beat;
    float gainState = 1.0f, gainCoef = 0.0f;
};
