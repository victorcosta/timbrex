#pragma once

#include <juce_dsp/juce_dsp.h>

#include <memory>
#include <vector>

namespace ReverbEngines { class Engine; }

/** Reverb sobre algoritmos de referência (TBX-415, ADR-007). Um objeto por bloco, com o motor fixo:
    - Room: Dragonfly Room (Freeverb3 progenitor2 + reflexões iniciais);
    - Hall: Dragonfly Hall (Freeverb3 zrev2 + reflexões iniciais);
    - Plate: Dattorro do Plateau;
    - Spring: mola do BYOD (mono);
    - Cloud: CloudSeedCore (cauda longa, difusa e modulada).

    A parte comum fica aqui:
    - pré-delay próprio, suavizado, antes do motor (o de cada base fica em 0);
    - Decay -> RT60 dos médios por tipo (faixas do TBX-413; Cloud com faixa longa), convertido no parâmetro do motor
      por tabela medida com impulso;
    - nível do wet normalizado por tabela (tipo x Decay x High Damp x Low Damp ou Spin), medida com sinal de guitarra,
      e lei do Mix de MixLaw.h;
    - com mix 0 o motor pára e é limpo em partes (sem estalo e sem pico de CPU); a saída fica bit a bit igual à entrada.

    Os knobs são suavizados e o motor é atualizado a cada fatia de até 64 amostras (menos, se o bloco do host for menor)
    enquanto mudam.
    Mesma forma de um Block do ADR-004 (sem herdar): prepare, process, reset, getLatencySamples. Aloca só em prepare. */
class Reverb
{
public:
    enum class Type { room, hall, plate, spring, cloud };

    explicit Reverb (Type type);
    ~Reverb();

    void prepare (const juce::dsp::ProcessSpec& spec);
    void process (juce::dsp::ProcessContextReplacing<float>& context) noexcept;
    void reset() noexcept;
    int getLatencySamples() const noexcept { return 0; }

    void setSize (float size) noexcept;           // Decay: 0 a 1
    void setDamping (float damping) noexcept;     // High Damp: 0 a 1 (0 = brilhante, 1 = escuro)
    void setLowDamp (float lowDamp) noexcept;     // Low Damp: 0 a 1 (Spring não usa)
    void setMod (bool deep) noexcept;             // false = Normal, true = Mod (Spring não usa)
    void setPreDelay (float ms) noexcept;         // 0 a 200 ms (Spring não usa)
    void setMix (float mix) noexcept;             // 0 a 1, lei de MixLaw.h
    void setSpin (float spin) noexcept;           // Spring: dispersão, 0 a 1
    void setDiffusion (float diffusion) noexcept; // Cloud: difusão da cauda, 0 a 1

    Type getType() const noexcept { return type; }

    /** RT60 nominal dos médios (0,7 a 2 kHz, Low e High Damp 0) em segundos, do tipo e do Decay. */
    static float rt60Seconds (Type type, float size) noexcept;

    static constexpr float maxPreDelayMs = 200.0f;
    static constexpr float defaultDamping = 0.3f, defaultLowDamp = 0.5f, defaultSpin = 0.5f, defaultDiffusion = 0.8f;
    static constexpr int chunkSize = 64;   // = ReverbEngines::Engine::maxBlock (static_assert no .cpp)

private:
    static constexpr int chunk = chunkSize;

    void updateEngine (int n) noexcept;
    void startClear() noexcept;
    void clearSome (int numSamples) noexcept;

    const Type type;
    std::unique_ptr<ReverbEngines::Engine> engine;

    std::vector<float> preBuf;   // L e R intercalados
    int preMask = 0, preWrite = 0;

    float inL[chunk] {}, inR[chunk] {}, wetL[chunk] {}, wetR[chunk] {};

    juce::SmoothedValue<float> sizeSm { 0.5f }, dampSm { defaultDamping }, lowDampSm { defaultLowDamp }, modSm { 0.0f },
                               spinSm { defaultSpin }, diffSm { defaultDiffusion }, preSm { 0.0f }, mixSm { 0.0f },
                               trimSm { 1.0f }, inGainSm { 1.0f };
    bool engineDirty = true;

    int clearPart = -1;   // próxima parte a limpar; -1 = limpo
    int clearCredit = 0;  // amostras acumuladas desde a última parte limpa
    bool inputDropped = false;   // a entrada foi descartada durante a limpeza (o motor não processou)
    bool idle = true;
    double sampleRate = 48000.0;
};
