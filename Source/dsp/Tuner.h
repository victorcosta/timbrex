#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <atomic>
#include <vector>

/**
    Detector de afinação YIN (de Cheveigné & Kawahara, 2002).

    Para ficar barato, a análise grossa roda sobre o sinal decimado para ~12 kHz; a seguir o período
    é refinado na taxa original (parabólica sobre a diferença), o que dá precisão de centésimos de
    semitom mesmo em 1 kHz. Faixa: 60 Hz a 1,4 kHz. Aloca só em prepare(); detect() serve na thread de áudio
    (o Harmonizer usa) e na do afinador.
*/
class YinDetector
{
public:
    /** `analysisWindow` em amostras da análise (~12 kHz): 1024 (~85 ms) no afinador; o harmonizador usa 256 (~21 ms)
        para seguir a troca de nota. Precisa ser maior que o período mais longo (200 amostras a 60 Hz). */
    void prepare (double sampleRate, int analysisWindow = 1024);

    /** Amostras que detect() consome (a janela mais recente do sinal). */
    int getFrameSize() const noexcept { return frameSize; }

    /** Frequência em Hz, ou 0 se não há tom claro (silêncio, ruído). `frame` tem getFrameSize() amostras. */
    float detect (const float* frame);

private:
    double sr = 48000.0;
    int decim = 4, window = 1024, tauMin = 8, tauMax = 200, frameSize = 0;
    std::vector<float> dec;          // sinal decimado
    std::vector<float> d, dNorm;     // diferença e diferença normalizada (CMND)
};

/**
    Afinador cromático.

    - push() roda na thread de áudio: copia amostras para um FIFO sem lock (alocado em prepare()).
      Quando o afinador está fechado, não faz nada.
    - Uma thread própria lê o FIFO, roda o YIN e publica o resultado em atomics.
    - applyOutputMute() (thread de áudio) silencia a saída com rampa de 20 ms enquanto o afinador está aberto.
    - getReading() (qualquer thread, em geral a da interface) devolve nota, cents e frequência.
*/
class Tuner : private juce::Thread
{
public:
    struct Reading
    {
        bool valid = false;        // false: sem tom detectado
        float frequency = 0.0f;    // Hz
        int midiNote = 0;
        const char* noteName = ""; // "C", "C#", ... (ASCII)
        int octave = 0;
        float cents = 0.0f;        // -50..+50 em relação à nota mais próxima (A4 = 440 Hz)
    };

    Tuner();
    ~Tuner() override;

    /** Fora da thread de áudio (prepareToPlay). */
    void prepare (double sampleRate, int maxBlockSize);

    void setActive (bool shouldBeActive);
    bool isActive() const noexcept { return active.load(); }

    void push (const float* mono, int numSamples) noexcept;
    void applyOutputMute (juce::AudioBuffer<float>& buffer, bool muteWhileActive) noexcept;

    Reading getReading() const noexcept;

    /** Converte uma frequência na nota mais próxima (A4 = 440 Hz). */
    static Reading readingFromFrequency (float hz) noexcept;

private:
    void run() override;
    void startAnalysis();
    void stopAnalysis();

    YinDetector yin;
    juce::AbstractFifo fifo { 1 };
    std::vector<float> fifoData, frame, chunk;
    int filled = 0;
    double sampleRate = 48000.0;

    juce::SmoothedValue<float> muteGain { 1.0f };   // só a thread de áudio mexe
    std::atomic<bool> active { false };
    std::atomic<float> frequency { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Tuner)
};
