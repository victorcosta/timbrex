#pragma once

#include "Block.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <cmath>
#include <vector>

/** A união dos dois caminhos (ADR-011 §2 e §2b): Level e Pan de cada um, a polaridade do B e um micro-atraso artístico
    por caminho. Sem Mix (`joined` falso) o Pan não vale: A sai em L e B em R, cada um somado a mono, (L + R) / 2. Com saída mono,
    cada caminho é somado assim e os dois entram com metade. É um Block só pelos parâmetros, que chegam junto com os dos outros blocos
    (cenas inclusive); não está na ordem da cadeia. */
class PathMix final : public Block
{
public:
    static constexpr float offDb = -60.0f, maxDb = 12.0f, maxDelayMs = 40.0f;   // no mínimo, o caminho some
    /** Algum caminho está fora do centro agora. O passo do Pan é 0,01; menos que isso é resto de arredondamento. */
    static bool isPanned (const juce::AudioProcessorValueTreeState& s)
    {
        return std::abs (s.getRawParameterValue ("mix1.pana")->load()) > 0.005f || std::abs (s.getRawParameterValue ("mix1.panb")->load()) > 0.005f;
    }

    PathMix (juce::AudioProcessorValueTreeState& s, const juce::String& instanceId)
        : Block (instanceId, nullptr)
    {
        const char* names[2][2] { { "levela", "pana" }, { "levelb", "panb" } };
        for (size_t p = 0; p < 2; ++p)
        {
            level[p].attach ({ *this, s.getRawParameterValue (instanceId + "." + names[p][0]) });
            pan[p].attach ({ *this, s.getRawParameterValue (instanceId + "." + names[p][1]) });
            delay[p].attach ({ *this, s.getRawParameterValue (instanceId + ".delay" + juce::String::charToString ((juce::juce_wchar) ('a' + p))) });
        }
        invert.attach ({ *this, s.getRawParameterValue (instanceId + ".invertb") });
    }

    void prepare (const juce::dsp::ProcessSpec& spec) override
    {
        sampleRate = spec.sampleRate;
        const auto samples = (size_t) juce::nextPowerOfTwo (juce::jmax (8, juce::roundToInt (maxDelayMs * 0.001 * sampleRate) + 4));
        for (auto& line : lines)
            line.assign (2 * samples, 0.0f);
        mask = samples - 1;
        fadeLength = juce::jmax (1, juce::roundToInt (0.020 * sampleRate));
        for (size_t p = 0; p < 2; ++p)
        {
            gain[p].reset (sampleRate, 0.02);
            side[p].reset (sampleRate, 0.02);
        }
        reset();
    }

    /** O contador torna todo conteúdo anterior a este reset inválido, sem limpar até 128 KB no callback. */
    void reset() noexcept override
    {
        written = 0;
        fading = {};
        for (size_t p = 0; p < 2; ++p)
        {
            gain[p].setCurrentAndTargetValue (wantedGain (p));
            side[p].setCurrentAndTargetValue (wantedSide (p));
            current[p] = target[p] = wantedDelay (p);
        }
    }

    void process (juce::dsp::ProcessContextReplacing<float>&, const BlockContext&) noexcept override {}

    void freeze() noexcept override
    {
        Block::freeze();
        for (size_t p = 0; p < 2; ++p)
        {
            level[p].freeze();
            pan[p].freeze();
            delay[p].freeze();
        }
        invert.freeze();
    }

    /** a = a união de `a` e `b`. `amount` por amostra (nullptr = 1): 0 deixa `a` como está; é como a divisão entra no meio do som. */
    void join (juce::dsp::AudioBlock<float> a, juce::dsp::AudioBlock<float> b, const BlockContext& context, const float* amount = nullptr) noexcept
    {
        for (size_t p = 0; p < 2; ++p)
        {
            gain[p].setTargetValue (wantedGain (p));
            side[p].setTargetValue (wantedSide (p));
            target[p] = wantedDelay (p);
        }
        const bool stereo = a.getNumChannels() > 1;
        float* left = a.getChannelPointer (0);
        float* right = a.getChannelPointer (stereo ? 1 : 0);
        const float* paths[2][2] { { left, right }, { b.getChannelPointer (0), b.getChannelPointer (stereo ? 1 : 0) } };
        for (size_t i = 0; i < a.getNumSamples(); ++i)
        {
            float outL = 0.0f, outR = 0.0f;
            for (size_t p = 0; p < 2; ++p)
            {
                if (! fading[p] && std::abs (target[p] - current[p]) > 1.0e-5f)
                {
                    next[p] = target[p];
                    fadePos[p] = 0;
                    fading[p] = true;
                }

                float delayed[2] { read (p, 0, current[p], paths[p][0][i]), read (p, 1, current[p], paths[p][1][i]) };
                if (fading[p])
                {
                    const float t = (float) ++fadePos[p] / (float) fadeLength, w = t * t * (3.0f - 2.0f * t);
                    for (size_t ch = 0; ch < 2; ++ch)
                        delayed[ch] += w * (read (p, ch, next[p], paths[p][ch][i]) - delayed[ch]);
                    if (fadePos[p] >= fadeLength)
                    {
                        current[p] = next[p];
                        fading[p] = false;
                    }
                }

                // No centro, metade em cada lado: dois caminhos iguais somam um. Ao ir para um lado, o outro lado é somado a ele.
                const float g = 0.5f * gain[p].getNextValue(), s = side[p].getNextValue();
                const float l = delayed[0], r = delayed[1];
                if (context.monoOutput)
                {
                    const float both = g * 0.5f * (l + r);
                    outL += both;
                    outR += both;
                    continue;
                }
                const float toLeft = juce::jmax (0.0f, -s), toRight = juce::jmax (0.0f, s);
                outL += g * ((1.0f - toRight) * l + toLeft * r);
                outR += g * ((1.0f - toLeft) * r + toRight * l);
            }
            // Escreve depois de ler: `amount == 0` ainda lê a entrada original até a escrita final abaixo.
            for (size_t p = 0; p < 2; ++p)
                for (size_t ch = 0; ch < 2; ++ch)
                    lines[p][2 * (written & mask) + ch] = paths[p][ch][i];
            ++written;

            const float t = amount != nullptr ? amount[i] : 1.0f;
            const float l = left[i], r = right[i];
            left[i] = t >= 1.0f ? outL : l + t * (outL - l);
            if (stereo)
                right[i] = t >= 1.0f ? outR : r + t * (outR - r);
        }
    }

    bool joined = true;   // com Mix. Só a thread de áudio escreve, ao adotar a cadeia; pôr e tirar o Mix anda em rampa

private:
    float wantedSide (size_t p) const noexcept { return joined ? pan[p].load() : p == 0 ? -1.0f : 1.0f; }
    float wantedGain (size_t p) const noexcept
    {
        const float db = level[p].load();
        const float g = db <= offDb ? 0.0f : juce::Decibels::decibelsToGain (db);
        return p == 1 && invert.load() > 0.5f ? -g : g;
    }
    float wantedDelay (size_t p) const noexcept
    {
        const float ms = delay[p].load();
        return std::isfinite (ms) ? juce::jlimit (0.0f, maxDelayMs, ms) * 0.001f * (float) sampleRate : 0.0f;
    }
    float at (size_t path, size_t channel, int offset) const noexcept
    {
        if (offset < 1 || (juce::uint64) offset > written)
            return 0.0f;
        return lines[path][2 * ((written - (juce::uint64) offset) & mask) + channel];
    }
    float read (size_t path, size_t channel, float samples, float input) const noexcept
    {
        if (samples <= 0.0f)
            return input;
        if (samples < 1.0f)   // automação inválida entre 0 e uma amostra: o tap linear ainda é causal
            return input + samples * (at (path, channel, 1) - input);

        const int whole = (int) std::floor (samples);
        const float f = samples - (float) whole;
        const float a = whole == 1 ? input : at (path, channel, whole - 1);
        const float b = at (path, channel, whole), c = at (path, channel, whole + 1), d = at (path, channel, whole + 2);
        const float c0 = -f * (f - 1.0f) * (f - 2.0f) / 6.0f;
        const float c1 = (f + 1.0f) * (f - 1.0f) * (f - 2.0f) / 2.0f;
        const float c2 = -(f + 1.0f) * f * (f - 2.0f) / 2.0f;
        const float c3 = (f + 1.0f) * f * (f - 1.0f) / 6.0f;
        return c0 * a + c1 * b + c2 * c + c3 * d;
    }

    std::array<BlockParam, 2> level, pan, delay;
    BlockParam invert;
    std::array<juce::SmoothedValue<float>, 2> gain, side;
    std::array<std::vector<float>, 2> lines;
    std::array<float, 2> current {}, target {}, next {};
    std::array<int, 2> fadePos {};
    std::array<bool, 2> fading {};
    juce::uint64 written = 0;
    size_t mask = 0;
    int fadeLength = 1;
    double sampleRate = 48000.0;
};
