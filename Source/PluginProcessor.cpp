#include "PluginProcessor.h"
#include "Text.h"
#include "PluginEditor.h"
#include "dsp/Delay.h"
#include "dsp/Rhythm.h"
#include "chain/BlockTypes.h"
#include "ui/Preferences.h"

#include <thread>

namespace
{
    const juce::StringArray defaultChain { "gate1", "amp1", "cab1", "delay1", "room1" };

    // O limitador de saída é ajuste do app: fica nas preferências, porque o estado do host e o preset são o JSON do som.
    // Valor gravado: "<ligado><modo>", ex.: "10" = ligado, com antecipação.
    constexpr auto limiterPrefKey = "outputLimiter";
    constexpr auto tempoPrefKey = "tempoMode";   // "global" ou "preset": o modo de uma instância nova

    juce::String formatDb (float v, int) { return juce::String (v, 1) + " dB"; }

    juce::String instanceName (const BlockTypeInfo& t, int n) { return juce::String::fromUTF8 (t.displayName) + " " + juce::String (n); }

    /** Ação desfazível feita de duas funções. `alreadyDone`: o efeito já aconteceu, só o refazer executa. */
    class Action final : public juce::UndoableAction
    {
    public:
        Action (std::function<bool()> doIt, std::function<bool()> undoIt, bool alreadyDone)
            : doFn (std::move (doIt)), undoFn (std::move (undoIt)), skipFirst (alreadyDone) {}

        bool perform() override
        {
            if (std::exchange (skipFirst, false))
                return true;
            return doFn();
        }

        bool undo() override { return undoFn(); }

    private:
        std::function<bool()> doFn, undoFn;
        bool skipFirst;
    };

    /** O valor do parâmetro, ou o padrão se falta. */
    float valueIn (const SceneValues& values, const juce::RangedAudioParameter& p)
    {
        const auto it = values.find (p.paramID);
        return it != values.end() ? it->second : p.getDefaultValue();
    }

    bool validInstanceId (const BlockTypeInfo& type, const juce::String& id)
    {
        const juce::String prefix (type.id);
        const auto rest = id.substring (prefix.length());
        return id.startsWith (prefix) && rest.isNotEmpty() && rest.containsOnly ("0123456789")
               && juce::String (rest.getIntValue()) == rest && rest.getIntValue() >= 1 && rest.getIntValue() <= type.maxInstances;
    }
}

/** Um gesto do usuário num parâmetro (arrastar o knob, clicar no interruptor) vira uma ação desfazível:
    começa uma transação e, no fim, grava o valor de antes e o de depois. Automação do host não passa por
    gesto, então não entra no histórico. */
class TimbrexProcessor::GestureTracker final : public juce::AudioProcessorParameter::Listener
{
public:
    explicit GestureTracker (TimbrexProcessor& o) : owner (o)
    {
        for (auto* p : owner.getParameters())
            p->addListener (this);
    }

    ~GestureTracker() override
    {
        for (auto* p : owner.getParameters())
            p->removeListener (this);
    }

    /** Durante um gesto, o que a pessoa escreveu. A automação chega pela thread de áudio e não é dela. */
    void parameterValueChanged (int index, float value) override
    {
        if (juce::MessageManager::existsAndIsCurrentThread())
            if (const auto it = open.find (index); it != open.end())
                it->second.to = value;
    }

    void parameterGestureChanged (int index, bool starting) override
    {
        if (! juce::MessageManager::existsAndIsCurrentThread())
            return;

        auto* p = owner.getParameters()[index];
        if (starting)
        {
            owner.tapStep.reset();   // o próximo toque é outro passo de desfazer
            owner.undoManager.beginNewTransaction();
            open[index] = { p->getValue(), {} };
            return;
        }

        if (const auto it = open.find (index); it != open.end())
        {
            const auto gesture = it->second;
            open.erase (it);
            finish (p, gesture);
        }
    }

    /** Troca de cena ou desfazer no meio de um gesto: o que foi feito até aqui fica como estava, e o resto do gesto é outro. */
    void split (const std::function<void()>& change)
    {
        const auto gestures = open;
        restart();
        for (const auto& [index, gesture] : gestures)
            finish (owner.getParameters()[index], gesture);
        change();
        if (! open.empty())
            owner.undoManager.beginNewTransaction();
        restart();
    }

    /** Os gestos abertos recomeçam do valor de agora (um preset entrou, por exemplo). */
    void restart()
    {
        for (auto& [index, gesture] : open)
            gesture = { owner.getParameters()[index]->getValue(), {} };
    }

private:
    struct Gesture { float from; std::optional<float> to; };   // sem `to`: não mexeu

    void finish (juce::AudioProcessorParameter* p, const Gesture& gesture)
    {
        if (! gesture.to || juce::approximatelyEqual (gesture.from, *gesture.to))
            return;
        const float from = gesture.from, to = *gesture.to;

        auto& o = owner;
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const std::scoped_lock lock (o.chainMutex);
            if (const auto& values = o.scenes.values (o.currentScene); values.count (ranged->paramID) > 0)   // de um bloco da cadeia: é da cena
            {
                // Só o ajuste, e não as cenas inteiras: são muitos no histórico. Desfazer e refazer vão para a cena dele (ADR-010 §4).
                const auto change = [&o, id = ranged->paramID, scene = o.currentScene, states = o.hostStates.load()] (float value, bool followAgain)
                {
                    if (states != o.hostStates.load())
                        return false;
                    auto next = o.copyScenes();
                    if (followAgain)
                        next.own[(size_t) scene].reset();
                    else
                        next.edit (scene)[id] = value;
                    return o.applyScenes (next, scene, id);
                };
                const float stored = values.at (ranged->paramID);
                const bool followed = o.scenes.followsA (o.currentScene);
                o.scenes.edit (o.currentScene)[ranged->paramID] = to;
                o.undoManager.perform (new Action ([change, to] { return change (to, false); }, [change, stored, followed] { return change (stored, followed); }, true));
                return;
            }
        }
        o.undoManager.perform (new Action ([p, to] { p->setValueNotifyingHost (to); return true; },
                                           [p, from] { p->setValueNotifyingHost (from); return true; }, true));
    }

    TimbrexProcessor& owner;
    std::map<int, Gesture> open;
};

TimbrexProcessor::TimbrexProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Timbrex", createLayout())
{
    pInputGain  = apvts.getRawParameterValue (ParamIDs::inputGain);
    pOutputGain = apvts.getRawParameterValue (ParamIDs::outputGain);
    pTunerMute  = apvts.getRawParameterValue (ParamIDs::tunerMute);
    pTempo      = apvts.getRawParameterValue (ParamIDs::tempo);
    tempoGlobal.store (ui::Preferences::get (tempoPrefKey) == "global");
    pLimiter     = apvts.getRawParameterValue (ParamIDs::limiter);
    pLimiterMode = apvts.getRawParameterValue (ParamIDs::limiterMode);
    if (const auto saved = ui::Preferences::get (limiterPrefKey); saved.length() == 2)
    {
        apvts.getParameter (ParamIDs::limiter)->setValueNotifyingHost (saved[0] == '1' ? 1.0f : 0.0f);
        apvts.getParameter (ParamIDs::limiterMode)->setValueNotifyingHost (saved[1] == '1' ? 1.0f : 0.0f);
    }
    savedLimiter = limiterPrefValue();

    mix = std::make_unique<PathMix> (apvts, mixId);
    {
        const std::scoped_lock lock (chainMutex);
        model.order = defaultChain;
        scenes.own[0] = getSceneValues();
        publishChain();
    }

    gestureTracker = std::make_unique<GestureTracker> (*this);
    startTimerHz (10);
}

TimbrexProcessor::~TimbrexProcessor()
{
    stopTimer();
    gestureTracker.reset();
}

juce::AudioProcessorValueTreeState::ParameterLayout TimbrexProcessor::createLayout()
{
    using namespace juce;
    using Float = AudioParameterFloat;
    auto db = AudioParameterFloatAttributes().withStringFromValueFunction (formatDb);

    AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<Float> (ParameterID { ParamIDs::inputGain, 1 }, "Input Gain",
                                         NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f, db));
    layout.add (std::make_unique<Float> (ParameterID { ParamIDs::outputGain, 1 }, "Output Volume",
                                         NormalisableRange<float> (-40.0f, 12.0f, 0.1f), -6.0f, db));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::tunerMute, 1 }, "Tuner Mute", true));

    // Uma pasta por instância ("Delay 1"), com "<id>.bypass" e os parâmetros do tipo (ADR-004 §1).
    constexpr int firstInstances = 2;   // as que existem desde o começo; as outras entram no fim da lista
    const auto firstTypes = blockTypes().first (numFirstTypes), laterTypes = blockTypes().subspan (numFirstTypes, numTypesBeforeTempo - numFirstTypes);
    const auto addInstance = [&layout] (const BlockTypeInfo& type, int n, int bypassVersion)
    {
        const auto id = type.id + String (n);
        const auto name = instanceName (type, n);
        auto group = std::make_unique<AudioProcessorParameterGroup> (id, name, " | ");
        group->addChild (std::make_unique<AudioParameterBool> (ParameterID { id + ".bypass", bypassVersion }, name + ": Bypass", false));
        type.addParameters (*group, id, name);
        layout.add (std::move (group));
    };
    for (const auto& type : firstTypes)
        for (int n = 1; n <= firstInstances; ++n)
            addInstance (type, n, 2);

    // Limitador de saída: no fim, para não mudar o índice dos parâmetros que já existiam (hosts que ligam por índice).
    // Não automatizável: é ajuste do app (preferências), e a automação do host sobrescreveria a escolha do usuário.
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::limiter, 1 }, "Output Limiter", true,
                                                      AudioParameterBoolAttributes().withAutomatable (false)));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::limiterMode, 1 }, "Output Limiter Mode",
                                                        StringArray { "Lookahead", "Zero Latency" }, 0,
                                                        AudioParameterChoiceAttributes().withAutomatable (false)));

    // Instâncias 3 e 4 (TBX-702): depois de tudo, pelo mesmo motivo.
    for (const auto& type : firstTypes)
        for (int n = firstInstances + 1; n <= type.maxInstances; ++n)
            addInstance (type, n, 3);

    // Tipos novos: sempre no fim, na ordem da tabela, com versionHint maior que o dos anteriores (o AU ordena por ele).
    for (const auto& type : laterTypes)
        for (int n = 1; n <= type.maxInstances; ++n)
            addInstance (type, n, 4);

    // A união dos caminhos paralelos (ADR-011): depois de tudo.
    {
        const String id (mixId), name ("Mix");
        auto group = std::make_unique<AudioProcessorParameterGroup> (id, name, " | ");
        const auto level = AudioParameterFloatAttributes()
                               .withStringFromValueFunction ([] (float v, int) { return v <= PathMix::offDb ? String ("Off") : formatDb (v, 0); })
                               .withValueFromStringFunction ([] (const String& text) { return text.trim().equalsIgnoreCase ("Off") ? PathMix::offDb : text.getFloatValue(); });
        const auto side = AudioParameterFloatAttributes()
                              .withStringFromValueFunction ([] (float v, int) { const int p = roundToInt (v * 100.0f); return p == 0 ? String ("Center") : (p < 0 ? "L" : "R") + String (std::abs (p)); })
                              .withValueFromStringFunction ([] (const String& text)
                                                               {
                                                                   const auto t = text.trim();
                                                                   if (t.equalsIgnoreCase ("Center")) return 0.0f;
                                                                   const float amount = t.substring (1).getFloatValue() * 0.01f;
                                                                   return t.startsWithIgnoreCase ("L") ? -amount : amount;
                                                               });
        const auto delay = AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " ms"; });
        for (const auto* path : { "a", "b" })
        {
            const auto label = String (path).toUpperCase();
            group->addChild (std::make_unique<Float> (ParameterID { id + ".level" + path, 5 }, name + ": Level " + label, NormalisableRange<float> (PathMix::offDb, PathMix::maxDb, 0.1f, 2.5f), 0.0f, level));
            group->addChild (std::make_unique<Float> (ParameterID { id + ".pan" + path, 5 }, name + ": Pan " + label, NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f, side));
        }
        group->addChild (std::make_unique<AudioParameterBool> (ParameterID { id + ".invertb", 5 }, name + ": Invert B", false));
        for (const auto* path : { "a", "b" })
        {
            const auto label = String (path).toUpperCase();
            group->addChild (std::make_unique<Float> (ParameterID { id + ".delay" + path, 5 }, name + ": Delay " + label,
                                                      NormalisableRange<float> (0.0f, PathMix::maxDelayMs, 0.1f, 0.5f), 0.0f, delay));
        }
        layout.add (std::move (group));
    }

    // Tempo global (ADR-012): o BPM do Timbrex e o Sync de tipos que já existiam. No fim, em grupos próprios: dentro da pasta do bloco, mudariam a ordem.
    layout.add (std::make_unique<Float> (ParameterID { ParamIDs::tempo, 6 }, "Tempo", NormalisableRange<float> ((float) preset::minBpm, (float) preset::maxBpm, 0.1f, 0.5f), 120.0f,
                                         AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1).replace (".0", "") + " BPM"; })));
    for (const auto& [type, title] : { std::pair { "delay", "Delay" }, { "tremolo", "Tremolo" }, { "chorus", "Chorus" }, { "phaser", "Phaser" }, { "rotary", "Rotary" } })
        for (int n = 1; n <= 4; ++n)
        {
            const String t (type), id (t + String (n)), name (String (title) + " " + String (n));
            auto group = std::make_unique<AudioProcessorParameterGroup> (id + ".tempo", name + " Tempo", " | ");
            const auto choice = [&] (const char* suffix, const char* label, const StringArray& names, const char* first)
            { group->addChild (std::make_unique<AudioParameterChoice> (ParameterID { id + suffix, 6 }, name + ": " + label, names, names.indexOf (first))); };
            group->addChild (std::make_unique<AudioParameterBool> (ParameterID { id + ".sync", 6 }, name + ": Sync", false));
            if (t == "rotary")
            {
                choice (".slowdiv", "Slow Division", rhythm::names (rhythm::slowRotary), "1/2");
                choice (".fastdiv", "Fast Division", rhythm::names (rhythm::fastRotary), "1/16");
            }
            else if (t != "delay")   // o Delay já tinha a Division
                choice (".division", "Division", rhythm::names (rhythm::figures), t == "tremolo" ? "1/8" : "1/1");
            layout.add (std::move (group));
        }

    // Tipos que vieram depois do tempo global: os amps modelados (TBX-713).
    for (const auto& type : blockTypes().subspan (numTypesBeforeTempo))
        for (int n = 1; n <= type.maxInstances; ++n)
            addInstance (type, n, 7);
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
    {   // as medidas são da configuração antiga: delas fica só o fator da máquina
        const std::scoped_lock lock (chainMutex);
        budgetPrior.store (budget::scale (budgetItems(), currentSampleRate.load(), budgetPrior.load()));
    }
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
    {
        const std::scoped_lock lock (chainMutex);   // a interface pode estar criando um bloco agora
        for (auto& block : pool)
            if (block != nullptr)
            {
                block->pullParams();
                block->prepare (stereo);
                block->createHistory (sampleRate);
                block->forgetPast();
                block->restartLoad();
            }
    }
    {
        const std::scoped_lock lock (chainMutex);
        mix->pullParams();
        mix->prepare (stereo);
    }
    scratch.setSize (2, juce::jmax (1, samplesPerBlock));
    {
        const std::scoped_lock lock (chainMutex);
        if (! tails.empty())
            publishChain (Transition::whole);   // a configuração mudou: as caudas param
    }
    runner.prepare (stereo);
    releaseTails();

    outGain.prepare ({ sampleRate, (juce::uint32) samplesPerBlock, numOut });
    outGain.setRampDurationSeconds (0.02);
    limiter.setEnabled (pLimiter->load() > 0.5f);
    limiter.setMode (pLimiterMode->load() > 0.5f ? OutputLimiter::Mode::instant : OutputLimiter::Mode::lookahead);
    limiter.prepare ({ sampleRate, (juce::uint32) samplesPerBlock, numOut });
    reportLatency (100);
}

void TimbrexProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    blocksProcessed.fetch_add (1, std::memory_order_relaxed);

    const int numSamples = buffer.getNumSamples();
    const auto startTicks = juce::Time::getHighResolutionTicks();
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

    // Andamento do host (sem alocar). Quando ele deixa de informar, fica o último válido.
    bool live = false, refused = false;
    std::optional<double> hostBeat;
    if (auto* playHead = getPlayHead())
        if (const auto position = playHead->getPosition())
            if (const auto bpm = position->getBpm(); bpm.hasValue())
            {
                if (const auto ppq = position->getPpqPosition(); ppq.hasValue() && std::abs (*ppq) < 1.0e9 && position->getIsPlaying())
                    hostBeat = *ppq;   // nem NaN nem infinito passam na comparação
                live = preset::isBpm (*bpm);
                refused = ! live;
                if (refused)
                    hostRefusedBpm.store (*bpm);
                if (live)
                {
                    hostBpm.store (*bpm);
                    hostBpmAt.store (juce::Time::getMillisecondCounter());
                }
            }
    hostBpmLive.store (live);
    hostRefused.store (refused);
    BlockContext context { activeHostBpm(), numOut == 1 };

    // Onde a música está (TBX-743): a posição da DAW, se o BPM também é o dela, ou as batidas contadas do último Tap.
    // Com a DAW no comando a contagem do Tap para; o próximo toque a recomeça.
    // shortcut: não desconta a latência dos blocos de antes (poucos ms, só com reamostragem); descontar por bloco se algum passar de 10 ms.
    if (const auto restarts = beatRestarts.load(); restarts != seenRestarts)
    {
        seenRestarts = restarts;
        ownBeat = 0.0;
    }
    if (context.hostBpm > 0.0)
    {
        context.hasBeat = live && hostBeat;
        context.beat = hostBeat.value_or (0.0);
        context.beatsPerSample = context.hostBpm / (60.0 * currentSampleRate.load());
    }
    else if (seenRestarts > 0)
    {
        context.hasBeat = true;
        context.beat = ownBeat;
        context.beatsPerSample = pTempo->load() / (60.0 * currentSampleRate.load());
        ownBeat += numSamples * context.beatsPerSample;
    }

    // Troca de preset com caudas: o som que sai fica no volume dele, e o volume novo entra com a cadeia nova, no silêncio da troca.
    const float volumeNow = juce::Decibels::decibelsToGain (pOutputGain->load());   // antes do newVolumeAt: a interface escreve na ordem contrária
    const auto volumeAt = newVolumeAt.load();
    context.volume = outGain.getGainLinear();

    const float presetVolume = runner.process (buffer, scratch, context);

    juce::dsp::AudioBlock<float> outBlock (buffer.getArrayOfWritePointers(), (size_t) numOut, (size_t) numSamples);
    juce::dsp::ProcessContextReplacing<float> outCtx (outBlock);
    if (presetVolume >= 0.0f)   // a cadeia do preset novo entrou agora: em silêncio, sem rampa
    {
        outGain.setGainLinear (presetVolume);
        outGain.reset();
    }
    else if (runner.getActiveGeneration() >= volumeAt)
        outGain.setGainLinear (volumeNow);
    outGain.process (outCtx);
    limiter.setEnabled (pLimiter->load() > 0.5f);
    limiter.setMode (pLimiterMode->load() > 0.5f ? OutputLimiter::Mode::instant : OutputLimiter::Mode::lookahead);
    limiter.process (outCtx);

    tuner.applyOutputMute (buffer, pTunerMute->load() > 0.5f);

    outputPeak.store (juce::jmax (outputPeak.load(), buffer.getMagnitude (0, numSamples)));

    if (numSamples > 0)
    {
        const double seconds = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - startTicks);
        const auto load = (float) (seconds * currentSampleRate.load() / numSamples);
        cpuPeak.store (juce::jmax (cpuPeak.load(), load));
        if (load > 1.0f && ! isNonRealtime())
            lateBlocks.fetch_add (1, std::memory_order_relaxed);
    }
}

// ---------------------------------------------------------------------------
// Cadeia
// ---------------------------------------------------------------------------
Block* TimbrexProcessor::findBlock (const juce::String& instanceId) const
{
    const std::scoped_lock lock (chainMutex);
    for (const auto& b : pool)
        if (b != nullptr && b->id == instanceId)
            return b.get();   // fora da trava só na thread da interface: é ela que tira blocos do pool, e eles só são apagados depois
    return nullptr;
}

Block* TimbrexProcessor::obtainBlock (const juce::String& instanceId)
{
    if (auto* existing = findBlock (instanceId))
        return existing;

    const auto* type = findBlockType (preset::typeOf (instanceId));
    const auto slot = std::find (pool.begin(), pool.end(), nullptr);
    if (type == nullptr || ! validInstanceId (*type, instanceId) || slot == pool.end())
        return nullptr;

    auto block = type->create (apvts, instanceId);
    // Antes do primeiro prepareToPlay não há configuração; se um estiver em andamento noutra thread, ele prepara de novo com a nova.
    if (const double sr = currentSampleRate.load(); sr > 0.0)
    {
        block->prepare ({ sr, (juce::uint32) blockSize.load(), 2 });
        block->createHistory (sr);
    }
    *slot = std::move (block);
    return slot->get();
}

void TimbrexProcessor::publishChain (Transition transition)
{
    // Um bloco removido e readicionado antes de a remoção ser adotada ainda tem o arquivo velho; ele fica fora da cadeia
    // até a limpeza acontecer (flushPendingClears republica), para o arquivo não sumir com o bloco tocando (estalo).
    const auto active = runner.getActiveGeneration();
    excludedFromChain.clear();
    auto dropped = updateTails (transition);
    auto chain = std::make_unique<Chain>();
    chain->transition = transition;
    if (publishedOrder != model.order || publishedSplit != model.split)
        orderSince = runner.getLastPublishedGeneration() + 1;
    chain->orderSince = orderSince;
    chain->mix = model.split ? mix.get() : nullptr;
    chain->joined = ! model.split || model.split->joined;
    const auto addTails = [&] (int before, int segment)
    {
        for (const auto& t : tails)
            if (t.group == 0 && t.before == before && t.segment == segment)
            {
                chain->tail[(size_t) chain->size] = true;
                chain->blocks[(size_t) chain->size++] = t.block.get();
            }
    };
    const auto addBlock = [&] (const juce::String& id)
    {
        if (std::any_of (pendingClears.begin(), pendingClears.end(), [&] (const PendingClear& c) { return c.id == id && c.generation > active; }))
            excludedFromChain.add (id);
        else if (auto* b = obtainBlock (id); b != nullptr)   // cabe sempre: os ids são únicos e há no máximo kTailSlots caudas
        {
            if (const auto copy = pendingCopies.find (id); copy != pendingCopies.end())
                chain->copyOf[(size_t) chain->size] = findBlock (copy->second);
            chain->blocks[(size_t) chain->size++] = b;
        }
    };
    const ChainModel::Split whole { model.order.size(), model.order.size(), model.order.size() };
    const auto split = model.split.value_or (whole);
    const int ends[] { split.from, split.middle, split.to, model.order.size() };
    for (int segment = 0, at = 0; segment < 4; ++segment)   // sem divisão, tudo cai no primeiro trecho
    {
        for (; at < ends[segment]; ++at)
        {
            addTails (at, segment);
            addBlock (model.order[at]);
        }
        addTails (at, segment);
        (segment == 0 ? chain->splitAt : segment == 1 ? chain->middle : chain->joinAt) = segment < 3 ? chain->size : chain->joinAt;
    }
    for (const auto* t = tails.data(); t != tails.data() + tails.size(); ++t)
        if (t->group != 0)
        {
            const auto i = (size_t) chain->size++;
            chain->blocks[i] = t->block.get();
            chain->tail[i] = true;
            chain->series[i] = t->series;
            chain->groupStart[i] = t == tails.data() || (t - 1)->group != t->group;
            chain->tailSegment[i] = (Chain::Segment) t->segment;
            chain->paths[i] = chain->groupStart[i] ? t->paths.get() : nullptr;
            ++chain->presetTails;
        }

    updateTailSeconds();

    if (newVolumeAt.load() == runner.getLastPublishedGeneration() + 1)
        chain->volume = juce::Decibels::decibelsToGain (pOutputGain->load());

    runner.collectGarbage();
    runner.publish (std::move (chain));
    publishedOrder = model.order;
    publishedSplit = model.split;
    pendingCopies.clear();
    for (auto& block : replacedBlocks)
        dropped.push_back ({ std::move (block) });
    replacedBlocks.clear();
    for (auto& paths : replacedPaths)
        dropped.push_back ({ nullptr, 0, std::move (paths) });
    replacedPaths.clear();
    for (auto& d : dropped)
        retiredTails.push_back ({ std::move (d.block), runner.getLastPublishedGeneration(), std::move (d.paths) });
}

std::vector<TimbrexProcessor::RetiredTail> TimbrexProcessor::updateTails (Transition transition)
{
    std::vector<RetiredTail> dropped;
    std::erase_if (tails, [&] (Tail& t)
    {
        const bool stays = transition == Transition::preset ? t.group != 0 : transition != Transition::whole;
        if (stays && ! t.block->isTailDone())
            return false;
        dropped.push_back ({ std::move (t.block), 0, t.paths });
        return true;
    });
    if (transition == Transition::whole)
        return dropped;
    if (transition == Transition::preset)
    {
        limitTails();
        return dropped;
    }

    // O que mudou na ordem: de `head` em diante, `out` blocos deram lugar a `in`.
    const auto& was = publishedOrder;
    const auto& is = model.order;
    const int shorter = juce::jmin (was.size(), is.size());
    int head = 0, same = 0;
    while (head < shorter && was[head] == is[head])
        ++head;
    while (same < shorter - head && was[was.size() - 1 - same] == is[is.size() - 1 - same])
        ++same;
    const int out = was.size() - head - same, in = is.size() - head - same;
    const bool moved = out > 1 && out == in;
    const int from = moved && is[head] == was[head + 1] ? head : head + out - 1, to = from == head ? head + in - 1 : head;   // só no mover

    // As caudas ficam onde estavam em relação aos outros blocos. Só quem entra no lugar vago delas não as processa.
    const auto carry = [&] (int before)
    {
        if (moved)
        {
            const bool wasAhead = from < before;
            const int without = before - (wasAhead ? 1 : 0);
            return without + (to < without || (to == without && wasAhead) ? 1 : 0);
        }
        if (before < head || (before == head && out > 0))
            return before;
        return juce::jmax (before, head + out) + in - out;
    };

    const auto wasIn = [this] (int index) { ChainModel then; then.split = publishedSplit; return then.segmentOf (index); };
    // Com a divisão nascendo, ou um ponto andando, a ordem muda em mais de um lugar: cada cauda fica junto do bloco vivo que tinha antes dela no
    // mesmo trecho. Vazio = o som dela passaria a ir só para um caminho, ou pularia blocos: sai no fade.
    const bool anchored = transition == Transition::points || (transition != Transition::fork && ! publishedSplit && model.split);
    const auto place = [&] (int before, int segment) -> std::optional<std::pair<int, int>>
    {
        if (! publishedSplit)
        {
            const auto end = model.split ? model.split->from : is.size();
            if (before <= end)
                return std::pair { before, (int) ChainModel::before };
            const bool pathsBehind = std::all_of (was.begin() + before, was.end(), [&] (const auto& id) { return model.segmentOf (is.indexOf (id)) == ChainModel::after; });
            return pathsBehind ? std::optional { std::pair { model.split->to, (int) ChainModel::after } } : std::nullopt;
        }
        for (int i = before - 1; i >= 0 && wasIn (i) == segment; --i)
            if (const int at = is.indexOf (was[i]); at >= 0 && model.segmentOf (at) == segment)
                return std::pair { at + 1, segment };
        const int starts[] { 0, model.split->from, model.split->middle, model.split->to };
        return std::pair { starts[segment], segment };
    };
    const auto keep = [&] (std::vector<Tail>& into, Tail&& t, int before, int carried)
    {
        const auto at = anchored && (model.split || ! publishedSplit) ? place (before, t.segment) : std::optional { std::pair { carried, t.segment } };
        if (! at)
            return dropped.push_back ({ std::move (t.block) });
        t.before = at->first;
        t.segment = at->second;
        into.push_back (std::move (t));
    };
    const auto cut = [&] (int segment) { return segment == ChainModel::pathB && ! model.split; };   // o caminho B saiu: a troca é um fade, e as caudas dele voltariam com o dobro do nível

    // Na ordem do sinal: cada cauda que já havia, e cada bloco que sai agora, no lugar em que estava.
    std::vector<Tail> now;
    for (int i = 0; i <= publishedOrder.size(); ++i)
    {
        for (auto& t : tails)
            if (t.block != nullptr && t.group == 0 && t.before == i && cut (t.segment))
                dropped.push_back ({ std::move (t.block) });
            else if (t.block != nullptr && t.group == 0 && t.before == i)
                keep (now, { std::move (t.block), 0, t.serial, 0, false, t.segment }, i, carry (i));
        if (i == publishedOrder.size() || model.order.contains (publishedOrder[i]) || cut (wasIn (i)) || ! audioRunning.load())   // sem áudio não há o que terminar de soar
            continue;
        const auto held = std::count_if (tails.begin(), tails.end(), [] (const Tail& t) { return t.block != nullptr; }) + (int) now.size();
        for (auto& slot : pool)
            if (slot != nullptr && slot->id == publishedOrder[i] && slot->isOn() && slot->getTailGap() > 0.0 && held < kTailSlots)
            {
                slot->freeze();
                keep (now, { std::move (slot), 0, ++tailSerial, 0, false, wasIn (i) }, i, head + in);
            }
    }
    // No limite entre dois trechos a posição é a mesma: cada cauda fica no seu, que pode ter acabado de encolher ou de sumir com a divisão.
    const auto split = model.split.value_or (ChainModel::Split { is.size(), is.size(), is.size() });
    const int starts[] { 0, split.from, split.middle, split.to, is.size() };
    for (auto& t : now)
    {
        t.segment = model.split ? t.segment : 0;
        t.before = juce::jlimit (starts[t.segment], starts[t.segment + 1], t.before);
    }
    for (auto& t : tails)   // as de preset, no fim
        if (t.block != nullptr)
            now.push_back (std::move (t));
    tails = std::move (now);
    limitTails();
    return dropped;
}

TimbrexProcessor::PresetEnd TimbrexProcessor::presetEnd() const
{
    PresetEnd end;
    // De trás para a frente, de `last` até `first`. Devolve se chegou ao começo.
    const auto walk = [&] (int segment, int first, int last)
    {
        auto& start = end.start[(size_t) segment];
        for (start = last; start > first; --start)
        {
            const auto& id = publishedOrder[start - 1];
            auto* b = findBlock (id);
            if (b == nullptr || excludedFromChain.contains (id))
                continue;
            const auto* level = apvts.getRawParameterValue (id + ".mix");
            const bool passes = ! b->isOn() || (level != nullptr && level->load() <= 0.0f);
            if (passes ? b->getLatencySamples() > 0 || b->acceptsFile() : b->getTailGap() <= 0.0)
                return false;
            (passes ? end.passing : end.leaving).push_back (b);
        }
        return true;
    };
    if (! publishedSplit)
        walk (ChainModel::before, 0, publishedOrder.size());
    else if (walk (ChainModel::after, publishedSplit->to, publishedOrder.size()))
    {
        walk (ChainModel::pathA, publishedSplit->from, publishedSplit->middle);
        walk (ChainModel::pathB, publishedSplit->middle, publishedSplit->to);
    }
    return end;
}

std::shared_ptr<PathTail> TimbrexProcessor::replaceMix()
{
    auto old = std::make_shared<PathTail>();
    mix->freeze();
    old->mix = std::move (mix);
    mix = std::make_unique<PathMix> (apvts, mixId);
    if (const double sr = currentSampleRate.load(); sr > 0.0)
        mix->prepare ({ sr, (juce::uint32) juce::jmax (1, blockSize.load()), 2 });
    return old;
}

bool TimbrexProcessor::hasPresetTails() const
{
    return std::any_of (tails.begin(), tails.end(), [] (const Tail& t) { return t.group != 0 && ! t.block->isTailDone(); });
}

void TimbrexProcessor::carryPresetTails()
{
    if (hasPresetTails())   // as de um preset anterior também ficam no volume delas
        newVolumeAt.store (runner.getLastPublishedGeneration() + 1);
    // Só com a última cadeia já tocando: senão os blocos dela podem estar noutro lugar na que se ouve.
    if (! audioRunning.load() || runner.getActiveGeneration() != runner.getLastPublishedGeneration())
        return;
    const auto end = presetEnd();
    const auto& leaving = end.leaving;
    const auto& passing = end.passing;
    const auto joins = [&end] (const Tail& t) { return end.contains (t) && ! t.block->isTailDone(); };
    if ((leaving.empty() && std::none_of (tails.begin(), tails.end(), joins)) || tails.size() + leaving.size() > (size_t) kTailSlots)
        return;
    newVolumeAt.store (runner.getLastPublishedGeneration() + 1);
    for (auto& slot : pool)   // o preset novo pode ligar estes, e eles apareceriam sobre a cauda até a troca: saem desligados
        if (slot != nullptr && std::find (passing.begin(), passing.end(), slot.get()) != passing.end())
        {
            slot->retire();
            replacedBlocks.push_back (std::move (slot));
        }

    std::vector<Tail> moved;
    const auto group = ++tailSerial;
    ChainModel was;
    was.split = publishedSplit;
    for (int i = 0; i <= publishedOrder.size(); ++i)   // na ordem do sinal: caminho A, caminho B e o que vem depois da união
    {
        for (int segment = 0; segment < 4; ++segment)   // no limite entre dois trechos há caudas dos dois
            for (auto& t : tails)
                if (t.block != nullptr && t.before == i && t.segment == segment && joins (t))
                    moved.push_back ({ std::move (t.block), 0, t.serial, group, false, publishedSplit ? t.segment : (int) ChainModel::after, publishedSplit ? replacedPaths.back() : nullptr });
        std::erase_if (tails, [] (const Tail& t) { return t.block == nullptr; });
        if (i < publishedOrder.size())
            for (auto& slot : pool)
                if (slot != nullptr && slot->id == publishedOrder[i] && std::find (leaving.begin(), leaving.end(), slot.get()) != leaving.end())
                {
                    slot->freeze();
                    moved.push_back ({ std::move (slot), 0, ++tailSerial, group, true, publishedSplit ? was.segmentOf (i) : (int) ChainModel::after, publishedSplit ? replacedPaths.back() : nullptr });
                }
    }
    std::stable_sort (moved.begin(), moved.end(), [] (const Tail& a, const Tail& b) { return a.segment < b.segment; });
    if (moved.front().segment == ChainModel::after)   // nada dentro dos caminhos: o grupo é uma fila só
        for (auto& t : moved)
            t.paths = nullptr;
    for (auto& t : moved)
        tails.push_back (std::move (t));
}

void TimbrexProcessor::limitTails()
{
    const auto running = budgetItems();
    for (;;)
    {
        auto all = running;
        int sounding = 0;
        const Tail* oldest = nullptr;
        for (const auto& t : tails)
            // Desligado, só passa o som nos 10 ms de uma troca de cena; o que nunca tocou (duas cenas seguidas) acaba ao entrar na cadeia.
            if (! t.block->isTailEnding() && t.block->isOn() && t.block->wasHeard())
            {
                all.push_back (budgetItem (*t.block, true));
                ++sounding;
                if (oldest == nullptr || t.serial < oldest->serial)
                    oldest = &t;
            }
        if (oldest == nullptr || (sounding <= maxTails && budget::levelFor (peakOf (all, running)) < budget::Level::confirm))
            return;
        oldest->block->endTail (shortTailFade);
    }
}

/** Com chainMutex. O primeiro eco pode sair em 12 s: com 4 s o host cortaria o fim num bounce.
    shortcut: valor fixo, cobre o Feedback padrão no tempo mais longo; calcular pelos parâmetros se algum host exigir. */
void TimbrexProcessor::updateTailSeconds()
{
    const auto value = [this] (const juce::String& id) { return apvts.getRawParameterValue (id)->load(); };
    const auto isLong = [&] (const juce::String& id)
    {
        const auto type = preset::typeOf (id);
        if (type != "delay")
            return type == "dualdelay";
        const float beat = value (id + ".sync") > 0.5f ? (float) (60000.0 / getTempo().bpm) : value (id + ".time");
        return Delay::echoTimeMs (beat, (Delay::Division) juce::roundToInt (value (id + ".division"))) > 2000.0f;   // até aí era o limite do Delay
    };
    tailSeconds.store (! tails.empty() || std::any_of (model.order.begin(), model.order.end(), isLong) ? 60.0 : 4.0);
}

void TimbrexProcessor::releaseTails()
{
    const std::scoped_lock lock (chainMutex);
    // Só com a última cadeia já adotada: publicar por cima de uma troca à espera a mandaria para o fade da cadeia inteira.
    if (runner.getActiveGeneration() == runner.getLastPublishedGeneration()
        && std::any_of (tails.begin(), tails.end(), [] (const Tail& t) { return t.block->isTailDone(); }))
        publishChain();
    runner.collectGarbage();   // antes de apagar os blocos: nenhuma cadeia guardada aponta mais para eles
    std::erase_if (retiredTails, [active = runner.getActiveGeneration()] (const RetiredTail& r) { return r.generation <= active; });
}

juce::StringArray TimbrexProcessor::getChain() const
{
    const std::scoped_lock lock (chainMutex);
    return model.order;
}

bool TimbrexProcessor::performUndoable (std::function<bool()> doIt, std::function<bool()> undoIt, bool alreadyDone)
{
    // O host pode trocar o estado por outra thread antes de o histórico ser limpo: o que é de antes não vale mais.
    const auto valid = [this, states = hostStates.load()] (std::function<bool()> action)
    { return [this, states, act = std::move (action)] { return states == hostStates.load() && act(); }; };
    tapStep.reset();
    undoManager.beginNewTransaction();
    return undoManager.perform (new Action (valid (std::move (doIt)), valid (std::move (undoIt)), alreadyDone));
}

// ---------------------------------------------------------------------------
// Tempo global (TBX-506, ADR-012)
// ---------------------------------------------------------------------------
TimbrexProcessor::Tempo TimbrexProcessor::getTempo() const
{
    if (const double host = activeHostBpm(); host > 0.0)
        return { host, hostBpmLive.load() || juce::Time::getMillisecondCounter() - hostBpmAt.load() < hostLostMs ? Tempo::Source::host : Tempo::Source::hostLast };
    return { preset::shortestFloat (pTempo->load()), tempoGlobal.load() ? Tempo::Source::global : Tempo::Source::preset };
}

std::optional<double> TimbrexProcessor::getPresetBpm() const
{
    const std::scoped_lock lock (chainMutex);
    return presetBpm;
}

void TimbrexProcessor::applyTempo (double bpm)
{
    auto* p = apvts.getParameter (ParamIDs::tempo);
    p->setValueNotifyingHost (p->convertTo0to1 ((float) bpm));
    const std::scoped_lock lock (chainMutex);
    ownBpm = bpm;
}

bool TimbrexProcessor::setTempo (double bpm)
{
    const auto saved = getPresetBpm();
    const bool isSaved = saved && juce::exactlyEqual (bpm, *saved);
    if ((! isSaved && ! (bpm >= minTempo && bpm <= maxTempo)) || activeHostBpm() > 0.0)   // NaN também não passa
        return false;
    if (! isSaved)
        bpm = std::round (bpm * 10.0) / 10.0;
    const double before = getTempo().bpm;
    if (juce::exactlyEqual (bpm, before))
        return true;
    return performUndoable ([this, bpm] { applyTempo (bpm); return true; }, [this, before] { applyTempo (before); return true; });
}

void TimbrexProcessor::tapTempo (double nowMs)
{
    if (nowMs - lastTapMs > TapTempo::resetAfterMs)
        tapStep.reset();
    lastTapMs = nowMs;
    if (activeHostBpm() <= 0.0)
        beatRestarts.fetch_add (1);
    const float ms = tap.tap (nowMs, 1.0f, 1.0e6f);
    const double bpm = ms > 0.0f ? std::round (60000.0 / ms) : 0.0;
    if (bpm < minTempo || bpm > maxTempo || activeHostBpm() > 0.0)   // um ritmo fora da faixa é ignorado, e não levado ao limite
        return;
    const double before = getTempo().bpm;
    if (juce::exactlyEqual (bpm, before))
        return;
    if (tapStep != nullptr)
    {
        *tapStep = bpm;
        return applyTempo (bpm);
    }
    const auto step = std::make_shared<double> (bpm);
    performUndoable ([this, step] { applyTempo (*step); return true; }, [this, before] { applyTempo (before); return true; });
    tapStep = step;
}

void TimbrexProcessor::setTempoGlobal (bool global)
{
    if (tempoGlobal.exchange (global) != global)
        ui::Preferences::set (tempoPrefKey, global ? "global" : "preset");
}

void TimbrexProcessor::setFollowHost (bool follow)
{
    const double sounding = activeHostBpm();
    if (! follow && sounding > 0.0)
        applyTempo (sounding);
    followHost.store (follow);
}

/** Preset ou sessão de antes do tempo global (ADR-012 §7): o Dual Delay com Sync tocava no Tempo dele quando não havia DAW. No app, cada um continua
    assim, com o Sync desligado. No plugin a DAW manda, como antes; se ela nunca informar, vale o Tempo do primeiro, ou, em Global, onde o preset não
    pode mudar o BPM, também o Sync desligado. */
void TimbrexProcessor::keepOldTempo (preset::Preset& p, juce::StringArray& warnings) const
{
    // Antes do primeiro bloco de áudio não se sabe se a DAW informa: vale segui-la.
    const bool keepEach = wrapperType == wrapperType_Standalone || (tempoGlobal.load() && activeHostBpm() <= 0.0 && blocksProcessed.load() > 0);
    bool kept = false;
    const auto valueOf = [] (preset::Settings& s, const char* name, double missing) -> double&
    {
        for (auto& v : s.params)
            if (v.first == name)
                return v.second;
        return s.params.emplace_back (name, missing).second;
    };
    const auto look = [&] (preset::Settings& s)
    {
        auto& sync = valueOf (s, "sync", 1.0);
        if (sync <= 0.5)
            return;
        if (keepEach)
        {
            sync = 0.0;
            kept = true;
        }
        else if (const double own = valueOf (s, "tempo", 120.0); ! p.bpm && preset::isBpm (own))
            p.bpm = own;
    };
    for (size_t i = 0; i < p.chain.size(); ++i)
        if (p.chain[i].type == "dualdelay")
        {
            look (p.chain[i]);
            for (auto& scene : p.scenes)
                if (scene && i < scene->size())
                    look ((*scene)[i]);
        }
    if (kept)
        warnings.add ("Dual Delay keeps its own tempo. Turn Sync on to follow the Timbrex tempo.");
}

bool TimbrexProcessor::undo()
{
    tapStep.reset();
    bool ok = false;
    gestureTracker->split ([&] { ok = undoManager.undo(); });
    return ok;
}

bool TimbrexProcessor::redo()
{
    tapStep.reset();
    bool ok = false;
    gestureTracker->split ([&] { ok = undoManager.redo(); });
    return ok;
}

juce::String TimbrexProcessor::addBlock (const juce::String& typeId, int index, int segment)
{
    const auto* type = findBlockType (typeId);
    if (type == nullptr)
        return {};

    juce::String id;
    {
        const std::scoped_lock lock (chainMutex);
        id = model.freeId (typeId, type->maxInstances);
    }
    if (id.isEmpty())
        return {};

    // Os parâmetros da instância voltam ao padrão ao entrar; desfazer devolve os de antes (a instância pode ter sido de outro bloco).
    SceneValues before;
    for (auto* p : parametersOf (id))
        before[p->paramID] = p->getValue();

    // Nas cenas (ADR-010 §3): os mesmos valores em todas; ligado na atual (e nas que a seguem, se é a A), desligado nas outras.
    Scenes was, now;
    {
        const std::scoped_lock lock (chainMutex);
        was = now = scenes;
        now.edit (currentScene);
        for (int i = 0; i < Scenes::count; ++i)
            if (auto& own = now.own[(size_t) i])
            {
                for (auto* p : parametersOf (id))
                    (*own)[p->paramID] = p->getDefaultValue();
                (*own)[id + ".bypass"] = i == currentScene ? 0.0f : 1.0f;
            }
    }

    auto doIt = [this, id, index, segment, now]
    {
        {
            const std::scoped_lock lock (chainMutex);
            if (model.order.contains (id))
                return false;
        }
        // A instância reaproveitada entra sem o arquivo da vez anterior. Com o áudio rodando só limpa o que a cadeia
        // ativa já largou; o resto fica fora da cadeia (publishChain) e sai pelo timer, depois da troca.
        flushPendingClears (id, audioRunning.load());
        writeBlock (id, now.values (getScene()));   // o reset() do bloco acontece ao entrar na cadeia

        const std::scoped_lock lock (chainMutex);
        scenes = now;
        model.insert (id, index, segment);
        publishChain();
        return true;
    };
    auto undoIt = [this, id, was, before]
    {
        {
            const std::scoped_lock lock (chainMutex);
            if (! model.remove (id))
                return false;
            scenes = was;
            publishChain();
            clearBlockFileAfterSwap (id);
        }
        writeBlock (id, before);
        return true;
    };
    return performUndoable (doIt, undoIt) ? id : juce::String();
}

bool TimbrexProcessor::removeBlock (const juce::String& instanceId)
{
    int index = -1, segment = 0;
    std::optional<ChainModel::Split> split;
    BlockFile saved;
    Scenes was, now;
    {
        const std::scoped_lock lock (chainMutex);
        index = model.order.indexOf (instanceId);
        if (index < 0)
            return false;
        saved = getBlockFileState (instanceId);
        segment = model.segmentOf (index);
        split = model.split;
        was = now = scenes;
        now.removeBlock (instanceId);
        if (split && split->to - split->from == 1 && index == split->from)   // o último bloco dos dois caminhos: a divisão some
            now.removeBlock (mixId);
    }

    auto doIt = [this, instanceId, now]
    {
        const std::scoped_lock lock (chainMutex);
        if (! model.remove (instanceId))
            return false;
        if (model.split && model.split->from == model.split->to)
            model.split.reset();
        scenes = now;
        publishChain();
        clearBlockFileAfterSwap (instanceId);
        return true;
    };
    auto undoIt = [this, instanceId, index, segment, split, saved, was]
    {
        {
            const std::scoped_lock lock (chainMutex);
            if (model.order.contains (instanceId))   // o estado do host mudou a cadeia por baixo do histórico
                return false;
        }
        if (! saved.isEmpty())
            restoreBlockFile (instanceId, saved);   // antes de entrar na cadeia: o arquivo volta sem o amp passar seco
        else
            flushPendingClears (instanceId, audioRunning.load());   // a limpeza da remoção não pode ficar pendente com o bloco de volta
        writeBlock (instanceId, was.values (getScene()));            // a cena atual pode ser outra
        if (split)
            writeBlock (mixId, was.values (getScene()));             // a divisão pode ter sumido; restaura o Mix da cena de agora

        const std::scoped_lock lock (chainMutex);
        scenes = was;
        model.insert (instanceId, index, segment);
        model.split = split;   // a divisão pode ter sumido com ele
        publishChain();
        return true;
    };
    return performUndoable (doIt, undoIt);
}

juce::String TimbrexProcessor::replaceBlock (const juce::String& oldId, const juce::String& typeId)
{
    const auto* type = findBlockType (typeId);
    if (type == nullptr)
        return {};

    int index = -1;
    juce::String newId;
    BlockFile saved;
    {
        const std::scoped_lock lock (chainMutex);
        index = model.order.indexOf (oldId);
        if (index < 0)
            return {};
        if (preset::typeOf (oldId) == typeId)
            return oldId;
        newId = model.freeId (typeId, type->maxInstances);
        saved = getBlockFileState (oldId);
    }
    if (newId.isEmpty())
        return {};

    // Como no addBlock, os parâmetros da instância nova voltam ao padrão (desfazer devolve os de antes); depois entram os que passam, em cada cena.
    SceneValues before;
    for (auto* p : parametersOf (newId))
        before[p->paramID] = p->getValue();
    Scenes was, now;
    {
        const std::scoped_lock lock (chainMutex);
        was = now = scenes;
        now.removeBlock (oldId);
        const auto carried = carriedParameters (preset::typeOf (oldId), typeId);
        for (int i = 0; i < Scenes::count; ++i)
            if (auto& own = now.own[(size_t) i])
                for (auto* p : parametersOf (newId))
                {
                    const auto suffix = p->paramID.substring (newId.length() + 1);
                    const auto* from = carried.contains (suffix) ? apvts.getParameter (oldId + "." + suffix) : nullptr;
                    (*own)[p->paramID] = from != nullptr ? p->convertTo0to1 (from->convertFrom0to1 (valueIn (*was.own[(size_t) i], *from))) : p->getDefaultValue();
                }
    }

    auto doIt = [this, oldId, newId, index, now]
    {
        {
            const std::scoped_lock lock (chainMutex);
            if (model.order.indexOf (oldId) != index || model.order.contains (newId))   // o estado do host mudou a cadeia por baixo
                return false;
        }
        flushPendingClears (newId, audioRunning.load());
        writeBlock (newId, now.values (getScene()));

        const std::scoped_lock lock (chainMutex);
        scenes = now;
        const auto transition = replaceTransition (oldId, newId, enteringItem (newId, 0.0f));
        const int segment = model.segmentOf (index);
        model.remove (oldId);
        model.insert (newId, index, segment);
        publishChain (transition);   // uma publicação só: um sai enquanto o outro entra
        clearBlockFileAfterSwap (oldId);
        return true;
    };
    auto undoIt = [this, oldId, newId, index, saved, was, before]
    {
        {
            const std::scoped_lock lock (chainMutex);
            if (model.order.indexOf (newId) != index || model.order.contains (oldId))
                return false;
        }
        if (! saved.isEmpty())
            restoreBlockFile (oldId, saved);   // antes de entrar na cadeia: o arquivo volta sem o amp passar seco
        else
            flushPendingClears (oldId, audioRunning.load());
        writeBlock (oldId, was.values (getScene()));   // a cena atual pode ser outra
        {
            const std::scoped_lock lock (chainMutex);
            scenes = was;
            const auto* back = findBlock (oldId);   // já com o arquivo
            const auto transition = replaceTransition (newId, oldId, enteringItem (oldId, back != nullptr ? back->getFileLoad() : 0.0f));
            const int segment = model.segmentOf (index);
            model.remove (newId);
            model.insert (oldId, index, segment);
            publishChain (transition);
            clearBlockFileAfterSwap (newId);
        }
        writeBlock (newId, before);
        return true;
    };
    return performUndoable (doIt, undoIt) ? newId : juce::String();
}

bool TimbrexProcessor::moveBlock (const juce::String& instanceId, int newIndex)
{
    const auto before = getModel();
    if (before.order.indexOf (instanceId) == newIndex)
        return true;
    auto after = before;
    if (! after.move (instanceId, newIndex) || after == before)
        return false;
    const auto put = [this] (const ChainModel& next)
    {
        const std::scoped_lock lock (chainMutex);
        model = next;
        publishChain();
        return true;
    };
    return performUndoable ([put, after] { return put (after); }, [put, before] { return put (before); });
}

void TimbrexProcessor::setBlockEnabled (const juce::String& instanceId, bool enabled)
{
    if (auto* p = apvts.getParameter (instanceId + ".bypass"))   // como um gesto do usuário: uma ação desfazível
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (enabled ? 0.0f : 1.0f);
        p->endChangeGesture();
    }
}

// ---------------------------------------------------------------------------
// Caminhos paralelos (TBX-708, ADR-011)
// ---------------------------------------------------------------------------
ChainModel TimbrexProcessor::getModel() const
{
    const std::scoped_lock lock (chainMutex);
    return model;
}

ChainLayout TimbrexProcessor::getLayout() const
{
    const std::scoped_lock lock (chainMutex);
    return { model, scenes, blockFiles };
}

PathEdit TimbrexProcessor::withCpu (PathEdit e) const
{
    const std::scoped_lock lock (chainMutex);
    const auto running = budgetItems();
    std::vector<budget::Item> edited;
    const auto& next = e.after.model;
    for (int i = 0; i < next.order.size(); ++i)
    {
        const auto copied = e.copies.find (next.order[i]);
        const int at = model.order.indexOf (copied != e.copies.end() ? copied->second : next.order[i]);   // a cópia custa o que o original custa
        edited.push_back (at >= 0 ? running[(size_t) at] : newBudgetItem (preset::typeOf (next.order[i]), running));
        edited.back().segment = next.segmentOf (i);
    }
    e.cpu = checkEdit (peakOf (running, running), edited, running);
    return e;
}

bool TimbrexProcessor::perform (const PathEdit& e)
{
    if (! e.changes())
        return false;
    gestureTracker->split ([] {});   // um arraste em andamento entra antes
    if (! (getLayout() == e.before))   // o plano era para outra cadeia, ou outros ajustes
        return false;
    // Quem entra num sentido sai no outro. Entrar traz os ajustes da cena de agora, que pode já ser outra ao refazer; sair devolve o que a
    // instância tinha, porque ela pode ter sido de outro bloco (como no addBlock).
    const auto entering = [] (const ChainLayout& from, const ChainLayout& to)
    {
        juce::StringArray ids;
        for (const auto& id : to.model.order)
            if (! from.model.order.contains (id))
                ids.add (id);
        if (to.model.split && ! from.model.split)
            ids.add (mixId);   // a primeira divisão inicializa os sete controles; pôr/tirar só o cartão preserva automação ao vivo
        return ids;
    };
    const auto coming = entering (e.before, e.after), returning = entering (e.after, e.before);
    const bool changingMixTopology = e.before.model.split && e.after.model.split && e.before.model.split->joined != e.after.model.split->joined;
    SceneValues outside;
    for (const auto& id : coming)
        for (auto* p : parametersOf (id))
            outside[p->paramID] = p->getValue();
    const auto inScene = [this, changingMixTopology] (const ChainLayout& layout, const juce::StringArray& ids, SceneValues params)
    {
        const auto& values = layout.scenes.values (getScene());
        for (const auto& id : ids)
            for (auto* p : parametersOf (id))
                params[p->paramID] = valueIn (values, *p);
        if (changingMixTopology)
            for (const auto* suffix : { "pana", "panb" })
            {
                const auto id = juce::String (mixId) + "." + suffix;
                params[id] = valueIn (values, *apvts.getParameter (id));
            }
        return params;
    };
    const auto transition = e.seamless ? Transition::fork : e.points ? Transition::points : Transition::single;
    const auto back = e.points ? Transition::points : Transition::single;
    return performUndoable ([this, e, transition, coming, inScene] { return applyLayout (e.after, e.copies, transition, inScene (e.after, coming, {})); },
                            [this, e, back, returning, outside, inScene] { return applyLayout (e.before, {}, back, inScene (e.before, returning, outside)); });
}

bool TimbrexProcessor::applyLayout (const ChainLayout& next, const std::map<juce::String, juce::String>& copies, Transition transition, const SceneValues& params)
{
    ChainModel was;
    {
        const std::scoped_lock lock (chainMutex);
        was = model;
    }
    // Quem entra é sempre um bloco novo: o que havia com este id pode ainda estar tocando. O arquivo carrega antes de notificar o host.
    std::vector<FreshBlock> fresh;
    for (const auto& id : next.model.order)
    {
        if (was.order.contains (id))
            continue;
        FreshBlock f { findBlockType (preset::typeOf (id))->create (apvts, id), {} };
        if (const auto file = next.files.find (id); file != next.files.end())
        {
            f.file = file->second;
            if (currentSampleRate.load() > 0.0)
                f.block->prepare ({ currentSampleRate.load(), (juce::uint32) juce::jmax (1, blockSize.load()), 2 });
            if (f.file.file != juce::File() && f.block->loadFile (f.file.file).isNotEmpty())
            {
                if (copies.contains (id))
                    return false;
                f.file = { {}, presetManager.makeRef (f.file.file) };
            }
        }
        fresh.push_back (std::move (f));
    }

    runner.beginParams();   // até o endParams, o som segue com os valores de antes: a união muda junto com a cadeia
    for (const auto& [id, value] : params)   // fora da trava: avisa o host
        apvts.getParameter (id)->setValueNotifyingHost (value);

    juce::StringArray leaving;
    {
        const std::scoped_lock lock (chainMutex);
        const BlockContext context { activeHostBpm(), getTotalNumOutputChannels() == 1 };
        const juce::dsp::ProcessSpec spec { currentSampleRate.load(), (juce::uint32) juce::jmax (1, blockSize.load()), 2 };
        if (transition == Transition::points && was.split && next.model.split && audioRunning.load())
            for (auto& slot : pool)   // um delay ou reverb que muda de trecho: o de antes termina de soar onde estava, e um novo entra vazio
            {
                const int index = slot != nullptr ? was.order.indexOf (slot->id) : -1;
                const int now = index >= 0 ? next.model.order.indexOf (slot->id) : -1;
                if (now < 0 || slot->getFillSeconds() <= 0.0 || was.segmentOf (index) == next.model.segmentOf (now) || tails.size() >= (size_t) kTailSlots)
                    continue;
                auto block = findBlockType (preset::typeOf (slot->id))->create (apvts, slot->id);
                block->prepare (spec);
                block->takeOver (*slot);
                block->createHistory (spec.sampleRate);   // a entrada dele é outra
                std::swap (slot, block);
                block->freeze();
                tails.push_back ({ std::move (block), index + 1, ++tailSerial, 0, false, was.segmentOf (index) });
            }

        for (const auto& id : was.order)
            if (! next.model.order.contains (id))
                leaving.add (id);
        model = next.model;
        scenes = next.scenes;
        swapIn (std::move (fresh));
        for (const auto& [copy, original] : copies)
            if (auto *b = findBlock (copy), *from = findBlock (original); b != nullptr && from != nullptr && spec.sampleRate > 0.0)
            {
                b->takeOver (*from);   // o custo medido, e o que o original ouviu
                if (transition == Transition::fork && b->getFillSeconds() > 0.0 && audioRunning.load())   // já nasce com os ecos: a soma dos dois não muda
                    b->hearHistory (spec.sampleRate, (int) spec.maximumBlockSize, context);
                b->createHistory (spec.sampleRate);   // daqui em diante a entrada dele é outra
            }
        pendingCopies = copies;
        publishChain (transition);
    }
    runner.endParams();
    for (const auto& id : leaving)
        clearBlockFileAfterSwap (id);
    return true;
}

// ---------------------------------------------------------------------------
// Cenas (ADR-010 §7)
// ---------------------------------------------------------------------------
std::vector<juce::RangedAudioParameter*> TimbrexProcessor::parametersOf (const juce::String& instanceId) const
{
    std::vector<juce::RangedAudioParameter*> out;
    for (auto* p : getParameters())   // ordem de declaração do tipo
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && ranged->paramID.startsWith (instanceId + "."))
            out.push_back (ranged);
    return out;
}

void TimbrexProcessor::writeBlock (const juce::String& instanceId, const SceneValues& values)
{
    for (auto* p : parametersOf (instanceId))
        p->setValueNotifyingHost (valueIn (values, *p));
}

int TimbrexProcessor::getScene() const
{
    const std::scoped_lock lock (chainMutex);
    return currentScene;
}

bool TimbrexProcessor::sceneFollowsA (int scene) const
{
    const std::scoped_lock lock (chainMutex);
    return scenes.followsA (scene);
}

bool TimbrexProcessor::scenesDiffer (int a, int b) const
{
    const std::scoped_lock lock (chainMutex);
    return scenes.values (a) != scenes.values (b);
}

void TimbrexProcessor::selectScene (int scene)
{
    if (scene == getScene())
        return;
    gestureTracker->split ([this, scene] { applyScenes (copyScenes(), scene); });
}

Scenes TimbrexProcessor::copyScenes() const
{
    const std::scoped_lock lock (chainMutex);
    return scenes;
}

bool TimbrexProcessor::applyScenes (const Scenes& next, int nextScene, const juce::String& knob)
{
    SceneValues writes;
    {
        const std::scoped_lock lock (chainMutex);
        const auto& will = next.values (nextScene);
        for (const auto& id : model.order)
            if (will.count (id + ".bypass") == 0)   // o estado do host mudou a cadeia por baixo do histórico
                return false;
        const auto& was = scenes.values (currentScene);
        for (const auto& [id, value] : will)   // na mesma cena, só o que muda: o resto pode estar com a automação
            if (const auto it = was.find (id); nextScene != currentScene || it == was.end() || it->second != value)
                writes[id] = value;
        scenes = next;
        currentScene = nextScene;
    }
    if (writes.size() == 1 && writes.begin()->first == knob)   // como mexer no controle
        apvts.getParameter (knob)->setValueNotifyingHost (writes.begin()->second);
    else
        switchTo (writes);
    return true;
}

void TimbrexProcessor::editScenes (const std::function<void (Scenes&)>& change)
{
    const auto before = copyScenes();
    auto after = before;
    change (after);
    if (after == before)
        return;
    performUndoable ([this, after] { return applyScenes (after, getScene()); }, [this, before] { return applyScenes (before, getScene()); });
}

void TimbrexProcessor::copyScene (int from, const std::vector<int>& to)
{
    editScenes ([from, &to] (Scenes& s)
    {
        const SceneValues source = s.values (from);
        for (const int scene : to)
            if (scene != from)
                s.own[(size_t) scene] = source;
    });
}

void TimbrexProcessor::resetScene (int scene)
{
    if (scene > 0)   // a A é a referência
        editScenes ([scene] (Scenes& s) { s.own[(size_t) scene].reset(); });
}

SceneValues TimbrexProcessor::getSceneValues() const
{
    const std::scoped_lock lock (chainMutex);
    SceneValues values;
    for (auto* p : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr)
            if (const auto id = ranged->paramID.upToFirstOccurrenceOf (".", false, false); model.order.contains (id) || (model.split && id == mixId))
                values[ranged->paramID] = ranged->getValue();
    return values;
}

void TimbrexProcessor::switchTo (const SceneValues& values)
{
    jassert (juce::MessageManager::existsAndIsCurrentThread());
    std::vector<std::pair<juce::RangedAudioParameter*, float>> writes;
    juce::StringArray changed;
    for (const auto& [id, value] : values)
        if (auto* p = apvts.getParameter (id); p != nullptr && p->getValue() != value)
        {
            writes.emplace_back (p, value);
            changed.addIfNotAlreadyThere (id.upToFirstOccurrenceOf (".", false, false));
        }
    if (writes.empty())
        return;

    // Um delay com Sync muda junto com o BPM do Timbrex: o de antes termina como cauda, no tempo dele (ADR-012 §5).
    if (changed.contains (ParamIDs::tempo) && activeHostBpm() <= 0.0)
        for (const auto& id : getChain())
            if (const auto* sync = apvts.getParameter (id + ".sync"))
                if (const auto it = values.find (id + ".sync"); (it != values.end() ? it->second : sync->getValue()) > 0.5f)
                    changed.addIfNotAlreadyThere (id);

    if (values.count (ParamIDs::outputGain) > 0)   // um preset: o volume dele também espera a cena
        newVolumeAt.store (runner.getLastPublishedGeneration() + 1);
    runner.beginParams();   // até o endParams, o som segue com os valores de antes
    for (const auto& [p, value] : writes)   // fora da trava: avisa o host
        p->setValueNotifyingHost (value);
    {
        const std::scoped_lock lock (chainMutex);
        std::vector<Block*> hearing;
        const juce::dsp::ProcessSpec spec { currentSampleRate.load(), (juce::uint32) juce::jmax (1, blockSize.load()), 2 };
        for (auto& slot : pool)
        {
            // Desligado ou em Mix 0 também dá lugar a um novo: ligar no lugar estala.
            // shortcut: sem vaga entre as kTailSlots (trocas muito seguidas), muda no lugar; aumentar as vagas se alguém ouvir.
            if (slot == nullptr || ! changed.contains (slot->id) || slot->getFillSeconds() <= 0.0 || ! model.order.contains (slot->id)
                || ! audioRunning.load() || tails.size() >= (size_t) kTailSlots)
                continue;
            auto block = findBlockType (preset::typeOf (slot->id))->create (apvts, slot->id);   // já com os valores novos
            block->prepare (spec);
            block->takeOver (*slot);
            // Um bloco que ainda não tocou não diz o que está soando: na dúvida, ouve.
            if (block->getDryGain() < (slot->wasHeard() ? slot->getDryGain() : 1.0f))   // o som direto abaixa: sem os ecos prontos, o volume cairia até eles chegarem
                hearing.push_back (block.get());
            std::swap (slot, block);
            block->freeze();
            const int position = model.order.indexOf (block->id) + 1;
            tails.insert (tails.begin(), { std::move (block), position, ++tailSerial, 0, false, model.segmentOf (position - 1) });
        }

        const BlockContext context { activeHostBpm(), getTotalNumOutputChannels() == 1 };
        std::vector<std::thread> helpers;   // cada um na sua thread, para a cena não esperar a soma deles
        for (size_t i = 1; i < hearing.size(); ++i)
            helpers.emplace_back ([&spec, &context, b = hearing[i]] { b->hearHistory (spec.sampleRate, (int) spec.maximumBlockSize, context); });
        if (! hearing.empty())
            hearing.front()->hearHistory (spec.sampleRate, (int) spec.maximumBlockSize, context);
        for (auto& t : helpers)
            t.join();
        for (auto* b : hearing)   // o que tocou enquanto os outros terminavam
            b->hearHistory (spec.sampleRate, (int) spec.maximumBlockSize, context);
        publishChain (Transition::scene);   // sem folga de CPU, o limitTails encurta as caudas mais velhas
    }
    runner.endParams();
}

juce::String TimbrexProcessor::limiterPrefValue() const
{
    return juce::String (pLimiter->load() > 0.5f ? "1" : "0") + (pLimiterMode->load() > 0.5f ? "1" : "0");
}

void TimbrexProcessor::reportLatency (int waitMs)
{
    if (const std::unique_lock lock (latencyMutex, std::chrono::milliseconds (waitMs)); lock.owns_lock())
        setLatencySamples (totalLatency());   // igual à de agora: não avisa ninguém
}

int TimbrexProcessor::totalLatency() const
{
    return chainLatency() + OutputLimiter::latencyFor (currentSampleRate.load(), pLimiter->load() > 0.5f,
                                                       pLimiterMode->load() > 0.5f ? OutputLimiter::Mode::instant : OutputLimiter::Mode::lookahead);
}

int TimbrexProcessor::chainLatency() const
{
    // Soma dos blocos da cadeia, ligados ou não: desligado, o bloco atrasa o seco igual (ADR-004 §4). Dos dois caminhos, conta o maior: o
    // outro é atrasado até ele (ADR-011 §3).
    const std::scoped_lock lock (chainMutex);
    int latency[4] {};
    for (int i = 0; i < model.order.size(); ++i)
        if (auto* b = findBlock (model.order[i]))
            latency[model.segmentOf (i)] += b->getLatencySamples();
    return latency[ChainModel::before] + juce::jmax (latency[ChainModel::pathA], latency[ChainModel::pathB]) + latency[ChainModel::after];
}

// ---------------------------------------------------------------------------
// Orçamento de processamento (ADR-008)
// ---------------------------------------------------------------------------
budget::Item TimbrexProcessor::budgetItem (const Block& b, bool isOn)
{
    budget::Item item;
    item.type = preset::typeOf (b.id);
    item.on = isOn;
    item.mean = b.getMeanLoad();
    item.excess = b.getExcessLoad();
    item.fileLoad = b.getFileLoad();
    return item;
}

budget::Item TimbrexProcessor::budgetItem (const juce::String& id) const
{
    const bool on = apvts.getRawParameterValue (id + ".bypass")->load() < 0.5f;
    if (const auto* b = findBlock (id))
        return budgetItem (*b, on);
    budget::Item item;
    item.type = preset::typeOf (id);
    item.on = on;
    return item;
}

std::vector<budget::Item> TimbrexProcessor::budgetItems() const
{
    const std::scoped_lock lock (chainMutex);
    std::vector<budget::Item> items;
    const bool panned = model.split && (! model.split->joined || PathMix::isPanned (apvts));
    for (int i = 0; i < model.order.size(); ++i)
    {
        items.push_back (budgetItem (model.order[i]));
        items.back().segment = model.segmentOf (i);
        items.back().panned = panned;
    }
    budget::setMeasuredStereo (items, currentSampleRate.load());
    return items;
}

float TimbrexProcessor::peakOf (const std::vector<budget::Item>& chain, const std::vector<budget::Item>& running) const
{
    const double sr = currentSampleRate.load();
    return budget::peak (chain, sr, blockSize.load(), budget::scale (running, sr, budgetPrior.load()));
}

budget::Item TimbrexProcessor::newBudgetItem (const juce::String& typeId, const std::vector<budget::Item>& running) const
{
    budget::Item item;
    item.type = typeId;
    for (const auto& other : running)   // outra instância do mesmo tipo já medida vale mais que a tabela; a de arquivo entra sem arquivo
        if (other.type == typeId && other.fileLoad <= 0.0f && other.mean > item.mean)
            item = other;
    return item;
}

float TimbrexProcessor::getEstimatedPeak() const
{
    const auto items = budgetItems();
    return peakOf (items, items);
}

budget::Check TimbrexProcessor::checkEdit (float before, const std::vector<budget::Item>& edited, const std::vector<budget::Item>& running) const
{
    auto c = budget::check (before, peakOf (edited, running));
    if (c.level >= budget::Level::warn)
        budget::suggestBuffer (c, edited, currentSampleRate.load(), blockSize.load(), budget::scale (running, currentSampleRate.load(), budgetPrior.load()));
    return c;
}

budget::Check TimbrexProcessor::getEstimate() const
{
    const auto items = budgetItems();
    return checkEdit (0.0f, items, items);
}

bool TimbrexProcessor::isCalibrating() const
{
    const auto items = budgetItems();
    return std::any_of (items.begin(), items.end(), [] (const auto& item) { return item.on && item.mean < 0.0f; });
}

budget::Check TimbrexProcessor::checkAdd (const juce::String& typeId) const
{
    const auto running = budgetItems();
    auto edited = running;
    edited.push_back (newBudgetItem (typeId, running));   // no fim da cadeia
    {
        const std::scoped_lock lock (chainMutex);
        edited.back().segment = model.split ? (int) ChainModel::after : 0;
    }
    return checkEdit (peakOf (running, running), edited, running);
}

budget::Check TimbrexProcessor::checkReplace (const juce::String& instanceId, const juce::String& typeId) const
{
    const std::scoped_lock lock (chainMutex);
    const auto running = budgetItems();
    auto edited = running;
    if (const int index = model.order.indexOf (instanceId); index >= 0)
    {
        edited[(size_t) index] = newBudgetItem (typeId, running);
        edited[(size_t) index].segment = model.segmentOf (index);
    }
    return checkEdit (peakOf (running, running), edited, running);
}

Transition TimbrexProcessor::replaceTransition (const juce::String& oldId, const juce::String& newId, budget::Item entering)
{
    const auto running = budgetItems();
    const int index = model.order.indexOf (oldId);
    if (index < 0)   // o estado do host mudou a cadeia por baixo
        return Transition::whole;

    // O que sai: o bloco de agora, ou outro que o áudio ainda pode estar tocando no lugar dele (trocas seguidas).
    std::vector<budget::Item> leaving { running[(size_t) index] };
    runner.collectGarbage();
    for (const auto& chain : runner.getHeldChains())
        for (int i = 0; i < chain->size; ++i)
            if (const auto* b = chain->blocks[(size_t) i]; (b != findBlock (b->id) || (! model.order.contains (b->id) && b->id != newId))
                && std::none_of (tails.begin(), tails.end(), [&] (const Tail& t) { return t.block.get() == b; }))   // as caudas entram abaixo
                leaving.push_back (budgetItem (*b, b->isOn()));

    // As caudas não impedem a troca: se só com elas passa de 85 %, limitTails encurta as mais antigas. Mas, enquanto somem, ainda rodam
    // junto com os dois blocos, e a soma tem de caber no prazo.
    for (const auto& item : leaving)
    {
        auto together = running;
        together[(size_t) index] = item;
        together[(size_t) index].segment = entering.segment = running[(size_t) index].segment;
        together.insert (together.begin() + index + 1, entering);
        auto withTails = together;
        for (const auto& t : tails)
            withTails.push_back (budgetItem (*t.block, true));
        if (budget::levelFor (peakOf (together, running)) >= budget::Level::confirm || peakOf (withTails, running) >= 1.0f)
            return Transition::whole;   // sem folga nem para uma cauda
    }
    return Transition::overlap;
}

budget::Item TimbrexProcessor::enteringItem (const juce::String& id, float fileLoad) const
{
    auto item = newBudgetItem (preset::typeOf (id), budgetItems());
    item.fileLoad = fileLoad;
    return item;
}

// ---------------------------------------------------------------------------
// Arquivos
// ---------------------------------------------------------------------------
BlockFile TimbrexProcessor::getBlockFileState (const juce::String& instanceId) const
{
    const std::scoped_lock lock (chainMutex);
    const auto it = blockFiles.find (instanceId);
    return it == blockFiles.end() ? BlockFile() : it->second;
}

juce::String TimbrexProcessor::applyBlockFile (const juce::String& instanceId, const BlockFile& s, const Block::AcceptLoad& accept)
{
    auto* b = findBlock (instanceId);
    if (b == nullptr || ! b->acceptsFile())
        return "This block does not use files.";

    if (audioRunning.load() && getChain().contains (instanceId))   // tocando: entra um bloco novo, já carregado, e os dois se cruzam (TBX-732)
    {
        FreshBlock f { findBlockType (preset::typeOf (instanceId))->create (apvts, instanceId), s };
        f.block->prepare ({ currentSampleRate.load(), (juce::uint32) blockSize.load(), 2 });   // `accept` recebe a carga na taxa e no buffer de agora
        if (s.file != juce::File())
            if (const auto error = f.block->loadFile (s.file, accept); error.isNotEmpty())
                return error;

        const std::scoped_lock lock (chainMutex);
        if (! model.order.contains (instanceId))
            return {};   // o host tirou o bloco enquanto o arquivo carregava
        const auto transition = replaceTransition (instanceId, instanceId, enteringItem (instanceId, f.block->getFileLoad()));
        std::vector<FreshBlock> fresh;
        fresh.push_back (std::move (f));
        swapIn (std::move (fresh));
        publishChain (transition);
        return {};
    }

    const auto stillLoaded = dropPendingClears (instanceId);   // senão o timer apagaria o arquivo recém-carregado
    if (s.file != juce::File() && stillLoaded == s.file && ! accept)
        ;   // desfeito antes da limpeza: o bloco pode ainda estar tocando, e recarregar o mesmo arquivo estalaria
    else if (s.file != juce::File())
    {
        if (const auto error = b->loadFile (s.file, accept); error.isNotEmpty())
        {
            if (stillLoaded)   // o estado já não tem o arquivo velho: a limpeza volta a ficar pendente
            {
                const std::scoped_lock lock (chainMutex);
                pendingClears.push_back ({ instanceId, runner.getLastPublishedGeneration(), *stillLoaded });
            }
            return error;
        }
    }
    else
    {
        b->clearFile();
    }
    b->restartLoad();   // o custo medido era o do arquivo anterior

    const std::scoped_lock lock (chainMutex);
    if (s.isEmpty())
        blockFiles.erase (instanceId);
    else
        blockFiles[instanceId] = s;
    limitTails();   // o arquivo novo pode pesar mais
    return {};
}

void TimbrexProcessor::restoreBlockFile (const juce::String& instanceId, const BlockFile& s)
{
    if (applyBlockFile (instanceId, s).isNotEmpty())   // o arquivo sumiu ou não carrega mais: fica marcado como ausente
        applyBlockFile (instanceId, { {}, presetManager.makeRef (s.file) });
}

juce::String TimbrexProcessor::loadBlockFile (const juce::String& instanceId, const juce::File& file, budget::Check* gate)
{
    const auto before = getBlockFileState (instanceId);
    const BlockFile after { file, {} };
    Block::AcceptLoad accept;
    if (gate != nullptr)
        accept = [this, instanceId, gate] (float fileLoad)
        {
            const std::scoped_lock lock (chainMutex);
            const auto running = budgetItems();
            const int index = model.order.indexOf (instanceId);
            if (index < 0)
                return true;
            // Antes e depois saem da mesma estimativa, e só o custo do arquivo muda: o medido do bloco não entra, porque um engasgo do sistema
            // o faria parecer mais pesado que qualquer arquivo novo (TBX-740).
            auto current = running;
            current[(size_t) index].mean = -1.0f;
            auto edited = current;
            edited[(size_t) index].fileLoad = fileLoad;
            *gate = checkEdit (peakOf (current, running), edited, running);
            return gate->level < budget::Level::confirm;
        };
    if (const auto error = applyBlockFile (instanceId, after, accept); error.isNotEmpty())
        return error;

    performUndoable ([this, instanceId, after] { restoreBlockFile (instanceId, after); return true; },
                     [this, instanceId, before] { restoreBlockFile (instanceId, before); return true; }, true);
    return {};
}

juce::String TimbrexProcessor::locateMissingFile (const juce::String& instanceId, const juce::File& file)
{
    if (getBlockFileState (instanceId).missing.isEmpty())
        return "This block's file is not missing.";
    return loadBlockFile (instanceId, file);
}

void TimbrexProcessor::clearBlockFile (const juce::String& instanceId)
{
    auto* b = findBlock (instanceId);
    if (b == nullptr || ! b->acceptsFile())
        return;

    const auto before = getBlockFileState (instanceId);
    applyBlockFile (instanceId, {});
    if (! before.isEmpty())
        performUndoable ([this, instanceId] { applyBlockFile (instanceId, {}); return true; },
                         [this, instanceId, before] { restoreBlockFile (instanceId, before); return true; }, true);
}

void TimbrexProcessor::clearBlockFileAfterSwap (const juce::String& instanceId)
{
    // Tirar o arquivo antes do fade-out da troca de cadeia faria o bloco virar passagem direta de uma vez (estalo).
    // O estado perde o arquivo já; o bloco só o perde quando a cadeia sem ele foi adotada (flushPendingClears).
    const std::scoped_lock lock (chainMutex);
    if (auto* b = findBlock (instanceId); b != nullptr && b->acceptsFile())
    {
        pendingClears.push_back ({ instanceId, runner.getLastPublishedGeneration(), getBlockFileState (instanceId).file });
        blockFiles.erase (instanceId);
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

    const std::scoped_lock lock (chainMutex);   // o bloco que a cadeia deixou de fora (readicionado) volta agora, sem arquivo
    if (std::any_of (ready.begin(), ready.end(), [&] (const juce::String& id) { return excludedFromChain.contains (id); }))
        publishChain();
}

std::optional<juce::File> TimbrexProcessor::dropPendingClears (const juce::String& instanceId)
{
    const std::scoped_lock lock (chainMutex);
    std::optional<juce::File> file;
    std::erase_if (pendingClears, [&] (const PendingClear& c)
    {
        if (c.id != instanceId)
            return false;
        if (! file || c.file != juce::File())   // uma segunda limpeza pendente do mesmo bloco já não sabe do arquivo
            file = c.file;
        return true;
    });
    if (excludedFromChain.contains (instanceId))
        publishChain();
    return file;
}

juce::File TimbrexProcessor::getBlockFile (const juce::String& instanceId) const
{
    return getBlockFileState (instanceId).file;
}

juce::File TimbrexProcessor::getMissingFile (const juce::String& instanceId) const
{
    const auto state = getBlockFileState (instanceId);
    return state.missing.isEmpty() ? juce::File() : presetManager.referencedFile (state.missing);
}

void TimbrexProcessor::timerCallback()
{
    const auto processed = blocksProcessed.load (std::memory_order_relaxed);
    // Um tick sem callback não é o fim quando o buffer é tão longo quanto o intervalo do timer.
    idleTicks = processed != lastBlocksProcessed ? 0 : idleTicks + 1;
    audioRunning.store (idleTicks * 0.1 * currentSampleRate.load() < 2.0 * blockSize.load());
    lastBlocksProcessed = processed;

    flushPendingClears ({}, true);
    {
        const std::scoped_lock lock (chainMutex);
        for (auto& b : pool)
            if (b != nullptr)
                b->releaseRetired();
        releaseTails();
        updateTailSeconds();   // girar o Time, a figura ou o BPM também muda a cauda
    }

    if (resetCpu.exchange (false))
    {
        cpuHistory.fill (0.0f);
        cpuPeakHistory.fill (0.0f);
        cpuPeak.store (0.0f);
        cpuHistoryPos = 0;
    }

    // Média móvel de 1 s (10 leituras a 10 Hz) sobre o medidor do JUCE, que só suaviza por bloco.
    cpuPeakHistory[cpuHistoryPos % cpuPeakHistory.size()] = cpuPeak.exchange (0.0f);
    cpuPeakHeld.store (*std::max_element (cpuPeakHistory.begin(), cpuPeakHistory.end()));
    cpuHistory[cpuHistoryPos++ % cpuHistory.size()] = (float) loadMeasurer.getLoadAsProportion();
    float sum = 0.0f;
    for (auto v : cpuHistory) sum += v;
    cpuLoad.store (sum / (float) cpuHistory.size());

    // A troca de captura acontece na thread de áudio, que não pode chamar setLatencySamples();
    // os blocos publicam a latência em atomics e este timer (thread da interface) repassa ao host.
    reportLatency (0);

    // Pelo menu ou pela automação do host: o limitador mudou, grava (aqui, na thread da interface; nunca no áudio).
    if (const auto now = limiterPrefValue(); now != savedLimiter)
    {
        savedLimiter = now;
        ui::Preferences::set (limiterPrefKey, now);
    }
}

// ---------------------------------------------------------------------------
// Presets e estado do host (TBX-206, ADR-005): o mesmo JSON nos dois
// ---------------------------------------------------------------------------
juce::String TimbrexProcessor::getPresetName() const
{
    const std::scoped_lock lock (chainMutex);
    return presetName;
}

void TimbrexProcessor::setPresetName (const juce::String& name)
{
    const std::scoped_lock lock (chainMutex);
    presetName = name;
}

preset::Preset TimbrexProcessor::capturePreset (std::optional<int> inScene) const
{
    // A fonte é o que o usuário montou (ChainModel e Scenes), não o que está tocando.
    preset::Preset p;
    const auto library = presetManager.getLibraryFolder();   // lê a preferência antes da trava
    const std::scoped_lock lock (chainMutex);
    p.name = presetName;
    p.inputGain = preset::shortestFloat (pInputGain->load());
    p.outputGain = preset::shortestFloat (pOutputGain->load());
    p.bpm = tempoGlobal.load() ? presetBpm : std::optional<double> (ownBpm);
    p.scene = inScene.value_or (currentScene);
    for (int i = 0; i < Scenes::count; ++i)
        if (! scenes.followsA (i))
            p.scenes[(size_t) i].emplace();

    if (model.split)
    {
        p.paths = true;
        p.joined = model.split->joined;
        const auto mixIn = [this] (int scene)
        {
            std::vector<std::pair<juce::String, double>> values;
            for (const auto* param : parametersOf (mixId))
                values.emplace_back (param->paramID.fromFirstOccurrenceOf (".", false, false), preset::shortestFloat (param->convertFrom0to1 (valueIn (scenes.values (scene), *param))));
            return values;
        };
        p.mix = mixIn (p.scene);
        for (int i = 0; i < Scenes::count; ++i)
            if (p.scenes[(size_t) i])
                p.mixScenes[(size_t) i] = mixIn (i);
    }

    for (const auto& id : model.order)
    {
        const auto parameters = parametersOf (id);
        const auto settingsIn = [&] (int scene)
        {
            preset::Settings settings;
            const auto& values = scenes.values (scene);
            for (const auto* param : parameters)   // na ordem de declaração do tipo: o arquivo sai sempre igual
            {
                const double value = preset::shortestFloat (param->convertFrom0to1 (valueIn (values, *param)));
                if (const auto name = param->paramID.substring (id.length() + 1); name == "bypass")
                    settings.bypass = value > 0.5;
                else
                    settings.params.emplace_back (name, value);
            }
            return settings;
        };

        preset::Block b;
        static_cast<preset::Settings&> (b) = settingsIn (p.scene);
        b.id = id;
        b.type = preset::typeOf (id);
        b.segment = model.segmentOf (model.order.indexOf (id));
        if (const auto it = blockFiles.find (id); it != blockFiles.end())
            b.file = it->second.file != juce::File() ? presetManager.makeRef (it->second.file, library) : it->second.missing;   // ausente: a referência original
        p.chain.push_back (std::move (b));
        for (int i = 0; i < Scenes::count; ++i)
            if (auto& settings = p.scenes[(size_t) i])
                settings->push_back (settingsIn (i));
    }
    return p;
}

bool TimbrexProcessor::isPresetFromNewerVersion() const
{
    const std::scoped_lock lock (chainMutex);
    return newerVersion;
}

juce::String TimbrexProcessor::getSkippedBlocks() const
{
    const std::scoped_lock lock (chainMutex);
    return skippedBlocks;
}

juce::String TimbrexProcessor::getPresetJson() const
{
    return preset::toJson (capturePreset());
}

juce::String TimbrexProcessor::getPresetJsonInSceneA() const
{
    return preset::toJson (capturePreset (0));
}

preset::LoadResult TimbrexProcessor::loadPresetJson (const juce::String& json, const juce::File& presetFolder, bool keepTails)
{
    preset::Preset parsed;
    preset::LoadResult result;
    juce::StringArray warnings;
    if (json.getNumBytesAsUTF8() > (size_t) preset::maxTextBytes)
    {
        result.error = "File too large to be a Timbrex preset.";
        return result;
    }
    if (const auto r = preset::fromJson (json, parsed, warnings); r.failed())
    {
        result.error = r.getErrorMessage();
        return result;
    }

    if (parsed.version < 6)
        keepOldTempo (parsed, warnings);
    result = applyPreset (parsed, presetFolder, keepTails);
    warnings.addArray (result.warnings);
    result.warnings = warnings;
    return result;
}

preset::LoadResult TimbrexProcessor::loadPreset (const juce::File& file)
{
    if (! file.existsAsFile())
    {
        preset::LoadResult result;
        result.error = "File not found: " + file.getFullPathName();
        return result;
    }

    if (file.getSize() > preset::maxTextBytes)
    {
        preset::LoadResult result;
        result.error = "File too large to be a Timbrex preset.";
        return result;
    }
    auto result = loadPresetJson (file.loadFileAsString(), file.getParentDirectory());
    if (result.ok && getPresetName().isEmpty())
        setPresetName (file.getFileNameWithoutExtension());
    return result;
}

juce::String TimbrexProcessor::savePreset (const juce::File& file)
{
    setPresetName (file.getFileNameWithoutExtension());
    if (! file.getParentDirectory().createDirectory() || ! file.replaceWithText (getPresetJson(), false, false, "\n"))
        return "Couldn't write " + file.getFullPathName();
    const std::scoped_lock lock (chainMutex);
    newerVersion = false;   // o arquivo gravado é da versão atual
    if (! tempoGlobal.load())
        presetBpm = ownBpm;   // foi o que se gravou
    skippedBlocks = {};
    return {};
}

void TimbrexProcessor::newPreset (std::function<void (bool)> onSwitch)
{
    gestureTracker->split ([] {});   // um arraste em andamento entra antes
    auto before = capturePreset();
    if (isPresetFromNewerVersion())
        before.version = preset::currentVersion + 1;   // desfazer devolve também essa marca
    preset::Preset empty;
    empty.inputGain = before.inputGain;
    empty.outputGain = before.outputGain;

    const auto go = [this, onSwitch, skipped = getSkippedBlocks()] (const preset::Preset& p, bool isNew)
    {
        applyPreset (p, {}, true, false);
        if (! isNew)
        {
            const std::scoped_lock lock (chainMutex);
            skippedBlocks = skipped;   // o arquivo ainda tem o que não abriu
        }
        if (onSwitch) onSwitch (isNew);
        return true;
    };
    performUndoable ([go, empty] { return go (empty, true); }, [go, before] { return go (before, false); });
}

preset::LoadResult TimbrexProcessor::applyPreset (const preset::Preset& src, const juce::File& presetFolder, bool keepTails, bool clearHistory)
{
    preset::LoadResult result;
    result.ok = true;
    result.newerVersion = src.version > preset::currentVersion;

    // 1. Blocos válidos e seus ids (ADR-005 §Leitura 4 e 5).
    struct Slot { const preset::Block* src; const BlockTypeInfo* type; juce::String id; };
    std::vector<Slot> slots;
    for (const auto& b : src.chain)
    {
        if (const auto* type = findBlockType (b.type))
            slots.push_back ({ &b, type, {} });
        else
            result.warnings.add (b.type == "harmonizer" ? juce::String ("The Harmonizer was removed from Timbrex, so it was skipped.") : "Unknown block type skipped: " + b.type);
    }

    juce::StringArray used;
    for (auto& slot : slots)
        if (validInstanceId (*slot.type, slot.src->id) && ! used.contains (slot.src->id))
        {
            slot.id = slot.src->id;
            used.add (slot.id);
        }
    for (auto& slot : slots)
    {
        if (slot.id.isNotEmpty())
            continue;
        for (int n = 1; n <= slot.type->maxInstances && slot.id.isEmpty(); ++n)
            if (const auto candidate = juce::String (slot.type->id) + juce::String (n); ! used.contains (candidate))
                slot.id = candidate;
        if (slot.id.isEmpty())
            result.warnings.add ("Block " + slot.src->type + " skipped: no free instance.");
        else
            used.add (slot.id);
    }
    std::erase_if (slots, [] (const Slot& slot) { return slot.id.isEmpty(); });
    const auto skipped = result.warnings.joinIntoString (" ");   // até aqui, só blocos que ficaram de fora

    // 2. Valor final de todos os parâmetros: o do preset (limitado à faixa) ou o padrão, para a automação não herdar o preset anterior.
    // O BPM só vem do preset que tem um, e no modo Preset (ADR-012 §1); senão fica o de agora.
    // O afinador (tunerMute) e o limitador de saída não fazem parte do preset (são do app, não do som).
    SceneValues target;
    for (auto* p : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
            ranged != nullptr && ranged->paramID != ParamIDs::tempo && ranged->paramID != ParamIDs::tunerMute && ranged->paramID != ParamIDs::limiter && ranged->paramID != ParamIDs::limiterMode)
            target[ranged->paramID] = ranged->getDefaultValue();

    const auto setReal = [this] (SceneValues& values, const juce::String& paramId, double value)
    {
        if (auto* ranged = apvts.getParameter (paramId); ranged != nullptr && values.count (paramId) > 0)
            values[paramId] = ranged->convertTo0to1 (ranged->convertFrom0to1 (ranged->convertTo0to1 ((float) value)));   // limita e arredonda à faixa, como o parâmetro fará
    };
    if (src.inputGain)  setReal (target, ParamIDs::inputGain, *src.inputGain);
    if (src.outputGain) setReal (target, ParamIDs::outputGain, *src.outputGain);
    const bool ownTempo = src.bpm && ! tempoGlobal.load();
    if (ownTempo)
        target[ParamIDs::tempo] = apvts.getParameter (ParamIDs::tempo)->convertTo0to1 ((float) *src.bpm);

    Scenes loaded;
    loaded.own[0].reset();
    const auto readScene = [&] (const auto& mixValues, const auto& settingsOf)   // settingsOf (posição em src.chain)
    {
        SceneValues values;
        if (src.paths)
        {
            for (auto* p : parametersOf (mixId))
                values[p->paramID] = p->getDefaultValue();
            for (const auto& [name, value] : mixValues)
                setReal (values, juce::String (mixId) + "." + name, value);
        }
        for (const auto& slot : slots)
        {
            for (auto* p : parametersOf (slot.id))
                values[p->paramID] = p->getDefaultValue();
            const preset::Settings& settings = settingsOf ((size_t) (slot.src - src.chain.data()));
            setReal (values, slot.id + ".bypass", settings.bypass ? 1.0 : 0.0);
            for (const auto& [name, value] : settings.params)
                if (name != "bypass")   // parâmetro desconhecido: setReal ignora
                    setReal (values, slot.id + "." + name, value);
        }
        return values;
    };
    for (size_t i = 0; i < src.scenes.size(); ++i)
        if (const auto& settings = src.scenes[i])
            loaded.own[i] = readScene (src.mixScenes[i], [&] (size_t block) -> const preset::Settings& { return (*settings)[block]; });
    if (! loaded.own[0])   // sem cenas próprias (ou de antes da versão 4): a A é o que está na cadeia
        loaded.own[0] = readScene (src.mix, [&] (size_t block) -> const preset::Settings& { return src.chain[block]; });
    const int scene = juce::jlimit (0, Scenes::count - 1, src.scene);
    for (const auto& [id, value] : loaded.values (scene))
        target[id] = value;

    juce::StringArray order;
    std::optional<ChainModel::Split> split;
    if (src.paths)
        split = ChainModel::Split { 0, 0, 0, src.joined };
    WantedFiles wanted;
    for (const auto& slot : slots)
    {
        if (split)   // os blocos vêm na ordem dos trechos
        {
            split->from += slot.src->segment < ChainModel::pathA ? 1 : 0;
            split->middle += slot.src->segment < ChainModel::pathB ? 1 : 0;
            split->to += slot.src->segment < ChainModel::after ? 1 : 0;
        }
        order.add (slot.id);
        wanted.emplace_back (slot.id, slot.src->file);
    }

    if (split && split->from == split->to)   // nenhum bloco dos caminhos existe aqui
    {
        split.reset();
        loaded.removeBlock (mixId);
    }

    // 3. Os arquivos carregam antes de tudo: até a troca, o som de antes segue inteiro.
    const bool isMessageThread = juce::MessageManager::existsAndIsCurrentThread();
    std::vector<FreshBlock> fresh;
    if (isMessageThread)
        fresh = loadFreshBlocks (wanted, presetFolder);
    else
        ++hostStates;   // o que está no histórico é do estado de antes
    keepTails = keepTails && isMessageThread;
    bool swaps = false;
    {
        const std::scoped_lock lock (chainMutex);
        // Com a mesma cadeia e os mesmos arquivos nada sai: só os ajustes mudam. A não ser que o volume mude com a cauda de
        // um preset anterior soando: ele só pode mudar sem levá-la junto no silêncio de uma troca.
        swaps = order != model.order || split != model.split || ! fresh.empty()
                || (keepTails && hasPresetTails() && target[ParamIDs::outputGain] != apvts.getParameter (ParamIDs::outputGain)->getValue());
        if (swaps && model.split)   // antes de mudar os parâmetros: o que sai fica com a união de agora
            replacedPaths.push_back (replaceMix());
        if (keepTails && swaps)
            carryPresetTails();
    }

    const auto tailsBefore = tailSerial;
    if (keepTails && ! swaps)   // nada sai da cadeia: a troca é a de uma cena (ADR-010 §7)
        switchTo (target);
    else
        for (const auto& [paramId, normalised] : target)   // fora da trava: avisa o host
            if (auto* ranged = apvts.getParameter (paramId); ranged != nullptr && ranged->getValue() != normalised)
                ranged->setValueNotifyingHost (normalised);

    // 4. Cadeia (mesma estrutura e mesmos arquivos: sem o vazio da troca).
    {
        const std::scoped_lock lock (chainMutex);
        presetName = src.name;
        presetBpm = src.bpm;
        if (ownTempo)
            ownBpm = *src.bpm;
        scenes = loaded;
        currentScene = scene;
        newerVersion = src.version > preset::currentVersion;
        skippedBlocks = skipped;
        if (swaps || order != model.order || split != model.split)
        {
            model.order = order;
            model.split = split;
            swapIn (std::move (fresh));
            publishChain (keepTails ? Transition::preset : Transition::whole);   // os valores e os arquivos de todos os blocos mudam junto
        }
        else
        {
            const auto end = presetEnd();
            for (auto& t : tails)   // a cadeia não troca, mas o som é outro: das que já havia, ficam só as do fim
                if (! keepTails || (t.serial <= tailsBefore && t.group == 0 && ! end.contains (t)))
                    t.block->endTail (shortTailFade);
        }

        for (const auto& b : pool)   // os que ficaram fora do preset perdem o arquivo
            if (b != nullptr && b->acceptsFile() && ! order.contains (b->id))
                wanted.emplace_back (b->id, preset::FileRef());
    }

    // 5. O que falta dos arquivos (thread da interface) e o histórico de desfazer.
    if (isMessageThread)
    {
        result.warnings.addArray (applyPresetFiles (wanted, presetFolder));
        gestureTracker->restart();   // um knob seguro não leva o valor de antes para o preset novo
        tapStep.reset();
        if (clearHistory)
            undoManager.clearUndoHistory();
    }
    else
    {
        juce::MessageManager::callAsync ([safeThis = juce::WeakReference<TimbrexProcessor> (this), wanted, presetFolder]
        {
            if (auto* self = safeThis.get())
            {
                if (auto late = self->loadFreshBlocks (wanted, presetFolder); ! late.empty())
                {
                    const std::scoped_lock lock (self->chainMutex);
                    if (self->swapIn (std::move (late)))
                        self->publishChain (Transition::whole);
                }
                self->applyPresetFiles (wanted, presetFolder);
                self->gestureTracker->restart();
                self->tapStep.reset();
                self->undoManager.clearUndoHistory();
            }
        });
    }
    return result;
}

std::vector<TimbrexProcessor::FreshBlock> TimbrexProcessor::loadFreshBlocks (const WantedFiles& wanted, const juce::File& presetFolder)
{
    std::vector<FreshBlock> fresh;
    if (! audioRunning.load())   // ninguém ouve: applyPresetFiles carrega no próprio bloco
        return fresh;

    for (const auto& [id, ref] : wanted)
    {
        const auto* type = findBlockType (preset::typeOf (id));
        const auto now = getBlockFileState (id);
        auto file = ref.isEmpty() ? juce::File() : presetManager.resolve (ref, presetFolder);
        if (type == nullptr || file == now.file)   // sem mudança (blocos sem arquivo inclusive)
            continue;

        FreshBlock f { type->create (apvts, id), {} };
        if (! f.block->acceptsFile())
            continue;
        if (file != juce::File() && f.block->loadFile (file).isNotEmpty())
            file = juce::File();   // applyPresetFiles tenta de novo e avisa
        f.file = file != juce::File() ? BlockFile { file, {} } : BlockFile { {}, ref };   // ausente ou ilegível: guarda a referência
        fresh.push_back (std::move (f));
    }
    return fresh;
}

bool TimbrexProcessor::swapIn (std::vector<FreshBlock>&& fresh)
{
    bool any = false;
    for (auto& f : fresh)
    {
        const auto id = f.block->id;
        if (! model.order.contains (id))   // o estado mudou enquanto o arquivo carregava
            continue;
        f.block->pullParams();
        if (currentSampleRate.load() > 0.0)
        {
            f.block->prepare ({ currentSampleRate.load(), (juce::uint32) blockSize.load(), 2 });
            f.block->createHistory (currentSampleRate.load());
        }
        std::erase_if (pendingClears, [&] (const PendingClear& c) { return c.id == id; });   // era do bloco que sai

        auto slot = std::find_if (pool.begin(), pool.end(), [&] (const auto& b) { return b != nullptr && b->id == id; });
        if (slot != pool.end())
            replacedBlocks.push_back (std::move (*slot));
        else
            slot = std::find (pool.begin(), pool.end(), nullptr);
        *slot = std::move (f.block);

        if (f.file.isEmpty())
            blockFiles.erase (id);
        else
            blockFiles[id] = f.file;
        any = true;
    }
    return any;
}

juce::StringArray TimbrexProcessor::applyPresetFiles (const WantedFiles& wanted, const juce::File& presetFolder)
{
    juce::StringArray warnings;
    for (const auto& [id, ref] : wanted)
    {
        if (ref.isEmpty())
        {
            if (! getBlockFileState (id).isEmpty())
                clearBlockFileAfterSwap (id);   // o preset novo pode ter tirado o bloco da cadeia
            continue;
        }

        const auto found = presetManager.resolve (ref, presetFolder);
        juce::String problem;
        if (found == juce::File())
            problem = "file not found";
        else if (getBlockFile (id) != found)   // o mesmo arquivo já carregado fica como está (sem recarregar a captura)
            problem = applyBlockFile (id, { found, {} });

        if (problem.isNotEmpty())
        {
            clearBlockFileAfterSwap (id);
            const std::scoped_lock lock (chainMutex);
            blockFiles[id] = { {}, ref };   // a referência original é salva de novo até o usuário localizar
            warnings.add ("Block " + id + ": " + problem + " (" + presetManager.referencedFile (ref).getFileName() + ").");
        }
    }
    return warnings;
}

void TimbrexProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    double bpm;
    {
        const std::scoped_lock lock (chainMutex);
        bpm = ownBpm;
    }
    const preset::Session session { tempoGlobal.load(), followHost.load(), bpm };
    const auto json = preset::toJson (capturePreset(), &session);
    destData.replaceAll (json.toRawUTF8(), json.getNumBytesAsUTF8());
}

void TimbrexProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (sizeInBytes > preset::maxTextBytes)   // não é estado nosso
        return;

    // Cabeçalho do copyXmlToBinary = estado antigo em XML ("versão 0" do M0/M1 ou o provisório do M2); senão é JSON.
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        preset::Preset legacy;
        if (xml->hasTagName (apvts.state.getType()) && preset::fromLegacyXml (*xml, legacy))
            applyPreset (legacy, {}, false);
        return;
    }

    const auto text = juce::String::fromUTF8 (static_cast<const char*> (data), sizeInBytes);
    const auto session = preset::sessionFrom (text);
    // Da sessão: não vira a preferência das próximas. Uma de antes do tempo global seguia a DAW e, sem ela, o que o preset traz (ADR-012 §7).
    const bool wasGlobal = tempoGlobal.exchange (session && session->globalTempo), wasFollowing = followHost.exchange (! session || session->followHost);
    if (! loadPresetJson (text, {}, false).ok)   // inválido: nada muda
    {
        tempoGlobal.store (wasGlobal);
        followHost.store (wasFollowing);
    }
    else if (session)
        applyTempo (session->bpm);
}

juce::AudioProcessorEditor* TimbrexProcessor::createEditor()
{
    return new TimbrexEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TimbrexProcessor();
}
