#pragma once

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <vector>

/** Delay duplo estéreo (TBX-703): uma linha por lado, cada uma com a própria figura rítmica sobre o mesmo BPM.
    - Dual: L entra na linha L, R na linha R; ecos em n x TL e n x TR.
    - Ping-Pong: a média de L e R entra só na linha L, que alimenta a R inteira; o Feedback age na volta de R para L. Ecos em TL (L),
      TL + TR (R), 2TL + TR (L)...: o tempo de cada lado conta a partir do eco anterior.
    Feedback 0 = um eco por lado nos dois modos. O knob é o ganho por repetição do lado mais curto; os outros caminhos usam a
    potência que dá a mesma queda em dB por segundo (loopGains), então nenhum passa dele.
    High Cut e Low Cut (um polo) agem em cada passagem pelo laço: o primeiro eco sai limpo.
    Mudar de tempo ou de figura é um crossfade entre a leitura velha e a nova, sem deslizar a afinação. Uma mudança durante o crossfade espera
    o fim dele e vale a mais nova. O que já está gravado continua soando, no espaçamento novo.
    Mix: MixLaw.h. Com saída mono (`monoOutput` ou 1 canal) os ecos dos dois lados são somados: média no Dual (com figuras iguais, o nível de um
    delay simples) e soma no Ping-Pong, onde os ecos nunca coincidem (cada um no nível de um delay simples; a energia total sobe até 3 dB). */
class DualDelay
{
public:
    enum class Mode { dual, pingPong };

    static constexpr int numDivisions = 13;
    static juce::StringArray divisionNames();
    /** Semínimas que a figura dura. */
    static double beatsOf (int division) noexcept;

    static constexpr float minBpm = 40.0f, maxBpm = 240.0f;   // faixa do Tempo
    static constexpr double minHostBpm = 20.0, maxHostBpm = 999.0;   // o que o Timbrex segue (ADR-012 §2)
    static constexpr float maxFeedback = 0.9f;
    static constexpr double maxEchoSeconds = 12.0;             // 1/1 a 20 BPM: toda figura cabe
    static constexpr float lowpassOffHz = 20000.0f, highpassOffHz = 20.0f;   // neutros: filtro desligado

    /** Tempo da figura em segundos, sempre o exato: a figura nunca é reduzida (ADR-012). */
    static double echoSeconds (double bpm, int division) noexcept;

    /** Ganhos do laço: por repetição de cada lado no Dual e por ciclo completo (L e R) no Ping-Pong. */
    struct LoopGains { std::array<float, 2> side; float pingPong; };
    static LoopGains loopGains (float feedback, double left, double right) noexcept;

    void prepare (const juce::dsp::ProcessSpec&);
    /** Instantâneo: as linhas não são zeradas (seriam megabytes na thread de áudio); o que foi gravado antes deixa de ser lido. */
    void reset() noexcept;

    void setTimes (double bpm, int leftDivision, int rightDivision) noexcept;
    void setMode (Mode m) noexcept { mode = m; }
    void setFeedback (float f) noexcept { feedback = f; }
    void setMix (float m) noexcept { mix = m; }
    void setFilter (float lowpassHz, float highpassHz) noexcept { lowpassCutoff = lowpassHz; highpassCutoff = highpassHz; }

    void process (const juce::dsp::AudioBlock<float>&, bool monoOutput = false) noexcept;

    size_t getMemoryBytes() const noexcept { return (lines[0].size() + lines[1].size()) * sizeof (float); }

private:
    static constexpr double rampSeconds = 0.04;

    float read (size_t side, int delay) const noexcept;
    float onePoleCoef (float hz) const noexcept;
    void updateTargets() noexcept;

    std::array<std::vector<float>, 2> lines;
    int writePos = 0, written = 0;   // written: amostras gravadas desde o reset, até encher a linha

    std::array<int, 2> target { 1, 1 }, current { 1, 1 }, next { 1, 1 };   // atrasos em amostras inteiras: a leitura não perde agudos
    int fadeLength = 1, fadePos = 0;
    bool fading = false, fresh = true;   // fresh: nada tocou desde o reset, os valores entram sem rampa

    using Smoothed = juce::SmoothedValue<float>;
    std::array<Smoothed, 2> sideGain;
    Smoothed pingPongGain, pingPongAmount, mixSmoothed, lowpassCoef, highpassCoef, highpassAmount;
    std::array<float, 2> lowpassState {}, highpassState {};

    double sampleRate = 48000.0;
    Mode mode = Mode::dual;
    float feedback = 0.35f, mix = 0.0f, lowpassCutoff = lowpassOffHz, highpassCutoff = highpassOffHz;
};
