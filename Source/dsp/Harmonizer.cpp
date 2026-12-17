#include "Harmonizer.h"

#include <cmath>

namespace
{
    constexpr double minFreq = 70.0;              // abaixo disso (ou sem tom): grão padrão
    constexpr double hopSeconds = 0.005;           // YIN a cada 5 ms
    constexpr double defaultPeriodSeconds = 0.005; // grão sem tom
    constexpr double holdSeconds = 0.1;            // mantém o último período por 100 ms de falhas (fim de nota)
    constexpr int yinWindow = 256;                 // ~21 ms a 12 kHz
    constexpr float gainSmoothSeconds = 0.02f;

    int nextPow2 (int v) { int p = 1; while (p < v) p <<= 1; return p; }

    // Interpolação cúbica de Hermite entre b e c (a e d são os vizinhos)
    inline float hermite (float a, float b, float c, float d, float t) noexcept
    {
        const float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
        return ((c3 * t + c2) * t + c1) * t + b;
    }
}

float Harmonizer::windowNorm (float ratio) noexcept
{
    // Subindo, os grãos se sobrepõem com fases diferentes e a soma já fica no nível da entrada (medido em tons
    // harmônicos de 110 a 330 Hz, +4 a +12); só descendo há buracos entre grãos para compensar.
    if (ratio >= 1.0f)
        return 1.0f;

    // Unidades de meio grão: janela w(v) = 0,5 - 0,5 cos(pi v) em [0, 2), grãos a cada S = 1/razão.
    const double step = 1.0 / (double) ratio;
    constexpr int points = 64;
    double meanSquare = 0.0;
    for (int i = 0; i < points; ++i)
    {
        const double u = step * (i + 0.5) / points;
        double sum = 0.0;
        for (double v = u; v < 2.0; v += step)
            sum += 0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * v);
        meanSquare += sum * sum;
    }
    meanSquare /= points;
    return meanSquare > 0.0 ? (float) (1.0 / std::sqrt (meanSquare)) : 1.0f;
}

void Harmonizer::prepare (double sampleRate, int maxBlockSize)
{
    sr = sampleRate;
    hop = juce::jmax (1, juce::roundToInt (sr * hopSeconds));
    maxPeriod = (int) std::ceil (sr / minFreq);
    latency = 2 * maxPeriod + 3;   // + vizinhos da interpolação cúbica
    defaultPeriod = (float) (sr * defaultPeriodSeconds);
    holdHops = juce::roundToInt (holdSeconds / hopSeconds);

    yin.prepare (sr, yinWindow);
    frame.assign ((size_t) yin.getFrameSize(), 0.0f);

    // Entrada: janela do YIN e o grão mais antigo lido (latência + 2 períodos atrás). Saída: grãos até 2 períodos à frente.
    const int inSize = nextPow2 (juce::jmax (yin.getFrameSize(), latency + 2 * maxPeriod) + 2 * hop + 4);
    in.assign ((size_t) inSize, 0.0f);
    inMask = inSize - 1;
    const int outSize = nextPow2 (2 * maxPeriod + 2 * hop + 4);
    outMask = outSize - 1;
    for (auto& v : voices)
    {
        v.out.assign ((size_t) outSize, 0.0f);
        v.gain.reset (sr, gainSmoothSeconds);
    }
    dry.reset (sr, gainSmoothSeconds);
    juce::ignoreUnused (maxBlockSize);   // trabalha em pedaços de até 1 hop; não depende do bloco do host
    reset();
}

void Harmonizer::reset() noexcept
{
    std::fill (in.begin(), in.end(), 0.0f);
    written = 0;
    sinceAnalysis = 0;
    nextMark = 0.0;
    period = defaultPeriod;
    misses = holdHops + 1;
    markCount = 0;
    markNewest = -1;
    for (auto& v : voices)
    {
        std::fill (v.out.begin(), v.out.end(), 0.0f);
        v.next = (double) maxPeriod;
        v.gain.setCurrentAndTargetValue (v.gain.getTargetValue());
    }
    dry.setCurrentAndTargetValue (dry.getTargetValue());
}

void Harmonizer::setVoice (int index, float semitones, float gain) noexcept
{
    auto& v = voices[(size_t) juce::jlimit (0, numVoices - 1, index)];
    if (! juce::exactlyEqual (semitones, v.semitones))
    {
        v.semitones = semitones;
        v.ratio = std::pow (2.0f, semitones / 12.0f);
        v.norm = windowNorm (v.ratio);
    }
    v.gain.setTargetValue (gain);
}

void Harmonizer::setDryGain (float gain) noexcept { dry.setTargetValue (gain); }

void Harmonizer::analyse() noexcept
{
    const int fs = (int) frame.size();
    float f = 0.0f;
    if (written >= fs)
    {
        for (int i = 0; i < fs; ++i)
            frame[(size_t) i] = in[(size_t) ((written - fs + i) & inMask)];
        f = yin.detect (frame.data());
    }

    if (f >= (float) minFreq)
    {
        period = (float) (sr / f);
        misses = 0;
    }
    else if (++misses > holdHops)
    {
        period = defaultPeriod;
    }
    const bool voiced = misses <= holdHops;

    // Com tom, cada marca vai para o pico positivo da onda a até 1/4 de período da posição prevista: a fase entre
    // grão e pulso fica a mesma em toda nota. Sem o ajuste, o nível da voz variava até ~5 dB conforme a fase em que
    // a nota começava (+7). A busca precisa da janela inteira já recebida; as marcas ficam até ~1/4 de período atrás.
    const int half = voiced ? juce::jmax (1, (int) (period * 0.25f)) : 0;
    while (nextMark + half + 1.0 < (double) written)
    {
        auto best = (int64_t) std::llround (nextMark);
        if (voiced)
        {
            const auto centre = best;
            float peak = in[(size_t) (centre & inMask)];
            for (auto i = centre - half; i <= centre + half; ++i)
                if (const float v = in[(size_t) (i & inMask)]; v > peak)
                {
                    peak = v;
                    best = i;
                }
        }
        markNewest = (markNewest + 1) % maxMarks;
        marks[(size_t) markNewest] = { voiced ? (double) best : nextMark, period };
        markCount = juce::jmin (maxMarks, markCount + 1);
        nextMark = (voiced ? (double) best : nextMark) + period;
    }
}

const Harmonizer::Mark* Harmonizer::latestMarkAtOrBefore (double t) const noexcept
{
    for (int k = 0, i = markNewest; k < markCount; ++k, i = (i + maxMarks - 1) % maxMarks)
        if (marks[(size_t) i].pos <= t)
            return &marks[(size_t) i];
    return nullptr;
}

void Harmonizer::addGrains (Voice& v) noexcept
{
    // Grãos que alcançam a saída até `written`. Com latência = 2 períodos máximos, a fonte do grão (marca em
    // next - latência, mais 1 período) já entrou inteira, e o grão começa depois do que já saiu.
    while (v.next - maxPeriod < (double) written)
    {
        const auto* m = latestMarkAtOrBefore (v.next - latency);
        if (m == nullptr)
        {
            v.next += defaultPeriod / v.ratio;
            continue;
        }

        const int h = juce::jlimit (1, maxPeriod, juce::roundToInt (m->period));
        const double centre = std::ceil (v.next);
        const auto dst = (int64_t) centre - h;
        // A fonte anda a mesma fração que o destino arredondou: sem ela, o erro de até 1 amostra tira a fase dos
        // harmônicos agudos entre grãos (notas acima de ~250 Hz perdiam até 5 dB).
        const double srcPos = m->pos - h + (centre - v.next);
        const auto src = (int64_t) std::floor (srcPos);
        const float frac = (float) (srcPos - (double) src);

        // Hann de 2h amostras pela recorrência cos((k+1)a) = 2 cos(a) cos(ka) - cos((k-1)a)
        const double c1 = std::cos (juce::MathConstants<double>::pi / h);
        double cPrev = c1, cCur = 1.0;   // cos(-a), cos(0)
        float* out = v.out.data();
        for (int k = 0; k < 2 * h; ++k)
        {
            const float w = v.norm * (float) (0.5 - 0.5 * cCur);
            const auto i = src + k;
            out[(dst + k) & outMask] += w * hermite (in[(size_t) ((i - 1) & inMask)], in[(size_t) (i & inMask)],
                                                     in[(size_t) ((i + 1) & inMask)], in[(size_t) ((i + 2) & inMask)], frac);
            const double cNext = 2.0 * c1 * cCur - cPrev;
            cPrev = cCur;
            cCur = cNext;
        }
        v.next += m->period / v.ratio;
    }
}

void Harmonizer::process (juce::dsp::AudioBlock<float> block) noexcept
{
    const int channels = (int) block.getNumChannels();
    const int total = (int) block.getNumSamples();
    if (in.empty())
        return;   // sem prepare()

    for (int start = 0; start < total;)
    {
        const int n = juce::jmin (total - start, hop - sinceAnalysis);

        for (int i = 0; i < n; ++i)
        {
            float sum = 0.0f;
            for (int ch = 0; ch < channels; ++ch)
                sum += block.getSample (ch, start + i);
            in[(size_t) ((written + i) & inMask)] = sum / (float) channels;
        }
        written += n;
        sinceAnalysis += n;
        if (sinceAnalysis >= hop)
        {
            sinceAnalysis = 0;
            analyse();
        }

        for (auto& v : voices)
            addGrains (v);

        for (int i = 0; i < n; ++i)
        {
            const auto t = (written - n + i) & outMask;
            float wet = 0.0f;
            for (auto& v : voices)
            {
                wet += v.gain.getNextValue() * v.out[(size_t) t];
                v.out[(size_t) t] = 0.0f;
            }
            const float d = dry.getNextValue();
            for (int ch = 0; ch < channels; ++ch)
            {
                auto* x = block.getChannelPointer ((size_t) ch) + start;
                x[i] = d * x[i] + wet;
            }
        }
        start += n;
    }
}
