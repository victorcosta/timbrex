#pragma once

#include "DreamerCab.h"

/** Gabinetes do Albus (TBX-754): o Celestion G12-65 num 4x12 e o Electro-Voice EVM12L num 1x12. Quatro IRs embutidas, ac00.wav a ac03.wav, na ordem de `setups`.
    Mesmo motor do Dreamer Cab: mono, sem latência, troca em 20 ms, IRs prontas uma vez por banco e taxa. */
class AlbusCab
{
public:
    struct Setup { const char* speaker; const char* mic; };
    static constexpr int numIrs = 4;
    /** A ordem é a dos valores do parâmetro no host e nos presets: não muda (ver SetupCabBlock). */
    static constexpr std::array<Setup, (size_t) numIrs> setups { { { "G12-65", "e906" }, { "EVM12L", "SM57" }, { "EVM12L", "N22" }, { "EVM12L", "Both mics" } } };
    static constexpr int defaultSetup = 0;

    AlbusCab() { engine.bank = DreamerCab::Bank::albus; }
    void prepare (double sampleRate) { engine.prepare (sampleRate, DreamerCab::Bank::albus); }
    void setSetup (int index) noexcept { engine.setSetup (index); }
    void process (float* mono, int numSamples) noexcept { engine.process (mono, numSamples); }
    void reset() noexcept { engine.reset(); }

    const std::vector<float>& getIr (int index) const { return engine.getIr (index); }
    size_t getSharedBytes() const { return engine.getSharedBytes(); }

private:
    DreamerCab engine;
};
