#include "PitchShifter.h"

#include <signalsmith-stretch/signalsmith-stretch.h>

#include <limits>

namespace
{
    // Bloco de análise de 43 ms (2048 amostras a 48 kHz), intervalo de 1/4. Com 21 ms as notas graves perdem o tom
    // (medido no TBX-409); o usuário escolheu 43 ms ouvindo.
    constexpr double blockSeconds = 2048.0 / 48000.0;
    constexpr float gainSmoothSeconds = 0.02f;
}

struct PitchShifter::Voice
{
    signalsmith::stretch::SignalsmithStretch<float> stretch { 409 };   // semente fixa: saída determinística
    float semitones = 0.0f, applied = std::numeric_limits<float>::quiet_NaN();
    juce::SmoothedValue<float> gain { 0.0f };
};

PitchShifter::PitchShifter()
{
    for (auto& v : voices)
        v = std::make_unique<Voice>();
}

PitchShifter::~PitchShifter() = default;

void PitchShifter::prepare (double sampleRate, int maxBlockSize, int voiceCount)
{
    numVoices = juce::jlimit (1, maxVoices, voiceCount);
    const int block = juce::roundToInt (sampleRate * blockSeconds);
    for (int i = 0; i < numVoices; ++i)   // vozes sem uso ficam sem buffers (o Pitch usa 1)
    {
        auto& v = *voices[(size_t) i];
        v.stretch.configure (1, block, block / 4);
        v.gain.reset (sampleRate, gainSmoothSeconds);
        v.applied = std::numeric_limits<float>::quiet_NaN();
    }
    latency = voices[0]->stretch.inputLatency() + voices[0]->stretch.outputLatency();

    const auto n = (size_t) juce::jmax (1, maxBlockSize);
    mono.assign (n, 0.0f);
    voiceOut.assign (n, 0.0f);
    wet.assign (n, 0.0f);
    dry.reset (sampleRate, gainSmoothSeconds);
    reset();
}

void PitchShifter::reset() noexcept
{
    for (int i = 0; i < numVoices; ++i)
    {
        auto& v = *voices[(size_t) i];
        v.stretch.reset();
        v.gain.setCurrentAndTargetValue (v.gain.getTargetValue());
    }
    dry.setCurrentAndTargetValue (dry.getTargetValue());
}

void PitchShifter::setVoice (int index, float semitones, float gain) noexcept
{
    auto& v = *voices[(size_t) juce::jlimit (0, maxVoices - 1, index)];
    v.semitones = semitones;
    v.gain.setTargetValue (gain);
}

void PitchShifter::setDryGain (float gain) noexcept { dry.setTargetValue (gain); }

void PitchShifter::process (juce::dsp::AudioBlock<float> block) noexcept
{
    const int channels = (int) block.getNumChannels();
    const int total = (int) block.getNumSamples();
    const int maxChunk = (int) mono.size();
    if (maxChunk == 0)
        return;   // sem prepare()

    for (int start = 0; start < total; start += maxChunk)
    {
        const int n = juce::jmin (maxChunk, total - start);

        for (int i = 0; i < n; ++i)
        {
            float sum = 0.0f;
            for (int ch = 0; ch < channels; ++ch)
                sum += block.getSample (ch, start + i);
            mono[(size_t) i] = sum / (float) channels;
            wet[(size_t) i] = 0.0f;
        }

        for (int vi = 0; vi < numVoices; ++vi)
        {
            auto& v = *voices[(size_t) vi];
            if (! juce::exactlyEqual (v.semitones, v.applied))
            {
                v.stretch.setTransposeSemitones (v.semitones);
                v.applied = v.semitones;
            }
            // Sempre processa (mesmo em ganho 0): a voz fica em dia e volta sem resto velho.
            const float* in[1] = { mono.data() };
            float* out[1] = { voiceOut.data() };
            v.stretch.process (in, n, out, n);
            for (int i = 0; i < n; ++i)
                wet[(size_t) i] += v.gain.getNextValue() * voiceOut[(size_t) i];
        }

        for (int i = 0; i < n; ++i)
        {
            const float d = dry.getNextValue();
            for (int ch = 0; ch < channels; ++ch)
            {
                auto* x = block.getChannelPointer ((size_t) ch) + start;
                x[i] = d * x[i] + wet[(size_t) i];
            }
        }
    }
}
