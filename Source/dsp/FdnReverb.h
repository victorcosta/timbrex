#pragma once

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <vector>

/** Reverb no modelo do Strymon blueSky (TBX-413): Decay, Pre-Delay, Mix, Low Damp, High Damp, Type e Mod.

    Room, Hall e Plate: rede de atraso com realimentação (FDN, Jot 1991; matriz de Hadamard, 8 linhas).
    Entrada: L e R separados, cada um com seu pré-delay e seus all-pass em série (difusão, mesmos tempos nos dois
    canais) -> 8 linhas de atraso. L entra só nas linhas pares e R só nas ímpares (vetores de entrada de suportes
    disjuntos, logo ortogonais), e a saída L sai só das linhas pares e a R só das ímpares: um som só em L começa a
    cauda em L e a matriz de Hadamard o espalha para R depois da primeira volta. Com L = R (mono) o comportamento e o
    nível são os da entrada somada.
    Laço: cada linha sai com um passa-baixas de um polo (High Damp: os agudos decaem antes), uma prateleira de graves
    de um polo (Low Damp: os graves decaem antes) e o ganho de absorção (RT60 dos médios); a matriz de Hadamard 8x8
    (ortogonal) mistura as linhas. O comprimento das linhas oscila (um LFO lento por linha); Mod aumenta a excursão
    e a velocidade, sem desafinar (desvio de altura abaixo de 10 cents).

    O caráter de cada tipo vem do começo da resposta, não só do tamanho:
    - Room: reflexões iniciais curtas e densas (taps de 2 a 25 ms lidos do pré-delay), linhas curtas.
    - Hall: reflexões esparsas que crescem até ~45 ms (ataque lento), linhas longas e cauda longa.
    - Plate: sem reflexões; a entrada passa por 8 all-pass curtos e já sai densa no wet; cauda brilhante.
    - Spring: 4 linhas (duas molas por lado, Hadamard 4x4), cada uma com uma cascata de 100 all-pass esticados no laço
      (dispersão até 3 kHz: os agudos chegam antes e os graves depois, o chirp de mola; Välimäki, Parker e Abel 2010),
      saída com banda até ~5 kHz.

    O Decay escala o comprimento das linhas (0,5x a 1,5x) e o RT60 de forma exponencial. A cauda é normalizada
    (média do modelo de energia do laço na banda da guitarra, 100 Hz a 3 kHz) para ter, junto das reflexões, a energia
    do sinal de entrada com guitarra contínua, em qualquer tipo e ajuste (+-1,1 dB), então no mix 50% efeito e original
    têm o mesmo nível (lei do Mix em MixLaw.h).

    Sem estalo: Decay, Low e High Damp, pré-delay, profundidade do Mod e mix são suavizados; a cada 32 amostras os
    ganhos e comprimentos são recalculados e interpolados (a mudança de Decay dobra a altura da cauda por um instante,
    como uma fita). A troca de tipo apaga o wet em 15 ms, limpa os buffers no silêncio e volta em 15 ms, com a
    entrada também em rampa de 15 ms (o começo do som chega atrasado nos buffers vazios). Com mix 0 o
    processamento pára e os buffers são limpos, então a cauda antiga não volta quando o mix sobe.

    Mesma forma de um Block do ADR-004 (sem herdar): prepare, process, reset, getLatencySamples. Aloca só em prepare. */
class FdnReverb
{
public:
    enum class Type { room, hall, plate, spring };

    void prepare (const juce::dsp::ProcessSpec& spec);
    void process (juce::dsp::ProcessContextReplacing<float>& context) noexcept;
    void reset() noexcept;
    int getLatencySamples() const noexcept { return 0; }

    void setType (Type newType) noexcept;
    void setSize (float size) noexcept;          // Decay: 0 a 1 (0,5 = tamanho nominal do tipo)
    void setDamping (float damping) noexcept;    // High Damp: 0 a 1 (0 = brilhante, 1 = escuro)
    void setLowDamp (float lowDamp) noexcept;    // Low Damp: 0 a 1 (0 = graves decaem como os médios, 1 = em 1/5 do tempo)
    void setMod (bool deep) noexcept;            // false = Normal (modulação discreta), true = Mod
    void setPreDelay (float ms) noexcept;        // 0 a 200 ms
    void setMix (float mix) noexcept;            // 0 a 1, lei de MixLaw.h: 0-50% o efeito sobe até igualar o original, 50-100% o original some

    /** RT60 nominal (médios, Low e High Damp 0) em segundos do tipo e do Decay, para testes e para a interface. */
    static float rt60Seconds (Type type, float size) noexcept;

    static constexpr int lines = 8;
    static constexpr float maxPreDelayMs = 200.0f;
    static constexpr float defaultDamping = 0.3f, defaultLowDamp = 0.5f;

private:
    static constexpr int maxDiffusers = 8;
    static constexpr int springStages = 100;   // all-pass esticados por mola (Välimäki, Parker e Abel usam ~100)
    static constexpr int chunk = 32;        // amostras entre as atualizações de ganho e comprimento
    static constexpr int energyPoints = 40; // frequências da média do modelo de energia

    struct Preset;
    static const Preset& preset (Type t) noexcept;

    void clearState() noexcept;
    void rampInput() noexcept;
    void applyType (Type t) noexcept;
    void updateChunk (int n) noexcept;

    // preBuf e diffBuf guardam os dois canais (L, depois R); os índices e os tempos são iguais nos dois.
    // springBuf: [canal][estágio][springK], um all-pass esticado por estágio.
    std::vector<float> lineBuf, preBuf, diffBuf, springBuf;
    std::array<int, maxDiffusers> diffLen {}, diffPos {};
    int numDiff = 0, lineMask = 0, preMask = 0, writePos = 0, preWrite = 0, diffCap = 0, springK = 1, springPos = 0;
    float springDelay = 0.0f, springDelayLow = 0.0f;   // atraso de grupo da cascata da mola a 1 kHz e em DC (amostras)

    // Por linha. nominal = comprimento (amostras) no Decay 0,5; delayNow/Step formam a rampa da fatia.
    std::array<float, lines> nominal {}, delayNow {}, delayEnd {}, delayStep {}, gain {}, shelfK {}, lpState {}, lowState {}, lfoPhase {};
    float lpCoef = 0.0f, lowCoef = 0.0f, trim = 1.0f, earlyGain = 0.0f, preNow = 0.0f, preEnd = 0.0f, preStep = 0.0f, diffGain = 0.6f;
    float scaleNow = 1.0f, scaleStep = 0.0f;   // escala do Decay, por amostra, para os taps de reflexão
    std::array<float, energyPoints> energyCos {}, energyWeight {};

    juce::SmoothedValue<float> sizeSm { 0.5f }, dampSm { defaultDamping }, lowDampSm { defaultLowDamp }, modSm { 0.0f },
                               preSm { 0.0f }, mixSm { 0.0f }, typeGainSm { 1.0f }, inGainSm { 1.0f };

    Type currentType = Type::room, targetType = Type::room;
    bool idle = true;
    double sampleRate = 48000.0;
};
