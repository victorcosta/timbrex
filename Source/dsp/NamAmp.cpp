#include "NamAmp.h"
#include "Resampler.h"
#include "Text.h"

#include <NAM/dsp.h>
#include <NAM/get_dsp.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <mutex>
#include <tuple>

namespace
{
    constexpr double targetLoudnessDb = -18.0;   // mesmo alvo do plugin oficial do NAM
    constexpr double maxNormalizeGainDb = 24.0;  // proteção contra metadado absurdo
}

namespace
{
    nlohmann::json withoutWeights (const nlohmann::json& j)
    {
        auto out = j;
        if (out.is_object())
            out.erase ("weights");
        if (out.is_structured())
            for (auto& child : out)
                child = withoutWeights (child);
        return out;
    }

    /** A rede sem os pesos: capturas com a mesma arquitetura e o mesmo tamanho fazem as mesmas contas. */
    size_t networkId (const nam::dspData& data)
    {
        return std::hash<std::string>() (data.architecture + withoutWeights (data.config).dump());
    }

    /** O que decide o custo de uma captura: a rede, a taxa em que ela roda (a declarada, ou a do host se não houver), a taxa do host (se for
        outra, há reamostragem nos dois sentidos) e o maior buffer. */
    using CostKey = std::tuple<size_t, double, double, int>;

    /** O custo é cronometrado uma vez por chave e vale para o app inteiro. Assim duas capturas iguais custam o mesmo,
        e "não é mais pesada que a atual" é exato: sem folga para o ruído do relógio, não dá para subir a carga aos poucos (ADR-008). */
    template <typename Measure>
    float loadOf (const CostKey& key, Measure&& measure)
    {
        static std::mutex lock;   // interface e prepareToPlay; nunca a thread de áudio
        static std::map<CostKey, float> known;
        {
            const std::lock_guard<std::mutex> guard (lock);
            if (const auto it = known.find (key); it != known.end())
                return it->second;
        }
        const float load = measure();
        const std::lock_guard<std::mutex> guard (lock);
        return known.emplace (key, load).first->second;   // outra thread mediu antes: vale a dela
    }
}

/** Uma captura pronta para a thread de áudio. Toda a memória é alocada em configure(). */
struct NamAmp::Model
{
    std::unique_ptr<nam::DSP> dsp;
    float normGain = 1.0f;          // linear; 1 se a captura não tem loudness
    int latency = 0;                // amostras do host
    double hostRate = 0.0;
    int maxBlock = 0;

    bool resample = false;
    Resampler down, up;
    std::vector<float> dspIn, dspOut, upOut, fifo;
    int dspBlock = 0, fifoCount = 0;
    float load = 0.0f;              // carga da captura, com a reamostragem: tempo ÷ prazo
    size_t network = 0;             // networkId()

    void configure (double newHostRate, int newMaxBlock)
    {
        hostRate = newHostRate;
        maxBlock = newMaxBlock;

        const double modelRate = dsp->GetExpectedSampleRate();
        resample = modelRate > 0.0 && std::abs (modelRate - hostRate) > 1.0;

        dspBlock = maxBlock;
        latency = 0;
        fifoCount = 0;

        if (resample)
        {
            down.prepare (hostRate, modelRate, maxBlock);
            dspBlock = down.maxOutputFor (maxBlock);
            up.prepare (modelRate, hostRate, dspBlock);

            // Quanto o fluxo reamostrado atrasa: antecipação dos dois filtros (+2 de folga de arredondamento).
            // A FIFO começa com `latency` zeros, então a saída nunca fica sem amostras.
            latency = (int) std::ceil (down.lookahead() + up.lookahead() * hostRate / modelRate) + 2;
            upOut.assign ((size_t) up.maxOutputFor (dspBlock), 0.0f);
            fifo.assign ((size_t) latency + upOut.size() + (size_t) maxBlock + 8, 0.0f);
            fifoCount = latency;
            dspIn.assign ((size_t) dspBlock, 0.0f);
        }

        dspOut.assign ((size_t) dspBlock, 0.0f);

        // Reset() também faz o "prewarm" da rede, fora da thread de áudio.
        const double rate = resample ? modelRate : hostRate;
        dsp->Reset (rate, dspBlock);
        load = loadOf ({ network, rate, hostRate, maxBlock }, [this] { return measureLoad(); });
        dsp->Reset (rate, dspBlock);   // a medição mexeu no estado (LSTM, reamostradores): a captura entra sempre do mesmo ponto
        resetStreams();
    }

    /** Mediana de algumas passadas de silêncio pelo process() inteiro (o custo não depende do sinal). */
    float measureLoad()
    {
        const juce::ScopedNoDenormals noDenormals;   // como no callback
        std::vector<float> mono ((size_t) maxBlock);
        std::array<juce::int64, 9> ticks {};
        const int passes = std::max (1, 256 / maxBlock);
        for (auto& t : ticks)
        {
            const auto start = juce::Time::getHighResolutionTicks();
            for (int i = 0; i < passes; ++i)
            {
                std::fill (mono.begin(), mono.end(), 0.0f);
                process (mono.data(), maxBlock);
            }
            t = juce::Time::getHighResolutionTicks() - start;
        }
        std::nth_element (ticks.begin(), ticks.begin() + ticks.size() / 2, ticks.end());
        return (float) (juce::Time::highResolutionTicksToSeconds (ticks[ticks.size() / 2]) * hostRate / (passes * maxBlock));
    }

    void resetStreams() noexcept
    {
        if (! resample)
            return;
        down.reset();
        up.reset();
        std::fill (fifo.begin(), fifo.end(), 0.0f);
        fifoCount = latency;
    }

    void process (float* mono, int numSamples) noexcept
    {
        if (! resample)
        {
            float* in[]  = { mono };
            float* out[] = { dspOut.data() };
            dsp->process (in, out, numSamples);
            std::memcpy (mono, dspOut.data(), sizeof (float) * (size_t) numSamples);
            return;
        }

        const int m = down.process (mono, numSamples, dspIn.data(), dspBlock);
        if (m > 0)
        {
            float* in[]  = { dspIn.data() };
            float* out[] = { dspOut.data() };
            dsp->process (in, out, m);
        }

        const int k = std::min (up.process (dspOut.data(), m, upOut.data(), (int) upOut.size()),
                                (int) fifo.size() - fifoCount);
        std::memcpy (fifo.data() + fifoCount, upOut.data(), sizeof (float) * (size_t) k);
        fifoCount += k;

        const int n = std::min (fifoCount, numSamples);
        std::memcpy (mono, fifo.data(), sizeof (float) * (size_t) n);
        std::fill (mono + n, mono + numSamples, 0.0f);
        std::memmove (fifo.data(), fifo.data() + n, sizeof (float) * (size_t) (fifoCount - n));
        fifoCount -= n;
    }
};

NamAmp::NamAmp() = default;

NamAmp::~NamAmp()
{
    delete pending.load();
    delete retired.load();
}

void NamAmp::prepare (double newSampleRate, int maxBlockSize)
{
    // Chamado pelo host antes do áudio começar (nunca junto com process()); aqui podemos alocar.
    const std::lock_guard<std::mutex> lock (configLock);

    sampleRate = newSampleRate;
    maxBlock = std::max (1, maxBlockSize);

    if (clearRequested.exchange (false))
        active.reset();
    bool ready = false;
    if (auto* next = pending.exchange (nullptr))
    {
        active.reset (next);
        ready = juce::exactlyEqual (active->hostRate, sampleRate) && active->maxBlock == maxBlock;   // o loadModel acabou de configurar
    }
    delete retired.exchange (nullptr);

    if (active != nullptr)
    {
        if (! ready)
            active->configure (sampleRate, maxBlock);
        modelLoad.store (active->load);
    }
    latency.store (active != nullptr ? active->latency : 0);

    loudnessGain.reset (sampleRate, 0.05);
    loudnessGain.setCurrentAndTargetValue (active != nullptr && normalize.load() ? active->normGain : 1.0f);
}

namespace
{
    // TBX-108: o NAM Core lança a mensagem em inglês; aqui só a classificamos (sem reimplementar o parser)
    // para o usuário distinguir arquitetura não suportada, arquivo corrompido e leitura indisponível.
    juce::String classifyNamError (const juce::String& what)
    {
        juce::Logger::writeToLog ("NamAmp: " + what);   // o detalhe técnico (em inglês) vai para o log, não para a tela (DESIGN.md §6)
        if (what.contains ("No config parser registered for architecture"))
            return "This capture's architecture isn't supported by this version of Timbrex. Update Timbrex or choose another capture.";
        if (what.contains ("unsupported version"))
            return "This capture's format version isn't supported by this version of Timbrex. Update Timbrex or choose another capture.";
        if (what.contains ("file does not exist"))
            return "File not found.";
        if (what.contains ("could not be read"))
            return "Couldn't read the file (permission denied or disk unavailable).";
        if (what.contains ("Could not parse") || what.contains ("missing required key") || what.contains ("must be an object")
            || what.contains ("missing weights") || what.contains ("json.exception") || what.contains ("Invalid version string")
            || what.contains ("SlimmableContainer:") || what.contains ("ContainerModel:"))
            return "The file is corrupt or not a valid .nam capture. Download it again or choose another.";
        return "Couldn't read the capture. Download it again or choose another.";
    }
}

juce::String NamAmp::loadModel (const juce::File& file, const std::function<bool (float)>& accept)
{
    if (! file.existsAsFile())
        return "File not found: " + file.getFullPathName();

    std::unique_ptr<nam::DSP> model;
    size_t network = 0;

    try
    {
        nam::dspData data;
        model = nam::get_dsp (std::filesystem::path (file.getFullPathName().toStdString()), data);
        network = networkId (data);
    }
    catch (const std::exception& e)
    {
        return classifyNamError (juce::String (juce::CharPointer_UTF8 (e.what())));   // o caminho no texto pode ter acento
    }

    if (model == nullptr)
        return "Couldn't read the capture.";

    if (model->NumInputChannels() != 1 || model->NumOutputChannels() != 1)
        return "Only mono captures (1 input, 1 output) are supported for now.";

    double sr;
    int block;
    {
        const std::lock_guard<std::mutex> lock (configLock);
        sr = sampleRate;
        block = maxBlock;
    }

    auto m = std::make_unique<Model>();
    m->dsp = std::move (model);
    m->network = network;
    if (m->dsp->HasLoudness())
    {
        const double gainDb = juce::jlimit (-maxNormalizeGainDb, maxNormalizeGainDb, targetLoudnessDb - m->dsp->GetLoudness());
        m->normGain = (float) juce::Decibels::decibelsToGain (gainDb);
    }
    m->configure (sr, block);   // aloca e faz o prewarm aqui, fora da trava e da thread de áudio
    if (accept && ! accept (m->load))
        return "Not loaded.";
    modelSampleRate.store (m->dsp->GetExpectedSampleRate());

    const std::lock_guard<std::mutex> lock (configLock);

    // Se o host mudou a taxa ou o bloco enquanto o prewarm rodava, refaz com os valores atuais.
    if (std::abs (m->hostRate - sampleRate) > 0.5 || m->maxBlock != maxBlock)
        m->configure (sampleRate, maxBlock);

    clearRequested.store (false);
    modelLoad.store (m->load);
    delete pending.exchange (m.release());   // um pendente anterior nunca chegou à thread de áudio
    modelLoaded.store (true);
    return {};
}

void NamAmp::clearModel()
{
    {
        const std::lock_guard<std::mutex> lock (configLock);
        delete pending.exchange (nullptr);
        clearRequested.store (true);
    }

    modelLoaded.store (false);
    modelSampleRate.store (0.0);
}

void NamAmp::releaseRetiredModels()
{
    delete retired.exchange (nullptr);   // fora da thread de áudio
}

void NamAmp::adopt (Model* next) noexcept
{
    const bool first = (active == nullptr);
    retired.store (active.release());
    active.reset (next);
    latency.store (active != nullptr ? active->latency : 0);
    if (first && active != nullptr)   // sem captura anterior não há degrau a suavizar
        loudnessGain.setCurrentAndTargetValue (normalize.load() ? active->normGain : 1.0f);
}

void NamAmp::reset() noexcept
{
    if (active != nullptr)
        active->resetStreams();
}

void NamAmp::adoptPending() noexcept
{
    // Só troca quando a interface já liberou o modelo anterior (o `retired` tem uma vaga).
    if (retired.load() != nullptr)
        return;

    if (clearRequested.exchange (false))
        adopt (nullptr);
    else if (auto* next = pending.exchange (nullptr))
        adopt (next);
}

void NamAmp::process (float* mono, int numSamples) noexcept
{
    adoptPending();

    if (active == nullptr || numSamples > active->maxBlock)
        return;

    active->process (mono, numSamples);

    // Ganho de loudness com rampa de 50 ms: vale na troca de captura e ao ligar/desligar a opção.
    loudnessGain.setTargetValue (normalize.load() ? active->normGain : 1.0f);
    loudnessGain.applyGain (mono, numSamples);
}
