#pragma once

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <memory>
#include <vector>

class AlbusCab;
class VocareCab;

/** Convolução de gabinete por IR embutida (TBX-751, TBX-753, TBX-754). Mono, sem latência. Convolução própria, e não a do JUCE: aquela carrega a IR em segundo plano, e aqui a troca de microfone precisa cair no callback da cena. As IRs de cada banco ficam prontas
    na memória, uma vez por taxa e divididas por todas as instâncias; trocar é um crossfade de 20 ms entre duas convoluções da mesma entrada.
    Começo da IR em FIR direta (uma partição), o resto por FFT em partições iguais. DreamerCab, VocareCab e AlbusCab são o mesmo motor em bancos diferentes. */
class DreamerCab
{
public:
    static constexpr int numIrs = 28;
    /** Uma medida que existe no pacote. Só estas: nenhuma combinação é inventada nem aproximada. O índice vai para presets e automação: a lista não muda. */
    struct Setup { const char* mic; const char* position; const char* file; };
    static const std::array<Setup, numIrs>& setups();

    static constexpr int defaultSetup = 1;            // SM57, Cap Edge

    void prepare (double sampleRate);                 // fora da thread de áudio: pode aquecer as IRs desta taxa
    void setSetup (int index) noexcept;               // na tabela acima; passa de uma à outra em 20 ms
    void process (float* mono, int numSamples) noexcept;
    void reset() noexcept;

    /** A IR na taxa preparada, com o ganho do bloco, para os testes. */
    const std::vector<float>& getIr (int index) const { return set->ir[(size_t) index]; }
    /** Memória das IRs prontas numa taxa, dividida por todas as instâncias. */
    size_t getSharedBytes() const;

private:
    friend class AlbusCab;
    friend class VocareCab;
    enum class Bank { dreamer, vocare, albus };

    struct Set   // tudo o que não muda num banco numa taxa
    {
        Set (double rate, Bank bank);
        int part = 128, parts = 0;                   // amostras por partição, e quantas
        std::vector<std::vector<float>> ir;
        std::vector<std::vector<float>> spectra;     // parts x (2 part + 2): reais e imaginários intercalados
    };
    static std::shared_ptr<const Set> setFor (double rate, Bank bank);
    static const char* resource (Bank bank, int index);
    static int count (Bank bank);

    void prepare (double sampleRate, Bank bank);
    void computeTail (int ir, std::vector<float>& tail) noexcept;
    void finishPartition() noexcept;

    Bank bank = Bank::dreamer;
    std::shared_ptr<const Set> set;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> input;                        // a partição anterior e a atual
    std::vector<float> history;                      // espectros das últimas `parts` partições de entrada
    std::vector<float> work, tailNow, tailNext, outNow, outNext;
    int filled = 0, newest = 0;                      // amostras na partição atual; posição do espectro mais novo
    int current = 0, next = 0, wanted = 0;           // IRs: a que soa, a que entra, a pedida
    int fadeLeft = 0, fadeLength = 1;
    bool fresh = true;                               // nada soou ainda: a IR pedida vale direto
};
