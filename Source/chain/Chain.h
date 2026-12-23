#pragma once

#include "Block.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

/** Máximo de blocos numa cadeia; precisa ser >= a soma de maxInstances de blockTypes() (testParameters confere). */
inline constexpr int kPoolSize = 116;   // 29 tipos x 4 instâncias

/** Ordem do sinal publicada para a thread de áudio. Imutável depois de publicada; aponta para o pool. */
struct Chain
{
    std::array<Block*, kPoolSize> blocks {};
    int size = 0;
    uint64_t generation = 0;
};

/**
    Roda a cadeia e troca a cadeia sem trava (ADR-004 §3).

    - A interface publica uma Chain nova num ponteiro atômico. No começo do process(), a thread de
      áudio vê o pendente, faz fade-out de 10 ms, pega a cadeia com exchange, dá reset() nos blocos
      que entraram e faz fade-in de 10 ms.
    - A thread de áudio nunca aloca nem libera: as cadeias são criadas e apagadas pela interface,
      que só apaga as de geração menor que a ativa (collectGarbage).
    - publish() e collectGarbage() não são thread-safe entre si: o processor chama os dois com a mesma trava.
*/
class ChainRunner
{
public:
    // Thread da interface
    void publish (std::unique_ptr<Chain>);
    void collectGarbage();

    // prepareToPlay (nunca roda junto com process): adota o pendente direto, sem fade
    void prepare (const juce::dsp::ProcessSpec&);

    // Thread de áudio. scratch: 2 canais; buffers maiores que ele são processados em pedaços.
    void process (juce::AudioBuffer<float>&, juce::AudioBuffer<float>& scratch, const BlockContext&) noexcept;

    // Diagnóstico e testes (thread da interface)
    size_t getNumHeldChains() const noexcept { return owned.size(); }
    uint64_t getActiveGeneration() const noexcept { return activeGeneration.load(); }
    uint64_t getLastPublishedGeneration() const noexcept { return nextGeneration - 1; }   // thread da interface
    int getLastPublishedSize() const noexcept { return owned.empty() ? 0 : owned.back()->size; }   // thread da interface

private:
    void adopt() noexcept;
    void runBlock (Block&, juce::dsp::AudioBlock<float> main, juce::dsp::AudioBlock<float> dry,
                   const BlockContext&) noexcept;
    void addLoad (Block&, juce::int64 ticks, int numSamples) noexcept;   // telemetria por bloco (ADR-008 §1)

    std::atomic<Chain*> pending { nullptr };
    std::atomic<uint64_t> activeGeneration { 0 };
    Chain* active = nullptr;                          // só a thread de áudio
    std::vector<std::unique_ptr<Chain>> owned;        // só a interface; dona de todas as cadeias
    uint64_t nextGeneration = 1;                      // só a interface
    juce::SmoothedValue<float> swapGain { 1.0f };     // fade de troca, 10 ms
    double sampleRate = 48000.0;
};
