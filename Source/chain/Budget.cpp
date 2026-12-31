#include "Budget.h"

#include <array>

namespace budget
{

namespace
{
    enum class Channels { mono, same, stereo };   // o que sai: L = R; igual ao que entrou; L != R

    // Bench do ADR-008 (TimbrexTests --bench 1, Apple M5, 48 kHz, 128 amostras), em µs por callback, já sem a cadeia vazia:
    // média com L = R, média com L != R na entrada e a mediana do excesso do p99 nos buffers de 32, 64 e 128.
    // Gerar de novo ao acrescentar um tipo. Amp e cab são 0: o custo deles é o do arquivo (Item::fileLoad).
    // `hops`: trabalha em saltos, e o pico em µs cresce com a taxa (Octaver: 58 a 48 kHz, 213 a 192 kHz); nos outros ele quase não muda.
    struct Row { const char* type; float mean, stereoMean, excess; Channels out; bool hops = false; };
    constexpr std::array<Row, 34> table {{
        { "gate", 0.8f, 0.8f, 0.1f, Channels::mono },
        { "amp", 0.0f, 0.0f, 20.1f, Channels::mono },
        { "cab", 0.0f, 0.0f, 5.6f, Channels::mono },
        { "delay", 5.8f, 5.8f, 2.5f, Channels::same },
        { "room", 25.9f, 25.9f, 6.8f, Channels::stereo },
        { "hall", 19.0f, 19.0f, 1.8f, Channels::stereo },
        { "plate", 8.1f, 8.1f, 0.6f, Channels::stereo },
        { "spring", 9.0f, 9.0f, 4.5f, Channels::same, true },
        { "cloud", 48.9f, 48.9f, 6.5f, Channels::stereo },
        { "compressor", 1.0f, 1.0f, 0.1f, Channels::same },
        { "eq", 1.9f, 1.9f, 0.1f, Channels::same },
        { "chorus", 1.5f, 1.5f, 0.1f, Channels::stereo },
        { "phaser", 1.5f, 1.5f, 0.1f, Channels::stereo },
        { "tremolo", 0.4f, 0.4f, 0.1f, Channels::same },
        { "wah", 0.8f, 0.8f, 0.1f, Channels::same },
        { "pitch", 8.2f, 8.2f, 27.9f, Channels::same, true },
        { "octaver", 15.3f, 15.3f, 57.6f, Channels::same, true },
        { "greendrive", 51.2f, 87.3f, 7.3f, Channels::same },
        { "bbdrive", 55.9f, 97.8f, 5.7f, Channels::same },
        { "centauro", 57.0f, 101.6f, 9.1f, Channels::same },
        { "odc", 62.0f, 116.9f, 5.9f, Channels::same },
        { "rato", 46.2f, 85.3f, 5.6f, Channels::same },
        { "yellowdist", 111.6f, 204.6f, 9.6f, Channels::same },
        { "cruncher", 69.3f, 129.1f, 14.8f, Channels::same },
        { "rotary", 2.6f, 2.6f, 0.1f, Channels::stereo },
        { "bigfuzz", 100.6f, 183.3f, 7.6f, Channels::same },
        { "boost", 26.5f, 39.4f, 1.7f, Channels::same },
        { "dualdelay", 0.9f, 0.9f, 0.1f, Channels::stereo },
        { "dreamer", 250.0f, 250.0f, 28.0f, Channels::mono },
        { "dreamercab", 4.0f, 4.0f, 2.0f, Channels::mono },
        { "vocare", 265.0f, 265.0f, 28.0f, Channels::mono },
        { "vocarecab", 4.0f, 4.0f, 2.0f, Channels::mono },
        { "albus", 290.0f, 290.0f, 30.0f, Channels::mono },   // com o canal overdrive, o mais caro
        { "albuscab", 4.0f, 4.0f, 2.0f, Channels::mono },
    }};

    const Row& rowOf (const juce::String& type)
    {
        for (const auto& r : table)
            if (type == r.type)
                return r;
        jassertfalse;   // tipo sem linha na tabela (testBudgetRules confere todos)
        return table.front();
    }

    // shortcut: custo por amostra constante e proporcional à taxa; superestima os reverbs a 192 kHz (~2x) até o bloco ser medido
    float tableMean (const Row& r, bool stereo, double sampleRate)
    {
        return (float) ((stereo ? r.stereoMean : r.mean) * 1.0e-6 * sampleRate / 128.0);
    }

    // O fileLoad é cronometrado nesta máquina, fora do callback: só falta o fator do callback, não o da máquina.
    float estimatedMean (const Item& item, const Row& r, bool stereo, double sampleRate, float k)
    {
        return tableMean (r, stereo, sampleRate) * k + item.fileLoad * defaultScale;
    }

    /** Ligado, medido e processando de verdade; parado (Mix em 0, sem arquivo) o bloco mede perto de zero. */
    bool isRunning (const Item& item, const Row& r, bool stereo, double sampleRate)
    {
        return item.on && item.mean > 0.25f * estimatedMean (item, r, stereo, sampleRate, 1.0f);
    }

    /** Se há L != R em cada ponto do sinal, pelos dois caminhos. */
    struct StereoFlow
    {
        bool now = false;

        void enter (int next, bool joinIsStereo)
        {
            for (; segment < next; ++segment)
            {
                if (segment == 0)      beforeSplit = now;
                else if (segment == 1) { afterA = now; now = beforeSplit; }
                else                   now = now || afterA || joinIsStereo;
            }
        }

    private:
        int segment = 0;
        bool beforeSplit = false, afterA = false;
    };

    bool stereoAfter (const Row& r, bool stereoIn) { return r.out == Channels::stereo || (r.out == Channels::same && stereoIn); }
}

void setMeasuredStereo (std::vector<Item>& running, double sampleRate)
{
    StereoFlow stereo;
    for (auto& item : running)
    {
        const auto& r = rowOf (item.type);
        stereo.enter (item.segment, item.panned);
        item.measuredStereo = stereo.now;
        if (isRunning (item, r, stereo.now, sampleRate))
            stereo.now = stereoAfter (r, stereo.now);
    }
}

float scale (const std::vector<Item>& running, double sampleRate, float prior)
{
    constexpr float priorWeight = 0.01f;   // 1 % do prazo: uma cadeia só de blocos leves quase não mexe no fator
    float measured = priorWeight * prior, expected = priorWeight;
    for (const auto& item : running)
    {
        const auto& r = rowOf (item.type);
        if (r.mean > 0.0f && isRunning (item, r, item.measuredStereo, sampleRate))
        {
            measured += item.mean;
            expected += tableMean (r, item.measuredStereo, sampleRate);
        }
    }
    return juce::jlimit (0.5f, 4.0f, measured / expected);
}

float peak (const std::vector<Item>& chain, double sampleRate, int blockSize, float k)
{
    if (sampleRate <= 0.0 || blockSize <= 0)
        return 0.0f;

    float total = 0.0f;
    StereoFlow stereo;
    for (const auto& item : chain)
    {
        const auto& r = rowOf (item.type);
        stereo.enter (item.segment, true);   // uma cena ou a automação pode abrir os caminhos sem passar por aqui
        if (r.mean > 0.0f || item.fileLoad > 0.0f)   // amp ou cab sem arquivo: passa direto
        {
            const float now = estimatedMean (item, r, stereo.now, sampleRate, k);
            if (item.mean > 0.25f * estimatedMean (item, r, item.measuredStereo, sampleRate, 1.0f))   // vale também a de antes de desligar
                total += item.mean * now / estimatedMean (item, r, item.measuredStereo, sampleRate, k) + item.excess;
            else   // o excesso é fixo em µs por callback
                total += now + (float) (r.excess * 1.0e-6 * k * (r.hops ? sampleRate / 48000.0 : 1.0) * sampleRate / blockSize);
        }
        stereo.now = stereoAfter (r, stereo.now);
    }
    return total;
}

Level levelFor (float p)
{
    return p < 0.70f ? Level::ok : p < 0.85f ? Level::warn : p < 1.0f ? Level::confirm : Level::over;
}

Check check (float before, float after)
{
    const auto level = levelFor (after);
    return { after <= before ? juce::jmin (level, Level::warn) : level, after };
}

void suggestBuffer (Check& c, std::vector<Item> chain, double sampleRate, int blockSize, float k)
{
    for (int from = blockSize, n = juce::nextPowerOfTwo (blockSize + 1); n <= 1024; from = n, n *= 2)
    {
        for (auto& item : chain)
            item.excess *= (float) from / (float) n;
        if (const float p = peak (chain, sampleRate, n, k); levelFor (p) == Level::ok)
        {
            c.betterBuffer = n;
            c.betterPeak = p;
            return;
        }
    }
}

bool needsConfirm (const Check& c, float accepted)
{
    if (c.level < Level::confirm)
        return false;
    return accepted <= 0.0f || c.peak > accepted + 0.05f || (c.level == Level::over && levelFor (accepted) < Level::over);
}

} // namespace budget
