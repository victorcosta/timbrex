#include "Tuner.h"

#include <cmath>

namespace
{
    constexpr double analysisRate = 12000.0;   // taxa da análise grossa
    constexpr float fMin = 60.0f, fMax = 1400.0f;
    constexpr float yinThreshold = 0.15f;      // limiar absoluto do YIN
    constexpr float yinFallback = 0.35f;       // sem passar do limiar, aceita o mínimo global até aqui
    constexpr float minPower = 1.0e-6f;        // potência média mínima (-60 dBFS RMS)
    constexpr int analysisPeriodMs = 30;
    constexpr int missesBeforeInvalid = 6;     // ~180 ms sem tom antes de apagar a leitura

    // Interpolação parabólica em torno de um mínimo; devolve o deslocamento (-0,5..0,5) em relação a `i`.
    float parabolicOffset (float a, float b, float c) noexcept
    {
        const float den = a - 2.0f * b + c;
        return std::abs (den) < 1.0e-20f ? 0.0f : juce::jlimit (-0.5f, 0.5f, 0.5f * (a - c) / den);
    }
}

// ---------------------------------------------------------------------------
void YinDetector::prepare (double sampleRate, int analysisWindow)
{
    sr = sampleRate;
    decim = juce::jmax (1, juce::roundToInt (sr / analysisRate));
    const double sd = sr / decim;
    window = analysisWindow;
    tauMin = juce::jmax (2, (int) (sd / fMax));
    tauMax = (int) std::ceil (sd / fMin);
    frameSize = (window + tauMax + 2) * decim;

    dec.assign ((size_t) (window + tauMax + 2), 0.0f);
    d.assign ((size_t) (tauMax + 2), 0.0f);
    dNorm.assign ((size_t) (tauMax + 2), 1.0f);
}

float YinDetector::detect (const float* frame)
{
    // Decimação por média de blocos (passa-baixas simples; basta para achar o período)
    const int nDec = window + tauMax + 2;
    float power = 0.0f;
    for (int i = 0; i < nDec; ++i)
    {
        float acc = 0.0f;
        for (int k = 0; k < decim; ++k)
            acc += frame[i * decim + k];
        dec[(size_t) i] = acc / (float) decim;
        power += dec[(size_t) i] * dec[(size_t) i];
    }
    if (power / (float) nDec < minPower)
        return 0.0f;

    // Diferença d(tau) e sua normalização cumulativa (passos 2 e 3 do artigo)
    const float* x = dec.data();
    for (int tau = 1; tau <= tauMax + 1; ++tau)
    {
        float acc = 0.0f;
        for (int j = 0; j < window; ++j)
        {
            const float diff = x[j] - x[j + tau];
            acc += diff * diff;
        }
        d[(size_t) tau] = acc;
    }

    float running = 0.0f;
    dNorm[0] = 1.0f;
    for (int tau = 1; tau <= tauMax + 1; ++tau)
    {
        running += d[(size_t) tau];
        dNorm[(size_t) tau] = running > 0.0f ? d[(size_t) tau] * (float) tau / running : 1.0f;
    }

    // Primeiro vale abaixo do limiar (passo 4); sem ele, o mínimo global se for aceitável
    int best = -1;
    for (int tau = tauMin; tau <= tauMax; ++tau)
        if (dNorm[(size_t) tau] < yinThreshold)
        {
            while (tau + 1 <= tauMax && dNorm[(size_t) tau + 1] < dNorm[(size_t) tau])
                ++tau;
            best = tau;
            break;
        }

    if (best < 0)
    {
        float lowest = yinFallback;
        for (int tau = tauMin; tau <= tauMax; ++tau)
            if (dNorm[(size_t) tau] < lowest)
                lowest = dNorm[(size_t) (best = tau)];
    }
    if (best < 0)
        return 0.0f;

    // Período grosso em amostras da taxa original
    const float coarse = ((float) best + parabolicOffset (dNorm[(size_t) best - 1], dNorm[(size_t) best],
                                                          dNorm[(size_t) best + 1])) * (float) decim;
    if (decim == 1)
        return (float) (sr / coarse);

    // Refino na taxa original: diferença em lags inteiros ao redor do período grosso
    const int centre = juce::roundToInt (coarse);
    const int wFull = window * decim;
    const int lo = juce::jmax (1, centre - decim);
    float diffs[64] = {};   // 2 * decim + 1 lags; cobre taxas até ~380 kHz
    const int count = juce::jmin (64, centre + decim - lo + 1);
    int bestIdx = 0;
    for (int i = 0; i < count; ++i)
    {
        const int lag = lo + i;
        double acc = 0.0;
        for (int j = 0; j < wFull; ++j)
        {
            const double diff = (double) frame[j] - (double) frame[j + lag];
            acc += diff * diff;
        }
        diffs[i] = (float) acc;
        if (diffs[i] < diffs[bestIdx])
            bestIdx = i;
    }

    float period = (float) (lo + bestIdx);
    if (bestIdx > 0 && bestIdx < count - 1)
        period += parabolicOffset (diffs[bestIdx - 1], diffs[bestIdx], diffs[bestIdx + 1]);
    return (float) (sr / period);
}

// ---------------------------------------------------------------------------
Tuner::Tuner() : juce::Thread ("Timbrex Tuner") {}

Tuner::~Tuner()
{
    stopAnalysis();
}

void Tuner::startAnalysis()
{
    if (! isThreadRunning())
        startThread (juce::Thread::Priority::low);
}

void Tuner::stopAnalysis()
{
    signalThreadShouldExit();
    notify();
    stopThread (2000);
}

void Tuner::prepare (double newSampleRate, int maxBlockSize)
{
    stopAnalysis();   // a thread não pode estar lendo os buffers que vamos realocar

    sampleRate = newSampleRate;
    yin.prepare (sampleRate);

    int capacity = 1;
    while (capacity < 2 * yin.getFrameSize() + maxBlockSize)
        capacity <<= 1;
    fifo.setTotalSize (capacity);
    fifo.reset();
    fifoData.assign ((size_t) capacity, 0.0f);
    chunk.assign ((size_t) capacity, 0.0f);
    frame.assign ((size_t) yin.getFrameSize(), 0.0f);
    filled = 0;

    muteGain.reset (sampleRate, 0.02);
    muteGain.setCurrentAndTargetValue (1.0f);   // applyOutputMute rampa até o alvo certo (silenciar pode estar desligado)
    frequency.store (0.0f);

    startAnalysis();
}

void Tuner::setActive (bool shouldBeActive)
{
    if (active.exchange (shouldBeActive) != shouldBeActive)
        notify();
}

void Tuner::push (const float* mono, int numSamples) noexcept
{
    if (! active.load (std::memory_order_relaxed))
        return;

    int start1, size1, start2, size2;
    fifo.prepareToWrite (numSamples, start1, size1, start2, size2);   // se não cabe tudo, escreve o que couber
    if (size1 > 0) juce::FloatVectorOperations::copy (fifoData.data() + start1, mono, size1);
    if (size2 > 0) juce::FloatVectorOperations::copy (fifoData.data() + start2, mono + size1, size2);
    fifo.finishedWrite (size1 + size2);
}

void Tuner::applyOutputMute (juce::AudioBuffer<float>& buffer, bool muteWhileActive) noexcept
{
    muteGain.setTargetValue (muteWhileActive && active.load (std::memory_order_relaxed) ? 0.0f : 1.0f);
    muteGain.applyGain (buffer, buffer.getNumSamples());
}

void Tuner::run()
{
    bool wasActive = false;
    int misses = 0;

    while (! threadShouldExit())
    {
        if (! active.load())
        {
            wasActive = false;
            frequency.store (0.0f);
            wait (-1);
            continue;
        }

        if (! wasActive)   // acabou de abrir: descarta o que sobrou e recomeça a janela
        {
            wasActive = true;
            fifo.finishedRead (fifo.getNumReady());
            filled = 0;
            misses = 0;
        }

        const int ready = fifo.getNumReady();

        // Traz tudo o que chegou para o fim da janela deslizante
        if (ready > 0)
        {
            int start1, size1, start2, size2;
            fifo.prepareToRead (ready, start1, size1, start2, size2);
            std::copy (fifoData.begin() + start1, fifoData.begin() + start1 + size1, chunk.begin());
            std::copy (fifoData.begin() + start2, fifoData.begin() + start2 + size2, chunk.begin() + size1);
            fifo.finishedRead (size1 + size2);

            const int n = size1 + size2, size = (int) frame.size();
            if (n >= size)
                std::copy (chunk.begin() + (n - size), chunk.begin() + n, frame.begin());
            else
            {
                std::copy (frame.begin() + n, frame.end(), frame.begin());
                std::copy (chunk.begin(), chunk.begin() + n, frame.end() - n);
            }
            filled = juce::jmin (size, filled + n);
        }

        if (ready == 0)   // áudio parado: não reanalisa a mesma janela; a leitura apaga
        {
            if (++misses >= missesBeforeInvalid)
                frequency.store (0.0f);
        }
        else if (filled >= (int) frame.size())
        {
            if (const float hz = yin.detect (frame.data()); hz > 0.0f)
            {
                frequency.store (hz);
                misses = 0;
            }
            else if (++misses >= missesBeforeInvalid)
                frequency.store (0.0f);
        }

        wait (analysisPeriodMs);
    }
}

Tuner::Reading Tuner::getReading() const noexcept
{
    return readingFromFrequency (frequency.load());
}

Tuner::Reading Tuner::readingFromFrequency (float hz) noexcept
{
    Reading r;
    if (! (hz > 0.0f))
        return r;

    static constexpr const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const double midi = 69.0 + 12.0 * std::log2 ((double) hz / 440.0);
    const int nearest = (int) std::lround (midi);

    r.valid = true;
    r.frequency = hz;
    r.midiNote = nearest;
    r.noteName = names[((nearest % 12) + 12) % 12];
    r.octave = (int) std::floor (nearest / 12.0) - 1;
    r.cents = (float) (100.0 * (midi - nearest));
    return r;
}
