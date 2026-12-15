#include "PluginProcessor.h"
#include "Text.h"
#include "PluginEditor.h"
#include "chain/BlockTypes.h"

namespace
{
    const juce::Identifier chainId { "chain" };   // ids da cadeia separados por vírgula (estado provisório até o TBX-206)
    const juce::StringArray defaultChain { "gate1", "amp1", "cab1", "delay1", "reverb1" };

    juce::Identifier fileId (const juce::String& instanceId) { return "file_" + instanceId; }

    juce::String formatDb (float v, int) { return juce::String (v, 1) + " dB"; }

    juce::String instanceName (const BlockTypeInfo& t, int n) { return juce::String::fromUTF8 (t.displayName) + " " + juce::String (n); }

    /** Estado do M0/M1 (cadeia fixa, ids antigos) para o modelo de blocos (ADR-004 §5). */
    void convertLegacyState (juce::XmlElement& xml)
    {
        static const std::pair<const char*, const char*> renames[] = {
            { "gateThreshold", "gate1.threshold" }, { "ampBypass", "amp1.bypass" }, { "normalizeLoudness", "amp1.normalize" },
            { "cabBypass", "cab1.bypass" }, { "delayTime", "delay1.time" }, { "delayFeedback", "delay1.feedback" },
            { "delayMix", "delay1.mix" }, { "reverbSize", "reverb1.size" }, { "reverbDamping", "reverb1.damping" },
            { "reverbMix", "reverb1.mix" },
        };
        for (auto* param : xml.getChildWithTagNameIterator ("PARAM"))
            for (const auto& [from, to] : renames)
                if (param->getStringAttribute ("id") == from)
                    param->setAttribute ("id", to);

        for (const auto& [from, to] : { std::pair { "namPath", "amp1" }, std::pair { "irPath", "cab1" } })
            if (xml.hasAttribute (from))
            {
                xml.setAttribute (fileId (to), xml.getStringAttribute (from));
                xml.removeAttribute (from);
            }

        xml.setAttribute (chainId, defaultChain.joinIntoString (","));
    }
}

TimbrexProcessor::TimbrexProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Entrada", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Saída"_u, juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Timbrex", createLayout())
{
    pInputGain  = apvts.getRawParameterValue (ParamIDs::inputGain);
    pOutputGain = apvts.getRawParameterValue (ParamIDs::outputGain);
    pTunerMute  = apvts.getRawParameterValue (ParamIDs::tunerMute);

    for (const auto& type : blockTypes())
        for (int n = 1; n <= type.maxInstances; ++n)
            pool.push_back (type.create (apvts, type.id + juce::String (n)));
    jassert ((int) pool.size() <= kPoolSize);

    {
        const std::scoped_lock lock (chainMutex);
        model.order = defaultChain;
        publishChain();
    }

    startTimerHz (10);
}

TimbrexProcessor::~TimbrexProcessor()
{
    stopTimer();
}

juce::AudioProcessorValueTreeState::ParameterLayout TimbrexProcessor::createLayout()
{
    using namespace juce;
    using Float = AudioParameterFloat;
    auto db = AudioParameterFloatAttributes().withStringFromValueFunction (formatDb);

    AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<Float> (ParameterID { ParamIDs::inputGain, 1 }, "Ganho de entrada",
                                         NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f, db));
    layout.add (std::make_unique<Float> (ParameterID { ParamIDs::outputGain, 1 }, "Volume de saída"_u,
                                         NormalisableRange<float> (-40.0f, 12.0f, 0.1f), -6.0f, db));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::tunerMute, 1 }, "Silenciar ao afinar", true));

    // Uma pasta por instância ("Delay 1"), com "<id>.bypass" e os parâmetros do tipo (ADR-004 §1).
    for (const auto& type : blockTypes())
        for (int n = 1; n <= type.maxInstances; ++n)
        {
            const auto id = type.id + String (n);
            const auto name = instanceName (type, n);
            auto group = std::make_unique<AudioProcessorParameterGroup> (id, name, " | ");
            group->addChild (std::make_unique<AudioParameterBool> (ParameterID { id + ".bypass", 2 }, name + ": Desligado", false));
            type.addParameters (*group, id, name);
            layout.add (std::move (group));
        }

    return layout;
}

bool TimbrexProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in  = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();

    const bool inOk  = in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
    const bool outOk = out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
    return inOk && outOk;
}

void TimbrexProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate.store (sampleRate);
    blockSize.store (samplesPerBlock);
    loadMeasurer.reset (sampleRate, samplesPerBlock);
    cpuLoad.store (0.0f);
    resetCpu.store (true);

    const auto numOut = (juce::uint32) juce::jmax (1, getTotalNumOutputChannels());
    const juce::dsp::ProcessSpec mono   { sampleRate, (juce::uint32) samplesPerBlock, 1 };
    const juce::dsp::ProcessSpec stereo { sampleRate, (juce::uint32) samplesPerBlock, 2 };

    inGain.prepare (mono);
    inGain.setRampDurationSeconds (0.02);
    tuner.prepare (sampleRate, samplesPerBlock);

    flushPendingClears ({}, false);   // sem áudio a geração não avança: o que ficou pendente sai agora
    for (auto& block : pool)
        block->prepare (stereo);
    scratch.setSize (2, juce::jmax (1, samplesPerBlock));
    runner.prepare (stereo);
    setLatencySamples (chainLatency());

    outGain.prepare ({ sampleRate, (juce::uint32) samplesPerBlock, numOut });
    outGain.setRampDurationSeconds (0.02);
}

void TimbrexProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    juce::AudioProcessLoadMeasurer::ScopedTimer loadTimer (loadMeasurer, numSamples);
    const int numOut = getTotalNumOutputChannels();

    // Guitarra entra no canal 1 da interface.
    for (int ch = getTotalNumInputChannels(); ch < numOut; ++ch)
        buffer.clear (ch, 0, numSamples);

    float* monoData = buffer.getWritePointer (0);
    juce::dsp::AudioBlock<float> monoBlock (&monoData, 1, (size_t) numSamples);
    juce::dsp::ProcessContextReplacing<float> monoCtx (monoBlock);

    inGain.setGainDecibels (pInputGain->load());
    inGain.process (monoCtx);
    inputPeak.store (juce::jmax (inputPeak.load(), buffer.getMagnitude (0, 0, numSamples)));

    tuner.push (monoData, numSamples);   // entrada (com o ganho de entrada), antes da cadeia

    // Mono -> estéreo: a cadeia recebe L == R (blocos mono tiram a média, que fica igual ao canal 0).
    for (int ch = 1; ch < buffer.getNumChannels(); ++ch)
        buffer.copyFrom (ch, 0, buffer, 0, 0, numSamples);

    // Andamento do host (sem alocar); 120 bpm quando ele não informa.
    BlockContext context;
    if (auto* playHead = getPlayHead())
        if (const auto position = playHead->getPosition())
            if (const auto bpm = position->getBpm(); bpm.hasValue() && std::isfinite (*bpm) && *bpm > 0.0)
                context.bpm = *bpm;

    runner.process (buffer, scratch, context);

    juce::dsp::AudioBlock<float> outBlock (buffer.getArrayOfWritePointers(), (size_t) numOut, (size_t) numSamples);
    juce::dsp::ProcessContextReplacing<float> outCtx (outBlock);
    outGain.setGainDecibels (pOutputGain->load());
    outGain.process (outCtx);

    tuner.applyOutputMute (buffer, pTunerMute->load() > 0.5f);

    outputPeak.store (juce::jmax (outputPeak.load(), buffer.getMagnitude (0, numSamples)));
}

// ---------------------------------------------------------------------------
// Cadeia
// ---------------------------------------------------------------------------
Block* TimbrexProcessor::findBlock (const juce::String& instanceId) const
{
    for (const auto& b : pool)
        if (b->id == instanceId)
            return b.get();
    return nullptr;
}

void TimbrexProcessor::publishChain()
{
    auto chain = std::make_unique<Chain>();
    for (const auto& id : model.order)
        if (auto* b = findBlock (id); b != nullptr && chain->size < kPoolSize)
            chain->blocks[(size_t) chain->size++] = b;

    apvts.state.setProperty (chainId, model.order.joinIntoString (","), nullptr);
    runner.collectGarbage();
    runner.publish (std::move (chain));
}

juce::StringArray TimbrexProcessor::getChain() const
{
    const std::scoped_lock lock (chainMutex);
    return model.order;
}

juce::String TimbrexProcessor::addBlock (const juce::String& typeId, int index)
{
    const auto* type = findBlockType (typeId);
    if (type == nullptr)
        return {};

    juce::String id;
    {
        const std::scoped_lock lock (chainMutex);
        id = model.add (typeId, type->maxInstances, index);
    }
    if (id.isEmpty())
        return {};

    flushPendingClears (id, false);   // a instância reaproveitada entra sem o arquivo da vez anterior

    // A instância volta ao padrão (fora da trava: avisa o host). O reset() do bloco acontece ao entrar na cadeia.
    for (auto* p : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && ranged->paramID.startsWith (id + "."))
            ranged->setValueNotifyingHost (ranged->getDefaultValue());

    const std::scoped_lock lock (chainMutex);
    publishChain();
    return id;
}

bool TimbrexProcessor::removeBlock (const juce::String& instanceId)
{
    {
        const std::scoped_lock lock (chainMutex);
        if (! model.remove (instanceId))
            return false;
        publishChain();
        clearBlockFileAfterSwap (instanceId);
    }
    return true;
}

bool TimbrexProcessor::moveBlock (const juce::String& instanceId, int newIndex)
{
    const std::scoped_lock lock (chainMutex);
    if (! model.move (instanceId, newIndex))
        return false;
    publishChain();
    return true;
}

void TimbrexProcessor::setBlockEnabled (const juce::String& instanceId, bool enabled)
{
    if (auto* p = apvts.getParameter (instanceId + ".bypass"))
        p->setValueNotifyingHost (enabled ? 0.0f : 1.0f);
}

int TimbrexProcessor::chainLatency() const
{
    // Soma dos blocos da cadeia, ligados ou não: desligado, o bloco atrasa o seco igual (ADR-004 §4).
    const std::scoped_lock lock (chainMutex);
    int latency = 0;
    for (const auto& id : model.order)
        if (auto* b = findBlock (id))
            latency += b->getLatencySamples();
    return latency;
}

// ---------------------------------------------------------------------------
// Arquivos
// ---------------------------------------------------------------------------
juce::String TimbrexProcessor::loadBlockFile (const juce::String& instanceId, const juce::File& file)
{
    auto* b = findBlock (instanceId);
    if (b == nullptr || ! b->acceptsFile())
        return "Este bloco não usa arquivo."_u;

    flushPendingClears (instanceId, false);   // senão o timer apagaria o arquivo recém-carregado
    const auto error = b->loadFile (file);
    if (error.isEmpty())
    {
        const std::scoped_lock lock (chainMutex);
        apvts.state.setProperty (fileId (instanceId), file.getFullPathName(), nullptr);
    }
    return error;
}

void TimbrexProcessor::clearBlockFile (const juce::String& instanceId)
{
    auto* b = findBlock (instanceId);
    if (b == nullptr || ! b->acceptsFile())
        return;

    b->clearFile();
    const std::scoped_lock lock (chainMutex);
    apvts.state.removeProperty (fileId (instanceId), nullptr);
}

void TimbrexProcessor::clearBlockFileAfterSwap (const juce::String& instanceId)
{
    // Tirar o arquivo antes do fade-out da troca de cadeia faria o bloco virar passagem direta de uma vez (estalo).
    // O estado perde o arquivo já; o bloco só o perde quando a cadeia sem ele foi adotada (flushPendingClears).
    const std::scoped_lock lock (chainMutex);
    if (auto* b = findBlock (instanceId); b != nullptr && b->acceptsFile())
    {
        apvts.state.removeProperty (fileId (instanceId), nullptr);
        pendingClears.push_back ({ instanceId, runner.getLastPublishedGeneration() });
    }
}

void TimbrexProcessor::flushPendingClears (const juce::String& onlyId, bool onlyAdopted)
{
    juce::StringArray ready;
    {
        const std::scoped_lock lock (chainMutex);
        const auto activeGeneration = runner.getActiveGeneration();
        std::erase_if (pendingClears, [&] (const PendingClear& c)
        {
            if ((onlyId.isNotEmpty() && c.id != onlyId) || (onlyAdopted && activeGeneration < c.generation))
                return false;
            ready.add (c.id);
            return true;
        });
    }
    for (const auto& id : ready)   // fora da trava: NamAmp::clearModel pega o configLock
        if (auto* b = findBlock (id))
            b->clearFile();
}

juce::File TimbrexProcessor::getBlockFile (const juce::String& instanceId) const
{
    const std::scoped_lock lock (chainMutex);
    const auto path = apvts.state.getProperty (fileId (instanceId)).toString();
    return path.isEmpty() ? juce::File() : juce::File (path);
}

void TimbrexProcessor::timerCallback()
{
    flushPendingClears ({}, true);
    for (auto& b : pool)
        b->releaseRetired();
    {
        const std::scoped_lock lock (chainMutex);
        runner.collectGarbage();
    }

    if (resetCpu.exchange (false))
    {
        cpuHistory.fill (0.0f);
        cpuHistoryPos = 0;
    }

    // Média móvel de 1 s (10 leituras a 10 Hz) sobre o medidor do JUCE, que só suaviza por bloco.
    cpuHistory[cpuHistoryPos++ % cpuHistory.size()] = (float) loadMeasurer.getLoadAsProportion();
    float sum = 0.0f;
    for (auto v : cpuHistory) sum += v;
    cpuLoad.store (sum / (float) cpuHistory.size());

    // A troca de captura acontece na thread de áudio, que não pode chamar setLatencySamples();
    // os blocos publicam a latência em atomics e este timer (thread da interface) repassa ao host.
    if (const int latency = chainLatency(); latency != getLatencySamples())
        setLatencySamples (latency);
}

// ---------------------------------------------------------------------------
// Presets / estado (provisório até o TBX-206: XML do APVTS + "chain" + "file_<id>")
// ---------------------------------------------------------------------------
void TimbrexProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    const std::scoped_lock lock (chainMutex);
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void TimbrexProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;

    if (! xml->hasAttribute (chainId.toString()))
        convertLegacyState (*xml);

    // O que o estado não traz volta ao padrão (ex.: bypass e instâncias que o estado antigo não conhecia).
    // Os que ele traz não passam pelo padrão: o áudio não vê o valor intermediário.
    juce::StringArray inState;
    for (auto* param : xml->getChildWithTagNameIterator ("PARAM"))
        inState.add (param->getStringAttribute ("id"));
    for (auto* p : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && ! inState.contains (ranged->paramID))
            ranged->setValueNotifyingHost (ranged->getDefaultValue());

    const auto state = juce::ValueTree::fromXml (*xml);
    {
        const std::scoped_lock lock (chainMutex);
        apvts.replaceState (state);

        juce::StringArray order;
        for (const auto& id : juce::StringArray::fromTokens (state.getProperty (chainId).toString(), ",", {}))
            if (findBlock (id) != nullptr && ! order.contains (id) && order.size() < kPoolSize)
                order.add (id);
        if (order != model.order)   // mesma estrutura: sem o vazio de 20 ms da troca
        {
            model.order = order;
            publishChain();
        }
    }

    applyFilesFromState (*xml);
}

void TimbrexProcessor::applyFilesFromState (const juce::XmlElement& xml)
{
    // Do XML (cópia local): o ValueTree do estado é o da interface, e depois do replaceState ele é o mesmo objeto.
    juce::StringPairArray files;   // id -> caminho ("" = sem arquivo)
    for (const auto& b : pool)
        if (b->acceptsFile())
            files.set (b->id, xml.getStringAttribute (fileId (b->id).toString()));

    auto apply = [files] (TimbrexProcessor& self)
    {
        for (const auto& id : files.getAllKeys())
        {
            const auto path = files[id];
            if (path.isEmpty())
                self.clearBlockFileAfterSwap (id);   // o estado novo pode ter tirado o bloco da cadeia
            else
                self.loadBlockFile (id, juce::File (path));
        }
    };

    // Carregar arquivo é coisa da thread da interface; o host pode chamar daqui de outra.
    if (juce::MessageManager::existsAndIsCurrentThread())
        apply (*this);
    else
        juce::MessageManager::callAsync ([safeThis = juce::WeakReference<TimbrexProcessor> (this), apply]
        {
            if (auto* self = safeThis.get())
                apply (*self);
        });
}

juce::AudioProcessorEditor* TimbrexProcessor::createEditor()
{
    return new TimbrexEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TimbrexProcessor();
}
