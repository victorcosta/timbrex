#include "Chain.h"

#include <algorithm>
#include <utility>

namespace
{
    constexpr double rampSeconds = 0.01;   // fade de troca, transição local e rampa de ligar/desligar
    constexpr double loadWindowSeconds = 0.5;   // cada medição de custo por bloco

    // Fim das caudas (ADR-009 §6). −100 dBFS e não mais: um amp de muito ganho pode vir depois.
    constexpr float tailSilence = 1.0e-5f;
    constexpr double tailLimitSeconds = 60.0;   // com o fade
    constexpr float tailLimitFade = 5.0f;

    const Chain emptyChain;

    void multiply (juce::dsp::AudioBlock<float> block, const std::vector<float>& curve) noexcept
    {
        for (size_t ch = 0; ch < block.getNumChannels(); ++ch)
            juce::FloatVectorOperations::multiply (block.getChannelPointer (ch), curve.data(), (int) block.getNumSamples());
    }

    int indexOf (const Chain& chain, const Block* block) noexcept
    {
        for (int i = 0; i < chain.size; ++i)
            if (chain.blocks[(size_t) i] == block)
                return i;
        return -1;
    }

    bool contains (const Chain* chain, const Block* block) noexcept
    {
        return chain != nullptr && std::find (chain->blocks.begin(), chain->blocks.begin() + chain->size, block)
                                       != chain->blocks.begin() + chain->size;
    }
}

void Block::hear (juce::dsp::AudioBlock<float> scratch, juce::uint64 end, const BlockContext& context, juce::SmoothedValue<float>* ease) noexcept
{
    while (heardUpTo < end)
    {
        auto part = scratch.getSubBlock (0, (size_t) juce::jmin ((juce::uint64) scratch.getNumSamples(), end - heardUpTo));
        heardFrom->read (heardUpTo, part);
        if (ease != nullptr && ease->isSmoothing())
            part.multiplyBy (*ease);
        juce::dsp::ProcessContextReplacing<float> ctx (part);
        process (ctx, context);
        heardUpTo += part.getNumSamples();
    }
}

void Block::hearHistory (double sampleRate, int maxBlock, const BlockContext& context)
{
    if (history == nullptr)
        return;
    juce::ScopedNoDenormals noDenormals;
    juce::AudioBuffer<float> scratch (2, maxBlock);
    if (prefilled)   // de novo: só o que falta
        return hear (scratch, heardFrom->end(), context);
    heardFrom = history;

    juce::SmoothedValue<float> ease;   // o trecho começa no meio do som: sem a rampa, o degrau voltaria como eco
    ease.reset (sampleRate, 0.03);
    ease.setCurrentAndTargetValue (0.0f);
    ease.setTargetValue (1.0f);

    const auto now = history->end();
    heardUpTo = now - juce::jmin (now - history->begin(), (juce::uint64) (getFillSeconds() * sampleRate));
    for (int pass = 0; pass < 8 && heardUpTo < history->end(); ++pass)   // de novo, para o que tocou enquanto ele ouvia; o resto, na troca
        hear (scratch, history->end(), context, &ease);
    prefilled = true;
}

void ChainRunner::publish (std::unique_ptr<Chain> chain)
{
    chain->generation = nextGeneration++;
    if (chain->transition == Transition::whole || chain->transition == Transition::preset)
        lastWhole = chain->generation;
    chain->lastWhole = lastWhole;
    if (chain->transition == Transition::scene)
        lastScene = chain->generation;
    chain->lastScene = lastScene;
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
    leaving = entering = nullptr;   // uma transição no meio acaba aqui
    other.setSize (2, (int) spec.maximumBlockSize);
    group.setSize (2, (int) spec.maximumBlockSize);
    pathBuffer.setSize (2, (int) spec.maximumBlockSize);
    forkAge = -1;
    swapCurve.assign ((size_t) spec.maximumBlockSize, 1.0f);
    easeCurve = tailCurve = entryCurve = forkCurve = swapCurve;
    tailGain.reset (sampleRate, rampSeconds);
    tailGain.setCurrentAndTargetValue (1.0f);
    carryAt = -1;
    swapHold = 0;
    sceneLeft = 0;

    if (auto* next = pending.exchange (nullptr))
        active = next;

    if (active != nullptr)
    {
        activeGeneration.store (active->generation);
        if (active->mix != nullptr)
        {
            active->mix->pullParams();
            active->mix->joined = active->joined;
            active->mix->reset();
        }
        restartAligns();
        for (int i = 0; i < active->size; ++i)
        {
            auto& b = *active->blocks[(size_t) i];
            if (active->tail[(size_t) i])
                b.tailDone.store (true);   // a configuração mudou: as caudas param
            else
                b.pullParams();
            b.wet.reset (sampleRate, rampSeconds);
            b.wet.setCurrentAndTargetValue (b.isOn() ? 1.0f : 0.0f);
        }
    }
}

int ChainRunner::rampSamples() const noexcept { return juce::jmax (1, (int) (sampleRate * rampSeconds)); }

void ChainRunner::enter (Block& b) noexcept
{
    b.reset();   // sem cauda de quando esteve na cadeia antes
    b.restartLoad();
    b.wet.reset (sampleRate, rampSeconds);
    b.wet.setCurrentAndTargetValue (b.isOn() ? 1.0f : 0.0f);
    b.easeIn = false;
    if (b.history != nullptr)
        b.history->restart();
}

void ChainRunner::startTails (const Chain& before, float feed) noexcept
{
    for (int i = 0; i < active->size; ++i)
    {
        if (! active->tail[(size_t) i])
            continue;
        auto& b = *active->blocks[(size_t) i];
        const int was = indexOf (before, &b);
        if (was < 0)
            b.tailDone.store (true);   // saiu antes de chegar a tocar
        else if (! before.tail[(size_t) was])
        {
            b.tail = {};
            b.tail.feed.reset (sampleRate, rampSeconds);
            b.tail.feed.setCurrentAndTargetValue (feed);
            b.tail.feed.setTargetValue (0.0f);
            b.tail.gain.setCurrentAndTargetValue (1.0f);
        }
    }
}

bool ChainRunner::fetchParams (const Chain& chain, uint32_t writes) noexcept
{
    if ((writes & 1) != 0)
        return false;
    if (chain.mix != nullptr)
        chain.mix->fetchParams();
    for (int i = 0; i < chain.size; ++i)
        if (! chain.tail[(size_t) i])
            chain.blocks[(size_t) i]->fetchParams();
    return paramWrites.load() == writes;
}

void ChainRunner::commitParams (const Chain& chain) noexcept
{
    if (chain.mix != nullptr)
        chain.mix->commitParams();
    for (int i = 0; i < chain.size; ++i)
        if (! chain.tail[(size_t) i])
            chain.blocks[(size_t) i]->commitParams();
}

bool ChainRunner::catchUp (const Chain& next, int numSamples, const BlockContext& context) noexcept
{
    bool ready = true;
    for (int i = 0; i < next.size; ++i)
        if (auto& b = *next.blocks[(size_t) i]; ! next.tail[(size_t) i] && b.prefilled && ! contains (active, &b))
        {
            const auto end = b.heardFrom->end();
            b.hear (juce::dsp::AudioBlock<float> (group), juce::jmin (end, b.heardUpTo + (juce::uint64) juce::jmax (128, 3 * numSamples)), context);
            ready = ready && b.heardUpTo == end;
        }
    return ready;
}

bool ChainRunner::startScene (const BlockContext& context, int numSamples) noexcept
{
    const auto writes = paramWrites.load();   // antes do pendente: se a cena já está lá, os valores dela também
    auto* next = pending.load();
    if (active == nullptr || next->lastScene <= active->generation || next->lastWhole > active->generation || next->orderSince > active->generation
        || other.getNumSamples() == 0)
        return false;
    for (int i = 0; i < active->size; ++i)   // saiu alguém que não virou cauda (uma captura nova, por exemplo): só o fade da cadeia inteira
        if (! active->tail[(size_t) i] && indexOf (*next, active->blocks[(size_t) i]) < 0)
            return false;
    if (! catchUp (*next, numSamples, context) || ! fetchParams (*next, writes) || ! pending.compare_exchange_strong (next, nullptr))
        return true;   // ainda ouvindo o passado, ou outra cena está chegando
    commitParams (*next);

    const auto& before = *active;
    active = next;
    startTails (before, 1.0f);
    Block* fresh = nullptr;   // o último bloco vivo, se entrou agora: as caudas dele vêm logo depois
    for (int i = 0; i < next->size; ++i)
    {
        auto& b = *next->blocks[(size_t) i];
        const int was = indexOf (before, &b);
        if (next->tail[(size_t) i])
        {
            if (fresh != nullptr && was >= 0 && ! before.tail[(size_t) was])
                fresh->replaces = &b;
            continue;
        }
        b.replaces = nullptr;
        fresh = was < 0 ? &b : nullptr;
        if (fresh != nullptr)
        {
            // Recém-preparado: sem reset(), que zeraria as linhas de atraso no callback.
            b.wet.reset (sampleRate, rampSeconds);
            b.wet.setCurrentAndTargetValue (b.isOn() ? 1.0f : 0.0f);
        }
    }
    sceneLeft = rampSamples();
    activeGeneration.store (next->generation);   // quem saiu está na cadeia nova, como cauda
    return true;
}

bool ChainRunner::startLocal() noexcept
{
    const auto writes = paramWrites.load();
    // O pendente pode ser lido antes de ser pego: o GC só apaga cadeias mais velhas que a ativa.
    auto* next = pending.load();
    if (active == nullptr || next->lastWhole > active->generation || next->lastScene > active->generation || other.getNumSamples() == 0)
        return false;
    if (! fetchParams (*next, writes))
        return true;   // a interface ainda grava uma cena ou a topologia; conserva o som de antes

    // Os blocos vivos de cada cadeia, sem os que só viram cauda; o que há entre o começo igual e o fim igual é a diferença.
    std::array<int, kPoolSize + kTailSlots> a, n;
    int numA = 0, numN = 0;
    for (int i = 0; i < active->size; ++i)
        if (const int at = indexOf (*next, active->blocks[(size_t) i]); ! active->tail[(size_t) i] && (at < 0 || ! next->tail[(size_t) at]))
            a[(size_t) numA++] = i;
    for (int i = 0; i < next->size; ++i)
        if (! next->tail[(size_t) i])
            n[(size_t) numN++] = i;
    const auto blockA = [&] (int i) { return active->blocks[(size_t) a[(size_t) i]]; };
    const auto blockN = [&] (int i) { return next->blocks[(size_t) n[(size_t) i]]; };
    const int shorter = juce::jmin (numA, numN);
    int head = 0, tail = 0;
    while (head < shorter && blockA (head) == blockN (head))
        ++head;
    while (tail < shorter - head && blockA (numA - 1 - tail) == blockN (numN - 1 - tail))
        ++tail;
    const int out = numA - head - tail, in = numN - head - tail;
    if (out > 1 || in > 1 || (out + in == 2 && next->transition != Transition::overlap) || next->mix != active->mix)
        return false;
    for (int i = 0; i < head; ++i)   // o bloco mudou de caminho sem mudar de lugar na lista: não é local
        if (active->segmentOf (a[(size_t) i]) != next->segmentOf (n[(size_t) i]))
            return false;
    for (int i = 1; i <= tail; ++i)
        if (active->segmentOf (a[(size_t) (numA - i)]) != next->segmentOf (n[(size_t) (numN - i)]))
            return false;
    if (out + in == 2 && active->segmentOf (a[(size_t) head]) != next->segmentOf (n[(size_t) head]))
        return false;
    if (! pending.compare_exchange_strong (next, nullptr))   // publicaram outra agora: fica para o próximo process()
        return true;
    commitParams (*next);

    changeIn = in == 1 ? next->segmentOf (n[(size_t) head]) : out == 1 ? active->segmentOf (a[(size_t) head]) : 0;
    leaving = out == 1 ? blockA (head) : nullptr;
    entering = in == 1 ? blockN (head) : nullptr;
    changeAt = 0;
    if (entering != nullptr)
        changeAt = n[(size_t) head];
    else if (leaving != nullptr)   // logo depois do que já vinha antes dele e continua, caudas inclusive
        for (int i = a[(size_t) head] - 1; i >= 0 && changeAt == 0; --i)
            changeAt = indexOf (*next, active->blocks[(size_t) i]) + 1;
    changeAt = juce::jlimit (next->segmentStart (changeIn), next->segmentEnd (changeIn), changeAt);

    const auto& before = *active;
    active = next;
    startTails (before, 1.0f);
    if (entering != nullptr)
    {
        entering->pullParams();   // fora da cadeia a cópia dele parou no tempo
        enter (*entering);
    }
    if (leaving == nullptr && entering == nullptr)   // nenhum bloco vivo entrou ou saiu
        activeGeneration.store (next->generation);

    changeAge = 0;
    changeLead = entering != nullptr ? rampSamples() : 0;
    return true;
}

bool ChainRunner::startFork (const BlockContext& context, int numSamples) noexcept
{
    const auto writes = paramWrites.load();
    auto* next = pending.load();
    if (next->transition != Transition::fork || active == nullptr || active->mix != nullptr || next->lastWhole > active->generation
        || next->lastScene > active->generation || other.getNumSamples() == 0)
        return false;
    for (int i = 0; i < active->size; ++i)   // tudo o que toca segue, e só o caminho B é novo. Uma cauda que falta já tinha acabado
        if (! active->tail[(size_t) i] && indexOf (*next, active->blocks[(size_t) i]) < 0)
            return false;
    for (int i = 0; i < next->size; ++i)
        if ((next->segmentOf (i) == Chain::pathB) == contains (active, next->blocks[(size_t) i]))
            return false;
    if (! catchUp (*next, numSamples, context) || ! fetchParams (*next, writes) || ! pending.compare_exchange_strong (next, nullptr))
        return true;
    commitParams (*next);

    active = next;
    next->mix->joined = next->joined;
    next->mix->reset();
    for (int i = next->middle; i < next->joinAt; ++i)
    {
        auto& b = *next->blocks[(size_t) i];
        const auto* original = next->copyOf[(size_t) i];
        forkWhole = b.prefilled || (original != nullptr && b.copyStateFrom (*original));
        if (forkWhole)   // já ouviu o passado, ou continua o do original: reset() o apagaria
        {
            b.wet.reset (sampleRate, rampSeconds);
            b.wet.setCurrentAndTargetValue (b.isOn() ? 1.0f : 0.0f);
        }
        else
            enter (b);
    }
    restartAligns();
    forkAge = 0;
    activeGeneration.store (next->generation);   // nada saiu
    return true;
}

void ChainRunner::restartAligns() noexcept
{
    if (active != nullptr && active->mix != nullptr)
        for (int p = 0; p < 2; ++p)
            aligns[(size_t) p].restart (juce::jlimit (0, PathAlign::size - 1, pathLatency (Chain::pathB - p) - pathLatency (Chain::pathA + p)));
}

void PathAlign::shift (juce::dsp::AudioBlock<float> signal) noexcept
{
    int at = write;
    for (size_t ch = 0; ch < signal.getNumChannels(); ++ch)
    {
        float* x = signal.getChannelPointer (ch);
        float* line = ring.getWritePointer ((int) ch);
        at = write;
        for (size_t i = 0; i < signal.getNumSamples(); ++i, at = (at + 1) & (size - 1))
        {
            line[at] = x[i];
            x[i] = line[(at - now) & (size - 1)];
        }
    }
    write = at;
}

int ChainRunner::pathLatency (int segment) const noexcept
{
    int latency = 0;
    for (int i = active->segmentStart (segment); i < active->segmentEnd (segment); ++i)
        if (! active->tail[(size_t) i])
            latency += active->blocks[(size_t) i]->getLatencySamples();
    return latency;
}

void ChainRunner::align (int path, juce::dsp::AudioBlock<float> signal) noexcept
{
    auto& a = aligns[(size_t) path];
    const int mine = path == 0 ? Chain::pathA : Chain::pathB, theirs = path == 0 ? Chain::pathB : Chain::pathA;
    const int wanted = juce::jlimit (0, PathAlign::size - 1, pathLatency (theirs) - pathLatency (mine));
    // Um bloco com latência entrou ou saiu: o atraso passa do valor antigo ao novo nos mesmos 10 ms em que ele passa a ser ouvido.
    const bool local = leaving != nullptr || entering != nullptr;
    if (a.age < 0 && wanted == a.now)
        return a.shift (signal);
    if (a.age < 0)
    {
        a.next = wanted;
        a.age = 0;
    }
    const auto ramp = (float) rampSamples();
    int age = a.age, write = a.write;
    for (size_t ch = 0; ch < signal.getNumChannels(); ++ch)
    {
        float* x = signal.getChannelPointer (ch);
        float* ring = a.ring.getWritePointer ((int) ch);
        age = a.age;
        write = a.write;
        for (size_t i = 0; i < signal.getNumSamples(); ++i, write = (write + 1) & (PathAlign::size - 1))
        {
            ring[write] = x[i];
            const float was = ring[(write - a.now) & (PathAlign::size - 1)];
            const float g = juce::jlimit (0.0f, 1.0f, (float) (local ? ageAtChunk + (int) i - changeLead : age++) / ramp);
            x[i] = was + g * (ring[(write - a.next) & (PathAlign::size - 1)] - was);
        }
    }
    a.write = write;
    a.age = local ? a.age : age;
    if ((local ? ageAtChunk + (int) signal.getNumSamples() - changeLead : age) >= (int) ramp)
    {
        a.now = a.next;
        a.age = -1;
    }
}

int ChainRunner::firstCarried (const Chain& next) const noexcept
{
    for (int i = 0; i < active->liveEnd(); ++i)
        if (indexOf (next, active->blocks[(size_t) i]) >= next.liveEnd())
            return i;
    return -1;
}

void ChainRunner::findCarried (const Chain& next) noexcept
{
    carryAt = swapGain.getCurrentValue() == 1.0f && ! swapGain.isSmoothing() ? firstCarried (next) : -1;
    const int segment = carryAt < 0 ? 0 : active->segmentOf (carryAt);
    carryPaths = segment == Chain::pathA || segment == Chain::pathB;
    for (int p = 0; p < 2 && carryPaths; ++p)
    {
        auto& at = carryPathAt[(size_t) p];
        for (at = active->segmentStart (Chain::pathA + p); at < active->segmentEnd (Chain::pathA + p); ++at)
            if (indexOf (next, active->blocks[(size_t) at]) >= next.liveEnd())
                break;
    }
}

bool ChainRunner::losesTails (const Chain& next) const noexcept
{
    if (carryAt >= 0 && firstCarried (next) < 0)
        return true;
    for (int i = active->liveEnd(); i < active->size; ++i)
        if (const auto* b = active->blocks[(size_t) i]; ! b->tailDone.load() && indexOf (next, b) < 0)
            return true;
    return false;
}

bool ChainRunner::adopt (const BlockContext& context) noexcept
{
    const auto writes = paramWrites.load();   // antes do pendente, como em startScene
    auto* next = pending.load();
    if (! fetchParams (*next, writes) || ! pending.compare_exchange_strong (next, nullptr))
        return false;   // a interface está no meio de uma cena: o silêncio dura mais um callback
    commitParams (*next);

    for (int i = 0; i < next->size; ++i)
    {
        auto& b = *next->blocks[(size_t) i];
        if (next->tail[(size_t) i] || contains (active, &b))
            continue;
        enter (b);
        if (auto* source = next->copyOf[(size_t) i]; source != nullptr && b.copyStateFrom (*source))
            continue;   // continua de onde o original está, e recebe o mesmo sinal
        b.easeIn = true;
    }

    const auto& before = active != nullptr ? *active : emptyChain;
    active = next;
    for (int i = active->liveEnd(); i < active->size; ++i)   // as caudas dos caminhos que saem agora levam os atrasos deles, com o que está a caminho
        if (auto* p = active->paths[(size_t) i]; p != nullptr && ! std::exchange (p->taken, true))
            p->aligns = aligns;   // mesmos tamanhos: não aloca
    if (active->mix != nullptr)   // em silêncio: a união começa nos valores certos
    {
        active->mix->joined = active->joined;
        active->mix->reset();
    }
    restartAligns();
    startTails (before, 0.0f);   // a saída está em silêncio: sem rampa na entrada
    // shortcut: compensa até 12 dB; com mais que isso, subir o Volume enquanto a cauda soa a deixaria alta demais.
    const float volumeRatio = active->volume > 0.0f ? juce::jmin (4.0f, context.volume / active->volume) : 1.0f;
    for (int i = active->liveEnd(); i < active->size; ++i)
    {
        auto& b = *active->blocks[(size_t) i];
        const int was = indexOf (before, &b);
        const bool isNew = was >= 0 && was < before.liveEnd();
        if (isNew && carryAt < 0)
            b.tailDone.store (true);   // a saída dela já sumiu no fade
        b.tail.level = (isNew ? 1.0f : b.tail.level) * volumeRatio;
    }
    carryAt = -1;
    tailGain.setCurrentAndTargetValue (1.0f);
    activeGeneration.store (next->generation);
    swapHold = rampSamples();
    return true;
}

float ChainRunner::process (juce::AudioBuffer<float>& buffer, juce::AudioBuffer<float>& scratch, const BlockContext& whole) noexcept
{
    auto context = whole;
    float newVolume = -1.0f;
    const auto writes = paramWrites.load();   // antes do pendente
    if (const auto* next = pending.load(); active != nullptr && (next == nullptr || next->lastScene <= active->generation) && fetchParams (*active, writes))
        commitParams (*active);
    const bool changingNow = leaving != nullptr || entering != nullptr || sceneLeft > 0 || forkAge >= 0;
    if (const auto* next = pending.load(); next != nullptr && changingNow)   // espera, mas em dia
        catchUp (*next, buffer.getNumSamples(), context);
    if (pending.load() != nullptr && ! changingNow
        && ! (swapGain.getTargetValue() == 1.0f && (startScene (context, buffer.getNumSamples()) || startFork (context, buffer.getNumSamples()) || startLocal())))
    {
        const auto& next = *pending.load();   // o GC só apaga cadeias mais velhas que a ativa
        if (active != nullptr && swapGain.getTargetValue() != 0.0f)   // no meio de um fade-in as caudas sairiam mais alto do que estavam: não ficam
            findCarried (next);
        if (active != nullptr && losesTails (next))
            tailGain.setTargetValue (0.0f);
        if (active == nullptr || (swapGain.getCurrentValue() == 0.0f && ! swapGain.isSmoothing() && ! tailGain.isSmoothing()))
        {
            if (adopt (context))
                newVolume = active->volume;
        }
        else
            swapGain.setTargetValue (0.0f);
    }

    const int total = buffer.getNumSamples();
    const auto numChannels = (size_t) juce::jmin (2, buffer.getNumChannels(), scratch.getNumChannels());
    const bool changing = leaving != nullptr || entering != nullptr;
    const bool tails = active != nullptr && std::find (active->tail.begin(), active->tail.begin() + active->size, true) != active->tail.begin() + active->size;
    swapping = swapGain.isSmoothing() || swapHold > 0 || swapGain.getCurrentValue() != 1.0f;
    const int maxChunk = changing || tails || swapping || (active != nullptr && active->mix != nullptr) ? juce::jmin (scratch.getNumSamples(), other.getNumSamples()) : scratch.getNumSamples();

    if (active != nullptr && maxChunk > 0)
    {
        const auto signal = juce::dsp::AudioBlock<float> (buffer).getSubsetChannelBlock (0, numChannels);
        const auto dryWhole = juce::dsp::AudioBlock<float> (scratch).getSubsetChannelBlock (0, numChannels);

        for (int start = 0; start < total; start += maxChunk)
        {
            const auto n = (size_t) juce::jmin (maxChunk, total - start);
            const auto main = signal.getSubBlock ((size_t) start, n);
            context.beat = whole.beat + start * whole.beatsPerSample;
            const auto dry = dryWhole.getSubBlock (0, n);
            if (swapping)
                for (size_t i = 0; i < n; ++i)
                {
                    easeCurve[i] = 1.0f - (float) swapHold / (float) rampSamples();
                    if (swapHold > 0 && --swapHold == 0)
                        swapGain.setTargetValue (1.0f);
                    swapCurve[i] = swapGain.getNextValue();
                    tailCurve[i] = tailGain.getNextValue();
                }
            fadeInputs = true;
            ageAtChunk = changeAge;
            runSegment (Chain::before, main, dry, context);
            if (active->mix != nullptr)
            {
                auto second = juce::dsp::AudioBlock<float> (pathBuffer).getSubsetChannelBlock (0, numChannels).getSubBlock (0, n);
                second.copyFrom (main);
                const int lead = rampSamples();
                const bool forking = forkAge >= 0;
                if (forking)
                    for (size_t i = 0; i < n; ++i)
                        forkCurve[i] = (float) (forkAge + (int) i) / (float) lead;   // 0 a 1 no preparo, 1 a 2 na passagem
                runSegment (Chain::pathA, main, dry, context);
                if (forking && ! forkWhole)   // a entrada sobe em rampa, sem se ouvir
                    for (size_t ch = 0; ch < numChannels; ++ch)
                        for (size_t i = 0; i < n; ++i)
                            second.getChannelPointer (ch)[i] *= juce::jmin (1.0f, forkCurve[i]);
                fadeInputs = true;   // cada caminho é cortado no seu lugar
                runSegment (Chain::pathB, second, dry, context);
                fadeInputs = ! (swapping && carryAt >= 0 && carryPaths);
                align (0, main);
                align (1, second);
                if (forking)
                {
                    for (size_t i = 0; i < n; ++i)
                        forkCurve[i] = juce::jlimit (0.0f, 1.0f, forkCurve[i] - 1.0f);
                    forkAge += (int) n;
                    if (forkAge > 2 * lead)
                        forkAge = -1;
                }
                active->mix->joined = active->joined;
                active->mix->join (main, second, context, forking ? forkCurve.data() : nullptr);
                runSegment (Chain::after, main, dry, context);
            }
            if (swapping)
                multiply (main, carryAt >= 0 ? tailCurve : swapCurve);
            runPresetTails (main, dry, context);
            sceneLeft = juce::jmax (0, sceneLeft - (int) n);
        }
    }

    if (changing && changeAge >= changeLead + rampSamples())   // o que saiu parou de tocar
    {
        leaving = entering = nullptr;
        activeGeneration.store (active->generation);
    }
    return newVolume;
}

void ChainRunner::runSegment (int segment, juce::dsp::AudioBlock<float> main, juce::dsp::AudioBlock<float> dry, const BlockContext& context) noexcept
{
    const bool changing = (leaving != nullptr || entering != nullptr) && changeIn == segment;
    const int end = active->segmentEnd (segment);
    // Onde o preset que sai é cortado: pela entrada das caudas que ficam, e não pela saída.
    const bool path = segment == Chain::pathA || segment == Chain::pathB;
    const int cut = ! swapping || carryAt < 0 ? -1 : carryPaths ? (path ? carryPathAt[(size_t) (segment - Chain::pathA)] : -1) : active->segmentOf (carryAt) == segment ? carryAt : -1;
    for (int i = active->segmentStart (segment); i <= end; ++i)
    {
        const bool here = changing && i == changeAt;
        if (here)
            runChange (main, dry, context);
        if (i == cut)
        {
            multiply (main, swapCurve);
            fadeInputs = false;
        }
        if (i == end || (here && entering != nullptr))   // o que entra já tocou no runChange
            continue;
        auto& b = *active->blocks[(size_t) i];
        if (active->tail[(size_t) i])
        {
            if (! std::exchange (b.tail.played, false))
                runTail (b, main, dry, context);
            continue;
        }
        if (b.history != nullptr)
            b.history->write (main);
        if (sceneLeft > 0 && b.replaces != nullptr)
            runScenePair (b, main, dry, context);
        else
            runBlock (b, main, dry, context);
    }
}

void ChainRunner::runChange (juce::dsp::AudioBlock<float> main, juce::dsp::AudioBlock<float> dry, const BlockContext& context) noexcept
{
    const auto n = main.getNumSamples();
    auto in = juce::dsp::AudioBlock<float> (other).getSubsetChannelBlock (0, main.getNumChannels()).getSubBlock (0, n);
    in.copyFrom (main);
    if (leaving != nullptr)
        runBlock (*leaving, main, dry, context);

    const auto ramp = (float) rampSamples();
    if (entering != nullptr)
    {
        // Preparo, sem se ouvir: a entrada dele sobe em rampa. Um delay ou pitch guardaria um começo brusco e o soltaria depois da
        // transição; uma captura ou um pedal com latência começaria no meio do sinal.
        for (size_t i = 0; i < n && changeAge + (int) i < changeLead; ++i)
            for (size_t ch = 0; ch < in.getNumChannels(); ++ch)
                in.getChannelPointer (ch)[i] *= (float) (changeAge + (int) i) / ramp;
        runBlock (*entering, in, dry, context);
    }

    for (size_t i = 0; i < n; ++i)
    {
        const float g = juce::jlimit (0.0f, 1.0f, (float) (changeAge++ - changeLead) / ramp);
        for (size_t ch = 0; ch < main.getNumChannels(); ++ch)
        {
            float& out = main.getChannelPointer (ch)[i];
            out += g * (in.getChannelPointer (ch)[i] - out);
        }
    }
}

void ChainRunner::runTail (Block& b, juce::dsp::AudioBlock<float> main, juce::dsp::AudioBlock<float> dry, const BlockContext& context) noexcept
{
    if (b.tailDone.load())
        return;

    auto& t = b.tail;
    const auto n = (int) main.getNumSamples();
    const auto numChannels = main.getNumChannels();
    auto in = juce::dsp::AudioBlock<float> (other).getSubsetChannelBlock (0, numChannels).getSubBlock (0, (size_t) n);
    const bool feeding = t.feed.isSmoothing();
    if (feeding)   // a entrada passa do bloco para o caminho direto em 10 ms
        for (int i = 0; i < n; ++i)
        {
            const float f = t.feed.getNextValue();
            for (size_t ch = 0; ch < numChannels; ++ch)
            {
                float& x = main.getChannelPointer (ch)[i];
                in.getChannelPointer (ch)[i] = f * x;
                x -= f * x;
            }
        }
    else
        in.clear();

    runBlock (b, in, dry, context);
    if (! feeding)
        followTail (b, in, true);
    main.add (in);
}

void ChainRunner::runScenePair (Block& b, juce::dsp::AudioBlock<float> main, juce::dsp::AudioBlock<float> dry, const BlockContext& context) noexcept
{
    // O de antes recebe o que falta para o novo, então o som direto soma sempre um: vai do nível de uma cena ao da outra sem cair no meio.
    auto& old = *b.replaces;
    const auto n = main.getNumSamples();
    auto in = juce::dsp::AudioBlock<float> (other).getSubsetChannelBlock (0, main.getNumChannels()).getSubBlock (0, n);
    for (size_t i = 0; i < n; ++i)
    {
        const float f = old.tail.feed.getNextValue();
        entryCurve[i] = 1.0f - f;
        for (size_t ch = 0; ch < main.getNumChannels(); ++ch)
            in.getChannelPointer (ch)[i] = f * main.getChannelPointer (ch)[i];
    }
    if (! b.prefilled)   // a entrada sobe em rampa: um começo brusco voltaria no eco
        multiply (main, entryCurve);
    runBlock (b, main, dry, context);
    if (b.prefilled)     // já ouvia o som inteiro, e um buraco voltaria no eco: em rampa vem a saída
        multiply (main, entryCurve);
    runBlock (old, in, dry, context);
    old.tail.played = true;
    main.add (in);
}

void ChainRunner::followTail (Block& b, juce::dsp::AudioBlock<float> sound, bool mayEnd) noexcept
{
    auto& t = b.tail;
    const auto n = (int) sound.getNumSamples();
    float peak = 0.0f;
    for (size_t ch = 0; ch < sound.getNumChannels(); ++ch)
    {
        const auto range = juce::FloatVectorOperations::findMinAndMax (sound.getChannelPointer (ch), n);
        peak = juce::jmax (peak, -range.getStart(), range.getEnd());
    }
    t.quiet = mayEnd && peak < tailSilence ? t.quiet + n : 0;
    t.age += n;

    float fade = b.tailFade.load();
    if (fade <= 0.0f && (double) t.age > (tailLimitSeconds - tailLimitFade) * sampleRate)
        fade = tailLimitFade;
    if (fade > 0.0f && (t.fade <= 0.0f || fade < t.fade))   // um fim mais rápido encurta o que já estava em andamento
    {
        const float now = t.gain.getCurrentValue();
        t.gain.reset (sampleRate, fade);
        t.gain.setCurrentAndTargetValue (now);
        t.gain.setTargetValue (0.0f);
        t.fade = fade;
    }
    if (t.fade > 0.0f)
        sound.multiplyBy (t.gain);
    if ((! b.isOn() && ! b.wet.isSmoothing()) || (t.fade > 0.0f && ! t.gain.isSmoothing()) || (double) t.quiet > b.getTailGap() * sampleRate)
        b.tailDone.store (true);
}

void ChainRunner::runPresetTails (juce::dsp::AudioBlock<float> main, juce::dsp::AudioBlock<float> dry, const BlockContext& context) noexcept
{
    if (active->presetTails == 0)
        return;
    const auto buffer = [&] (juce::AudioBuffer<float>& b) { return juce::dsp::AudioBlock<float> (b).getSubsetChannelBlock (0, main.getNumChannels()).getSubBlock (0, main.getNumSamples()); };
    auto sound = buffer (group);
    fadeInputs = false;
    for (int i = active->liveEnd(); i < active->size;)
    {
        const int first = i;
        // Os blocos seguidos de um trecho do grupo. `before`: algo antes deles ainda soa, e pode chegar depois de um silêncio. Devolve se algo ainda soa.
        const auto run = [&] (Chain::Segment segment, juce::dsp::AudioBlock<float> signal, int from, bool before)
        {
            for (; i < active->size && (i == first || ! active->groupStart[(size_t) i]) && active->tailSegment[(size_t) i] == segment; ++i)
            {
                auto& b = *active->blocks[(size_t) i];
                if (b.tailDone.load())
                    continue;
                if (active->series[(size_t) i])
                {
                    runBlock (b, signal, dry, context);
                    followTail (b, signal, ! before);
                    if (b.tailDone.load())   // terminou num fade: o que vinha antes dela sumiu junto
                        for (int k = from; k < i; ++k)
                            active->blocks[(size_t) k]->tailDone.store (true);
                }
                else
                    runTail (b, signal, dry, context);
                before = before || ! b.tailDone.load();
            }
            return before;
        };

        const float level = active->blocks[(size_t) first]->tail.level;
        sound.clear();
        bool before = false;
        if (auto* p = active->paths[(size_t) first])
        {
            auto second = buffer (pathBuffer);
            second.clear();
            before = run (Chain::pathA, sound, i, false);
            before = run (Chain::pathB, second, i, false) || before;
            p->aligns[0].shift (sound);
            p->aligns[1].shift (second);
            p->mix->join (sound, second, context);
        }
        run (Chain::after, sound, first, before);
        i = juce::jmax (i, first + 1);   // um trecho fora do lugar não pode travar o áudio

        sound.multiplyBy (level);
        if (swapping)
            multiply (sound, tailCurve);
        main.add (sound);
    }
}

void ChainRunner::runBlock (Block& b, juce::dsp::AudioBlock<float> main, juce::dsp::AudioBlock<float> dry,
                            const BlockContext& context) noexcept
{
    b.heard.store (true, std::memory_order_relaxed);
    const bool on = b.isOn();
    if (on && b.wet.getCurrentValue() == 0.0f && ! b.wet.isSmoothing())
        b.reset();   // religando um bloco parado: sem cauda velha
    b.wet.setTargetValue (on ? 1.0f : 0.0f);
    if (swapping && fadeInputs && b.keepsSound())
        multiply (main, swapCurve);
    else if (b.easeIn)
        multiply (main, easeCurve);
    b.easeIn = b.easeIn && swapping && swapHold > 0;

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
