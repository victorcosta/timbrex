#include "NamAmp.h"
#include "Text.h"

#include <NAM/dsp.h>
#include <NAM/get_dsp.h>

#include <algorithm>
#include <cstring>

NamAmp::NamAmp() = default;
NamAmp::~NamAmp() = default;

void NamAmp::prepare (double newSampleRate, int maxBlockSize)
{
    // Chamado pelo host antes do áudio começar; aqui podemos alocar.
    const juce::SpinLock::ScopedLockType lock (swapLock);

    sampleRate = newSampleRate;
    maxBlock = std::max (1, maxBlockSize);
    outBuffer.assign ((size_t) maxBlock, 0.0f);

    if (active != nullptr)
        active->Reset (sampleRate, maxBlock);

    if (pending != nullptr)
        pending->Reset (sampleRate, maxBlock);
}

juce::String NamAmp::loadModel (const juce::File& file)
{
    if (! file.existsAsFile())
        return "Arquivo não encontrado: "_u + file.getFullPathName();

    std::unique_ptr<nam::DSP> model;

    try
    {
        model = nam::get_dsp (std::filesystem::path (file.getFullPathName().toStdString()));
    }
    catch (const std::exception& e)
    {
        return juce::String ("Não foi possível ler a captura: "_u) + e.what();
    }

    if (model == nullptr)
        return "Não foi possível ler a captura."_u;

    if (model->NumInputChannels() != 1 || model->NumOutputChannels() != 1)
        return "Só capturas mono (1 entrada, 1 saída) são suportadas por enquanto."_u;

    double sr;
    int block;
    {
        const juce::SpinLock::ScopedLockType lock (swapLock);
        sr = sampleRate;
        block = maxBlock;
    }

    // Reset() também faz o "prewarm" da rede, fora da thread de áudio.
    model->Reset (sr, block);
    modelSampleRate.store (model->GetExpectedSampleRate());

    swapIn (std::move (model));
    return {};
}

void NamAmp::clearModel()
{
    std::unique_ptr<nam::DSP> toFree;
    {
        const juce::SpinLock::ScopedLockType lock (swapLock);
        toFree = std::move (pending);
        clearRequested.store (true);
    }

    modelLoaded.store (false);
    modelSampleRate.store (0.0);
}

void NamAmp::swapIn (std::unique_ptr<nam::DSP> newModel)
{
    const juce::SpinLock::ScopedLockType lock (swapLock);
    pending = std::move (newModel);  // se já havia um pendente, ele é liberado aqui (thread da interface)
    clearRequested.store (false);
    modelLoaded.store (true);
}

void NamAmp::releaseRetiredModels()
{
    std::unique_ptr<nam::DSP> toFree;
    {
        const juce::SpinLock::ScopedLockType lock (swapLock);
        toFree = std::move (retired);
    }
    // toFree é destruído aqui, fora da trava e fora da thread de áudio.
}

void NamAmp::process (float* mono, int numSamples) noexcept
{
    const juce::SpinLock::ScopedTryLockType lock (swapLock);

    if (! lock.isLocked())
        return; // a interface está trocando o modelo; deixa este bloco passar limpo

    // Só troca quando o modelo anterior já foi liberado pela interface.
    if (retired == nullptr)
    {
        if (clearRequested.load())
        {
            retired = std::move (active);
            clearRequested.store (false);
        }
        else if (pending != nullptr)
        {
            retired = std::move (active);
            active = std::move (pending);
        }
    }

    if (active == nullptr || numSamples > maxBlock)
        return;

    float* in[]  = { mono };
    float* out[] = { outBuffer.data() };
    active->process (in, out, numSamples);
    std::memcpy (mono, outBuffer.data(), sizeof (float) * (size_t) numSamples);
}
