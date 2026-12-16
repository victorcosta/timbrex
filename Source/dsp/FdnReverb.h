#pragma once

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <vector>

/** Reverb de rede de atraso com realimentação (FDN, Jot 1991; matriz de Hadamard, 8 linhas).

    Entrada: L e R separados, cada um com seu pré-delay e seus 4 all-pass em série (difusão, mesmos tempos nos dois
    canais) -> 8 linhas de atraso. L entra só nas linhas pares e R só nas ímpares (vetores de entrada de suportes
    disjuntos, logo ortogonais), e a saída L sai só das linhas pares e a R só das ímpares: um som só em L começa a
    cauda em L e a matriz de Hadamard o espalha para R depois da primeira volta (um som
    alternando L e R não vira mono no reverb). Com L = R (mono) o comportamento e o nível são os da entrada somada.
    Laço: cada linha sai com ganho de absorção (decaimento RT60 do tipo e do tamanho) e um passa-baixas de um
    polo (abafamento: os agudos decaem antes dos graves); a matriz de Hadamard 8x8 (ortogonal, sem perda de
    energia) mistura as linhas. O comprimento das linhas oscila de leve (LFO lento por linha) para a cauda
    não soar metálica. As linhas pares e ímpares são independentes na saída, o que decorrela os dois
    canais. A cauda é normalizada (modelo de energia do laço com o passa-baixas) para ter a mesma
    energia do sinal de entrada em ruído branco contínuo, em qualquer tipo, tamanho e abafamento (+-1,1 dB), então
    no mix 50% efeito e original têm o mesmo nível (lei do Mix em MixLaw.h).

    Tipos (Sala, Salão, Placa): tabela de comprimento das linhas, faixa de RT60, difusão, brilho e modulação.
    O parâmetro "tamanho" escala o comprimento das linhas (0,5x a 1,5x) e o RT60 de forma exponencial.

    Sem estalo: tamanho, abafamento, pré-delay e mix são suavizados e a cada 32 amostras os ganhos e
    comprimentos são recalculados e interpolados (a mudança de tamanho dobra a altura da cauda por um instante,
    como uma fita). A troca de tipo apaga o wet em 15 ms, limpa os buffers no silêncio e volta em 15 ms (a cauda
    antiga é cortada, mas sem degrau). Com mix 0 o processamento pára e os buffers são limpos, então a cauda
    antiga não volta quando o mix sobe.

    Mesma forma de um Block do ADR-004 (sem herdar): prepare, process, reset, getLatencySamples.
    O juce::dsp::Reverb (Freeverb) é de 8 combs, sem tipos, sem pré-delay e sem estéreo decorrelacionado;
    por isso esta classe é própria. Aloca só em prepare. */
class FdnReverb
{
public:
    enum class Type { room, hall, plate };

    void prepare (const juce::dsp::ProcessSpec& spec);
    void process (juce::dsp::ProcessContextReplacing<float>& context) noexcept;
    void reset() noexcept;
    int getLatencySamples() const noexcept { return 0; }

    void setType (Type newType) noexcept;
    void setSize (float size) noexcept;          // 0 a 1 (0,5 = tamanho nominal do tipo)
    void setDamping (float damping) noexcept;    // 0 a 1 (0 = brilhante, 1 = escuro)
    void setPreDelay (float ms) noexcept;        // 0 a 200 ms
    void setMix (float mix) noexcept;            // 0 a 1, lei de MixLaw.h: 0-50% o efeito sobe até igualar o original, 50-100% o original some

    /** RT60 nominal (graves) em segundos do tipo e tamanho, para testes e para a interface. */
    static float rt60Seconds (Type type, float size) noexcept;

    static constexpr int lines = 8;
    static constexpr float maxPreDelayMs = 200.0f;

private:
    static constexpr int numDiffusers = 4;
    static constexpr int chunk = 32;   // amostras entre as atualizações de ganho e comprimento

    struct Preset;
    static const Preset& preset (Type t) noexcept;

    void clearState() noexcept;
    void applyType (Type t) noexcept;
    void updateChunk (int n) noexcept;

    // preBuf e diffBuf guardam os dois canais (L, depois R); os índices e os tempos são iguais nos dois.
    std::vector<float> lineBuf, preBuf, diffBuf;
    std::array<int, numDiffusers> diffLen {}, diffPos {};
    int lineMask = 0, preMask = 0, writePos = 0, preWrite = 0, diffCap = 0;

    // Por linha. nominal = comprimento (amostras) no tamanho 0,5; delayNow/Step formam a rampa da fatia.
    std::array<float, lines> nominal {}, delayNow {}, delayEnd {}, delayStep {}, gain {}, lpState {}, lfoPhase {};
    float lpCoef = 0.0f, trim = 1.0f, preNow = 0.0f, preEnd = 0.0f, preStep = 0.0f, diffGain = 0.6f;

    juce::SmoothedValue<float> sizeSm { 0.5f }, dampSm { 0.4f }, preSm { 0.0f }, mixSm { 0.0f }, typeGainSm { 1.0f };

    Type currentType = Type::room, targetType = Type::room;
    bool idle = true;
    double sampleRate = 48000.0;
};
