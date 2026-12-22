#include "Chain.h"

#include <algorithm>

namespace
{
    constexpr double rampSeconds = 0.01;   // fade de troca e rampa de ligar/desligar
    constexpr double loadWindowSeconds = 0.5;   // cada medição de custo por bloco

    bool isOn (const std::atomic<float>* bypass) noexcept { return bypass->load() < 0.5f; }

    bool contains (const Chain* chain, const Block* block) noexcept
    {
        return chain != nullptr && std::find (chain->blocks.begin(), chain->blocks.begin() + chain->size, block)
                                       != chain->blocks.begin() + chain->size;
    }
}

void ChainRunner::publish (std::unique_ptr<Chain> chain)
{
    chain->generation = nextGeneration++;
    owned.push_back (std::move (chain));
    pending.exchange (owned.back().get());   // um pendente anterior que a thread de áudio não pegou fica em owned até o GC
}

void ChainRunner::collectGarbage()
{
    // A thread de áudio só troca no começo de um process() e não volta a uma cadeia mais velha que a ativa.
    const auto activeGen = activeGeneration.load();
    owned.erase (std::remove_if (owned.begin(), owned.end(), [activeGen] (const auto& c) { return c->generation < activeGen; }),
                 owned.end());
}

void ChainRunner::prepare (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
    swapGain.reset (sampleRate, rampSeconds);
    swapGain.setCurrentAndTargetValue (1.0f);

    if (auto* next = pending.exchange (nullptr))
    {
        active = next;
        activeGeneration.store (next->generation);
    }

    if (active != nullptr)
        for (int i = 0; i < active->size; ++i)
        {
            auto& b = *active->blocks[(size_t) i];
            b.wet.reset (sampleRate, rampSeconds);
            b.wet.setCurrentAndTargetValue (isOn (b.bypass) ? 1.0f : 0.0f);
        }
}

void ChainRunner::adopt() noexcept
{
    auto* next = pending.exchange (nullptr);
    if (next == nullptr)
        return;

    for (int i = 0; i < next->size; ++i)
    {
        auto& b = *next->blocks[(size_t) i];
        if (contains (active, &b))
            continue;
        b.reset();   // entrou agora: sem cauda de quando esteve na cadeia antes
        b.restartLoad();
        b.wet.reset (sampleRate, rampSeconds);
        b.wet.setCurrentAndTargetValue (isOn (b.bypass) ? 1.0f : 0.0f);
    }

    active = next;
    activeGeneration.store (next->generation);
    swapGain.setTargetValue (1.0f);
}

void ChainRunner::process (juce::AudioBuffer<float>& buffer, juce::AudioBuffer<float>& scratch, const BlockContext& context) noexcept
{
    if (pending.load() != nullptr)
    {
        if (swapGain.getCurrentValue() == 0.0f && ! swapGain.isSmoothing())
            adopt();
        else
            swapGain.setTargetValue (0.0f);
    }

    const int total = buffer.getNumSamples();
    const auto numChannels = (size_t) juce::jmin (2, buffer.getNumChannels(), scratch.getNumChannels());
    const int maxChunk = scratch.getNumSamples();

    if (active != nullptr && maxChunk > 0)
    {
        const auto whole = juce::dsp::AudioBlock<float> (buffer).getSubsetChannelBlock (0, numChannels);
        const auto dryWhole = juce::dsp::AudioBlock<float> (scratch).getSubsetChannelBlock (0, numChannels);

        for (int start = 0; start < total; start += maxChunk)
        {
            const auto n = (size_t) juce::jmin (maxChunk, total - start);
            const auto main = whole.getSubBlock ((size_t) start, n);
            const auto dry = dryWhole.getSubBlock (0, n);
            for (int i = 0; i < active->size; ++i)
                runBlock (*active->blocks[(size_t) i], main, dry, context);
        }
    }

    if (swapGain.isSmoothing() || swapGain.getCurrentValue() != 1.0f)
        swapGain.applyGain (buffer, total);
}

void ChainRunner::runBlock (Block& b, juce::dsp::AudioBlock<float> main, juce::dsp::AudioBlock<float> dry,
                            const BlockContext& context) noexcept
{
    const bool on = isOn (b.bypass);
    if (on && b.wet.getCurrentValue() == 0.0f && ! b.wet.isSmoothing())
        b.reset();   // religando um bloco parado: sem cauda velha
    b.wet.setTargetValue (on ? 1.0f : 0.0f);

    const bool ramping = b.wet.isSmoothing();

    if (! ramping && b.wet.getCurrentValue() == 0.0f)   // desligado e parado: não gasta CPU
    {
        juce::dsp::ProcessContextReplacing<float> ctx (main);
        b.processBypassed (ctx);
        return;
    }

    if (ramping || b.getLatencySamples() > 0)   // seco (alinhado pela latência) para a mistura
    {
        dry.copyFrom (main);
        juce::dsp::ProcessContextReplacing<float> ctx (dry);
        b.processBypassed (ctx);
    }

    const auto n = (int) main.getNumSamples();
    const auto start = juce::Time::getHighResolutionTicks();
    if (b.isMono() && main.getNumChannels() > 1)
    {
        float* left = main.getChannelPointer (0);
        float* right = main.getChannelPointer (1);
        juce::FloatVectorOperations::add (left, right, n);
        juce::FloatVectorOperations::multiply (left, 0.5f, n);   // L == R (guitarra mono): fica bit a bit igual
        auto monoBlock = main.getSingleChannelBlock (0);
        juce::dsp::ProcessContextReplacing<float> ctx (monoBlock);
        b.process (ctx, context);
        juce::FloatVectorOperations::copy (right, left, n);
    }
    else
    {
        juce::dsp::ProcessContextReplacing<float> ctx (main);
        b.process (ctx, context);
    }
    addLoad (b, juce::Time::getHighResolutionTicks() - start, n);

    if (ramping)
        for (int i = 0; i < n; ++i)
        {
            const float w = b.wet.getNextValue();
            for (size_t ch = 0; ch < main.getNumChannels(); ++ch)
            {
                const float d = dry.getSample ((int) ch, i);
                main.setSample ((int) ch, i, d + w * (main.getSample ((int) ch, i) - d));
            }
        }
}

void ChainRunner::addLoad (Block& b, juce::int64 ticks, int numSamples) noexcept
{
    constexpr auto relaxed = std::memory_order_relaxed;
    auto& w = b.window;
    if (b.loadRestart.load (relaxed) && b.loadRestart.exchange (false))
    {
        w = {};
        b.meanLoad.store (-1.0f, relaxed);   // uma janela velha pode ter fechado depois do restartLoad()
    }

    w.busy += ticks;
    w.second = juce::jmax (w.second, juce::jmin (w.longest, ticks));
    w.longest = juce::jmax (w.longest, ticks);
    w.samples += numSamples;
    w.callback = juce::jmax (w.callback, numSamples);
    if (w.samples < (int) (sampleRate * loadWindowSeconds))
        return;

    // Pico = o segundo callback mais longo: os saltos do pitch se repetem na janela, uma preempção isolada do sistema não.
    const auto mean = (float) (juce::Time::highResolutionTicksToSeconds (w.busy) * sampleRate / w.samples);
    const auto top = (float) (juce::Time::highResolutionTicksToSeconds (w.second) * sampleRate / w.callback);
    const float before = b.meanLoad.load (relaxed);
    b.excessLoad.store (juce::jmax (top - mean, 0.5f * b.excessLoad.load (relaxed), 0.0f), relaxed);
    b.meanLoad.store (before < 0.0f ? mean : 0.5f * (before + mean), relaxed);
    w = {};
}
