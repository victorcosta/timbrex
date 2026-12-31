#pragma once

#include "DreamerCab.h"

/** Gabinete do Vocare (TBX-753): 2x12, 11 captações, cada uma em Regular e EQ. 22 IRs embutidas, vc00.wav … vc21.wav, na ordem setup * 2 + voicing (voicing 0 = Regular, 1 = EQ).
    Mesmo motor do Dreamer Cab: mono, sem latência, troca em 20 ms, IRs prontas uma vez por banco e taxa. */
class VocareCab
{
public:
    static constexpr int numSetups = 11;
    static constexpr int numVoicings = 2;
    static constexpr int numIrs = numSetups * numVoicings;
    static constexpr int defaultSetup = 0;            // primeira captação, Regular

    static constexpr int flattened (int setup, int voicing) noexcept { return setup * numVoicings + voicing; }

    VocareCab() { engine.bank = DreamerCab::Bank::vocare; }
    void prepare (double sampleRate) { engine.prepare (sampleRate, DreamerCab::Bank::vocare); }
    void setSetup (int flattenedIndex) noexcept { engine.setSetup (flattenedIndex); }
    void process (float* mono, int numSamples) noexcept { engine.process (mono, numSamples); }
    void reset() noexcept { engine.reset(); }

    const std::vector<float>& getIr (int index) const { return engine.getIr (index); }
    size_t getSharedBytes() const { return engine.getSharedBytes(); }

private:
    DreamerCab engine;
};
