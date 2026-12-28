#pragma once

#include <juce_dsp/juce_dsp.h>

#include <vector>

/** Rotary: caixa Leslie (corneta de agudos e tambor de graves girando), saída estéreo de dois microfones.

    Modelo (referências; nada foi copiado, o código é próprio):
    - Smith, Serafin, Abel e Berners, "Doppler simulation and the Leslie", DAFx 2002: a corneta como fonte que gira num
      círculo, atraso interpolado que varia com a distância até cada microfone (o Doppler sai da derivada do atraso),
      diretividade que cai quando a corneta aponta para longe, mais nos agudos.
    - Pekonen, Pihlajamäki e Välimäki, "Computationally efficient Hammond organ synthesis", DAFx 2011, §3: separação em
      agudos e graves (Butterworth de 4ª ordem em 800 Hz), um modulador para cada rotor, com a aceleração do tambor mais
      lenta que a da corneta.
    - Herrera, Hanson e Abel, "Discrete time emulation of the Leslie speaker", AES 127, 2009: os rotores têm constantes de
      tempo de aceleração e de frenagem diferentes (valores via setBfree, GPL-2 ou posterior, `b_whirl/whirl.c`).
    - Velocidades do Leslie 147 (HammondWiki "Leslie Rotation Speed"): corneta 48 / 400 rpm, tambor 40 / 342 rpm.

    Caminho: entrada mono (média de L e R) -> crossover LR4 em 800 Hz -> [agudos: corneta] [graves: tambor]. Cada rotor
    tem uma linha de atraso e, para cada microfone (L e R, a +-60 graus da frente da caixa), um tap interpolado cujo
    atraso vem da geometria (distância microfone-saída do rotor), um ganho de diretividade e um passa-baixas de um polo
    cuja frequência cai quando o rotor aponta para longe. Os ganhos são normalizados para o nível médio da potência
    ficar igual ao da entrada. A velocidade de cada rotor segue o alvo (lenta ou rápida) por um filtro de 1ª ordem, com
    constante de tempo diferente na subida e na descida: é a inércia que dá o som da troca.

    Não modelado (YAGNI): reflexões da caixa, a distorção do amplificador, a geometria real do tambor. O som do tambor
    é só atraso e amplitude. Mesma forma de um Block do ADR-004: prepare, process, reset, getLatencySamples. */
class Rotary
{
public:
    enum class Speed { slow, fast };

    // Física e constantes do modelo, expostas porque os testes calculam o esperado a partir delas.
    static constexpr float crossoverHz = 800.0f;
    static constexpr float hornSlowHz = 0.8f, hornFastHz = 400.0f / 60.0f;   // 48 e 400 rpm
    static constexpr float drumSlowHz = 40.0f / 60.0f, drumFastHz = 5.7f;    // 40 e 342 rpm
    static constexpr float hornAccSeconds = 0.161f, hornDecSeconds = 0.321f; // constantes de tempo de 1ª ordem
    static constexpr float drumAccSeconds = 4.127f, drumDecSeconds = 1.371f;
    static constexpr float speedOfSound = 340.0f, micDistance = 0.42f;       // m/s, m
    static constexpr float hornRadius = 0.192f, drumRadius = 0.22f;          // m
    static constexpr float micHalfAngle = 1.0471976f;                        // 60 graus
    // Diretividade (ganho mínimo quando o rotor aponta para longe) e passa-baixas de um polo que gira junto (Hz, longe e de frente).
    static constexpr float hornFloor = 0.25f, hornLowpassAwayHz = 2500.0f, hornLowpassFacingHz = 16000.0f;
    static constexpr float drumFloor = 0.5f, drumLowpassAwayHz = 700.0f, drumLowpassFacingHz = 6000.0f;

    void prepare (const juce::dsp::ProcessSpec& spec);
    void process (juce::dsp::ProcessContextReplacing<float>& context) noexcept;
    void reset() noexcept;   // zera as caudas e põe os rotores já na velocidade do alvo
    int getLatencySamples() const noexcept { return 0; }

    void setSpeed (Speed newSpeed) noexcept;
    /** Com Sync: voltas da corneta por segundo em Slow e em Fast; o tambor mantém a proporção do Leslie. Sem argumentos, as velocidades dele. */
    void setHornRates (float slowHz = hornSlowHz, float fastHz = hornFastHz) noexcept;
    void setBalance (float balance) noexcept;   // 0 = só o tambor (graves), 0,5 = igual, 1 = só a corneta (agudos)
    void setMix (float mix) noexcept;           // 0 = seco, 1 = só o efeito

    float getHornHz() const noexcept { return (float) horn.hz; }   // velocidade atual dos rotores, para os testes
    float getDrumHz() const noexcept { return (float) drum.hz; }

private:
    struct Rotor
    {
        // fixos
        float radius = 0.0f, floorGain = 0.0f, lpAwayHz = 0.0f, lpFacingHz = 0.0f, norm = 1.0f;
        float slowHz = 0.0f, fastHz = 0.0f, accSeconds = 0.0f, decSeconds = 0.0f;
        // por taxa de amostragem; em double porque com float o passo (alvo - hz) * coef some abaixo da precisão e a velocidade trava antes do alvo
        double accCoef = 0.0, decCoef = 0.0;
        // estado
        double hz = 0.0, targetHz = 0.0;
        float lp[2] {};
        double angle = 0.0;   // voltas
        std::vector<float> line;
        int writeIndex = 0, mask = 0;

        void configure (double sampleRate);
        void reset (bool keepSpeed) noexcept;
        void tick (float in, float& outLeft, float& outRight, const Rotary& owner) noexcept;
        float read (float delaySamples) const noexcept;
    };

    juce::dsp::LinkwitzRileyFilter<float> crossover;
    juce::SmoothedValue<float> hornGainSm, drumGainSm, mixSm;
    Rotor horn, drum;

    Speed speed = Speed::slow;
    float slowHorn = hornSlowHz, fastHorn = hornFastHz;
    float balance = 0.5f, mix = 1.0f;
    double sampleRate = 48000.0;
    float samplesPerMetre = 0.0f, lpScale = 0.0f;   // fs / c e 2 pi / fs
    float cosMic = 0.0f, sinMic = 0.0f;
};
