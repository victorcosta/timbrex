// Testes de linha de comando do Timbrex.
// Rodar: cmake -B build -DTIMBREX_BUILD_TESTS=ON && cmake --build build --target TimbrexTests && ctest --test-dir build

#include <juce_core/juce_core.h>
#include "Text.h"
#include "BinaryData.h"
#include <juce_dsp/juce_dsp.h>

#include "dsp/AmpEq.h"
#include "dsp/CutFilter.h"
#include "dsp/Delay.h"
#include "dsp/Reverb.h"
#include "dsp/Rhythm.h"
#include "dsp/Rotary.h"
#include "dsp/NamAmp.h"
#include "dsp/Tuner.h"
#include "dsp/Resampler.h"
#include "dsp/Albus.h"
#include "dsp/AlbusCab.h"
#include "dsp/VocareCab.h"
#include "PluginProcessor.h"
#include "app/UpdateCheck.h"
#include "ui/Preferences.h"
#include "ui/PresetSession.h"
#include "ui/components/Knob.h"
#include "ui/BlockStyle.h"
#include "chain/BlockTypes.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_devices/juce_audio_devices.h>

#include <NAM/dsp.h>
#include <NAM/get_dsp.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <random>
#include <atomic>
#include <cstdlib>
#include <functional>
#include <map>
#include <new>
#include <thread>
#include <set>
#include <vector>

#if JUCE_MAC
 #include <malloc/malloc.h>   // allocatedMB (bench do TBX-701)
 #include <pthread.h>
#endif

#include "OneShotServer.h"
#include "AllocCounter.h"   // TBX-203: substitui new/delete; ligado só durante o process()
#include "TimeLimit.h"

// Acesso de teste ao que o timer e a cadeia do processor fazem às escondidas (friend em PluginProcessor.h).
struct TimbrexProcessorTestAccess
{
    static void tick (TimbrexProcessor& p) { p.timerCallback(); }   // GC, blocos aposentados, arquivos pendentes, latência
    static uint64_t publications (TimbrexProcessor& p) { return p.runner.getLastPublishedGeneration(); }
    static size_t heldChains (TimbrexProcessor& p) { return p.runner.getNumHeldChains(); }
    static int publishedSize (TimbrexProcessor& p) { return p.runner.getLastPublishedSize(); }
    static bool lastChainAdopted (TimbrexProcessor& p) { return p.runner.getActiveGeneration() == p.runner.getLastPublishedGeneration(); }
    /** Logo depois do process(), na thread de áudio: 0 = a cadeia que toca está toda com os valores de `a`, 1 = de `b`, -1 = misturados. `free` fica de fora. */
    static int sceneHeard (TimbrexProcessor& p, const SceneValues& a, const SceneValues& b, const juce::String& free)
    {
        bool isA = true, isB = true;
        const auto& chain = *p.runner.active;
        for (int i = 0; i < chain.size; ++i)
        {
            auto& block = *chain.blocks[(size_t) i];
            if (chain.tail[(size_t) i] || block.id == free)
                continue;
            for (const auto* param : block.params)
                for (const auto& [id, value] : a)
                    if (param->source.load() == p.apvts.getRawParameterValue (id))
                    {
                        const auto matches = [&] (float normalised) { return std::abs (param->load() - p.apvts.getParameter (id)->convertFrom0to1 (normalised)) < 1.0e-3f * juce::jmax (1.0f, std::abs (param->load())); };
                        isA = isA && matches (value);
                        isB = isB && matches (b.at (id));
                    }
        }
        return isA ? 0 : isB ? 1 : -1;
    }
    static uint64_t activeGeneration (TimbrexProcessor& p) { return p.runner.getActiveGeneration(); }
    static bool prefilled (TimbrexProcessor& p, const juce::String& id) { return block (p, id)->prefilled; }
    static int heardTailsEnding (TimbrexProcessor& p) { return (int) std::count_if (p.tails.begin(), p.tails.end(), [] (const auto& t) { return t.block->heard.load() && t.block->isTailEnding(); }); }
    static bool volumeWaits (TimbrexProcessor& p) { return p.newVolumeAt.load() > p.runner.getActiveGeneration(); }
    static float outputGain (TimbrexProcessor& p) { return p.outGain.getGainLinear(); }
    /** Entre o fim do que o bloco novo ouviu do passado e o som de agora: no callback em que ele entra, só pode faltar o próprio callback. */
    static juce::uint64 missedPast (TimbrexProcessor& p, const juce::String& id) { const auto& b = *block (p, id); return b.prefilled ? b.history->end() - b.heardUpTo : 1; }
    static bool waiting (TimbrexProcessor& p) { return p.runner.pending.load() != nullptr; }
    static void beginParams (TimbrexProcessor& p) { p.runner.beginParams(); }
    static void endParams (TimbrexProcessor& p) { p.runner.endParams(); }
    static float heard (TimbrexProcessor& p, const juce::String& id)   // thread de áudio: o valor que o bloco usou
    {
        const auto& chain = *p.runner.active;
        for (int i = 0; i < chain.size; ++i)
            for (const auto* param : chain.blocks[(size_t) i]->params)
                if (param->source.load() == p.apvts.getRawParameterValue (id)) return param->load();
        return -1.0f;
    }
    /** Caudas que ainda soam e não estão na cadeia publicada: ninguém as toca, e elas nunca terminariam. */
    static int lostTails (TimbrexProcessor& p)
    {
        const std::scoped_lock lock (p.chainMutex);
        const auto& chain = *p.runner.getHeldChains().back();
        return (int) std::count_if (p.tails.begin(), p.tails.end(), [&] (const auto& t)
        { return ! t.block->isTailDone() && std::find (chain.blocks.begin(), chain.blocks.begin() + chain.size, t.block.get()) == chain.blocks.begin() + chain.size; });
    }
    static int tails (TimbrexProcessor& p) { const std::scoped_lock lock (p.chainMutex); return (int) p.tails.size(); }
    static void endTails (TimbrexProcessor& p) { const std::scoped_lock lock (p.chainMutex); for (auto& t : p.tails) t.block->endTail (0.01f); }
    static int soundingTails (TimbrexProcessor& p) { const std::scoped_lock lock (p.chainMutex); return (int) std::count_if (p.tails.begin(), p.tails.end(), [] (const auto& t) { return ! t.block->isTailEnding(); }); }
    /** A cadeia publicada, com as caudas entre parênteses: "greendrive1 (delay1) eq1". */
    static juce::String layout (TimbrexProcessor& p)
    {
        juce::StringArray out;
        const auto& chain = *p.runner.getHeldChains().back();
        for (int i = 0; i < chain.size; ++i)
            out.add (chain.tail[(size_t) i] ? "(" + chain.blocks[(size_t) i]->id + ")" : chain.blocks[(size_t) i]->id);
        return out.joinIntoString (" ");
    }
    static void setTailLoads (TimbrexProcessor& p, float mean) { for (auto& t : p.tails) { t.block->meanLoad.store (mean); t.block->excessLoad.store (0.0f); } }
    static bool audioRunning (TimbrexProcessor& p) { return p.audioRunning.load(); }
    static Transition lastTransition (TimbrexProcessor& p) { const std::scoped_lock lock (p.chainMutex); return p.runner.getHeldChains().back()->transition; }
    static int retiredTails (TimbrexProcessor& p) { return (int) p.retiredTails.size(); }
    static Block* block (TimbrexProcessor& p, const juce::String& id) { return p.findBlock (id); }   // nullptr = ainda não foi criado
    static int createdBlocks (TimbrexProcessor& p) { return (int) std::count_if (p.pool.begin(), p.pool.end(), [] (const auto& b) { return b != nullptr; }); }
    static void shrinkDeadline (TimbrexProcessor& p) { p.currentSampleRate.store (1.0e12); }   // até o próximo prepareToPlay
    static void setLoad (TimbrexProcessor& p, const juce::String& id, float mean, float excess)   // como se o callback tivesse medido
    {
        block (p, id)->meanLoad.store (mean);
        block (p, id)->excessLoad.store (excess);
    }
};

namespace
{
    int failures = 0;

    /** Pasta temporária só desta execução, apagada no fim: com nomes fixos, duas execuções juntas trocavam os arquivos uma da outra (TBX-739). */
    const juce::File& testTemp()
    {
        struct Dir
        {
            juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("timbrex-tests-" + juce::Uuid().toString());
            Dir()  { dir.createDirectory(); }
            ~Dir() { dir.deleteRecursively(); }
        };
        static const Dir run;
        return run.dir;
    }

    void check (bool condition, const juce::String& what)
    {
        std::cout << (condition ? "  ok    " : "  FALHA ") << what.toRawUTF8() << std::endl;
        if (! condition)
            ++failures;
    }

    std::vector<float> makeGuitarLikeSignal (int n, double sr)
    {
        std::vector<float> x ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr;
            const double env = std::exp (-3.0 * t);
            x[(size_t) i] = (float) (0.3 * env * (std::sin (2.0 * juce::MathConstants<double>::pi * 110.0 * t)
                                                  + 0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * t)));
        }
        return x;
    }

    bool allFinite (const std::vector<float>& v)
    {
        for (auto s : v)
            if (! std::isfinite (s))
                return false;
        return true;
    }

    float rms (const std::vector<float>& v)
    {
        double acc = 0.0;
        for (auto s : v) acc += (double) s * s;
        return (float) std::sqrt (acc / (double) v.size());
    }

    void testNamModel (const juce::File& file)
    {
        std::cout << "Captura: " << file.getFileName() << std::endl;

        constexpr double sr = 48000.0;
        constexpr int block = 256;
        constexpr int total = 48000;

        NamAmp amp;
        amp.prepare (sr, block);

        const auto error = amp.loadModel (file);
        check (error.isEmpty(), "captura carregada" + (error.isEmpty() ? juce::String() : " -> " + error));
        if (error.isNotEmpty())
            return;
        check (amp.hasModel(), "modelo marcado como carregado");

        auto input = makeGuitarLikeSignal (total, sr);
        auto signal = input;

        for (int pos = 0; pos < total; pos += block)
            amp.process (signal.data() + pos, juce::jmin (block, total - pos));

        check (allFinite (signal), "saída sem NaN/Inf"_u);
        check (rms (signal) > 1.0e-5f, "saída não é silêncio"_u);
        check (signal != input, "o modelo alterou o sinal");

        amp.clearModel();
        amp.releaseRetiredModels();
        auto dry = input;
        amp.process (dry.data(), block);   // aplica o pedido de remoção
        amp.releaseRetiredModels();
        dry = input;
        amp.process (dry.data(), block);
        check (std::equal (dry.begin(), dry.begin() + block, input.begin()), "sem modelo o sinal passa limpo");
    }

    // TBX-108: capturas SlimmableContainer (A2 e variantes) carregam pelo fluxo normal, processam áudio
    // finito, e uma captura inválida não derruba a captura ativa (preserva o que já tocava).
    void testSlimmableContainer (const juce::File& dir)
    {
        std::cout << "SlimmableContainer (TBX-108)" << std::endl;
        const auto a2 = dir.getChildFile ("A2.nam");   // architecture: "SlimmableContainer" no arquivo

        {
            const auto text = a2.loadFileAsString();
            check (text.contains ("\"architecture\": \"SlimmableContainer\""), "A2.nam declara architecture=SlimmableContainer"_u);
        }

        constexpr double sr = 48000.0;
        constexpr int block = 256, total = 48000;

        NamAmp amp;
        amp.prepare (sr, block);
        const auto error = amp.loadModel (a2);
        check (error.isEmpty(), "SlimmableContainer carrega pelo fluxo normal"_u + (error.isEmpty() ? juce::String() : " -> " + error));
        check (amp.hasModel(), "modelo marcado como carregado"_u);

        auto signal = makeGuitarLikeSignal (total, sr);
        for (int pos = 0; pos < total; pos += block)
            amp.process (signal.data() + pos, juce::jmin (block, total - pos));
        check (allFinite (signal), "SlimmableContainer: saída sem NaN/Inf"_u);
        check (rms (signal) > 1.0e-5f, "SlimmableContainer: saída não é silêncio"_u);

        // Captura inválida (arquitetura não registrada): não derruba a captura ativa.
        const auto badArch = testTemp().getChildFile ("timbrex_bad_arch.nam");
        badArch.replaceWithText (a2.loadFileAsString().replace ("SlimmableContainer", "ArquiteturaInexistenteXYZ"));
        const auto err1 = amp.loadModel (badArch);
        check (err1.isNotEmpty() && err1.contains ("architecture") && amp.hasModel(), "arquitetura não suportada: erro em inglês e captura ativa preservada: '"_u + err1 + "'");
        badArch.deleteFile();

        // Arquivo corrompido (JSON inválido): idem.
        const auto corrupt = testTemp().getChildFile ("timbrex_corrupt.nam");
        corrupt.replaceWithText ("isto nao e json"_u);
        const auto err2 = amp.loadModel (corrupt);
        check (err2.isNotEmpty() && err2.contains ("corrupt") && amp.hasModel(), "arquivo corrompido: erro em inglês e captura ativa preservada: '"_u + err2 + "'");
        corrupt.deleteFile();

        // Depois dos dois erros o som tem de ser o da captura original: um NamAmp de referência, que nunca viu
        // erro, processa o mesmo sinal e a saída tem de ser igual bit a bit (hasModel() sozinho não prova isso).
        NamAmp ref;
        ref.prepare (sr, block);
        ref.loadModel (a2);
        auto refSignal = makeGuitarLikeSignal (total, sr);
        for (int pos = 0; pos < total; pos += block)
            ref.process (refSignal.data() + pos, juce::jmin (block, total - pos));

        const auto dry = makeGuitarLikeSignal (block, sr);
        auto afterErrors = dry, afterRef = dry;
        amp.process (afterErrors.data(), block);
        ref.process (afterRef.data(), block);
        check (afterErrors == afterRef && afterErrors != dry,
               "depois dos erros: mesma saída (bit a bit) da captura original, e não o sinal seco"_u);
    }

    void testDelay()
    {
        std::cout << "Delay" << std::endl;
        constexpr double sr = 48000.0;
        Delay d;
        d.prepare ({ sr, 512, 2 });
        d.setParameters (10.0f, 0.0f, 1.0f);

        juce::AudioBuffer<float> buf (2, 2048);
        buf.clear();
        buf.setSample (0, 0, 1.0f);
        buf.setSample (1, 0, 1.0f);

        // Deixa os parâmetros suavizados chegarem no alvo
        juce::AudioBuffer<float> warm (2, 4096);
        warm.clear();
        d.process (warm);
        d.reset();

        d.process (buf);
        const int expected = (int) (0.010 * sr);
        check (std::abs (buf.getSample (0, expected) - 1.0f) < 0.05f, "eco aparece em 10 ms");
    }

    constexpr double twoPi = 2.0 * juce::MathConstants<double>::pi;

    // Tons de 110 Hz a 3 kHz com envelope decrescente; amostrado na taxa pedida (analítico, sem reamostrar).
    std::vector<float> makeRichSignal (int n, double sr, double amp = 0.3, double decay = 2.0)
    {
        std::vector<float> x ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr;
            x[(size_t) i] = (float) (amp * std::exp (-decay * t)
                                     * (std::sin (twoPi * 110.0 * t) + 0.5 * std::sin (twoPi * 330.0 * t)
                                        + 0.3 * std::sin (twoPi * 1500.0 * t) + 0.2 * std::sin (twoPi * 3000.0 * t)));
        }
        return x;
    }

    // Processa em blocos de tamanhos variáveis (ciclo fixo, determinístico).
    void processVariableBlocks (NamAmp& amp, std::vector<float>& x)
    {
        static const int sizes[] = { 256, 100, 37, 256, 1, 200, 64 };
        int pos = 0, i = 0;
        while (pos < (int) x.size())
        {
            const int n = juce::jmin (sizes[i++ % 7], (int) x.size() - pos);
            amp.process (x.data() + pos, n);
            pos += n;
        }
    }

    float errorDb (const std::vector<float>& test, int testOffset, const std::vector<float>& ref, int from, int to)
    {
        double e = 0.0, r = 0.0;
        for (int n = from; n < to; ++n)
        {
            const double d = (double) test[(size_t) (n + testOffset)] - (double) ref[(size_t) n];
            e += d * d;
            r += (double) ref[(size_t) n] * ref[(size_t) n];
        }
        return (float) (10.0 * std::log10 (e / r + 1.0e-30));
    }

    std::vector<float> resampleAll (const std::vector<float>& x, double inRate, double outRate)
    {
        Resampler r;
        r.prepare (inRate, outRate, 256);
        std::vector<float> out (x.size() * 2 + 64);
        int produced = 0;
        for (size_t pos = 0; pos < x.size(); pos += 256)
            produced += r.process (x.data() + pos, (int) std::min<size_t> (256, x.size() - pos),
                                   out.data() + produced, (int) out.size() - produced);
        out.resize ((size_t) produced);
        return out;
    }

    void testResampler()
    {
        std::cout << "Reamostrador" << std::endl;
        struct Case { double in, out; };
        for (auto c : { Case { 44100.0, 48000.0 }, Case { 48000.0, 44100.0 }, Case { 96000.0, 48000.0 }, Case { 48000.0, 96000.0 } })
        {
            const int n = (int) c.in;   // 1 s
            const auto x = makeRichSignal (n, c.in, 0.5, 0.0);
            const auto y = resampleAll (x, c.in, c.out);
            const auto ref = makeRichSignal ((int) y.size(), c.out, 0.5, 0.0);   // mesmo sinal analítico na taxa nova
            const float err = errorDb (y, 0, ref, 500, (int) y.size() - 500);
            check (err < -60.0f, juce::String (c.in / 1000.0, 1) + " -> " + juce::String (c.out / 1000.0, 1)
                                     + " kHz: erro " + juce::String (err, 1) + " dB (< -60)");
        }

        // Saída por bloco nunca passa do limite anunciado
        Resampler r;
        r.prepare (96000.0, 48000.0, 512);
        std::vector<float> in (512, 0.1f), out ((size_t) r.maxOutputFor (512));
        bool within = true;
        for (int i = 0; i < 20; ++i)
            within &= r.process (in.data(), 512, out.data(), (int) out.size()) <= r.maxOutputFor (512);
        check (within, "saída por bloco dentro de maxOutputFor"_u);
    }

    void testNamResampling (const juce::File& file)
    {
        std::cout << "Reamostragem NAM: " << file.getFileName() << " (host 44,1 kHz, captura 48 kHz)" << std::endl;

        constexpr int total = 48000;
        const auto x48 = makeRichSignal (total, 48000.0);
        const auto x44 = makeRichSignal ((int) (total * 44100.0 / 48000.0), 44100.0);

        // Referência: renderização nativa a 48 kHz, depois reamostrada para 44,1 kHz.
        NamAmp native;
        native.prepare (48000.0, 256);
        native.setNormalizeLoudness (false);
        check (native.loadModel (file).isEmpty(), "captura carregada (48 kHz)");
        auto y48 = x48;
        for (int pos = 0; pos < total; pos += 256)
            native.process (y48.data() + pos, juce::jmin (256, total - pos));
        check (native.getLatencySamples() == 0, "host a 48 kHz: sem latência extra"_u);
        const auto ref = resampleAll (y48, 48000.0, 44100.0);

        NamAmp amp;
        amp.prepare (44100.0, 256);
        amp.setNormalizeLoudness (false);
        check (amp.loadModel (file).isEmpty(), "captura carregada (44,1 kHz)");
        auto y44 = x44;
        processVariableBlocks (amp, y44);
        const int latency = amp.getLatencySamples();
        check (latency > 0 && latency < 200, "latência informada: "_u + juce::String (latency) + " amostras ("
                                                  + juce::String (1000.0 * latency / 44100.0, 2) + " ms)");
        check (allFinite (y44), "saída sem NaN/Inf"_u);

        const int to = (int) y44.size() - latency - 1;
        const float err = errorDb (y44, latency, ref, 4000, juce::jmin (to, (int) ref.size()));
        check (err < -40.0f, "erro vs. 48 kHz nativo: " + juce::String (err, 1) + " dB (< -40)");
        const float errOff = errorDb (y44, latency + 1, ref, 4000, juce::jmin (to - 1, (int) ref.size()));
        check (errOff > -50.0f, "o teste enxerga 1 amostra de desalinhamento ("_u + juce::String (errOff, 1) + " dB)");

        // Bloco maior que o preparado: não mexe no sinal nem estoura memória
        std::vector<float> big (1024, 0.25f);
        amp.process (big.data(), 1024);
        check (std::all_of (big.begin(), big.end(), [] (float v) { return v == 0.25f; }), "bloco maior que o máximo passa intacto"_u);
    }

    void testNoResamplingWhenRatesMatch (const juce::File& file)
    {
        std::cout << "Sem reamostragem com taxas iguais: " << file.getFileName() << std::endl;

        constexpr int total = 24000;
        const auto input = makeRichSignal (total, 48000.0);

        // O que o NamAmp fazia antes: rede direto, bloco a bloco.
        auto direct = nam::get_dsp (std::filesystem::path (file.getFullPathName().toStdString()));
        direct->Reset (48000.0, 256);
        auto expected = input;
        std::vector<float> tmp (256);
        for (int pos = 0; pos < total; pos += 256)
        {
            const int n = juce::jmin (256, total - pos);
            float* in[]  = { expected.data() + pos };
            float* out[] = { tmp.data() };
            direct->process (in, out, n);
            std::copy (tmp.begin(), tmp.begin() + n, expected.begin() + pos);
        }

        NamAmp amp;
        amp.prepare (48000.0, 256);
        amp.setNormalizeLoudness (false);
        check (amp.loadModel (file).isEmpty(), "captura carregada");
        auto y = input;
        for (int pos = 0; pos < total; pos += 256)
            amp.process (y.data() + pos, juce::jmin (256, total - pos));

        check (y == expected, "saída idêntica (bit a bit) à da rede direta"_u);
        check (amp.getLatencySamples() == 0, "latência 0"_u);
    }

    // Nível RMS (dB) da saída para um tom estacionário, sem o trecho inicial.
    float outputLevelDb (const juce::File& file, bool normalize)
    {
        constexpr double sr = 48000.0;
        constexpr int total = 96000;
        std::vector<float> x ((size_t) total);
        for (int i = 0; i < total; ++i)
            x[(size_t) i] = (float) (0.1 * (std::sin (twoPi * 110.0 * i / sr) + 0.5 * std::sin (twoPi * 330.0 * i / sr)));

        NamAmp amp;
        amp.prepare (sr, 256);
        amp.setNormalizeLoudness (normalize);
        amp.loadModel (file);
        for (int pos = 0; pos < total; pos += 256)
            amp.process (x.data() + pos, juce::jmin (256, total - pos));

        return juce::Decibels::gainToDecibels (rms (std::vector<float> (x.begin() + total / 2, x.end())));
    }

    // Duas capturas com loudness diferente. Nenhum par dos example_models serve (o metadado deles não
    // acompanha o nível real com sinais de teste), então criamos uma cópia temporária do wavenet.nam
    // com o último peso (head_scale, 0,02) 4x menor (-12,04 dB reais na saída) e o loudness do metadado
    // ajustado na mesma medida.
    void testLoudness (const juce::File& dir)
    {
        std::cout << "Normalizacao de volume" << std::endl;

        const auto loud = dir.getChildFile ("wavenet.nam");   // loudness -20,02 dB no metadado
        auto text = loud.loadFileAsString();
        const bool patched = text.contains ("0.019999999552965164]") && text.contains ("\"loudness\": -20.020729064941406");
        check (patched, "metadado do wavenet.nam localizado para a cópia temporária"_u);
        if (! patched)
            return;

        const auto quiet = testTemp().getChildFile ("timbrex_quiet.nam");
        quiet.replaceWithText (text.replace ("0.019999999552965164]", "0.004999999888241291]")
                                   .replace ("\"loudness\": -20.020729064941406", "\"loudness\": -32.061929064941406"));

        const float rawDiff  = outputLevelDb (loud, false) - outputLevelDb (quiet, false);
        const float normDiff = outputLevelDb (loud, true)  - outputLevelDb (quiet, true);
        check (rawDiff > 10.0f, "sem normalizar as capturas diferem " + juce::String (rawDiff, 2) + " dB (> 10)");
        check (std::abs (normDiff) < 2.0f, "normalizadas diferem " + juce::String (normDiff, 2) + " dB (< 2)");
        quiet.deleteFile();

        // Sem metadado de loudness, não ajusta: nível idêntico com a opção ligada ou desligada
        const auto noMeta = dir.getChildFile ("wavenet_a1_standard.nam");
        check (std::abs (outputLevelDb (noMeta, true) - outputLevelDb (noMeta, false)) < 0.001f,
               "sem metadado o volume não muda"_u);

        // Ligar a opção no meio do sinal (+20 dB no lstm.nam) não pode gerar degrau
        const auto lstm = dir.getChildFile ("lstm.nam");
        constexpr double sr = 48000.0;
        constexpr int total = 48000, toggleAt = 24576;
        std::vector<float> x ((size_t) total);
        for (int i = 0; i < total; ++i)
            x[(size_t) i] = (float) (0.1 * std::sin (twoPi * 110.0 * i / sr));

        NamAmp amp;
        amp.prepare (sr, 256);
        amp.setNormalizeLoudness (false);
        amp.loadModel (lstm);
        for (int pos = 0; pos < total; pos += 256)
        {
            if (pos == toggleAt)
                amp.setNormalizeLoudness (true);
            amp.process (x.data() + pos, juce::jmin (256, total - pos));
        }

        auto maxStep = [&x] (int from, int to)
        {
            float m = 0.0f;
            for (int i = from; i < to; ++i)
                m = juce::jmax (m, std::abs (x[(size_t) i] - x[(size_t) i - 1]));
            return m;
        };
        const float steady = maxStep (total - 4800, total);      // já no ganho final
        const float around = maxStep (toggleAt - 10, toggleAt + 2400);
        check (around <= steady * 1.2f, "ligar a normalização não gera degrau (maior salto "_u
                                            + juce::String (around, 4) + " vs " + juce::String (steady, 4) + " em regime)");
    }
    // TBX-105 ----------------------------------------------------------------
    std::vector<float> makeSine (int n, double sr, double hz, double phase = 0.0, double harmonic2 = 0.0, double harmonic3 = 0.0)
    {
        std::vector<float> x ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            const double w = twoPi * hz * i / sr + phase;
            x[(size_t) i] = (float) (0.5 * std::sin (w) + harmonic2 * std::sin (2.0 * w + 0.7) + harmonic3 * std::sin (3.0 * w + 1.9));
        }
        return x;
    }

    double centsBetween (double measured, double expected) { return 1200.0 * std::log2 (measured / expected); }

    void testYin()
    {
        std::cout << "Afinador: YIN" << std::endl;
        const double freqs[] = { 82.41, 87.31, 98.0, 110.0, 130.81, 146.83, 196.0, 246.94, 329.63, 440.0, 659.26, 880.0, 1000.0 };
        for (double sr : { 44100.0, 48000.0 })
        {
            YinDetector yin;
            yin.prepare (sr);
            double worst = 0.0;
            double worstHz = 0.0;
            for (double hz : freqs)
                for (double phase : { 0.0, 1.3 })
                {
                    const auto x = makeSine (yin.getFrameSize(), sr, hz, phase);
                    const double err = std::abs (centsBetween (yin.detect (x.data()), hz));
                    if (err > worst) { worst = err; worstHz = hz; }
                }
            check (worst <= 1.0, juce::String (sr / 1000.0, 1) + " kHz, senos de 82 a 1000 Hz: pior erro "
                                     + juce::String (worst, 3) + " cents em " + juce::String (worstHz, 2) + " Hz (<= 1)");

            // Com harmônicos (fundamental mais fraca que o 2º harmônico), ainda acha a fundamental
            const auto rich = makeSine (yin.getFrameSize(), sr, 82.41, 0.4, 0.35, 0.25);
            const double richErr = std::abs (centsBetween (yin.detect (rich.data()), 82.41));
            check (richErr <= 3.0, juce::String (sr / 1000.0, 1) + " kHz, 82,41 Hz com harmônicos: erro "_u + juce::String (richErr, 3) + " cents (<= 3)");

            const std::vector<float> silence ((size_t) yin.getFrameSize(), 0.0f);
            check (yin.detect (silence.data()) == 0.0f, juce::String (sr / 1000.0, 1) + " kHz, silêncio: sem tom"_u);
        }

        // Custo: uma análise sobre sinal de guitarra grave (pior caso: janela e faixa de lags maiores)
        YinDetector yin;
        yin.prepare (48000.0);
        const auto x = makeSine (yin.getFrameSize(), 48000.0, 82.41, 0.0, 0.3, 0.2);
        constexpr int runs = 200;
        const auto t0 = std::chrono::steady_clock::now();
        float sink = 0.0f;
        for (int i = 0; i < runs; ++i)
            sink += yin.detect (x.data());
        const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count() / runs;
        std::cout << "  custo: " << juce::String (ms, 3) << " ms por análise a 48 kHz (a ~33 por segundo = "_u.toRawUTF8()
                  << juce::String (ms * 33.0 / 10.0, 2) << "% de um núcleo)" << (sink < 0 ? "!" : "") << std::endl;
        check (ms < 10.0, "análise abaixo de 10 ms (folga para máquina carregada; o custo real está na linha acima)"_u);

        const auto a4 = Tuner::readingFromFrequency (440.0f);
        check (a4.valid && a4.midiNote == 69 && std::string (a4.noteName) == "A" && a4.octave == 4 && std::abs (a4.cents) < 0.01f, "440 Hz = A4, 0 cents");
        const auto e2 = Tuner::readingFromFrequency (82.41f);
        check (std::string (e2.noteName) == "E" && e2.octave == 2 && std::abs (e2.cents) < 1.0f, "82,41 Hz = E2"_u);
        const auto sharp = Tuner::readingFromFrequency (110.0f * (float) std::pow (2.0, 20.0 / 1200.0));
        check (std::string (sharp.noteName) == "A" && std::abs (sharp.cents - 20.0f) < 0.1f, "A2 +20 cents"_u);
        check (! Tuner::readingFromFrequency (0.0f).valid, "frequência 0 = sem leitura"_u);
    }

    void testTunerThread()
    {
        std::cout << "Afinador: thread, FIFO e silenciar" << std::endl;
        constexpr double sr = 48000.0;
        constexpr int block = 128;

        Tuner tuner;
        tuner.prepare (sr, block);

        // Fechado: a thread de áudio não copia nada e a leitura fica vazia
        const auto x = makeSine (block * 600, sr, 110.0, 0.0, 0.3, 0.2);
        for (int b = 0; b < 100; ++b)
            tuner.push (x.data() + b * block, block);
        check (! tuner.getReading().valid, "afinador fechado: sem leitura"_u);

        // Aberto, alimentado em ritmo de tempo real até haver leitura (no mínimo 600 blocos; limite folgado
        // para máquina carregada). 600 blocos = 176 ciclos exatos de 110 Hz: repetir o trecho não tem emenda.
        tuner.setActive (true);
        for (int b = 0; b < 5000 && ! (b >= 600 && tuner.getReading().valid); ++b)
        {
            tuner.push (x.data() + (b % 600) * block, block);
            juce::Thread::sleep (2);
        }
        auto r = tuner.getReading();
        check (r.valid && std::abs (centsBetween (r.frequency, 110.0)) <= 1.0,
              "110 Hz pelo FIFO e thread: " + juce::String (r.frequency, 2) + " Hz, "_u + juce::String (r.cents, 2) + " cents");

        // Estouro do FIFO (thread parada por muito tempo) não pode travar nem corromper
        for (int b = 0; b < 600; ++b)
            tuner.push (x.data() + b * block, block);

        // Sinal some: a leitura é apagada
        const std::vector<float> silence (block, 0.0f);
        for (int b = 0; b < 5000 && tuner.getReading().valid; ++b)
        {
            tuner.push (silence.data(), block);
            juce::Thread::sleep (2);
        }
        check (! tuner.getReading().valid, "silêncio apaga a leitura"_u);
        tuner.setActive (false);

        // Silenciar com rampa: 20 ms, sem degrau
        Tuner t2;
        t2.prepare (sr, block);
        juce::AudioBuffer<float> buf (2, block);
        float last = 1.0f, maxStep = 0.0f, lo = 1.0f, hi = 0.0f;
        auto run = [&] (int blocks, bool mute)
        {
            for (int b = 0; b < blocks; ++b)
            {
                for (int ch = 0; ch < 2; ++ch)
                    juce::FloatVectorOperations::fill (buf.getWritePointer (ch), 1.0f, block);
                t2.applyOutputMute (buf, mute);
                for (int i = 0; i < block; ++i)
                {
                    const float v = buf.getSample (0, i);
                    maxStep = juce::jmax (maxStep, std::abs (v - last));
                    last = v;
                    lo = juce::jmin (lo, v); hi = juce::jmax (hi, v);
                }
            }
        };
        run (10, true);
        check (last == 1.0f && maxStep == 0.0f, "afinador fechado: saída intacta"_u);
        t2.setActive (true);
        run (20, true);
        const float step = maxStep;
        check (last == 0.0f && step <= 1.5f / (0.02f * (float) sr) && lo >= 0.0f,
              "abrir silencia com rampa: maior salto " + juce::String (step, 5) + ", final " + juce::String (last, 2));
        maxStep = 0.0f;
        run (20, false);
        check (last == 1.0f && maxStep <= 1.5f / (0.02f * (float) sr), "desligar a opção volta com rampa (maior salto "_u + juce::String (maxStep, 5) + ")");
        maxStep = 0.0f;
        run (20, true);
        t2.setActive (false);
        run (20, true);
        check (last == 1.0f && hi <= 1.0f, "fechar o afinador volta o som"_u);
    }

    // TBX-202 ----------------------------------------------------------------
    // IR sintética (ruído com decaimento exponencial), gravada num .wav temporário.
    juce::File makeTestIr (int length = 2048)
    {
        const auto file = testTemp().getChildFile (length == 2048 ? juce::String ("timbrex_test_ir.wav") : "timbrex_test_ir_" + juce::String (length) + ".wav");
        file.deleteFile();
        juce::AudioBuffer<float> ir (1, length);
        juce::Random rng (42);
        for (int i = 0; i < ir.getNumSamples(); ++i)
            ir.setSample (0, i, (rng.nextFloat() * 2.0f - 1.0f) * std::exp (-i / (300.0f * (float) length / 2048.0f)));   // decai até ~-60 dB no fim (o Trim não corta)
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        if (auto out = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24)))
            out->writeFromAudioSampleBuffer (ir, 0, ir.getNumSamples());
        return file;
    }

    /** Como a automação do host: muda o que soa, sem ser uma edição da cena. */
    void automate (TimbrexProcessor& proc, const juce::String& id, float value)
    {
        auto* p = proc.apvts.getParameter (id);
        if (p == nullptr) { check (false, "parâmetro existe: "_u + id); return; }
        p->setValueNotifyingHost (p->convertTo0to1 (value));
    }

    /** Como a interface: um gesto (edição da cena e passo de desfazer). */
    void setParam (TimbrexProcessor& proc, const juce::String& id, float value)
    {
        if (auto* p = proc.apvts.getParameter (id)) p->beginChangeGesture();
        automate (proc, id, value);
        if (auto* p = proc.apvts.getParameter (id)) p->endChangeGesture();
    }

    float param (TimbrexProcessor& proc, const juce::String& id) { return proc.apvts.getRawParameterValue (id)->load(); }
    bool near (float a, float b) { return std::abs (a - b) < 1.0e-4f; }   // a faixa do parâmetro arredonda o valor

    using Stereo = std::array<std::vector<float>, 2>;

    // Cópia fiel do processBlock da cadeia fixa (M0/M1, antes do TBX-202), com os mesmos objetos de DSP.
    // TBX-408/TBX-415: o reverb trocou do Freeverb para o FdnReverb e depois para o Reverb de referência; o estado antigo
    // vira o bloco Room, e a cópia usa o mesmo Reverb (Room, pré-delay 0), então a ordem, os parâmetros e o mix continuam
    // conferidos bit a bit. O som do reverb é testado em EffectsTestsC.
    // Os valores vêm dos parâmetros do processor testado (já arredondados pela faixa de cada um).
    struct FixedChainValues { float inDb, gateDb, delayTime, delayFb, delayMix, revSize, revDamp, revMix, outDb; bool normalize; };

    Stereo renderFixedChain (const FixedChainValues& v, const juce::File& nam, const juce::File& irFile,
                             const std::vector<float>& input, double sr, int block, bool loadBeforePrepare)
    {
        const juce::dsp::ProcessSpec mono { sr, (juce::uint32) block, 1 }, stereo { sr, (juce::uint32) block, 2 };
        juce::dsp::Gain<float> inGain, outGain;
        juce::dsp::NoiseGate<float> gate;
        NamAmp amp;
        juce::dsp::Convolution cab;
        Delay delay;
        Reverb reverb (Reverb::Type::room);

        auto loadFiles = [&]
        {
            amp.loadModel (nam);
            cab.loadImpulseResponse (irFile, juce::dsp::Convolution::Stereo::no, juce::dsp::Convolution::Trim::yes, 0,
                                     juce::dsp::Convolution::Normalise::yes);
            juce::Thread::sleep (300);   // a IR é montada numa thread do JUCE
        };
        if (loadBeforePrepare)   // o Convolution instala a IR já no prepare (sem a rampa de troca)
            loadFiles();

        inGain.prepare (mono); inGain.setRampDurationSeconds (0.02);
        gate.prepare (mono); gate.setRatio (10.0f); gate.setAttack (1.0f); gate.setRelease (80.0f);
        amp.prepare (sr, block);
        cab.prepare (mono);
        delay.prepare (stereo);
        reverb.prepare (stereo);
        outGain.prepare (stereo); outGain.setRampDurationSeconds (0.02);

        if (! loadBeforePrepare)
            loadFiles();

        Stereo out { input, std::vector<float> (input.size()) };
        juce::AudioBuffer<float> buffer (2, block);
        for (int pos = 0; pos < (int) input.size(); pos += block)
        {
            const int n = juce::jmin (block, (int) input.size() - pos);
            buffer.setSize (2, n, false, false, true);
            buffer.copyFrom (0, 0, input.data() + pos, n);
            buffer.clear (1, 0, n);

            float* monoData = buffer.getWritePointer (0);
            juce::dsp::AudioBlock<float> monoBlock (&monoData, 1, (size_t) n);
            juce::dsp::ProcessContextReplacing<float> monoCtx (monoBlock);
            inGain.setGainDecibels (v.inDb);
            inGain.process (monoCtx);
            gate.setThreshold (v.gateDb);
            gate.process (monoCtx);
            amp.setNormalizeLoudness (v.normalize);
            amp.process (monoData, n);
            cab.process (monoCtx);
            buffer.copyFrom (1, 0, buffer, 0, 0, n);

            juce::dsp::AudioBlock<float> outBlock (buffer);
            juce::dsp::ProcessContextReplacing<float> outCtx (outBlock);
            delay.setParameters (v.delayTime, v.delayFb, v.delayMix);
            delay.process (buffer);
            reverb.setLowDamp (Reverb::defaultLowDamp);   // pré-delay, Low Damp e Mod padrão (o estado antigo não tem)
            reverb.setMod (false);
            reverb.setSize (v.revSize);
            reverb.setDamping (v.revDamp);
            reverb.setPreDelay (0.0f);
            reverb.setMix (v.revMix);
            reverb.process (outCtx);
            outGain.setGainDecibels (v.outDb);
            outGain.process (outCtx);

            for (int ch = 0; ch < 2; ++ch)
                std::copy (buffer.getReadPointer (ch), buffer.getReadPointer (ch) + n, out[(size_t) ch].begin() + pos);
        }
        return out;
    }

    Stereo renderProcessor (TimbrexProcessor& proc, const std::vector<float>& input, int block)
    {
        Stereo out { input, std::vector<float> (input.size()) };
        juce::AudioBuffer<float> buffer (2, block);
        juce::MidiBuffer midi;
        for (int pos = 0; pos < (int) input.size(); pos += block)
        {
            const int n = juce::jmin (block, (int) input.size() - pos);
            buffer.setSize (2, n, false, false, true);
            buffer.copyFrom (0, 0, input.data() + pos, n);
            buffer.clear (1, 0, n);
            proc.processBlock (buffer, midi);
            for (int ch = 0; ch < 2; ++ch)
                std::copy (buffer.getReadPointer (ch), buffer.getReadPointer (ch) + n, out[(size_t) ch].begin() + pos);
        }
        return out;
    }

    // Estado salvo pelo M0/M1 (XML do APVTS com os ids antigos), como o getStateInformation antigo gravava.
    juce::MemoryBlock makeLegacyState (const juce::File& nam, const juce::File& ir)
    {
        juce::XmlElement xml ("Timbrex");
        xml.setAttribute ("namPath", nam.getFullPathName());
        xml.setAttribute ("irPath", ir.getFullPathName());
        for (const auto& [id, value] : std::initializer_list<std::pair<const char*, float>> {
                 { "inputGain", 3.0f }, { "gateThreshold", -60.0f }, { "ampBypass", 0.0f }, { "cabBypass", 0.0f },
                 { "normalizeLoudness", 1.0f }, { "delayTime", 250.0f }, { "delayFeedback", 0.4f }, { "delayMix", 0.3f },
                 { "reverbSize", 0.6f }, { "reverbDamping", 0.3f }, { "reverbMix", 0.25f }, { "outputGain", -3.0f }, { "tunerMute", 1.0f } })
        {
            auto* p = xml.createNewChildElement ("PARAM");
            p->setAttribute ("id", id);
            p->setAttribute ("value", value);
        }
        juce::MemoryBlock data;
        juce::AudioProcessor::copyXmlToBinary (xml, data);
        return data;
    }

    // TBX-202: a cadeia de blocos padrão soa bit a bit igual à cadeia fixa. Com `legacyState`, os valores e
    // os arquivos chegam por um estado salvo pelo M0/M1 (ADR-004 §5: "o som do projeto antigo fica igual").
    void testChainMatchesFixedChain (const juce::File& nam, bool legacyState)
    {
        std::cout << (legacyState ? "Estado antigo convertido = cadeia fixa (ADR-004 §5)" : "Cadeia de blocos = cadeia fixa (TBX-202)") << std::endl;
        constexpr double sr = 48000.0;
        constexpr int block = 128;
        const auto irFile = makeTestIr();

        TimbrexProcessor proc;
        if (legacyState)   // como o host faz ao abrir o projeto: estado antes do prepareToPlay
        {
            const auto data = makeLegacyState (nam, irFile);
            proc.setStateInformation (data.getData(), (int) data.getSize());
            check (proc.getBlockFile ("amp1") == nam && proc.getBlockFile ("cab1") == irFile, "arquivos do estado antigo carregados");
        }
        proc.prepareToPlay (sr, block);
        if (! legacyState)   // mesmos valores pelos ids novos
        {
            setParam (proc, ParamIDs::inputGain, 3.0f);
            setParam (proc, "gate1.threshold", -60.0f);
            setParam (proc, "delay1.time", 250.0f);
            setParam (proc, "delay1.feedback", 0.4f);
            setParam (proc, "delay1.mix", 0.3f);
            setParam (proc, "room1.size", 0.6f);
            setParam (proc, "room1.damping", 0.3f);
            setParam (proc, "room1.mix", 0.25f);
            setParam (proc, ParamIDs::outputGain, -3.0f);
            check (proc.loadBlockFile ("amp1", nam).isEmpty() && proc.loadBlockFile ("cab1", irFile).isEmpty(), "captura e IR carregadas");
        }
        juce::Thread::sleep (300);

        const FixedChainValues v { param (proc, ParamIDs::inputGain), param (proc, "gate1.threshold"),
                                   param (proc, "delay1.time"), param (proc, "delay1.feedback"),
                                   param (proc, "delay1.mix"), param (proc, "room1.size"),
                                   param (proc, "room1.damping"), param (proc, "room1.mix"),
                                   param (proc, ParamIDs::outputGain), param (proc, "amp1.normalize") > 0.5f };
        check (near (v.delayMix, 0.3f) && near (v.gateDb, -60.0f) && near (v.outDb, -3.0f), "valores aplicados (delay mix 0,3, gate -60 dB, saída -3 dB)"_u);

        const auto input = makeRichSignal (96000, sr, 0.3, 1.0);
        const auto expected = renderFixedChain (v, nam, irFile, input, sr, block, legacyState);
        const auto actual = renderProcessor (proc, input, block);

        check (allFinite (actual[0]) && rms (actual[0]) > 1.0e-4f, "saída finita e com sinal"_u);
        check (actual[0] == expected[0] && actual[1] == expected[1], "saída idêntica (bit a bit) à da cadeia fixa, L e R"_u);
        irFile.deleteFile();
    }

    // Maior salto entre amostras vizinhas em [from, to).
    float maxStep (const std::vector<float>& x, int from, int to)
    {
        float m = 0.0f;
        for (int i = juce::jmax (1, from); i < to; ++i)
            m = juce::jmax (m, std::abs (x[(size_t) i] - x[(size_t) i - 1]));
        return m;
    }

    // NamAmp: troca sem trava (achados da revisão do M1) ------------------------------------
    void testNamAmpSwap (const juce::File& dir)
    {
        std::cout << "NamAmp: troca, prepare e latencia" << std::endl;
        const auto wavenet = dir.getChildFile ("wavenet.nam");   // captura de 48 kHz
        const auto x = makeRichSignal (22050, 44100.0);
        auto render = [&x] (NamAmp& amp)
        {
            auto y = x;
            for (int pos = 0; pos < (int) y.size(); pos += 256)
                amp.process (y.data() + pos, juce::jmin (256, (int) y.size() - pos));
            return y;
        };

        NamAmp fresh;   // referência: preparado a 44,1 kHz antes de carregar
        fresh.prepare (44100.0, 256);
        fresh.loadModel (wavenet);
        const auto ref = render (fresh);
        check (fresh.getLatencySamples() > 0, "referência a 44,1 kHz reamostra (latência "_u + juce::String (fresh.getLatencySamples()) + ")");

        NamAmp a;   // carregada a 48 kHz e tocando; o host muda para 44,1 kHz
        a.prepare (48000.0, 256);
        a.loadModel (wavenet);
        auto tmp = x;
        a.process (tmp.data(), 256);
        a.prepare (44100.0, 256);
        check (a.getLatencySamples() == fresh.getLatencySamples(), "prepare() com taxa nova depois de loadModel: latência atualizada"_u);
        // Igualdade por dB, não bit a bit: a rede é resetada duas vezes (48 -> 44,1 kHz) em vez de uma,
        // e isso pode diferir no último bit entre compiladores (GCC vs Clang), sem efeito audível.
        const auto rendA = render (a);
        const float errA = errorDb (rendA, 0, ref, 0, (int) ref.size());
        check (errA < -80.0f, "prepare() com taxa nova depois de loadModel: saída igual à de carregar já em 44,1 kHz ("_u + juce::String (errA, 1) + " dB)");

        NamAmp b;   // o host muda a taxa antes de a thread de áudio pegar o modelo pendente
        b.prepare (48000.0, 256);
        b.loadModel (wavenet);
        b.prepare (44100.0, 256);
        const auto rendB = render (b);
        const float errB = errorDb (rendB, 0, ref, 0, (int) ref.size());
        check (errB < -80.0f, "prepare() com modelo ainda pendente: refeito na taxa nova ("_u + juce::String (errB, 1) + " dB)");

        a.clearModel();
        a.releaseRetiredModels();
        tmp = x;
        a.process (tmp.data(), 256);
        check (a.getLatencySamples() == 0 && ! a.hasModel(), "clearModel zera a latência"_u);
        check (std::equal (tmp.begin(), tmp.begin() + 256, x.begin()), "sem modelo o sinal passa limpo"_u);

        // Troca A -> B com loudness diferente: o ganho de normalização faz rampa (50 ms), sem degrau.
        // B é o mesmo wavenet com o metadado de loudness 12 dB mais baixo; o ganho aplicado é saída(ligada) / saída(desligada).
        const auto text = wavenet.loadFileAsString();
        check (text.contains ("\"loudness\": -20.020729064941406"), "metadado do wavenet.nam localizado"_u);
        const auto quieter = testTemp().getChildFile ("timbrex_loud_b.nam");
        quieter.replaceWithText (text.replace ("\"loudness\": -20.020729064941406", "\"loudness\": -32.020729064941406"));

        constexpr double sr = 48000.0;
        constexpr int total = 48000, switchAt = 24064;
        std::vector<float> on ((size_t) total), off;
        for (int i = 0; i < total; ++i)
            on[(size_t) i] = (float) (0.1 * std::sin (twoPi * 110.0 * i / sr));
        off = on;

        NamAmp normOn, normOff;
        for (auto* amp : { &normOn, &normOff })
        {
            amp->prepare (sr, 256);
            amp->setNormalizeLoudness (amp == &normOn);
            amp->loadModel (wavenet);
        }
        for (int pos = 0; pos < total; pos += 256)
        {
            const int n = juce::jmin (256, total - pos);   // 48000 não é múltiplo de 256: o último bloco é menor
            if (pos == switchAt)
                for (auto* amp : { &normOn, &normOff })
                {
                    amp->releaseRetiredModels();
                    amp->loadModel (quieter);
                }
            normOn.process (on.data() + pos, n);
            normOff.process (off.data() + pos, n);
        }
        quieter.deleteFile();

        const float gA = juce::Decibels::decibelsToGain (-18.0f + 20.020729f), gB = juce::Decibels::decibelsToGain (-18.0f + 32.020729f);
        float maxDelta = 0.0f, prev = 0.0f, before = 0.0f, after = 0.0f;
        bool hasPrev = false;
        for (int i = 0; i < total; ++i)
        {
            if (std::abs (off[(size_t) i]) < 1.0e-3f) { hasPrev = false; continue; }
            const float g = on[(size_t) i] / off[(size_t) i];
            if (hasPrev) maxDelta = juce::jmax (maxDelta, std::abs (g - prev));
            prev = g; hasPrev = true;
            if (i < switchAt) before = g;
            after = g;
        }
        const float rampStep = (gB - gA) / (0.05f * (float) sr);
        check (std::abs (before - gA) < 0.01f * gA && std::abs (after - gB) < 0.01f * gB,
               "ganho vai de "_u + juce::String (before, 3) + " (A) a " + juce::String (after, 3) + " (B)");
        check (maxDelta <= 2.0f * rampStep, "troca A -> B em rampa: maior passo do ganho "_u + juce::String (maxDelta, 5)
                                                + " (rampa de 50 ms = " + juce::String (rampStep, 5) + " por amostra)");
    }

    // TBX-203 -----------------------------------------------------------------------------
    // Uma thread de áudio simulada roda a cadeia sem parar enquanto a "interface" publica 1.000 cadeias
    // aleatórias, liga/desliga blocos e recarrega a captura. Nada depende de tempo: no fim, o áudio roda
    // até adotar a última cadeia publicada.
    void testChainStress (const juce::File& nam)
    {
        std::cout << "Cadeia: 1.000 trocas com o audio rodando (TBX-203)" << std::endl;
        AllocCounter::active = true;
        int* volatile probe = new int (1);   // volatile: o compilador não pode eliminar o par new/delete
        delete probe;
        AllocCounter::active = false;
        check (AllocCounter::allocs.exchange (0) == 1 && AllocCounter::frees.exchange (0) == 1, "contador de alocações enxerga new/delete"_u);
        constexpr double sr = 44100.0;   // captura de 48 kHz: o amp reamostra e tem latência (exercita processBypassed)
        constexpr int block = 128, swaps = 1000;
        const auto irFile = makeTestIr();

        TimbrexProcessor proc;   // só pelos parâmetros (APVTS); o pool e o runner do teste são próprios
        std::vector<std::unique_ptr<Block>> pool;
        for (const auto& type : blockTypes())
            for (int n = 1; n <= type.maxInstances; ++n)
                pool.push_back (type.create (proc.apvts, type.id + juce::String (n)));

        const juce::dsp::ProcessSpec spec { sr, (juce::uint32) block, 2 };
        for (auto& b : pool)
            b->prepare (spec);
        for (auto& b : pool)
            if (b->id == "amp1") b->loadFile (nam);
            else if (b->id == "cab1") b->loadFile (irFile);
        setParam (proc, "delay1.mix", 0.3f);
        setParam (proc, "room1.mix", 0.3f);

        ChainRunner runner;
        auto first = std::make_unique<Chain>();
        for (auto& b : pool)
            first->blocks[(size_t) first->size++] = b.get();
        runner.publish (std::move (first));
        runner.prepare (spec);

        std::atomic<bool> uiDone { false }, finite { true };
        std::atomic<int> blocksRun { 0 }, adoptions { 0 };
        const uint64_t lastGeneration = 1 + swaps;

        std::thread audio ([&]
        {
            juce::AudioBuffer<float> buffer (2, block), scratch (2, block);
            const auto sine = makeSine (block * 64, sr, 110.0);
            uint64_t seen = runner.getActiveGeneration();
            for (int b = 0; ! uiDone.load() || runner.getActiveGeneration() < lastGeneration; ++b)
            {
                if (uiDone.load() && b > 10000000) break;   // proteção contra laço infinito (vira falha abaixo)
                for (int ch = 0; ch < 2; ++ch)
                    buffer.copyFrom (ch, 0, sine.data() + (b % 64) * block, block);

                AllocCounter::active = true;
                runner.process (buffer, scratch, BlockContext {});
                AllocCounter::active = false;

                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < block; ++i)
                        if (! std::isfinite (buffer.getSample (ch, i))) finite.store (false);
                if (const auto g = runner.getActiveGeneration(); g != seen) { seen = g; ++adoptions; }
                ++blocksRun;
            }
        });

        juce::Random rng (7);
        for (int i = 0; i < swaps; ++i)
        {
            auto chain = std::make_unique<Chain>();
            std::vector<Block*> order;
            for (auto& b : pool)
                if (rng.nextInt (3) != 0) order.push_back (b.get());
            std::shuffle (order.begin(), order.end(), std::mt19937 ((unsigned) i));
            for (auto* b : order)
                chain->blocks[(size_t) chain->size++] = b;

            runner.collectGarbage();
            runner.publish (std::move (chain));
            if (i % 5 != 0)   // 4 em 5 esperam a troca acontecer; a 5ª publica por cima de uma pendente
                while (runner.getActiveGeneration() < (uint64_t) (2 + i))
                    std::this_thread::yield();

            // modos discretos dos efeitos novos mudando com o áudio rodando (sem alocação)
            setParam (proc, "greendrive1.mode", (float) rng.nextInt (2));
            setParam (proc, "chorus2.mode", (float) rng.nextInt (2));
            setParam (proc, "phaser1.stages", (float) rng.nextInt (6));
            setParam (proc, "wah1.mode", (float) rng.nextInt (2));
            setParam (proc, "tremolo1.wave", (float) rng.nextInt (2));
            setParam (proc, "pitch1.shift", (float) (rng.nextInt (49) - 24));          // troca de intervalo no Stretch

            auto& victim = *pool[(size_t) rng.nextInt ((int) pool.size())];
            setParam (proc, victim.id + ".bypass", rng.nextBool() ? 1.0f : 0.0f);

            if (i % 100 == 50)
                for (auto& b : pool)
                    if (b->id == "amp1") { b->releaseRetired(); b->loadFile (nam); }
        }
        uiDone.store (true);
        audio.join();
        runner.collectGarbage();
        for (auto& b : pool)
            b->releaseRetired();
        irFile.deleteFile();

        check (runner.getActiveGeneration() == lastGeneration, "a última cadeia publicada foi adotada ("_u + juce::String (adoptions.load())
                                                                    + " trocas aplicadas em " + juce::String (blocksRun.load()) + " blocos de áudio)");
        check (finite.load(), "saída sempre finita"_u);
        check (AllocCounter::allocs.load() == 0 && AllocCounter::frees.load() == 0,
               "nenhuma alocação/liberação na thread de áudio ("_u + juce::String (AllocCounter::allocs.load()) + " new, "
                   + juce::String (AllocCounter::frees.load()) + " delete)");
        check (runner.getNumHeldChains() == 1, "sem vazamento: só a cadeia ativa continua guardada ("_u + juce::String ((int) runner.getNumHeldChains()) + ")");
    }

    // TBX-204 -----------------------------------------------------------------------------
    juce::AudioProcessorParameter* findParam (TimbrexProcessor& proc, const juce::String& id)
    {
        for (auto* p : proc.getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p); r != nullptr && r->paramID == id)
                return p;
        return nullptr;
    }

    // Renderiza `blocks` blocos de silêncio com um impulso no começo do primeiro (se `impulse`); devolve o canal 0.
    std::vector<float> renderImpulse (TimbrexProcessor& proc, int blocks, bool impulse, int block = 128)
    {
        std::vector<float> in ((size_t) (blocks * block), 0.0f);
        if (impulse) in[0] = 1.0f;
        return renderProcessor (proc, in, block)[0];
    }

    void testParameters()
    {
        std::cout << "Parametros por bloco e automacao (TBX-204)" << std::endl;
        TimbrexProcessor proc;

        const std::pair<const char*, const char*> names[] = {
            { "delay1.time", "Delay 1: Time" }, { "delay2.mix", "Delay 2: Mix" }, { "delay1.feedback", "Delay 1: Feedback" },
            { "amp1.bypass", "Amp 1: Bypass" }, { "amp2.normalize", "Amp 2: Normalize" }, { "amp1.gain", "Amp 1: Output" }, { "cab2.gain", "Cab 2: Volume" },
            { "amp1.input", "Amp 1: Gain" }, { "amp2.bass", "Amp 2: Bass" }, { "amp1.middle", "Amp 1: Middle" }, { "amp1.treble", "Amp 1: Treble" },
            { "amp2.presence", "Amp 2: Presence" }, { "cab1.lowcut", "Cab 1: Low Cut" }, { "cab2.highcut", "Cab 2: High Cut" },
            { "gate1.threshold", "Gate 1: Threshold" }, { "cab2.bypass", "Cab 2: Bypass" }, { "room2.damping", "Room 2: High Damp" }, { "room1.size", "Room 1: Decay" }, { "room1.lowdamp", "Room 1: Low Damp" }, { "room2.mod", "Room 2: Mod" },
            { "vocarecab1.setup", "Vocare Cab 1: Mic Setup" }, { "vocarecab1.voicing", "Vocare Cab 1: Voicing" },
            { "inputGain", "Input Gain" },
        };
        bool namesOk = true;
        for (const auto& [id, name] : names)
        {
            auto* p = findParam (proc, id);
            const bool ok = p != nullptr && p->getName (100) == juce::String::fromUTF8 (name);
            if (! ok) std::cout << "    " << id << " -> " << (p != nullptr ? p->getName (100) : juce::String ("(não existe)"_u)) << std::endl;
            namesOk &= ok;
        }
        check (namesOk, "nomes legíveis no host (\"Delay 1: Time\", \"Cab 2: Bypass\", ...)"_u);

        juce::StringArray ids;
        for (auto* p : proc.getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
                ids.addIfNotAlreadyThere (r->paramID);
        check (ids.size() == proc.getParameters().size() && ids.size() == 897,   // + 20 do Albus Cab (TBX-754: 4 x (bypass + Mic Setup, cortes e Volume)) + 56 do Albus (TBX-713: 4 x (bypass + 8 knobs, Output, Voice, Deep, Bright e Overdrive On)) + 821 anteriores
               juce::String (ids.size()) + " parâmetros com id único (5 globais + 4 instâncias de 34 tipos + 7 da união + 41 do tempo)"_u);

        // TBX-702: as instâncias 3 e 4 entram depois de tudo o que já existia (o índice dos antigos não muda) e com versionHint 3 (ordem do AU)
        bool order = true;
        for (int i = 0; i < 641; ++i)
        {
            auto* p = proc.getParameters()[i];
            const bool added = preset::typeOf (ids[i].upToFirstOccurrenceOf (".", false, false)) != ids[i] && ids[i].contains (".")
                               && ids[i].upToFirstOccurrenceOf (".", false, false).getTrailingIntValue() > 2;
            order = order && added == (i >= 323) && (! added || p->getVersionHint() == 3);
        }
        check (order && ids[321] == ParamIDs::limiter && ids[322] == ParamIDs::limiterMode && ids[323] == "gate3.bypass" && ids[640] == "boost4.gain",
               "instâncias 3 e 4 no fim da lista, versionHint 3; os 323 de antes no mesmo índice (sem o Harmonizer, TBX-744)"_u);
        bool later = ids[641] == "dualdelay1.bypass" && ids[680] == "dualdelay4.highpass" && ids[681] == "mix1.levela" && ids[685] == "mix1.invertb" && ids[686] == "mix1.delaya" && ids[687] == "mix1.delayb" && ids[688] == ParamIDs::tempo && ids[689] == "delay1.sync" && ids[692] == "delay4.sync" && ids[693] == "tremolo1.sync" && ids[694] == "tremolo1.division" && ids[728] == "rotary4.fastdiv" && ids[729] == "dreamer1.bypass" && ids[748] == "dreamer4.gain" && ids[749] == "dreamercab1.bypass" && ids[768] == "dreamercab4.gain" && ids[769] == "vocare1.bypass" && ids[796] == "vocare4.mode" && ids[797] == "vocarecab1.bypass" && ids[820] == "vocarecab4.gain" && ids[821] == "albus1.bypass" && ids[876] == "albus4.odon" && ids[877] == "albuscab1.bypass" && ids[896] == "albuscab4.gain";   // novos parâmetros só entram no fim
        std::set<int> hashes;
        for (int i = 0; i < ids.size(); ++i)
        {
            later = later && (i < 641 ? proc.getParameters()[i]->getVersionHint() < 4 : i >= 729 ? proc.getParameters()[i]->getVersionHint() == 7 : i >= 688 ? proc.getParameters()[i]->getVersionHint() == 6 : i >= 681 ? ids[i].startsWith ("mix1.") && proc.getParameters()[i]->getVersionHint() == 5 : ids[i].startsWith ("dualdelay") && proc.getParameters()[i]->getVersionHint() == 4);
            hashes.insert (ids[i].hashCode() & 0x7fffffff);
        }
        check (later, "Dual Delay, a união dos caminhos, o tempo global e os amps e gabinetes modelados no fim, com versionHint 4, 5, 6 e 7 (a lista do AU também só cresce no fim)"_u);
        check ((int) hashes.size() == ids.size(), "nenhuma colisão no hash do id, que é o número do parâmetro no AU e no VST3"_u);

        {   // TBX-738: o texto que a interface mostra precisa poder ser digitado de volta sem mudar o valor mostrado
            juce::StringArray bad;
            for (auto* p : proc.getParameters())
                if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
                    for (const float normalised : { 0.0f, ranged->getDefaultValue(), 0.2f, 0.5f, 0.8f, 1.0f })
                    {
                        const auto shown = ranged->getText (normalised, 64);
                        const auto back = ranged->getText (ranged->getValueForText (shown), 64);
                        if (back != shown)
                            bad.addIfNotAlreadyThere (ranged->paramID + ": '" + shown + "' -> '" + back + "'");
                    }
            check (bad.isEmpty(), "todo texto de parâmetro, digitado de volta, mantém o valor"_u
                                  + (bad.isEmpty() ? juce::String() : ": " + bad.joinIntoString ("; ")));
        }

        const auto* group = proc.getParameterTree().getGroupsForParameter (findParam (proc, "delay1.time")).getFirst();
        check (group != nullptr && group->getName() == "Delay 1", "pasta \"Delay 1\" no host"_u);

        // Automação: o host guarda o objeto/índice do parâmetro; ele precisa seguir mandando no mesmo delay depois de reordenar.
        constexpr double sr = 48000.0;
        proc.prepareToPlay (sr, 128);
        for (const auto* id : { "gate1", "amp1", "cab1", "room1" })
            proc.removeBlock (id);
        check (proc.addBlock ("delay") == "delay2", "segundo delay = delay2");
        auto* time1 = findParam (proc, "delay1.time");
        auto* mix1 = findParam (proc, "delay1.mix");
        auto* fb1 = findParam (proc, "delay1.feedback");
        auto setNorm = [] (juce::AudioProcessorParameter* p, float v) { p->setValueNotifyingHost (dynamic_cast<juce::RangedAudioParameter*> (p)->convertTo0to1 (v)); };
        setNorm (findParam (proc, ParamIDs::outputGain), 0.0f);
        setNorm (time1, 10.0f);
        setNorm (fb1, 0.0f);
        setNorm (mix1, 0.5f);   // lei do mix: em 50% o original e o eco têm o mesmo nível (em 100% o original sumiria do y[0])

        check (proc.moveBlock ("delay2", 0) && proc.getChain() == juce::StringArray { "delay2", "delay1" }, "reordenado: delay2, delay1");
        renderImpulse (proc, 200, false);   // troca de cadeia e rampas dos parâmetros
        auto y = renderImpulse (proc, 20, true);
        check (std::abs (y[0] - 1.0f) < 1.0e-4f && std::abs (y[480] - 1.0f) < 0.02f && std::abs (y[960]) < 1.0e-4f,
               "depois de reordenar, \"Delay 1: Time\" = 10 ms põe o eco em 10 ms ("_u + juce::String (y[480], 3) + ")");

        setNorm (time1, 20.0f);   // automação chega depois da troca
        renderImpulse (proc, 200, false);
        y = renderImpulse (proc, 20, true);
        check (std::abs (y[480]) < 1.0e-4f && std::abs (y[960] - 1.0f) < 0.02f, "automação de \"Delay 1: Time\" para 20 ms move o eco ("_u + juce::String (y[960], 3) + ")");
    }


    // Ganho de saída do Amp e do Gabinete: knob manual, -24 a +24 dB, padrão 0 dB, suavizado, sem efeito com o bloco desligado.
    // (0 dB igual a antes, bit a bit, já é conferido por testChainMatchesFixedChain.)
    void testOutputGain (const juce::File& nam)
    {
        std::cout << "Ganho de saida do Amp e do Gabinete" << std::endl;
        constexpr double sr = 48000.0;
        constexpr int block = 128;
        const auto irFile = makeTestIr();
        const auto rich = makeRichSignal ((int) sr, sr, 0.3, 1.0);
        auto sine = makeSine ((int) sr, sr, 100.0);
        for (auto& v : sine) v *= 0.4f;   // 0,2 de pico

        // Processor só com o bloco `id`, com a captura/IR carregada e o gain/bypass pedidos (depois do prepare: passam pela rampa).
        auto make = [&] (const juce::String& id, float gainDb, bool bypassed)
        {
            auto p = std::make_unique<TimbrexProcessor>();
            p->prepareToPlay (sr, block);
            for (const auto* other : { "gate1", "amp1", "cab1", "delay1", "room1" })
                if (id != other) p->removeBlock (other);
            check (p->loadBlockFile (id, id == "amp1" ? nam : irFile).isEmpty(), id + ": arquivo carregado");
            setParam (*p, id + ".gain", gainDb);
            setParam (*p, id + ".bypass", bypassed ? 1.0f : 0.0f);
            juce::Thread::sleep (300);
            renderProcessor (*p, std::vector<float> ((size_t) sr, 0.0f), block);   // deixa a rampa do ganho chegar no alvo
            return p;
        };

        for (const juce::String id : { "amp1", "cab1" })
        {
            const auto label = id + ": ";
            TimbrexProcessor probe;
            auto* pr = dynamic_cast<juce::RangedAudioParameter*> (findParam (probe, id + ".gain"));
            check (pr != nullptr && near (pr->convertFrom0to1 (pr->getDefaultValue()), 0.0f) && near (pr->getNormalisableRange().start, -24.0f)
                       && near (pr->getNormalisableRange().end, 24.0f) && near (pr->getNormalisableRange().interval, 0.1f),
                   label + "gain: padrão 0 dB, faixa -24 a +24 dB, passo 0,1");
            check (pr != nullptr && pr->getText (pr->convertTo0to1 (6.0f), 20) == "6.0 dB" && pr->getText (pr->convertTo0to1 (-24.0f), 20) == "-24.0 dB",
                   label + "gain: texto em dB ("_u + (pr != nullptr ? pr->getText (pr->convertTo0to1 (6.0f), 20) : juce::String()) + ")");

            auto unity = make (id, 0.0f, false);
            const auto ref = renderProcessor (*unity, rich, block)[0];
            check (allFinite (ref) && rms (ref) > 1.0e-4f, label + "referência (0 dB) finita e com sinal");
            for (const float gainDb : { 6.0f, -6.0f, 24.0f, -24.0f })
            {
                auto p = make (id, gainDb, false);
                const auto y = renderProcessor (*p, rich, block)[0];
                const float g = std::pow (10.0f, gainDb / 20.0f);
                float err = 0.0f, peak = 0.0f;
                for (size_t i = 0; i < y.size(); ++i) { err = juce::jmax (err, std::abs (y[i] - ref[i] * g)); peak = juce::jmax (peak, std::abs (y[i])); }
                check (err < 1.0e-4f * peak + 1.0e-7f, label + juce::String (gainDb, 0) + " dB multiplica a saída por " + juce::String (g, 3) + " (RMS "_u
                                                        + juce::String (rms (y) / rms (ref), 3) + "x, erro máx " + juce::String (err, 7) + ")");
            }

            {   // sem estalo: gain 0 -> +24 dB com a música tocando; o passo na rampa não passa do passo natural do sinal já em +24 dB
                auto p = make (id, 0.0f, false);
                const int half = (int) sr / 2;
                auto first = renderProcessor (*p, std::vector<float> (sine.begin(), sine.begin() + half), block)[0];
                setParam (*p, id + ".gain", 24.0f);
                const auto second = renderProcessor (*p, std::vector<float> (sine.begin() + half, sine.end()), block)[0];
                std::vector<float> y = first;
                y.insert (y.end(), second.begin(), second.end());
                const float inRamp = maxStep (y, half, half + 4800), settled = maxStep (y, (int) y.size() - 4800, (int) y.size());
                check (inRamp <= 1.25f * settled, label + "gain 0 -> +24 dB sem estalo: passo máx na rampa " + juce::String (inRamp, 4)
                                                  + ", no sinal já em +24 dB " + juce::String (settled, 4));
            }

            {   // bloco desligado: o ganho não se aplica (saída idêntica à de gain 0)
                auto a = make (id, 0.0f, true);
                auto b = make (id, 12.0f, true);
                const auto ya = renderProcessor (*a, rich, block), yb = renderProcessor (*b, rich, block);
                check (ya[0] == yb[0] && ya[1] == yb[1] && rms (ya[0]) > 1.0e-4f, label + "desligado, +12 dB não muda a saída (bit a bit)"_u);
            }
        }

        {   // Amp: o Gain só atua com captura carregada. Sem captura o bloco passa o sinal intacto
            auto onlyAmp = [&] (float gainDb)
            {
                auto p = std::make_unique<TimbrexProcessor>();
                p->prepareToPlay (sr, block);
                for (const auto* other : { "gate1", "cab1", "delay1", "room1" })
                    p->removeBlock (other);
                setParam (*p, "amp1.gain", gainDb);
                juce::Thread::sleep (300);
                return p;
            };
            auto flat = onlyAmp (0.0f), loud = onlyAmp (12.0f);
            const auto yFlat = renderProcessor (*flat, rich, block)[0], yLoud = renderProcessor (*loud, rich, block)[0];
            check (yFlat == yLoud && rms (yLoud) > 1.0e-4f, "amp1: sem captura, +12 dB não muda a saída (bit a bit)"_u);
        }

        {   // Gabinete: o Gain só atua com IR carregada. Sem IR o bloco passa o sinal intacto, qualquer que seja o Gain
            auto onlyCab = [&] (float gainDb)
            {
                auto p = std::make_unique<TimbrexProcessor>();
                p->prepareToPlay (sr, block);
                for (const auto* other : { "gate1", "amp1", "delay1", "room1" })
                    p->removeBlock (other);
                setParam (*p, "cab1.gain", gainDb);
                juce::Thread::sleep (300);
                return p;
            };
            auto flat = onlyCab (0.0f), loud = onlyCab (12.0f);
            const auto yFlat = renderProcessor (*flat, rich, block)[0], yLoud = renderProcessor (*loud, rich, block)[0];
            check (yFlat == yLoud && rms (yLoud) > 1.0e-4f, "cab1: sem IR, +12 dB não muda a saída (bit a bit)"_u);

            // Carregar a IR com +12 dB: o ganho entra pela rampa de 30 ms. Remover: vai direto a 0 dB. O degrau máximo não passa
            // de 1,25x o do mesmo percurso com 0 dB (o salto da própria IR) multiplicado pelos 4x do ganho.
            auto maxStepWhileSwitching = [&] (float gainDb)
            {
                auto p = onlyCab (gainDb);
                const int part = (int) sr / 2;
                auto slice = [&] (int i) { return std::vector<float> (sine.begin() + i * part, sine.begin() + (i + 1) * part); };
                auto y = renderProcessor (*p, slice (0), block)[0];
                check (p->loadBlockFile ("cab1", irFile).isEmpty(), "cab1: IR carregada para o teste de transição"_u);
                juce::Thread::sleep (300);
                const auto loaded = renderProcessor (*p, slice (0), block)[0];
                y.insert (y.end(), loaded.begin(), loaded.end());
                p->clearBlockFile ("cab1");
                const auto removed = renderProcessor (*p, slice (0), block)[0];
                y.insert (y.end(), removed.begin(), removed.end());
                return std::pair { maxStep (y, part, 2 * part), maxStep (y, 2 * part, 3 * part) };   // carga, remoção
            };
            const auto [load0, remove0] = maxStepWhileSwitching (0.0f);
            const auto [load12, remove12] = maxStepWhileSwitching (12.0f);
            check (load12 <= 1.25f * 3.981f * load0, "cab1: carregar a IR com +12 dB sem estalo: passo máx "_u + juce::String (load12, 4)
                                                      + ", com 0 dB x 3,98 = " + juce::String (3.981f * load0, 4));
            check (remove12 <= 1.25f * 3.981f * remove0, "cab1: remover a IR com +12 dB sem estalo: passo máx "_u + juce::String (remove12, 4)
                                                          + ", com 0 dB x 3,98 = " + juce::String (3.981f * remove0, 4));

            {   // remover a IR com +24 dB: o ganho cai a 0 dB no ato, então nenhuma amostra passa do seco (sem 30 ms de seco amplificado até 16x)
                auto p = onlyCab (24.0f);
                check (p->loadBlockFile ("cab1", irFile).isEmpty(), "cab1: IR carregada para o teste de remoção com +24 dB"_u);
                juce::Thread::sleep (300);
                renderProcessor (*p, rich, block);   // ganho em +24 dB
                p->clearBlockFile ("cab1");
                const auto y = renderProcessor (*p, rich, block)[0];
                const auto dry = renderProcessor (*flat, rich, block)[0];   // mesmo sinal sem IR e sem ganho
                float peakY = 0.0f, peakDry = 0.0f;
                for (size_t i = 0; i < y.size(); ++i) { peakY = juce::jmax (peakY, std::abs (y[i])); peakDry = juce::jmax (peakDry, std::abs (dry[i])); }
                check (peakDry > 0.1f && peakY <= peakDry * 1.001f + 1.0e-6f, "cab1: remover a IR com +24 dB: pico "_u + juce::String (peakY, 4)
                                                                               + " não passa do seco "_u + juce::String (peakDry, 4));
            }
        }
        irFile.deleteFile();
    }


    // TBX-722: trocar o modelo do bloco na mesma posição, num desfazer só
    void testReplaceBlock (const juce::File& nam)
    {
        std::cout << "Trocar o modelo do bloco (TBX-722)" << std::endl;
        TimbrexProcessor p;
        p.prepareToPlay (48000.0, 128);
        p.getUndoManager().clearUndoHistory();
        const juce::StringArray start { "gate1", "amp1", "cab1", "delay1", "room1" };
        check (p.getChain() == start, "cadeia padrão"_u);

        setParam (p, "room1.mix", 0.4f);
        setParam (p, "room1.size", 0.8f);
        setParam (p, "room1.bypass", 1.0f);
        p.getUndoManager().clearUndoHistory();

        const auto id = p.replaceBlock ("room1", "hall");
        check (id == "hall1" && p.getChain() == juce::StringArray { "gate1", "amp1", "cab1", "delay1", "hall1" }, "Room -> Hall na mesma posição: "_u + p.getChain().joinIntoString (","));
        check (near (param (p, "hall1.mix"), 0.4f) && param (p, "hall1.bypass") > 0.5f, "passam o Mix (mesma lei entre os reverbs) e o desligado"_u);
        auto* hallSize = p.apvts.getParameter ("hall1.size");
        check (near (hallSize->getValue(), hallSize->getDefaultValue()), "o resto do modelo novo começa no padrão (Decay não passa: cada reverb tem a sua tabela)"_u);
        check (p.canUndo(), "a troca entra no histórico"_u);

        p.undo();
        check (p.getChain() == start && near (param (p, "room1.mix"), 0.4f) && near (param (p, "room1.size"), 0.8f) && param (p, "room1.bypass") > 0.5f,
               "um desfazer devolve o Room com os parâmetros dele"_u);
        auto* hallMix = p.apvts.getParameter ("hall1.mix");
        check (near (hallMix->getValue(), hallMix->getDefaultValue()), "e o Hall volta aos valores de antes da troca"_u);
        check (! p.canUndo(), "a troca foi um passo só de desfazer"_u);
        p.redo();
        check (p.getChain()[4] == "hall1" && near (param (p, "hall1.mix"), 0.4f), "refazer troca de novo"_u);

        // Green Drive -> BB Drive: só o ligado/desligado passa (Level de um drive não é o Level do outro)
        check (p.addBlock ("greendrive", 1) == "greendrive1", "Green Drive adicionado"_u);
        setParam (p, "greendrive1.level", 0.9f);
        const auto other = p.replaceBlock ("greendrive1", "bbdrive");
        check (other == "bbdrive1" && p.getChain()[1] == "bbdrive1", "Green Drive -> BB Drive na mesma posição"_u);
        auto* otherVolume = p.apvts.getParameter ("bbdrive1.volume");
        check (otherVolume != nullptr && near (otherVolume->getValue(), otherVolume->getDefaultValue()), "o volume não passa entre drives diferentes"_u);

        // arquivo: o Amp sai da cadeia sem a captura; desfazer devolve a captura
        check (p.loadBlockFile ("amp1", nam).isEmpty(), "captura carregada no amp1"_u);
        const auto ampIndex = p.getChain().indexOf ("amp1");
        const auto green = p.replaceBlock ("amp1", "greendrive");
        check (green == "greendrive1" && p.getChain()[ampIndex] == "greendrive1" && p.getBlockFile ("amp1") == juce::File(), "Amp -> Green Drive: o Amp sai e larga a captura"_u);
        p.undo();
        check (p.getChain()[ampIndex] == "amp1" && p.getBlockFile ("amp1") == nam, "desfazer devolve o Amp com a captura"_u);

        // mesmo modelo: nada muda e nada entra no histórico; limite de instâncias: recusa limpa
        p.getUndoManager().clearUndoHistory();
        check (p.replaceBlock ("delay1", "delay") == "delay1" && ! p.canUndo(), "trocar pelo mesmo modelo não faz nada"_u);
        check (p.addBlock ("hall") == "hall2" && p.addBlock ("hall") == "hall3" && p.addBlock ("hall") == "hall4", "quatro Halls"_u);
        const auto before = p.getChain();
        p.getUndoManager().clearUndoHistory();
        check (p.replaceBlock ("delay1", "hall").isEmpty() && p.getChain() == before && ! p.canUndo(), "Hall no limite (4 de 4): a troca é recusada e nada muda"_u);
        check (p.replaceBlock ("naoexiste1", "hall").isEmpty() && p.replaceBlock ("delay1", "naoexiste").isEmpty(), "bloco ou modelo desconhecido: recusa"_u);

        {   // sem estalo: trocar o Room pelo Hall com o som passando; o maior passo não passa do de cada um sozinho (fade da cadeia)
            TimbrexProcessor q;
            q.prepareToPlay (48000.0, 128);
            for (const auto* id : { "gate1", "amp1", "cab1", "delay1" })
                q.removeBlock (id);
            setParam (q, "room1.mix", 0.5f);
            const auto sine = makeSine (48000, 48000.0, 220.0);
            auto steady = [&] (TimbrexProcessor& proc) { renderProcessor (proc, sine, 128); return renderProcessor (proc, sine, 128)[0]; };
            const auto roomOnly = steady (q);
            renderProcessor (q, sine, 128);
            const auto first = renderProcessor (q, std::vector<float> (sine.begin(), sine.begin() + 24000), 128)[0];
            q.replaceBlock ("room1", "hall");
            const auto second = renderProcessor (q, std::vector<float> (sine.begin() + 24000, sine.end()), 128)[0];
            const auto hallOnly = steady (q);
            auto y = first;
            y.insert (y.end(), second.begin(), second.end());
            const float event = maxStep (y, 23000, 30000), regime = juce::jmax (maxStep (roomOnly, 0, (int) roomOnly.size()), maxStep (hallOnly, 0, (int) hallOnly.size()));
            check (allFinite (y) && event <= regime * 1.25f, "trocar Room -> Hall com o som passando: maior passo "_u + juce::String (event, 4) + ", regime " + juce::String (regime, 4));
        }
    }

    // TBX-727: acrescentar, tirar ou trocar um bloco só mexe nele. ------------------------------------------------
    using Edit = std::function<void (TimbrexProcessor&)>;

    juce::String chainPreset (const juce::String& blocks) { return R"({ "format": "timbrex", "version": 3, "chain": [ )" + blocks + " ] }"; }

    // Toca `input` com a edição no começo do bloco `at`; o timer da interface roda a cada bloco (o pior caso para a limpeza de arquivos).
    Stereo renderEdit (TimbrexProcessor& p, const std::vector<float>& input, int block, int at, const Edit& edit)
    {
        Stereo out { std::vector<float> (input.size()), std::vector<float> (input.size()) };
        juce::AudioBuffer<float> buffer (2, block);
        juce::MidiBuffer midi;
        for (int b = 0; (b + 1) * block <= (int) input.size(); ++b)
        {
            if (b == at && edit)
            {
                for (const auto& id : p.getChain())   // custo fixo: com a máquina ocupada, o medido mandaria a troca para o fade da cadeia
                    TimbrexProcessorTestAccess::setLoad (p, id, 0.001f, 0.0f);
                edit (p);
            }
            for (int ch = 0; ch < 2; ++ch)
                buffer.copyFrom (ch, 0, input.data() + b * block, block);
            p.processBlock (buffer, midi);
            TimbrexProcessorTestAccess::tick (p);
            for (int ch = 0; ch < 2; ++ch)
                std::copy (buffer.getReadPointer (ch), buffer.getReadPointer (ch) + block, out[(size_t) ch].begin() + b * block);
        }
        return out;
    }

    // Maior queda de nível de `x` contra `ref`, em dB (RMS em janelas de 1 ms a 48 kHz), nos dois canais.
    float maxDropDb (const Stereo& x, const Stereo& ref, int from, int to)
    {
        constexpr int w = 48;
        float drop = 0.0f;
        for (size_t ch = 0; ch < 2; ++ch)
            for (int i = from; i + w <= to; i += w)
            {
                double a = 0.0, b = 0.0;
                for (int k = i; k < i + w; ++k)
                {
                    a += juce::square ((double) x[ch][(size_t) k]);
                    b += juce::square ((double) ref[ch][(size_t) k]);
                }
                if (b > 1.0e-10 * w)
                    drop = juce::jmax (drop, (float) (10.0 * std::log10 (b / juce::jmax (a, 1.0e-20))));
            }
        return drop;
    }

    void testLocalTransitionLevel()
    {
        std::cout << "Transicao local (TBX-727): o resto da cadeia nao cai" << std::endl;
        constexpr double sr = 48000.0;
        const juce::String tail = R"({ "id": "delay1", "type": "delay", "params": { "mix": 0.5, "feedback": 0.6, "time": 150 } }, { "id": "hall1", "type": "hall", "params": { "mix": 0.5 } })";
        const juce::String eq = R"({ "id": "eq1", "type": "eq" }, )";   // neutro: a saída certa é a da mesma cadeia sem a edição
        const std::pair<const char*, Edit> edits[] {
            { "acrescentar no começo", [] (auto& p) { p.addBlock ("eq", 0); } },
            { "acrescentar no meio",   [] (auto& p) { p.addBlock ("eq", 2); } },
            { "acrescentar no fim",    [] (auto& p) { p.addBlock ("eq"); } },
            { "tirar",                 [] (auto& p) { p.removeBlock ("eq1"); } },
            { "trocar",                [] (auto& p) { p.replaceBlock ("eq1", "amp"); } },   // amp sem captura: passa o sinal
            { "tirar e desfazer",      [] (auto& p) { p.removeBlock ("eq1"); p.undo(); } },
        };
        for (const bool held : { true, false })   // nota sustentada; nota que para antes da edição e deixa só as caudas
            for (const int block : { 32, 128, 1024 })
            {
                const int at = 48000 / block, total = 72000 / block * block;
                auto x = makeSine (total, sr, 2000.0);
                if (! held)
                    std::fill (x.begin() + 40000, x.end(), 0.0f);
                const auto play = [&] (const Edit& e)
                {
                    TimbrexProcessor p;
                    p.prepareToPlay (sr, block);
                    p.loadPresetJson (chainPreset (eq + tail));
                    return renderEdit (p, x, block, at, e);
                };
                const auto ref = play ({});
                for (const auto& [name, edit] : edits)
                {
                    const float drop = maxDropDb (play (edit), ref, at * block, total);
                    check (drop <= 1.0f, juce::String (held ? "nota, " : "caudas, ") + juce::String (block) + ": " + juce::String::fromUTF8 (name)
                                             + ": queda máx "_u + juce::String (drop, 2) + " dB");
                }
            }
    }

    // Acorde de Lá menor (5 notas), seno e acorde quente (4x mais forte), contínuos.
    std::vector<float> makeChord (int n, double sr, float amp)
    {
        std::vector<float> x ((size_t) n);
        for (int i = 0; i < n; ++i)
            for (const double hz : { 110.0, 164.81, 220.0, 261.63, 329.63 })
                x[(size_t) i] += amp * 0.2f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / sr);
        return x;
    }

    // Maior salto entre amostras nas `event` amostras desde a edição, sobre o maior do regime antes e depois (os dois canais). O regime
    // acompanha o nível: o eco que ainda não chegou muda a soma, e um som mais alto anda mais por amostra sem estalar. ~1 = sem estalo.
    float stepOverRegime (const Stereo& y, int at, int event, int regime)
    {
        float worst = 0.0f;
        const int n = (int) y[0].size();
        for (const auto& c : y)
        {
            const auto peak = [&c] (int from, int to) { return juce::jmax (1.0e-6f, juce::FloatVectorOperations::findMaximum (c.data() + from, to - from),
                                                                           -juce::FloatVectorOperations::findMinimum (c.data() + from, to - from)); };
            const float before = maxStep (c, at - regime, at - 4), after = maxStep (c, n - regime, n);
            const float slope = juce::jmax (before / peak (at - regime, at - 4), after / peak (n - regime, n));
            worst = juce::jmax (worst, maxStep (c, at - 4, at + event) / juce::jmax (1.0e-6f, before, after, slope * peak (at, at + event)));
        }
        return worst;
    }

    void testLocalTransitionClicks (const juce::File& nam)
    {
        std::cout << "Transicao local (TBX-727): sem estalo" << std::endl;
        constexpr double sr = 48000.0;
        constexpr int block = 128, at = 48000 / block, total = 144000 / block * block;
        const juce::String after = R"(, { "id": "delay4", "type": "delay", "params": { "mix": 0.4, "time": 100 } }, { "id": "room4", "type": "room", "params": { "mix": 0.3 } })";
        const std::pair<const char*, std::vector<float>> signals[] {
            { "seno", makeSine (total, sr, 220.0) }, { "acorde", makeChord (total, sr, 0.2f) }, { "acorde quente", makeChord (total, sr, 0.8f) } };
        const std::pair<const char*, const char*> pairs[] {   // sai (vazio = só entra), entra (vazio = só sai)
            { "greendrive", "rato" }, { "yellowdist", "odc" }, { "amp", "yellowdist" }, { "greendrive", "amp" }, { "room", "hall" }, { "cloud", "plate" },
            { "delay", "pitch" }, { "pitch", "octaver" }, { "compressor", "rotary" }, { "chorus", "delay" }, { "delay", "dualdelay" },
            { "", "greendrive" }, { "", "amp" }, { "", "cloud" }, { "", "delay" }, { "", "dualdelay" }, { "", "rotary" },
            { "greendrive", "" }, { "amp", "" }, { "hall", "" }, { "delay", "" }, { "dualdelay", "" }, { "pitch", "" }, { "rotary", "" } };
        for (const auto& [signal, x] : signals)
            for (const auto& [from, to] : pairs)
            {
                const auto params = [] (TimbrexProcessor& p, const juce::String& id)
                {
                    for (const auto* name : { ".mix", ".drive", ".depth" })
                        if (p.apvts.getParameter (id + name) != nullptr)
                            setParam (p, id + name, 0.6f);
                };
                const juce::String out (from), in (to), outId = out + "1", inId = in + "1";
                TimbrexProcessor p;
                p.prepareToPlay (sr, block);
                p.loadPresetJson (chainPreset ((out.isEmpty() ? juce::String (R"({ "id": "eq1", "type": "eq" })") : R"({ "id": ")" + outId + R"(", "type": ")" + out + "\" }") + after));
                if (out.isNotEmpty()) params (p, outId);
                if (out == "amp") p.loadBlockFile (outId, nam);
                const auto y = renderEdit (p, x, block, at, [&, out = out, in = in] (TimbrexProcessor& q)
                {
                    if (out.isEmpty())     q.addBlock (in, 1);
                    else if (in.isEmpty()) q.removeBlock (outId);
                    else                   q.replaceBlock (outId, in);
                    if (in.isNotEmpty())   params (q, inId);
                    if (in == "amp")       q.loadBlockFile (inId, nam);
                });
                const float ratio = stepOverRegime (y, at * block, 24000, 24000);
                check (allFinite (y[0]) && allFinite (y[1]) && ratio <= 1.2f, juce::String (signal) + ": " + (out.isEmpty() ? "-" : out) + " -> " + (in.isEmpty() ? "-" : in)
                                                                                  + ": maior salto "_u + juce::String (ratio, 2) + "x o regime");
            }
    }

    void testLocalTransitionRisks (const juce::File& nam)
    {
        std::cout << "Transicao local (TBX-727): trocas seguidas, arquivo, desfazer, prepare, latencia e quando nao cabe" << std::endl;
        using Access = TimbrexProcessorTestAccess;
        constexpr double sr = 48000.0;
        constexpr int block = 128, at = 48000 / block, total = 144000 / block * block;
        const juce::String after = R"({ "id": "delay4", "type": "delay", "params": { "mix": 0.4, "time": 100 } }, { "id": "room4", "type": "room", "params": { "mix": 0.3 } })";
        const auto chord = makeChord (total, sr, 0.2f);
        const auto sine = makeSine (total, sr, 2000.0), low = makeSine (total, sr, 500.0);
        const auto make = [&] (const juce::String& blocks, double rate = 48000.0, int size = 128)   // sr e block: um padrão não pode usar variável local
        {
            auto p = std::make_unique<TimbrexProcessor>();
            p->prepareToPlay (rate, size);
            p->loadPresetJson (chainPreset (blocks));
            return p;
        };

        for (const int every : { 1, 2, 5, 10 })   // a cada 2,7 a 27 ms: mais rápido que a transição, durante ela e logo depois
        {
            const juce::StringArray models { "greendrive", "chorus", "hall", "delay" };
            float regime = 0.0f;
            for (const auto& m : models)
            {
                auto p = make (R"({ "id": ")" + m + R"(1", "type": ")" + m + "\" }, " + after);
                const auto y = renderEdit (*p, chord, block, -1, {});
                regime = juce::jmax (regime, maxStep (y[0], total / 2, total), maxStep (y[1], total / 2, total));
            }
            auto p = make (R"({ "id": "greendrive1", "type": "greendrive" }, )" + after);
            renderEdit (*p, chord, block, -1, {});
            float event = 0.0f;
            juce::Random rng (every);
            std::array<std::vector<float>, 2> y;
            const std::vector<float> slice (chord.begin(), chord.begin() + every * block);
            size_t pos = 0;
            for (int i = 0; i < 60; ++i)
            {
                const auto part = std::vector<float> (chord.begin() + (long) pos, chord.begin() + (long) (pos + slice.size()));
                pos += slice.size();
                const auto r = renderEdit (*p, part, block, 0, [&] (TimbrexProcessor& q)
                {
                    if (rng.nextInt (4) == 0) { q.undo(); if (rng.nextBool()) q.redo(); }
                    else q.replaceBlock (q.getChain()[0], models[rng.nextInt (models.size())]);
                });
                for (size_t ch = 0; ch < 2; ++ch) y[ch].insert (y[ch].end(), r[ch].begin(), r[ch].end());
            }
            const auto r = renderEdit (*p, std::vector<float> (chord.begin() + (long) pos, chord.begin() + (long) pos + 24000), block, -1, {});
            for (size_t ch = 0; ch < 2; ++ch)
            {
                y[ch].insert (y[ch].end(), r[ch].begin(), r[ch].begin() + 23900);
                event = juce::jmax (event, maxStep (y[ch], 0, (int) y[ch].size()));
            }
            check (allFinite (y[0]) && event <= 1.2f * regime && Access::lastChainAdopted (*p) && Access::heldChains (*p) == 1,
                   "60 trocas, uma a cada "_u + juce::String (every) + " blocos: maior salto " + juce::String (event / regime, 2) + "x o regime, última cadeia adotada"_u);
        }

        {   // o arquivo e a cadeia velha ficam até o bloco parar de tocar
            auto p = make (R"({ "id": "amp1", "type": "amp" }, )" + after);
            check (p->loadBlockFile ("amp1", nam).isEmpty(), "(captura carregada)");
            renderEdit (*p, chord, block, -1, {});
            const std::vector<float> one (chord.begin(), chord.begin() + block);
            auto* amp = Access::block (*p, "amp1");
            p->removeBlock ("amp1");
            renderEdit (*p, one, block, -1, {});   // com o timer depois
            check (! Access::lastChainAdopted (*p) && Access::heldChains (*p) == 2 && amp->getFileLoad() > 0.0f && p->getBlockFile ("amp1") == juce::File(),
                   "no meio da saída: a cadeia velha e a captura continuam vivas; o estado já não tem o arquivo"_u);
            for (int i = 0; i < 8; ++i)
                renderEdit (*p, one, block, -1, {});
            check (Access::lastChainAdopted (*p) && Access::heldChains (*p) == 1 && amp->getFileLoad() <= 0.0f, "depois da saída: captura solta e só a cadeia nova guardada"_u);
        }

        for (const bool capture : { false, true })   // desfazer a troca de um amp: com a mesma carga na cadeia, só a captura faz passar de 85 %
        {
            auto p = make (R"({ "id": "amp1", "type": "amp" }, )" + after);
            if (capture)
                p->loadBlockFile ("amp1", nam);
            renderEdit (*p, chord, block, 0, [] (auto& q) { q.replaceBlock ("amp1", "eq"); });
            const auto y = renderEdit (*p, sine, block, at, [&] (auto& q) { Access::setLoad (q, "delay4", 0.785f, 0.0f); q.undo(); })[0];
            const auto silent = std::count_if (y.begin() + at * block, y.begin() + 72000, [] (float v) { return std::abs (v) < 1.0e-6f; });
            check ((silent > 10) == capture, capture ? "desfazer a troca de um amp com captura que não cabe: fade"_u : "o mesmo amp sem captura cabe: local"_u);
        }

        for (const int later : { 0, 1, 2, 3, 6 })   // desfazer e refazer antes, durante e depois da saída do amp com captura
        {
            auto p = make (R"({ "id": "amp1", "type": "amp" }, )" + after);
            p->loadBlockFile ("amp1", nam);
            const auto y = [&]
            {
                auto first = renderEdit (*p, std::vector<float> (chord.begin(), chord.begin() + (at + later) * block), block, at, [] (auto& q) { q.removeBlock ("amp1"); });
                const auto second = renderEdit (*p, std::vector<float> (chord.begin() + (at + later) * block, chord.end()), block, 0, [&] (auto& q) { if (later == 0) q.removeBlock ("amp1"); q.undo(); });
                for (size_t ch = 0; ch < 2; ++ch) first[ch].insert (first[ch].end(), second[ch].begin(), second[ch].end());
                return first;
            }();
            const float ratio = stepOverRegime (y, at * block, 24000, 24000);
            check (ratio <= 1.2f && p->getChain()[0] == "amp1" && p->getBlockFile ("amp1") == nam && Access::block (*p, "amp1")->getFileLoad() > 0.0f && Access::lastChainAdopted (*p),
                   "tirar o amp e desfazer "_u + juce::String (later) + " blocos depois: captura de volta, maior salto " + juce::String (ratio, 2) + "x o regime");
        }

        {   // prepareToPlay no meio: a cadeia nova vale já, e o som é o de uma cadeia recém-preparada
            const juce::String eqs = R"({ "id": "eq1", "type": "eq" })";
            const std::vector<float> start (chord.begin(), chord.begin() + 100 * block);
            auto p = make (R"({ "id": "greendrive1", "type": "greendrive" }, )" + eqs), fresh = make (eqs);
            renderEdit (*p, start, block, 98, [] (auto& q) { q.removeBlock ("greendrive1"); });
            renderEdit (*fresh, start, block, -1, {});
            check (! Access::lastChainAdopted (*p), "(transição no meio)"_u);
            p->prepareToPlay (sr, block);
            fresh->prepareToPlay (sr, block);
            check (Access::lastChainAdopted (*p), "prepareToPlay no meio da transição: cadeia nova adotada"_u);
            check (renderEdit (*p, chord, block, -1, {}) == renderEdit (*fresh, chord, block, -1, {}), "e o som é o da cadeia nova, bit a bit"_u);
        }

        const auto drop = [&] (const juce::String& blocks, const Edit& edit, int size = 128, const std::vector<float>* signal = nullptr)
        {
            auto a = make (blocks), b = make (blocks);
            const auto& x = signal != nullptr ? *signal : sine;
            return maxDropDb (renderEdit (*a, x, size, 48000 / size, edit), renderEdit (*b, x, size, 48000 / size, {}), 48000 / size * size, 96000);
        };
        const auto load = [] (TimbrexProcessor& p, float delayPeak) { Access::setLoad (p, "delay4", delayPeak, 0.0f); };   // o resto já tem custo fixo (renderEdit)
        const juce::String eq = R"({ "id": "eq1", "type": "eq" })", offDrive = R"({ "id": "greendrive1", "type": "greendrive", "bypass": true })", offEq = R"({ "id": "eq1", "type": "eq", "bypass": true })";
        const std::tuple<const char*, float, bool> levels[] {   // caso, queda, local
            { "cadeia vazia, entra um bloco", drop ("", [] (auto& p) { p.addBlock ("eq"); }), true },
            { "sai o único bloco", drop (eq, [] (auto& p) { p.removeBlock ("eq1"); }), true },
            { "sai um bloco desligado", drop (offDrive + ", " + after, [] (auto& p) { p.removeBlock ("greendrive1"); }, block, &low), true },   // 500 Hz: o pedal desligado atrasa 6 amostras
            { "troca com o bloco desligado (o novo também entra desligado)", drop (offDrive + ", " + after, [] (auto& p) { p.replaceBlock ("greendrive1", "rato"); }), true },
            { "buffer 4x maior que o preparado", drop (eq + ", " + after, [] (auto& p) { p.removeBlock ("eq1"); }, 512), true },
            { "troca que cabe no prazo", drop (eq + ", " + after, [&] (auto& p) { load (p, 0.7f); p.replaceBlock ("eq1", "amp"); }), true },
            { "troca que não cabe no prazo", drop (eq + ", " + after, [&] (auto& p) { load (p, 0.9f); p.replaceBlock ("eq1", "amp"); }), false },
            { "com a mesma carga, um bloco leve entra", drop (offEq + ", " + after, [&] (auto& p) { load (p, 0.75f); p.replaceBlock ("eq1", "compressor"); }), true },
            { "e o Yellow Distortion não cabe", drop (offEq + ", " + after, [&] (auto& p) { load (p, 0.75f); p.replaceBlock ("eq1", "yellowdist"); }), false },
            { "tirar um bloco acima do prazo", drop (eq + ", " + after, [&] (auto& p) { load (p, 1.1f); p.removeBlock ("eq1"); }), true },
            { "reordenar", drop (eq + ", " + after, [] (auto& p) { p.moveBlock ("eq1", 1); }), false },
            { "dois blocos de uma vez", drop (eq + ", " + after, [] (auto& p) { p.removeBlock ("eq1"); p.addBlock ("eq"); }), false },
            { "preset", drop (eq + ", " + after, [&] (auto& p) { p.loadPresetJson (chainPreset (after), {}, false); }), false } };
        for (const bool heavy : { false, true })   // duas trocas no meio de outra: o áudio junta o último com o que ainda toca, não com o do meio
        {
            const auto first = heavy ? "yellowdist" : "compressor";   // o que está tocando quando as outras duas chegam
            const auto split = [&] (bool edit)
            {
                auto p = make (offEq + ", " + after);
                const auto cut = low.begin() + (at + 1) * block;
                auto y = renderEdit (*p, std::vector<float> (low.begin(), cut), block, at, [&] (auto& q) { if (edit) q.replaceBlock ("eq1", first); });
                const auto rest = renderEdit (*p, std::vector<float> (cut, low.end()), block, 0, [&] (auto& q)
                {
                    load (q, 0.75f);
                    if (edit) { q.replaceBlock (juce::String (first) + "1", "eq"); q.replaceBlock ("eq1", "tremolo"); }
                });
                check (! edit || (p->getChain()[0] == "tremolo1" && Access::lastChainAdopted (*p)), "(a última troca vale)"_u);
                for (size_t ch = 0; ch < 2; ++ch) y[ch].insert (y[ch].end(), rest[ch].begin(), rest[ch].end());
                return y;
            };
            const float db = maxDropDb (split (true), split (false), at * block, 96000);
            check (heavy ? db > 10.0f : db <= 1.0f, juce::String ("duas trocas no meio de outra, ") + (heavy ? "com um bloco pesado ainda tocando: fade"_u : "com um leve: local"_u) + ", queda " + juce::String (db, 2) + " dB");
        }
        for (const bool heavy : { false, true })   // Yellow -> EQ cabe, e EQ -> ODC também; mas o Yellow ainda toca quando o ODC chega, e os dois juntos não
        {
            auto p = make (R"({ "id": "yellowdist1", "type": "yellowdist" }, )" + after);
            renderEdit (*p, low, block, -1, {});
            Access::setLoad (*p, "room4", 0.001f, 0.0f);   // custo fixo: o medido depende da máquina
            Access::setLoad (*p, "delay4", 0.40f, 0.0f);
            Access::setLoad (*p, "yellowdist1", heavy ? 0.38f : 0.02f, 0.0f);
            p->replaceBlock ("yellowdist1", "eq");
            const auto first = Access::lastTransition (*p);
            p->replaceBlock ("eq1", "odc");
            check (first == Transition::overlap && Access::lastTransition (*p) == (heavy ? Transition::whole : Transition::overlap),
                   heavy ? "o pedal que saiu mas ainda toca entra na conta da troca seguinte"_u : "com um pedal leve ainda tocando, a troca seguinte é local"_u);
        }
        {   // preset seguido de uma edição antes de o áudio pegar: os valores de todos os blocos mudaram, continua inteiro
            const float db = drop (eq + ", " + after, [&] (auto& p) { p.loadPresetJson (chainPreset (after + R"(, { "id": "eq2", "type": "eq" })"), {}, false); p.removeBlock ("eq2"); });
            check (db > 10.0f, "preset e, logo depois, uma edição: fade da cadeia inteira, queda "_u + juce::String (db, 1) + " dB");
        }
        for (const auto& [name, db, local] : levels)
            check (local ? db <= 1.0f : db > 10.0f, juce::String::fromUTF8 (name) + (local ? ": local, queda máx "_u : ": fade da cadeia inteira, queda máx "_u) + juce::String (db, 2) + " dB");

        for (const auto* what : { "sai o amp reamostrado", "entra o amp reamostrado", "entra um pedal" })   // latência que muda, a 44,1 kHz (captura de 48 kHz)
        {
            const bool leaves = what[0] == 's', pedal = juce::String (what).contains ("pedal");
            auto p = make ((leaves ? juce::String (R"({ "id": "amp1", "type": "amp" }, )") : juce::String()) + after, 44100.0);
            p->loadBlockFile ("amp1", nam);
            const auto y = renderEdit (*p, chord, block, at, [&] (auto& q)
            {
                if (leaves) q.removeBlock ("amp1");
                else if (pedal) q.addBlock ("greendrive", 0);
                else { q.addBlock ("amp", 0); q.loadBlockFile ("amp1", nam); }
            });
            const float ratio = stepOverRegime (y, at * block, 24000, 24000);
            const int latency = p->getLatencySamples();
            check (ratio <= 1.2f && (leaves ? latency == 0 : latency > 0), juce::String (what) + ": maior salto " + juce::String (ratio, 2) + "x o regime, host avisado (latência "_u + juce::String (latency) + ")");
        }
    }

    // TBX-205 -----------------------------------------------------------------------------
    void testChainApi (const juce::File& nam)
    {
        std::cout << "API da cadeia no processor (TBX-205)" << std::endl;
        TimbrexProcessor proc;
        check (proc.getChain() == juce::StringArray { "gate1", "amp1", "cab1", "delay1", "room1" }, "cadeia padrão = ordem da cadeia fixa");

        check (proc.addBlock ("delay") == "delay2" && proc.getChain()[5] == "delay2", "adicionar delay: delay2 no fim");
        check (proc.addBlock ("delay") == "delay3" && proc.addBlock ("delay") == "delay4", "terceiro e quarto delays"_u);
        check (proc.addBlock ("delay").isEmpty(), "quinto delay recusado (máximo 4)"_u);
        proc.removeBlock ("delay4");
        proc.removeBlock ("delay3");
        check (proc.addBlock ("fuzz").isEmpty(), "tipo desconhecido recusado");

        setParam (proc, "delay1.mix", 0.7f);
        check (proc.removeBlock ("delay1") && ! proc.getChain().contains ("delay1"), "remover delay1");
        check (! proc.removeBlock ("delay1"), "remover de novo devolve false");
        check (proc.addBlock ("delay", 0) == "delay1" && proc.getChain()[0] == "delay1", "adicionar reaproveita delay1 (menor número livre) na posição pedida"_u);
        check (near (param (proc, "delay1.mix"), 0.0f), "instância adicionada volta aos valores padrão"_u);

        check (proc.moveBlock ("delay1", 3) && proc.getChain().indexOf ("delay1") == 3, "mover delay1 para a posição 3"_u);
        check (! proc.moveBlock ("delay1", 99) && ! proc.moveBlock ("nada", 0), "mover para posição ou bloco inválido devolve false"_u);

        proc.setBlockEnabled ("room1", false);
        check (param (proc, "room1.bypass") == 1.0f, "desligar room1 liga \"Room 1: Bypass\""_u);
        proc.setBlockEnabled ("room1", true);
        check (param (proc, "room1.bypass") == 0.0f, "religar room1");

        check (proc.loadBlockFile ("amp1", nam).isEmpty() && proc.getBlockFile ("amp1") == nam, "carregar captura no amp1");
        check (proc.loadBlockFile ("delay1", nam).isNotEmpty(), "bloco sem arquivo recusa arquivo");
        check (proc.removeBlock ("amp1") && proc.getBlockFile ("amp1") == juce::File(), "remover o amp limpa o arquivo");

        // Desligar (rampa de 10 ms) e mudar a estrutura (fade de 10 + 10 ms) sem degrau no som.
        constexpr double sr = 48000.0;
        constexpr int block = 128, blocks = 375, toggleAt = 150, moveAt = 260;
        TimbrexProcessor p2;
        p2.prepareToPlay (sr, block);
        for (const auto* id : { "gate1", "amp1", "cab1", "room1" })
            p2.removeBlock (id);
        setParam (p2, ParamIDs::outputGain, 0.0f);
        setParam (p2, "delay1.time", 10.0f);
        setParam (p2, "delay1.feedback", 0.0f);
        setParam (p2, "delay1.mix", 1.0f);
        const auto x = makeSine (blocks * block, sr, 110.0);
        std::vector<float> y (x.size());
        juce::AudioBuffer<float> buffer (2, block);
        juce::MidiBuffer midi;
        for (int b = 0; b < blocks; ++b)
        {
            if (b == toggleAt) p2.setBlockEnabled ("delay1", false);
            if (b == moveAt) p2.addBlock ("hall", 0);   // reverb com mix 0: só muda a estrutura
            buffer.copyFrom (0, 0, x.data() + b * block, block);
            buffer.copyFrom (1, 0, x.data() + b * block, block);
            p2.processBlock (buffer, midi);
            std::copy (buffer.getReadPointer (0), buffer.getReadPointer (0) + block, y.begin() + b * block);
        }
        const float steady = juce::jmax (maxStep (y, (toggleAt - 30) * block, toggleAt * block), maxStep (y, (moveAt - 30) * block, moveAt * block));
        const float aroundToggle = maxStep (y, toggleAt * block - 4, (toggleAt + 10) * block);
        const float aroundMove = maxStep (y, moveAt * block - 4, (moveAt + 20) * block);
        check (aroundToggle <= steady * 1.2f, "desligar o delay não gera degrau (maior salto "_u + juce::String (aroundToggle, 4) + " vs " + juce::String (steady, 4) + ")");
        check (aroundMove <= steady * 1.2f, "mudar a estrutura com som tocando não gera degrau (maior salto "_u + juce::String (aroundMove, 4) + ")");
        check (std::abs (y.back()) > 0.0f && rms (std::vector<float> (y.end() - 4800, y.end())) > 0.3f, "o som volta depois da troca"_u);
    }

    // Bypass de bloco com latência: o seco sai atrasado igual, e a latência informada não muda.
    void testBypassLatency (const juce::File& nam)
    {
        std::cout << "Amp desligado com reamostragem: seco atrasado pela latencia" << std::endl;
        TimbrexProcessor proc;
        proc.prepareToPlay (44100.0, 128);   // captura de 48 kHz
        for (const auto* id : { "gate1", "cab1", "delay1", "room1" })
            proc.removeBlock (id);
        setParam (proc, ParamIDs::outputGain, 0.0f);
        proc.loadBlockFile ("amp1", nam);
        renderImpulse (proc, 100, false);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);   // timer do processor repassa a latência
        const int latency = proc.getLatencySamples();
        check (latency > 0, "latência informada com o amp ligado: "_u + juce::String (latency));

        proc.setBlockEnabled ("amp1", false);
        renderImpulse (proc, 100, false);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        check (proc.getLatencySamples() == latency, "desligado, a latência informada continua a mesma"_u);
        const auto y = renderImpulse (proc, 10, true);
        bool onlyAtLatency = true;
        for (int i = 0; i < (int) y.size(); ++i)
            onlyAtLatency &= std::abs (y[(size_t) i] - (i == latency ? 1.0f : 0.0f)) < 1.0e-6f;
        check (onlyAtLatency, "desligado, o impulso sai inteiro na amostra "_u + juce::String (latency));

        proc.setBlockEnabled ("amp1", true);
        const auto z = renderImpulse (proc, 40, false);
        check (allFinite (z), "religar o amp: saída finita"_u);

        proc.removeBlock ("amp1");
        renderImpulse (proc, 100, false);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        check (proc.getLatencySamples() == 0, "sem o amp na cadeia, latência 0"_u);
    }

    // Remover amp ou gabinete com arquivo carregado, com som passando: o arquivo só sai depois do fade-out da troca.
    void testRemoveWithFile (const juce::File& nam)
    {
        std::cout << "Remover amp/gabinete com arquivo, com audio rodando (sem estalo)" << std::endl;
        constexpr double sr = 48000.0;
        constexpr int block = 128, blocks = 240, removeAt = 120;
        const auto irFile = makeTestIr();
        const float dryStep = (float) (0.5 * 2.0 * juce::MathConstants<double>::pi * 110.0 / sr);   // maior salto do próprio seno

        for (const auto& [target, file] : { std::pair<juce::String, juce::File> { "amp1", nam }, { "cab1", irFile } })
        {
            TimbrexProcessor proc;
            proc.prepareToPlay (sr, block);
            for (const auto* id : { "gate1", "amp1", "cab1", "delay1", "room1" })
                if (target != id)
                    proc.removeBlock (id);
            setParam (proc, ParamIDs::outputGain, 0.0f);
            check (proc.loadBlockFile (target, file).isEmpty(), target + ": arquivo carregado");
            juce::Thread::sleep (300);   // a IR é montada numa thread do JUCE

            const auto x = makeSine (blocks * block, sr, 110.0);
            std::vector<float> y (x.size());
            juce::AudioBuffer<float> buffer (2, block);
            juce::MidiBuffer midi;
            for (int b = 0; b < blocks; ++b)
            {
                if (b == removeAt) proc.removeBlock (target);
                buffer.copyFrom (0, 0, x.data() + b * block, block);
                buffer.copyFrom (1, 0, x.data() + b * block, block);
                proc.processBlock (buffer, midi);
                std::copy (buffer.getReadPointer (0), buffer.getReadPointer (0) + block, y.begin() + b * block);
            }
            const float regime = maxStep (y, (removeAt - 30) * block, removeAt * block);
            const float event = maxStep (y, removeAt * block - 4, (removeAt + 30) * block);
            check (event <= juce::jmax (regime, dryStep) * 1.2f,
                   target + ": remover não gera estalo (maior salto "_u + juce::String (event, 4) + ", regime " + juce::String (regime, 4)
                       + ", seno seco " + juce::String (dryStep, 4) + ")");
            check (proc.getBlockFile (target) == juce::File(), target + ": o estado já não guarda o arquivo"_u);
        }

        // Sem áudio a geração não avança: adicionar de volta limpa o que ficou pendente (instância reaproveitada sem arquivo).
        {
            TimbrexProcessor proc;
            proc.prepareToPlay (sr, block);
            for (const auto* id : { "gate1", "cab1", "delay1", "room1" })
                proc.removeBlock (id);
            setParam (proc, ParamIDs::outputGain, 0.0f);
            proc.loadBlockFile ("amp1", nam);
            proc.removeBlock ("amp1");
            check (proc.addBlock ("amp") == "amp1", "amp1 volta à cadeia"_u);
            const auto x = makeSine (200 * block, sr, 110.0);
            const auto y = renderProcessor (proc, x, block)[0];
            float maxDiff = 0.0f;
            for (size_t i = x.size() - 4800; i < x.size(); ++i)
                maxDiff = juce::jmax (maxDiff, std::abs (y[i] - x[i]));
            check (maxDiff < 1.0e-5f, "amp1 reaproveitado volta sem captura (passagem direta, diferença "_u + juce::String (maxDiff, 7) + ")");
        }

        irFile.deleteFile();
    }

    // Amp desligado com captura carregada: a captura entra mesmo assim (latência e seco alinhados antes de ligar).
    void testAdoptWhileBypassed (const juce::File& nam)
    {
        std::cout << "Amp desligado adota a captura carregada" << std::endl;
        auto makeProc = [&] (TimbrexProcessor& proc, bool enabled)
        {
            proc.prepareToPlay (44100.0, 128);   // captura de 48 kHz: reamostra
            for (const auto* id : { "gate1", "cab1", "delay1", "room1" })
                proc.removeBlock (id);
            setParam (proc, ParamIDs::outputGain, 0.0f);
            proc.setBlockEnabled ("amp1", enabled);
            renderImpulse (proc, 30, false);   // a rampa de 10 ms termina
            proc.loadBlockFile ("amp1", nam);
            renderImpulse (proc, 30, false);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
            return proc.getLatencySamples();
        };

        TimbrexProcessor on;
        const int expected = makeProc (on, true);
        TimbrexProcessor off;
        const int latency = makeProc (off, false);
        check (expected > 0 && latency == expected, "latência informada com o amp desligado = a da captura ("_u + juce::String (latency) + " de " + juce::String (expected) + ")");

        const auto y = renderImpulse (off, 10, true);
        bool onlyAtLatency = true;
        for (int i = 0; i < (int) y.size(); ++i)
            onlyAtLatency &= std::abs (y[(size_t) i] - (i == expected ? 1.0f : 0.0f)) < 1.0e-6f;
        check (onlyAtLatency, "o seco já sai atrasado pela latência: impulso inteiro na amostra "_u + juce::String (expected));

        off.setBlockEnabled ("amp1", true);
        const auto z = renderImpulse (off, 40, false);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        check (allFinite (z) && off.getLatencySamples() == latency, "ligar não muda a latência informada"_u);
    }

    // TBX-203 pelo processor de verdade: addBlock/removeBlock/moveBlock, chainMutex, timer e GC, com o áudio rodando.
    void testProcessorStress (const juce::File& nam)
    {
        std::cout << "Processor: 1.000 operacoes na cadeia com o audio rodando (TBX-203)" << std::endl;
        constexpr double sr = 44100.0;   // captura de 48 kHz: o amp reamostra e tem latência
        constexpr int block = 128, operations = 1000, drainBlocks = 64;
        const auto irFile = makeTestIr();

        TimbrexProcessor proc;
        proc.prepareToPlay (sr, block);
        proc.loadBlockFile ("amp1", nam);
        proc.loadBlockFile ("cab1", irFile);
        juce::Thread::sleep (300);   // a IR é montada numa thread do JUCE
        setParam (proc, "delay1.mix", 0.3f);
        setParam (proc, "room1.mix", 0.3f);

        std::atomic<bool> uiDone { false }, finite { true };
        std::atomic<int> blocksRun { 0 };
        AllocCounter::allocs.store (0);
        AllocCounter::frees.store (0);

        std::thread audio ([&]
        {
            juce::AudioBuffer<float> buffer (2, block);
            juce::MidiBuffer midi;
            const auto sine = makeSine (block * 64, sr, 110.0);
            int drained = 0;
            for (int b = 0; drained < drainBlocks; ++b)   // depois do último comando, mais alguns blocos adotam a última cadeia
            {
                if (uiDone.load()) ++drained;
                for (int ch = 0; ch < 2; ++ch)
                    buffer.copyFrom (ch, 0, sine.data() + (b % 64) * block, block);

                AllocCounter::active = true;
                proc.processBlock (buffer, midi);
                AllocCounter::active = false;

                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < block; ++i)
                        if (! std::isfinite (buffer.getSample (ch, i))) finite.store (false);
                ++blocksRun;
            }
        });

        const int createdBefore = TimbrexProcessorTestAccess::createdBlocks (proc);
        check (createdBefore == 5, "antes: só os 5 blocos da cadeia padrão existem"_u);

        juce::Random rng (11);
        const auto types = blockTypes();
        int done = 0, adds = 0, removes = 0, moves = 0, replaces = 0;
        for (int step = 0; done < operations; ++step)
        {
            const auto chain = proc.getChain();
            switch (rng.nextInt (5))
            {
                case 3:   // TBX-722: troca de modelo (só conta a que trocou de verdade) e, às vezes, desfaz e refaz com o áudio rodando
                    if (! chain.isEmpty())
                    {
                        const auto from = chain[rng.nextInt (chain.size())];
                        if (const auto to = proc.replaceBlock (from, types[(size_t) rng.nextInt ((int) types.size())].id); to.isNotEmpty() && to != from)
                        {
                            ++done; ++replaces;
                            if (rng.nextBool()) { proc.undo(); if (rng.nextBool()) proc.redo(); }
                        }
                    }
                    break;
                case 0: if (! proc.addBlock (types[(size_t) rng.nextInt ((int) types.size())].id, rng.nextInt (chain.size() + 1)).isEmpty()) { ++done; ++adds; } break;
                case 1: if (! chain.isEmpty() && proc.removeBlock (chain[rng.nextInt (chain.size())])) { ++done; ++removes; } break;
                case 2: if (chain.size() > 1 && proc.moveBlock (chain[rng.nextInt (chain.size())], rng.nextInt (chain.size()))) { ++done; ++moves; } break;
                default:
                    if (! chain.isEmpty()) proc.setBlockEnabled (chain[rng.nextInt (chain.size())], rng.nextBool());
                    setParam (proc, "greendrive1.mode", (float) rng.nextInt (2));
                    setParam (proc, "tremolo1.wave", (float) rng.nextInt (2));
                    break;
            }
            if (step % 25 == 10)   // a captura volta (remover o amp limpa o arquivo) e o amp antigo sai pelo timer
                proc.loadBlockFile ("amp1", nam);

            TimbrexProcessorTestAccess::tick (proc);   // GC, blocos aposentados, arquivos pendentes (o timer da interface)
            const int target = blocksRun.load() + 1 + rng.nextInt (8);   // às vezes publica por cima de uma cadeia ainda pendente
            while (blocksRun.load() < target)
                std::this_thread::yield();
        }
        uiDone.store(true);
        audio.join();
        TimbrexProcessorTestAccess::tick (proc);
        TimbrexProcessorTestAccess::tick (proc);
        irFile.deleteFile();

        check (TimbrexProcessorTestAccess::lastChainAdopted (proc), "a última cadeia publicada foi adotada ("_u + juce::String (adds) + " adições, "
                                                                        + juce::String (removes) + " remoções, " + juce::String (moves) + " movimentos, " + juce::String (replaces) + " trocas de modelo, "
                                                                        + juce::String (blocksRun.load()) + " blocos de áudio)");
        check (finite.load(), "saída sempre finita"_u);
        check (AllocCounter::allocs.load() == 0 && AllocCounter::frees.load() == 0 && TimbrexProcessorTestAccess::createdBlocks (proc) > createdBefore,
               "nenhuma alocação/liberação no processBlock, com "_u + juce::String (TimbrexProcessorTestAccess::createdBlocks (proc) - createdBefore) + " blocos criados e medidos com o áudio rodando (" + juce::String (AllocCounter::allocs.load()) + " new, "
                   + juce::String (AllocCounter::frees.load()) + " delete)");
        check (TimbrexProcessorTestAccess::heldChains (proc) == 1, "sem vazamento: só a cadeia ativa continua guardada ("_u
                                                                       + juce::String ((int) TimbrexProcessorTestAccess::heldChains (proc)) + ")");
    }

    // TBX-702: blocos criados quando entram na cadeia, até 4 por tipo; presets e estado com as instâncias novas
    void testPoolOnDemand (const juce::File& nam)
    {
        std::cout << "Pool sob demanda e 4 instancias por tipo (TBX-702)" << std::endl;
        using Access = TimbrexProcessorTestAccess;
        constexpr double sr = 48000.0;
        TimbrexProcessor p;
        check (Access::createdBlocks (p) == 5, "abrir cria só os 5 blocos da cadeia padrão"_u);
        p.prepareToPlay (sr, 128);

        check (p.addBlock ("amp") == "amp2" && p.addBlock ("amp") == "amp3" && p.addBlock ("amp") == "amp4", "quatro amps na cadeia"_u);
        check (p.addBlock ("greendrive", 0) == "greendrive1" && p.addBlock ("greendrive", 0) == "greendrive2" && p.addBlock ("greendrive", 0) == "greendrive3",
               "três Green Drives"_u);
        for (const auto* id : { "amp1", "amp2", "amp3", "amp4" })
            check (p.loadBlockFile (id, nam).isEmpty(), juce::String (id) + ": captura carregada");
        const auto y = renderProcessor (p, makeRichSignal ((int) sr, sr, 0.3, 0.0), 128)[0];
        check (allFinite (y) && rms (y) > 0.0f, "a cadeia com 4 amps e 3 drives toca (criados já preparados)"_u);

        const int created = Access::createdBlocks (p);
        auto* drive = Access::block (p, "greendrive3");
        p.removeBlock ("greendrive3");
        p.undo();
        check (created == 11 && Access::createdBlocks (p) == created && Access::block (p, "greendrive3") == drive, "remover e desfazer reaproveita o mesmo bloco"_u);

        setParam (p, "greendrive3.drive", 0.8f);
        juce::MemoryBlock state;
        p.getStateInformation (state);
        TimbrexProcessor q;
        q.prepareToPlay (sr, 128);
        q.setStateInformation (state.getData(), (int) state.getSize());
        check (q.getChain() == p.getChain() && near (param (q, "greendrive3.drive"), 0.8f) && q.getBlockFile ("amp4") == nam, "estado do host com instâncias 3 e 4: ida e volta"_u);

        // o host pode carregar o estado noutra thread enquanto a interface edita e o áudio é reconfigurado
        bool sound = true;
        for (int i = 0; i < 20; ++i)
        {
            TimbrexProcessor r;
            std::thread host ([&] { r.setStateInformation (state.getData(), (int) state.getSize()); });
            std::thread device ([&] { r.prepareToPlay (i % 2 == 0 ? 96000.0 : sr, 64); });
            r.addBlock ("cloud");
            r.addBlock ("plate");
            host.join();
            device.join();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
            sound = sound && allFinite (renderProcessor (r, makeSine (4096, sr, 220.0), 64)[0]);
            for (const auto& id : r.getChain())
                sound = sound && Access::block (r, id) != nullptr;
        }
        check (sound, "20 rodadas de criação de blocos com prepareToPlay e estado do host em outras threads"_u);
    }

    // TBX-702: custo por bloco medido no ChainRunner, com um bloco que gasta um tempo conhecido
    void testLoadTelemetry()
    {
        std::cout << "Custo por bloco no callback (TBX-702)" << std::endl;
        struct Spin final : Block
        {
            using Block::Block;
            double us = 200.0, burstUs = 0.0;   // o segundo, a cada 4 callbacks
            int calls = 0;
            void prepare (const juce::dsp::ProcessSpec&) override {}
            void process (juce::dsp::ProcessContextReplacing<float>&, const BlockContext&) noexcept override
            {
                const double wait = us + (++calls % 4 == 0 ? burstUs : 0.0);
                const auto start = juce::Time::getHighResolutionTicks();
                while (juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - start) < wait * 1.0e-6) {}
            }
            void reset() noexcept override {}
        };
        std::atomic<float> bypass { 0.0f };
        Spin steady ("a", &bypass), burst ("b", &bypass);
        burst.burstUs = 400.0;
        const auto chainOf = [] (std::initializer_list<Block*> blocks)
        {
            auto c = std::make_unique<Chain>();
            for (auto* b : blocks)
                c->blocks[(size_t) c->size++] = b;
            return c;
        };
        ChainRunner runner;
        runner.publish (chainOf ({ &steady, &burst }));
        runner.prepare ({ 48000.0, 128, 2 });
        juce::AudioBuffer<float> buffer (2, 128), scratch (2, 128);
        buffer.clear();
        const auto run = [&] (int callbacks) { for (int i = 0; i < callbacks; ++i) runner.process (buffer, scratch, {}); };

        run (100);
        check (steady.getMeanLoad() < 0.0f, "menos de 0,5 s de áudio: ainda sem medida"_u);
        run (500);   // 1,6 s
        // prazo de 2667 µs: 200 µs = 7,5 %; o de saltos tem média 300 µs = 11,25 % e pico de 600 µs = 22,5 %
        check (steady.getMeanLoad() >= 0.075f && steady.getMeanLoad() < 0.12f, "média do bloco constante: "_u + juce::String (100.0f * steady.getMeanLoad(), 2) + " % (gasta 7,5 %)");
        check (burst.getMeanLoad() >= 0.11f && burst.getMeanLoad() < 0.17f, "média do bloco em saltos: "_u + juce::String (100.0f * burst.getMeanLoad(), 2) + " % (gasta 11,25 %)");
        check (burst.getExcessLoad() >= 0.08f, "o pico dos saltos aparece no excesso: "_u + juce::String (100.0f * burst.getExcessLoad(), 2) + " % (11,25 % acima da média)");

        const float before = steady.getMeanLoad();
        bypass.store (1.0f);
        run (400);
        check (near (steady.getMeanLoad(), before) || steady.getMeanLoad() > 0.07f, "desligado, guarda a última medida"_u);
        bypass.store (0.0f);
        steady.restartLoad();
        check (steady.getMeanLoad() < 0.0f, "restartLoad: volta a não medido"_u);
        run (100);
        check (steady.getMeanLoad() < 0.0f, "e só publica depois de uma janela inteira"_u);

        TimbrexProcessor p;
        p.prepareToPlay (48000.0, 128);
        p.addBlock ("greendrive");
        TimbrexProcessorTestAccess::tick (p);   // o primeiro depois do prepareToPlay zera o histórico
        renderProcessor (p, makeRichSignal (96000, 48000.0, 0.3, 0.0), 128);
        TimbrexProcessorTestAccess::tick (p);
        check (TimbrexProcessorTestAccess::block (p, "greendrive1")->getMeanLoad() > 0.0f && p.getCpuPeak() > 0.0f && p.getCpuPeak() >= p.getCpuLoad(),
               "no processor: Green Drive medido em "_u + juce::String (100.0f * TimbrexProcessorTestAccess::block (p, "greendrive1")->getMeanLoad(), 2) + " %, pico do callback "
                   + juce::String (100.0f * p.getCpuPeak(), 1) + " %");
        check (! p.isCalibrating(), "depois de 2 s de áudio, todo bloco ligado foi medido"_u);
        for (int i = 0; i < 10; ++i) TimbrexProcessorTestAccess::tick (p);
        check (p.getCpuPeak() <= 0.0f, "sem áudio, o pico volta a zero em 1 s"_u);
        p.prepareToPlay (48000.0, 256);
        check (TimbrexProcessorTestAccess::block (p, "greendrive1")->getMeanLoad() < 0.0f, "mudar o buffer zera as medidas"_u);
        check (p.isCalibrating(), "e a estimativa volta a calibrar"_u);

        // callbacks atrasados: com o prazo encolhido a quase nada, todos passam dele
        juce::AudioBuffer<float> one (2, 1);
        juce::MidiBuffer midi;
        const auto runOne = [&] { for (int i = 0; i < 400; ++i) { one.clear(); one.setSample (0, 0, 0.1f); p.processBlock (one, midi); } };
        p.resetLateBlocks();
        TimbrexProcessorTestAccess::shrinkDeadline (p);
        runOne();
        const int late = p.getLateBlocks();
        check (late == 400, "callbacks acima do prazo são contados ("_u + juce::String (late) + ")");
        p.prepareToPlay (48000.0, 128);
        check (p.getLateBlocks() == late, "mudar a configuração de áudio não apaga o total"_u);
        p.setNonRealtime (true);
        TimbrexProcessorTestAccess::shrinkDeadline (p);
        runOne();
        check (p.getLateBlocks() == late, "no bounce offline não conta"_u);
        p.setNonRealtime (false);
        p.resetLateBlocks();
        check (p.getLateBlocks() == 0, "Reset zera"_u);
    }

    /** Captura LSTM de tamanho `hidden`; `rate` 0 = sem taxa declarada (roda na taxa do host). */
    juce::File makeLstm (const juce::File& dir, int hidden, double rate, double weight = 0.01)
    {
        juce::StringArray w;
        for (int i = 0; i < 4 * hidden * (1 + hidden) + 4 * hidden + 2 * hidden + hidden + 1; ++i)
            w.add (juce::String (weight));
        const auto f = dir.getChildFile ("lstm" + juce::String (hidden) + "-" + juce::String ((int) rate) + "-" + juce::String (weight) + ".nam");
        f.replaceWithText ("{ \"version\": \"0.5.4\", \"architecture\": \"LSTM\", \"config\": { \"input_size\": 1, \"hidden_size\": " + juce::String (hidden)
                           + ", \"num_layers\": 1 }, \"weights\": [" + w.joinIntoString (",") + "]" + (rate > 0.0 ? ", \"sample_rate\": " + juce::String (rate) : juce::String()) + " }");
        return f;
    }

    // TBX-702: o custo de uma captura separa arquitetura, tamanho, taxa declarada, reamostragem e configuração de áudio, e é o mesmo para
    // capturas com a mesma rede
    void testCaptureCost (const juce::File& waveNet)
    {
        std::cout << "Custo das capturas (TBX-702)" << std::endl;
        const auto dir = testTemp().getNonexistentChildFile ("timbrex-custo", {});
        dir.createDirectory();
        const auto pct = [] (double v) { return juce::String (100.0 * v, 2) + " %"; };
        const auto costOf = [] (const juce::File& f, double hostRate, int block)
        {
            NamAmp amp;
            amp.prepare (hostRate, block);
            return amp.loadModel (f).isEmpty() ? amp.getModelLoad() : -1.0f;
        };
        // o que o process() gasta de verdade, com a reamostragem: mediana de 15 trechos de ~20 ms
        const auto realCost = [] (const juce::File& f, double hostRate, int block)
        {
            const juce::ScopedNoDenormals noDenormals;
            NamAmp amp;
            amp.prepare (hostRate, block);
            amp.loadModel (f);
            std::vector<float> x ((size_t) block, 0.0f);
            const int calls = juce::jmax (1, (int) (0.02 * hostRate / block));
            std::vector<double> runs;
            for (int r = 0; r < 15; ++r)
            {
                const auto t0 = juce::Time::getHighResolutionTicks();
                for (int i = 0; i < calls; ++i)
                {
                    std::fill (x.begin(), x.end(), 0.0f);
                    amp.process (x.data(), block);
                }
                runs.push_back (juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * hostRate / (calls * block));
            }
            std::nth_element (runs.begin(), runs.begin() + 7, runs.end());
            return runs[7];
        };

        // a mesma WaveNet do exemplo (sem taxa declarada), agora declarando 48 kHz
        const auto waveNet48 = dir.getChildFile ("wavenet48.nam");
        {
            auto json = juce::JSON::parse (waveNet);
            json.getDynamicObject()->setProperty ("sample_rate", 48000.0);
            waveNet48.replaceWithText (juce::JSON::toString (json, true));
        }

        const float small = costOf (makeLstm (dir, 16, 48000.0), 48000.0, 128), large = costOf (makeLstm (dir, 64, 48000.0), 48000.0, 128), wave = costOf (waveNet, 48000.0, 128);
        check (withinTime (large > 2.0f * small), "tamanho: LSTM de 16 "_u + pct (small) + ", de 64 " + pct (large));
        check (withinTime (wave > 1.3f * small && std::abs (wave - large) > 0.0f), "arquitetura: WaveNet "_u + pct (wave));
        check (juce::exactlyEqual (small, costOf (makeLstm (dir, 16, 48000.0, 0.02), 48000.0, 128)), "mesma rede com outros pesos: exatamente o mesmo custo"_u);
        check (juce::exactlyEqual (wave, costOf (waveNet48, 48000.0, 128)), "a 48 kHz, declarar 48 kHz ou não declarar dá no mesmo"_u);

        const float free96 = costOf (waveNet, 96000.0, 128), fixed96 = costOf (waveNet48, 96000.0, 128);
        check (withinTime (free96 > 1.3f * fixed96), "a 96 kHz: sem taxa roda a 96 ("_u + pct (free96) + "), declarando 48 roda a 48 e reamostra (" + pct (fixed96) + ")");

        // numa rede pequena quase todo o custo é a reamostragem
        const auto tiny = makeLstm (dir, 3, 48000.0);
        const float direct = costOf (tiny, 48000.0, 32);
        for (const auto& [rate, block] : { std::pair { 44100.0, 128 }, std::pair { 96000.0, 64 }, std::pair { 192000.0, 32 } })
        {
            const float estimated = costOf (tiny, rate, block);
            const double real = realCost (tiny, rate, block);
            check (withinTime (estimated > 1.2f * direct && estimated > 0.6 * real && estimated < 1.7 * real),
                   "reamostragem de "_u + juce::String (rate / 1000.0, 1) + " kHz/" + juce::String (block) + ": estimado " + pct (estimated) + ", medido " + pct (real) + " (sem reamostrar " + pct (direct) + ")");
        }
        const double realWave = realCost (waveNet48, 192000.0, 32);
        const float waveCost = costOf (waveNet48, 192000.0, 32);
        check (withinTime (waveCost > 0.6 * realWave && waveCost < 1.7 * realWave), "WaveNet de 48 kHz a 192 kHz/32: estimado "_u + pct (waveCost) + ", medido " + pct (realWave));

        // reabrir o áudio noutra taxa atualiza o custo da captura carregada, e voltar devolve o mesmo valor
        NamAmp amp;
        amp.prepare (48000.0, 128);
        amp.loadModel (waveNet48);
        std::vector<float> x (128, 0.0f);
        amp.process (x.data(), 128);   // a captura passa para a thread de áudio
        const float at48 = amp.getModelLoad();
        amp.prepare (192000.0, 32);
        const float at192 = amp.getModelLoad();
        amp.prepare (48000.0, 128);
        check (juce::exactlyEqual (at192, waveCost) && juce::exactlyEqual (amp.getModelLoad(), at48), "mudar a taxa e o buffer atualiza o custo ("_u + pct (at48) + " -> " + pct (at192) + ")");
        dir.deleteRecursively();
    }

    // TBX-702: regras do orçamento, com custos postos à mão
    void testBudgetRules (const juce::File& nam)
    {
        std::cout << "Regras do orcamento (TBX-702)" << std::endl;
        using Access = TimbrexProcessorTestAccess;
        using budget::Level;
        constexpr double sr = 48000.0;
        constexpr int block = 128;
        const auto item = [] (const char* type) { budget::Item i; i.type = type; return i; };
        const auto pct = [] (float v) { return juce::String (100.0f * v, 1) + " %"; };

        check (budget::levelFor (0.699f) == Level::ok && budget::levelFor (0.70f) == Level::warn && budget::levelFor (0.849f) == Level::warn
                   && budget::levelFor (0.85f) == Level::confirm && budget::levelFor (0.999f) == Level::confirm && budget::levelFor (1.0f) == Level::over,
               "limites de 70, 85 e 100 %"_u);
        check (budget::check (1.2f, 1.1f).level == Level::warn && budget::check (0.5f, 1.1f).level == Level::over, "edição que alivia a carga nunca é barrada"_u);

        // depois de um "sim": não repete a pergunta à toa, mas não esconde a carga que sobe
        const auto at = [] (float v) { return budget::check (0.0f, v); };
        check (budget::needsConfirm (at (0.90f), 0.0f) && ! budget::needsConfirm (at (0.84f), 0.0f), "sem nada aceito, pergunta a partir de 85 %"_u);
        check (! budget::needsConfirm (at (0.93f), 0.90f) && budget::needsConfirm (at (0.96f), 0.90f), "aceito em 90 %: 93 % passa, 96 % pergunta de novo"_u);
        check (budget::needsConfirm (at (1.01f), 0.98f) && ! budget::needsConfirm (at (1.04f), 1.01f) && budget::needsConfirm (at (1.10f), 1.01f),
               "passar de 100 % sempre pergunta, e acima disso a cada 5 pontos"_u);

        // a sugestão de buffer dilui o pico, não a média
        {
            auto hops = item ("octaver");
            budget::Check c = budget::check (0.0f, budget::peak ({ hops }, 192000.0, 32, 1.0f));
            budget::suggestBuffer (c, { hops }, 192000.0, 32, 1.0f);
            check (c.betterBuffer == 128 && c.betterPeak < 0.70f, "Octaver a 192 kHz/32: sugere 128 ("_u + pct (c.peak) + " -> " + pct (c.betterPeak) + ")");
            hops.mean = 0.10f;
            hops.excess = 0.80f;
            c = budget::check (0.0f, budget::peak ({ hops }, sr, 64, 1.0f));
            budget::suggestBuffer (c, { hops }, sr, 64, 1.0f);
            check (c.betterBuffer == 128 && std::abs (c.betterPeak - 0.50f) < 0.01f, "com o bloco medido: 90 % em 64 vira 50 % em 128 ("_u + pct (c.betterPeak) + ")");
            hops.mean = 0.95f;
            hops.excess = 0.02f;
            c = {};
            budget::suggestBuffer (c, { hops }, sr, 64, 1.0f);
            check (c.betterBuffer == 0, "média alta: nenhum buffer basta, e ele não promete"_u);
        }

        bool all = true;
        for (const auto& t : blockTypes())
        {
            auto i = item (t.id);
            i.fileLoad = 0.01f;   // amp e cab: custam o arquivo
            const float one = budget::peak ({ i }, sr, block, 1.0f);
            all = all && one > 0.0f && one < 0.2f && budget::peak ({ i }, 4.0 * sr, block, 1.0f) >= one;
        }
        check (all, "todo tipo tem custo na tabela, e ele não cai com a taxa"_u);
        check (budget::peak ({ item ("amp"), item ("cab") }, sr, block, 1.5f) <= 0.0f, "amp e cab sem arquivo não custam nada"_u);

        // 192k/32, contra as medidas do ADR-008 §1: só o pico dos blocos em saltos cresce com a taxa
        const auto fast = [&] (const char* type, float fileLoad) { auto i = item (type); i.fileLoad = fileLoad; return budget::peak ({ i }, 192000.0, 32, 1.0f); };
        check (fast ("yellowdist", 0.0f) < 0.30f && fast ("amp", 0.238f) < 0.55f, "192 kHz/32: Yellow "_u + pct (fast ("yellowdist", 0.0f)) + " e amp " + pct (fast ("amp", 0.238f)) + ", sem inflar o pico");
        check (fast ("octaver", 0.0f) > 1.0f && fast ("spring", 0.0f) > 0.10f, "192 kHz/32: o Octaver não cabe ("_u + pct (fast ("octaver", 0.0f)) + ")");

        const float before = budget::peak ({ item ("yellowdist"), item ("chorus") }, sr, block, 1.5f), after = budget::peak ({ item ("chorus"), item ("yellowdist") }, sr, block, 1.5f);
        check (after > 1.5f * before, "o pedal custa mais depois de um efeito estéreo ("_u + pct (before) + " -> " + pct (after) + ")");

        TimbrexProcessor p;
        check (p.getEstimatedPeak() <= 0.0f && p.checkAdd ("cloud").level == Level::ok, "sem áudio não há orçamento a aplicar"_u);
        p.prepareToPlay (sr, block);
        for (const auto& id : p.getChain())
            p.removeBlock (id);
        p.addBlock ("greendrive");
        constexpr float mean = 0.0288f;   // a tabela x 1,5: o fator da máquina fica no padrão
        const auto setPeak = [&] (float excess) { Access::setLoad (p, "greendrive1", mean, excess); };

        const auto chain = p.getChain();
        for (const auto& [excess, level] : { std::pair { 0.30f, Level::ok }, { 0.66f, Level::warn }, { 0.80f, Level::confirm }, { 0.95f, Level::over } })
        {
            setPeak (excess);
            const auto c = p.checkAdd ("yellowdist");
            check (c.level == level && std::abs (c.peak - (mean + excess + 0.068f)) < 0.003f, "Yellow com a cadeia em "_u + pct (mean + excess) + ": pico estimado " + pct (c.peak));
        }
        check (p.getChain() == chain, "a consulta não mexe na cadeia"_u);
        check (p.checkReplace ("greendrive1", "tremolo").level == Level::ok, "trocar por um modelo mais leve cabe"_u);
        setPeak (0.60f);
        check (p.checkAdd ("greendrive").level == Level::over, "mais um do mesmo tipo usa o custo medido, não a tabela"_u);

        const float on = p.getEstimatedPeak();
        p.setBlockEnabled ("greendrive1", false);
        check (near (p.getEstimatedPeak(), on), "bloco desligado conta como ligado ("_u + pct (on) + ")");
        p.setBlockEnabled ("greendrive1", true);

        p.addBlock ("room");
        Access::setLoad (p, "room1", 0.0002f, 0.0f);   // Mix em 0: ligado, mas não processa
        check (p.getEstimatedPeak() > on + 0.01f, "bloco com o Mix em 0 conta pela tabela"_u);
        p.removeBlock ("room1");

        // captura: a regra vale antes de ela entrar
        p.addBlock ("amp");
        setPeak (0.98f);
        budget::Check gate;
        check (p.loadBlockFile ("amp1", nam, &gate).isNotEmpty() && gate.level >= Level::confirm && p.getBlockFile ("amp1") == juce::File()
                   && Access::block (p, "amp1")->getFileLoad() <= 0.0f, "captura acima do orçamento: nada muda ("_u + pct (gate.peak) + ")");
        setPeak (0.0f);
        check (p.loadBlockFile ("amp1", nam, &gate).isEmpty() && gate.level == Level::ok && p.getBlockFile ("amp1") == nam, "com folga, carrega"_u);
        const float capture = Access::block (p, "amp1")->getFileLoad();
        check (capture > 0.0f && capture < 0.5f, "a captura foi cronometrada ao carregar: "_u + pct (capture));

        // trocar por outra do mesmo peso não aumenta a carga: cabe mesmo com a cadeia acima de 100 % e o amp medido abaixo da estimativa
        setPeak (1.2f);
        Access::setLoad (p, "amp1", 0.4f * capture, 0.0f);
        check (p.loadBlockFile ("amp1", nam, &gate).isEmpty() && gate.level == Level::warn, "captura do mesmo peso com a cadeia no vermelho: troca ("_u + pct (gate.peak) + ")");

        // capturas cada vez um pouco mais pesadas não passam uma a uma: com a cadeia acima de 100 %, nenhuma troca pode aumentar a carga
        {
            const auto dir = testTemp().getNonexistentChildFile ("timbrex-lstm", {});
            dir.createDirectory();
            const auto lstm = [&] (int hidden) { return makeLstm (dir, hidden, 48000.0); };
            const auto load = [&] { return Access::block (p, "amp1")->getFileLoad(); };
            check (p.loadBlockFile ("amp1", lstm (16)).isEmpty(), "ponto de partida: LSTM de 16"_u);
            const float start = load();
            int accepted = 0;
            for (int hidden = 17; hidden <= 64; ++hidden)
                accepted += p.loadBlockFile ("amp1", lstm (hidden), &gate).isEmpty() ? 1 : 0;
            check (load() <= start, "de 16 a 64, uma a uma: a carga não passa da inicial ("_u + pct (start) + " -> " + pct (load()) + ", " + juce::String (accepted) + " trocas aceitas)");
            check (p.loadBlockFile ("amp1", lstm (64)).isEmpty() && load() > start, "a de 64 pesa mais ("_u + pct (load()) + ")");
            check (p.loadBlockFile ("amp1", lstm (16), &gate).isEmpty() && gate.level == Level::warn, "voltar à mais leve é sempre possível"_u);
            float same = load();
            for (int i = 0; i < 20; ++i)
            {
                check (p.loadBlockFile ("amp1", lstm (16), &gate).isEmpty(), "a mesma captura de novo"_u);
                same = juce::jmax (same, std::abs (load() - same) > 0.0f ? 1.0f : same);
            }
            check (same < 1.0f, "a mesma rede tem sempre o mesmo custo, apesar da cronometragem"_u);
            check (p.loadBlockFile ("amp1", nam).isEmpty(), "volta à captura do teste"_u);
            dir.deleteRecursively();
        }
        setPeak (0.0f);

        // trocar um bloco mono por um estéreo encarece os pedais que vêm depois, e a conta inclui isso
        {
            TimbrexProcessor q;
            q.prepareToPlay (sr, block);
            for (const auto& id : q.getChain())
                q.removeBlock (id);
            for (const auto* type : { "tremolo", "yellowdist", "bigfuzz" })
                q.addBlock (type);
            const float dual = budget::peak ({ item ("chorus"), item ("yellowdist"), item ("bigfuzz") }, sr, block, budget::defaultScale);
            const auto c = q.checkReplace ("tremolo1", "chorus");
            check (near (c.peak, dual) && c.peak > 1.5f * q.getEstimatedPeak(), "Tremolo -> Chorus antes de dois pedais: "_u + pct (q.getEstimatedPeak()) + " -> " + pct (c.peak));
        }

        // mudar a configuração: volta à tabela, guardando o fator medido na máquina; a cadeia não muda
        p.removeBlock ("amp1");
        Access::setLoad (p, "greendrive1", 2.0f * mean, 0.0f);   // máquina 2x mais lenta
        p.prepareToPlay (sr, block);
        const float slow = p.getEstimatedPeak();
        check (slow > 1.4f * mean && slow < 2.2f * mean && p.getChain() == chain, "nova configuração: tabela x o fator medido ("_u + pct (slow) + ")");

        // presets e estado nunca são barrados
        TimbrexProcessor heavy;
        heavy.prepareToPlay (192000.0, 32);
        juce::StringArray blocks;
        for (const auto* type : { "bigfuzz", "yellowdist" })
            for (int n = 1; n <= 4; ++n)
                blocks.add (juce::String ("{ \"id\": \"") + type + juce::String (n) + "\", \"type\": \"" + type + "\" }");
        const auto r = heavy.loadPresetJson (R"({ "format": "timbrex", "version": 3, "chain": [ )" + blocks.joinIntoString (", ") + " ] }");
        check (r.ok && r.warnings.isEmpty() && heavy.getChain().size() == 8 && heavy.getEstimatedPeak() > 1.0f, "preset acima do orçamento abre inteiro ("_u + pct (heavy.getEstimatedPeak()) + ")");
        check (heavy.checkAdd ("odc").level == Level::over && heavy.checkReplace ("bigfuzz1", "boost").level < Level::confirm, "nele, acrescentar passa de 100 % e aliviar não pergunta"_u);
    }

    // TBX-401 a 406 e 410: efeitos do M4 ligados na cadeia -----------------------------------
    void testEffectBlocks()
    {
        std::cout << "Efeitos do M4 como blocos (TBX-401 a 407, 409, 410)" << std::endl;
        constexpr double sr = 48000.0;
        constexpr int block = 128;

        int instances = 0;
        for (const auto& type : blockTypes())
            instances += type.maxInstances;
        check (instances <= kPoolSize, "pool comporta todas as instâncias: "_u + juce::String (instances) + " de " + juce::String (kPoolSize));

        struct Case { const char* type; const char* paramId; const char* hostName; std::vector<std::pair<const char*, float>> setup; };
        const std::vector<Case> cases {
            { "room",       "room1.mod",           "Room 1: Mod",                 { { "room1.mix", 0.6f }, { "room1.mod", 1.0f }, { "room1.predelay", 20.0f } } },
            { "hall",       "hall1.lowdamp",       "Hall 1: Low Damp",            { { "hall1.mix", 0.6f } } },
            { "plate",      "plate1.damping",      "Plate 1: High Damp",          { { "plate1.mix", 0.6f } } },
            { "spring",     "spring1.spin",        "Spring 1: Spin",              { { "spring1.mix", 0.6f }, { "spring1.spin", 0.9f } } },
            { "cloud",      "cloud1.diffusion",    "Cloud 1: Diffusion",          { { "cloud1.mix", 0.6f }, { "cloud1.diffusion", 0.4f } } },
            { "compressor", "compressor1.threshold", "Compressor 1: Threshold",      { { "compressor1.threshold", -40.0f }, { "compressor1.ratio", 10.0f } } },
            { "eq",         "eq1.b2gain",          "EQ 1: Band 2 Gain",         { { "eq1.b2freq", 330.0f }, { "eq1.b2gain", 12.0f } } },
            { "chorus",     "chorus1.rate",        "Chorus 1: Rate",              {} },
            { "phaser",     "phaser1.centre",      "Phaser 1: Center", {} },
            { "tremolo",    "tremolo1.depth",      "Tremolo 1: Depth",     {} },
            { "delay",      "delay1.division",     "Delay 1: Division",    { { "delay1.mix", 0.5f } } },
            { "dualdelay",  "dualdelay1.divl",     "Dual Delay 1: Division L", { { "dualdelay1.mix", 0.5f }, { "dualdelay1.sync", 0.0f }, { "dualdelay1.tempo", 240.0f }, { "dualdelay1.divl", 11.0f } } },
            { "wah",        "wah1.pedal",          "Wah 1: Pedal",                {} },
            { "pitch",      "pitch1.shift",        "Pitch 1: Shift",              {} },
            { "octaver",    "octaver1.down",       "Octaver 1: Down",             {} },
            { "greendrive", "greendrive1.drive",   "Green Drive 1: Drive",        { { "greendrive1.drive", 1.0f }, { "greendrive1.level", 1.0f } } },
            { "bbdrive",    "bbdrive1.gain",       "BB Drive 1: Gain",            { { "bbdrive1.gain", 0.7f }, { "bbdrive1.volume", 1.0f } } },
            { "centauro",   "centauro1.treble",    "Centauro 1: Treble",          { { "centauro1.gain", 0.7f }, { "centauro1.output", 1.0f } } },
            { "odc",        "odc1.mode",           "ODC 1: HP/LP",                { { "odc1.drive", 0.7f }, { "odc1.volume", 1.0f } } },
            { "rato",       "rato1.mode",          "Rato 1: Mode",                { { "rato1.distortion", 0.7f }, { "rato1.volume", 1.0f } } },
            { "yellowdist", "yellowdist1.mode",    "Yellow Distortion 1: Mode",   { { "yellowdist1.distortion", 0.7f }, { "yellowdist1.level", 1.0f } } },
            { "cruncher",   "cruncher1.headroom",  "Cruncher 1: Headroom",        { { "cruncher1.drive", 0.7f }, { "cruncher1.volume", 1.0f } } },
            { "rotary",     "rotary1.speed",       "Rotary 1: Speed",             { { "rotary1.speed", 1.0f } } },
            { "bigfuzz",    "bigfuzz1.version",    "Big Fuzz 1: Version",         { { "bigfuzz1.sustain", 0.7f }, { "bigfuzz1.volume", 0.5f } } },
            { "boost",      "boost1.gain",         "Boost 1: Gain",               { { "boost1.gain", 12.0f } } },
            { "dreamer",    "dreamer1.gain",       "Dreamer 1: Output",           {} },
            { "vocare",     "vocare1.cut",         "Vocare 1: Cut",               {} },
            { "albus",      "albus1.odon",         "Albus 1: Overdrive On",       {} },
            { "dreamercab", "dreamercab1.setup",   "Dreamer Cab 1: Mic Setup",    {} },
            { "albuscab",   "albuscab1.setup",     "Albus Cab 1: Mic Setup",      {} },
        };

        const auto input = makeRichSignal ((int) sr, sr, 0.3, 0.0);
        for (const auto& c : cases)
        {
            const juce::String id = juce::String (c.type) + "1";
            TimbrexProcessor proc;
            proc.prepareToPlay (sr, block);
            for (const auto& old : proc.getChain())
                proc.removeBlock (old);
            setParam (proc, ParamIDs::outputGain, 0.0f);

            check (proc.addBlock (c.type) == id, juce::String (c.type) + ": addBlock cria "_u + id);
            auto* p = findParam (proc, c.paramId);
            check (p != nullptr && p->getName (100) == juce::String::fromUTF8 (c.hostName), juce::String::fromUTF8 (c.hostName) + ": nome legível no host"_u);

            // todo parâmetro do tipo tem o prefixo "<Tipo> <n>: " e um texto de valor
            bool allNamed = true;
            for (auto* q : proc.getParameters())
                if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (q); r != nullptr && r->paramID.startsWith (id + "."))
                    allNamed &= r->getName (100).startsWith (juce::String::fromUTF8 (findBlockType (c.type)->displayName) + " 1: ")
                                && q->getText (q->getValue(), 20).isNotEmpty();
            check (allNamed, id + ": todos os parâmetros com nome \"<Tipo> 1: ...\" e texto de valor"_u);

            for (const auto& [pidStr, v] : c.setup)
                setParam (proc, pidStr, v);

            renderProcessor (proc, input, block);   // aquece (suavizadores, troca de cadeia)
            const auto y = renderProcessor (proc, input, block)[0];
            std::vector<float> diff (y.size());
            for (size_t i = 0; i < y.size(); ++i) diff[i] = y[i] - input[i];
            check (allFinite (y), id + ": saída finita com sinal"_u);
            check (rms (diff) > 0.02f * rms (input), id + ": faz efeito ligado (diferença "_u + juce::String (rms (diff) / rms (input), 3) + " do sinal)");

            juce::MessageManager::getInstance()->runDispatchLoopUntil (300);   // timer repassa a latência
            const int latency = proc.getLatencySamples();
            check ((latency > 0) == juce::StringArray { "greendrive", "bbdrive", "centauro", "odc", "rato", "yellowdist", "cruncher", "bigfuzz", "boost", "dreamer", "vocare", "albus" }.contains (c.type), id + ": latência informada "_u + juce::String (latency));   // os drives têm o oversampling

            proc.setBlockEnabled (id, false);
            renderProcessor (proc, input, block);   // rampa de 10 ms
            const auto z = renderProcessor (proc, input, block)[0];
            float err = 0.0f;
            for (int i = latency; i < (int) z.size(); ++i)
                err = juce::jmax (err, std::abs (z[(size_t) i] - input[(size_t) (i - latency)]));
            check (err < 1.0e-5f, id + (latency > 0 ? ": desligado, o sinal sai limpo e atrasado em "_u + juce::String (latency) + " amostras"
                                                    : ": desligado, o sinal passa limpo"_u) + " (erro " + juce::String (err, 7) + ")");

            juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
            check (proc.getLatencySamples() == latency, id + ": a latência não muda com o bypass"_u);
        }

        // Latência total informada ao host muda quando o Green Drive entra ou sai.
        {
            TimbrexProcessor proc;
            proc.prepareToPlay (sr, block);
            for (const auto& old : proc.getChain())
                proc.removeBlock (old);
            renderImpulse (proc, 10, false);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
            check (proc.getLatencySamples() == 0, "cadeia vazia: latência 0"_u);
            proc.addBlock ("greendrive");
            renderImpulse (proc, 10, false);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
            const int withPedal = proc.getLatencySamples();
            check (withPedal > 0, "com o Green Drive na cadeia, a latência informada sobe para "_u + juce::String (withPedal));
            proc.removeBlock ("greendrive1");
            renderImpulse (proc, 10, false);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
            check (proc.getLatencySamples() == 0, "sem o Green Drive, a latência volta a 0"_u);
        }

        // Tremolo sem Sync (TBX-412; volta no TBX-506): o bpm do BlockContext não mexe na taxa (padrão 4 Hz = 8 ciclos em 2 s).
        {
            TimbrexProcessor proc;
            auto tremolo = findBlockType ("tremolo")->create (proc.apvts, "tremolo1");
            tremolo->prepare ({ sr, (juce::uint32) block, 2 });
            setParam (proc, "tremolo1.depth", 1.0f);
            tremolo->pullParams();   // fora da cadeia ninguém traz o valor novo
            const char* const synced[] { "tremolo1.sync", "delay1.sync" };
            check (proc.apvts.getParameter ("delay1.pingpong") == nullptr && std::all_of (std::begin (synced), std::end (synced), [&] (const char* id) { return proc.apvts.getParameter (id) != nullptr && proc.apvts.getParameter (id)->getDefaultValue() < 0.5f; }),
                   "o pingpong do delay não existe mais; os Syncs do tremolo e do delay voltaram com o tempo global (TBX-506), desligados"_u);
            auto cycles = [&] (double bpm)
            {
                tremolo->reset();
                juce::AudioBuffer<float> buf (2, block);
                int count = 0;
                bool low = false;
                for (int b = 0; b < (int) (2 * sr) / block; ++b)
                {
                    for (int ch = 0; ch < 2; ++ch)
                        juce::FloatVectorOperations::fill (buf.getWritePointer (ch), 1.0f, block);
                    juce::dsp::AudioBlock<float> ab (buf);
                    juce::dsp::ProcessContextReplacing<float> ctx (ab);
                    tremolo->process (ctx, BlockContext { bpm });
                    for (int i = 0; i < block; ++i)
                    {
                        const bool now = buf.getSample (0, i) < 0.5f;
                        if (now && ! low) ++count;
                        low = now;
                    }
                }
                return count;
            };
            const int c120 = cycles (120.0), c60 = cycles (60.0);
            check (c120 == 8 && c60 == 8, "tremolo sem sync: 8 ciclos em 2 s (4 Hz) a 120 e a 60 bpm (medido "_u + juce::String (c120) + " e " + juce::String (c60) + ")");
        }
    }

    // Estado: ida e volta e conversão do estado antigo -------------------------------------
    void testState (const juce::File& nam)
    {
        std::cout << "Estado do host (ida e volta, estado antigo)" << std::endl;
        juce::MemoryBlock saved;
        juce::StringArray chain;
        {
            TimbrexProcessor a;
            a.removeBlock ("gate1");
            a.addBlock ("delay", 0);
            a.moveBlock ("room1", 1);
            setParam (a, "delay2.time", 123.0f);
            a.setBlockEnabled ("cab1", false);
            a.loadBlockFile ("amp1", nam);
            chain = a.getChain();
            a.getStateInformation (saved);
        }
        TimbrexProcessor b;
        b.setStateInformation (saved.getData(), (int) saved.getSize());
        check (b.getChain() == chain, "cadeia volta igual: "_u + b.getChain().joinIntoString (", "));
        check (near (param (b, "delay2.time"), 123.0f) && param (b, "cab1.bypass") == 1.0f, "parâmetros voltam iguais"_u);
        check (b.getBlockFile ("amp1") == nam && b.getBlockFile ("cab1") == juce::File(), "arquivo do amp volta; gabinete sem arquivo");

        // Estado antigo sobre um processor mexido: tudo que o estado antigo não traz volta ao padrão.
        const auto ir = makeTestIr();
        TimbrexProcessor c;
        c.removeBlock ("room1");
        c.setBlockEnabled ("delay1", false);
        setParam (c, "delay2.mix", 0.5f);
        const auto legacy = makeLegacyState (nam, ir);
        c.setStateInformation (legacy.getData(), (int) legacy.getSize());
        check (c.getChain() == juce::StringArray { "gate1", "amp1", "cab1", "delay1", "room1" }, "estado antigo: cadeia fixa gate1, amp1, cab1, delay1, room1");
        check (near (param (c, "gate1.threshold"), -60.0f) && near (param (c, "delay1.time"), 250.0f) && near (param (c, "room1.mix"), 0.25f)
                   && near (param (c, "inputGain"), 3.0f) && param (c, "amp1.normalize") == 1.0f,
               "estado antigo: ids convertidos (gateThreshold -> gate1.threshold, ...)");
        check (param (c, "delay1.bypass") == 0.0f && near (param (c, "delay2.mix"), 0.0f), "estado antigo: o resto volta ao padrão"_u);
        check (c.getBlockFile ("amp1") == nam && c.getBlockFile ("cab1") == ir, "estado antigo: namPath e irPath viram arquivo do amp1 e do cab1");
        ir.deleteFile();
    }

    // TBX-206 / TBX-207: presets .timbrex e desfazer ----------------------------------------
    /** Preferências de teste, um arquivo por execução: com nome fixo, outra execução junto o apagaria e a biblioteca viraria a do usuário. */
    juce::File testPreferences()
    {
        static const auto file = testTemp().getChildFile ("test.ui.settings");
        return file;
    }

    struct TempDir
    {
        juce::File dir;
        TempDir()  { dir = testTemp().getNonexistentChildFile ("timbrex-presets", ""); dir.createDirectory(); }
        ~TempDir()
        {
            ui::Preferences::useFile (testPreferences());
            dir.deleteRecursively();
        }
    };

    // Preferências num arquivo temporário: o teste não mexe nas do usuário.
    void useTempSettings (TimbrexProcessor&, const TempDir& t)
    {
        ui::Preferences::useFile (t.dir.getChildFile ("settings.ui.xml"));
        ui::Preferences::set ("outputLimiter", "00");   // como no main: os processors criados depois começam sem o limitador
    }

    bool isInChainOrGlobal (const juce::String& paramId, const juce::StringArray& chain)
    {
        if (paramId == ParamIDs::inputGain || paramId == ParamIDs::outputGain)
            return true;
        return chain.contains (paramId.upToFirstOccurrenceOf (".", false, false));
    }

    // Todos os parâmetros do preset (globais e da cadeia) iguais, valor a valor; os de fora da cadeia no padrão.
    bool sameParameters (TimbrexProcessor& a, TimbrexProcessor& b, juce::String& firstDiff)
    {
        const auto chain = a.getChain();
        for (auto* p : a.getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p); r != nullptr && r->paramID != ParamIDs::tunerMute && isInChainOrGlobal (r->paramID, chain))
                if (a.apvts.getRawParameterValue (r->paramID)->load() != b.apvts.getRawParameterValue (r->paramID)->load())
                {
                    firstDiff = r->paramID + ": " + juce::String (a.apvts.getRawParameterValue (r->paramID)->load(), 9) + " != "
                                + juce::String (b.apvts.getRawParameterValue (r->paramID)->load(), 9);
                    return false;
                }
        return true;
    }

    juce::var jsonBlock (const juce::String& json, const juce::String& id)
    {
        const auto root = juce::JSON::parse (json);
        if (auto* chain = root["chain"].getArray())
            for (const auto& b : *chain)
                if (b["id"].toString() == id)
                    return b;
        return {};
    }

    juce::String oneBlockPreset (const juce::String& id, const juce::String& type, const juce::String& library, const juce::String& absolute)
    {
        preset::Preset p;
        preset::Block b;
        b.id = id;
        b.type = type;
        b.file = { library, absolute };
        p.chain.push_back (b);
        return preset::toJson (p);
    }

    // TBX-417: Gain de entrada e EQ no Amp; Low Cut e High Cut no Gabinete. O som dos filtros é testado em EffectsTestsA;
    // aqui, a ligação: parâmetros, posição na cadeia, só com arquivo, bloco novo neutro, troca de arquivo, preset e desfazer.
    // (Tudo no padrão = cadeia antiga bit a bit: testChainMatchesFixedChain.)
    // TBX-714: a chave TS9 / TS808 do Green Drive. Parâmetro novo (versionHint 3, padrão TS9): preset antigo carrega como TS9 e o som de antes.
    // Rotary no bloco: o Speed do parâmetro tem de valer já no prepare e no reset (revisão do TBX-414). O DSP lê o Speed padrão (Slow)
    // no prepare e o reset põe o rotor no alvo; sem passar o parâmetro antes, Fast na carga do preset começava em Slow (~12 s de rampa).
    void testRotaryBlockSpeed()
    {
        std::cout << "Rotary: Speed do parâmetro vale no prepare e depois de religar o bloco (revisão do TBX-414)" << std::endl;
        constexpr double sr = 48000.0;
        constexpr int block = 128, total = 48000;
        const juce::dsp::ProcessSpec spec { sr, (juce::uint32) block, 2 };
        auto in = makeSine (total, sr, 3000.0, 0.0, 0.0, 0.0);   // 3 kHz: só a corneta; a fase do rotor muda a saída
        const auto low = makeSine (total, sr, 200.0);
        for (int i = 0; i < total; ++i)
            in[(size_t) i] = 0.5f * in[(size_t) i] + 0.5f * low[(size_t) i];

        const auto reference = [&] (Rotary::Speed speed)
        {
            Rotary fx;
            fx.setSpeed (speed);
            fx.prepare (spec);
            std::vector<float> out (in);
            for (int i = 0; i < total; i += block)
            {
                float* ch[2] = { out.data() + i, nullptr };   // L = R de entrada; só o canal 0 é comparado
                std::vector<float> r (in.begin() + i, in.begin() + i + block);
                ch[1] = r.data();
                juce::dsp::AudioBlock<float> ab (ch, 2, (size_t) block);
                juce::dsp::ProcessContextReplacing<float> ctx (ab);
                fx.process (ctx);
            }
            return out;
        };
        const auto fast = reference (Rotary::Speed::fast), slow = reference (Rotary::Speed::slow);

        const auto runBlock = [&] (Block& b)
        {
            std::vector<float> out (in);
            for (int i = 0; i < total; i += block)
            {
                float* ch[2] = { out.data() + i, nullptr };
                std::vector<float> r (in.begin() + i, in.begin() + i + block);
                ch[1] = r.data();
                juce::dsp::AudioBlock<float> ab (ch, 2, (size_t) block);
                juce::dsp::ProcessContextReplacing<float> ctx (ab);
                b.process (ctx, BlockContext {});
            }
            return out;
        };
        const auto maxDiff = [] (const std::vector<float>& a, const std::vector<float>& b)
        {
            float worst = 0.0f;
            for (size_t i = 0; i < a.size(); ++i)
                worst = std::max (worst, std::abs (a[i] - b[i]));
            return worst;
        };
        check (maxDiff (fast, slow) > 0.05f, "o sinal de teste distingue Fast de Slow ("_u + juce::String (maxDiff (fast, slow), 3) + ")");

        const auto& type = *std::find_if (blockTypes().begin(), blockTypes().end(), [] (const auto& t) { return juce::String (t.id) == "rotary"; });
        TimbrexProcessor proc;
        setParam (proc, "rotary1.speed", 1.0f);   // preset aberto com Fast: o parâmetro já vale antes do prepare
        {
            auto b = type.create (proc.apvts, "rotary1");
            b->prepare (spec);
            const float d = maxDiff (runBlock (*b), fast);
            check (d < 1.0e-5f, "Speed = Fast na carga: o bloco sai igual ao Rotary em Fast desde o primeiro bloco (diferença "_u + juce::String (d, 6) + ")");
        }
        setParam (proc, "rotary1.speed", 0.0f);
        {
            auto b = type.create (proc.apvts, "rotary1");
            b->prepare (spec);
            runBlock (*b);
            setParam (proc, "rotary1.speed", 1.0f);   // muda com o bloco desligado; o runner chama reset() ao religar, antes do process
            b->pullParams();   // fora da cadeia ninguém traz o valor novo
            b->reset();
            const float d = maxDiff (runBlock (*b), fast);
            check (d < 1.0e-5f, "Speed mudado com o bloco desligado: ao religar parte da velocidade nova (diferença "_u + juce::String (d, 6) + ")");
        }
    }

    struct FakePlayHead final : juce::AudioPlayHead
    {
        std::optional<double> bpm;
        bool hasPosition = true, playing = false;
        std::optional<double> ppq;
        juce::Optional<PositionInfo> getPosition() const override
        {
            if (! hasPosition)
                return {};
            PositionInfo info;
            if (bpm)
                info.setBpm (*bpm);
            if (ppq)
                info.setPpqPosition (*ppq);
            info.setIsPlaying (playing);
            return info;
        }
    };

    // TBX-506: o som que as versões até o preset 5 davam, gravado por elas (Tests/tempo-v5.json, `TimbrexTests --record-tempo`). Presets e
    // sessões antigos têm de continuar soando assim (ADR-012 §7). Não regravar com uma versão mais nova: a gravação é a prova.
    struct TempoCase
    {
        juce::String name, preset;
        double host = 0.0;          // 0 = app, sem DAW
        int scene = 0;
        bool impulse = true;        // senão, uma soma de senos
        juce::String edit;          // parâmetro que muda no meio, e para quanto
        float editTo = 0.0f;
    };

    std::vector<TempoCase> tempoCases()
    {
        const auto preset = [] (const juce::String& chain, int version = 5, const juce::String& extra = {})
        { return "{ \"format\": \"timbrex\", \"version\": " + juce::String (version) + ", \"global\": { \"inputGain\": 0, \"outputGain\": 0 }, \"chain\": [ " + chain + " ]" + extra + " }"; };
        const auto dual = [] (int n, double tempo, int left, int right, const char* rest = "")
        { return "{ \"id\": \"dualdelay" + juce::String (n) + "\", \"type\": \"dualdelay\", \"params\": { \"mix\": 0.5, \"feedback\": 0.5, \"sync\": 1, \"tempo\": " + juce::String (tempo) + ", \"divl\": " + juce::String (left) + ", \"divr\": " + juce::String (right) + rest + " } }"; };
        const auto delay = [] (int time, int division, const char* rest = "")
        { return "{ \"id\": \"delay1\", \"type\": \"delay\", \"params\": { \"mix\": 0.5, \"feedback\": 0.5, \"time\": " + juce::String (time) + ", \"division\": " + juce::String (division) + rest + " } }"; };
        const auto effect = [] (const char* type, const char* params) { return "{ \"id\": \"" + juce::String (type) + "1\", \"type\": \"" + type + "\", \"params\": { " + params + " } }"; };

        const auto one = preset (dual (1, 90, 5, 7)), two = preset (dual (1, 90, 5, 5) + ", " + dual (2, 130, 5, 5));
        const auto four = preset (dual (1, 90, 5, 8) + ", " + dual (2, 130, 7, 5, ", \"mode\": 1") + ", " + dual (3, 71.5, 4, 9) + ", " + dual (4, 200, 2, 3));
        const auto scenes = preset (dual (1, 90, 5, 5) + ", " + delay (600, 2), 5,
                                    ", \"scenes\": { \"A\": { \"dualdelay1\": { \"params\": { \"mix\": 0.5, \"feedback\": 0.5, \"sync\": 1, \"tempo\": 90, \"divl\": 5, \"divr\": 5 } }, \"delay1\": { \"params\": { \"mix\": 0, \"time\": 600, \"division\": 2 } } }"
                                    ", \"B\": { \"dualdelay1\": { \"params\": { \"mix\": 0, \"sync\": 1, \"tempo\": 140, \"divl\": 5, \"divr\": 5 } }, \"delay1\": { \"params\": { \"mix\": 0.5, \"feedback\": 0.5, \"time\": 600, \"division\": 0 } } } }");
        return {
            { "um Dual Delay, app", one }, { "um Dual Delay, DAW a 120", one, 120.0 }, { "um Dual Delay, DAW a 300", one, 300.0 },
            { "dois Dual Delays, app", two }, { "dois Dual Delays, DAW a 120", two, 120.0 },
            { "quatro Dual Delays, app", four }, { "quatro Dual Delays, DAW a 97.3", four, 97.3 },
            { "Dual Delay sem Sync, DAW a 120", preset (dual (1, 90, 5, 7).replace ("\"sync\": 1", "\"sync\": 0")), 120.0 },
            { "cenas, na A", scenes }, { "cenas, na B", scenes, 0.0, 1 },
            { "Delay que cabe, 400 em 1/1", preset (delay (400, 0)) }, { "Delay cortado, 600 em 1/1", preset (delay (600, 0)) }, { "Delay cortado duas vezes, 1500 em 1/1", preset (delay (1500, 0)) },
            { "Delay cortado, 1500 em 1/2", preset (delay (1500, 1)) }, { "Delay no limite, 500 em 1/1", preset (delay (500, 0)) },
            { "Delay antigo, com sync e ping-pong", preset ("{ \"id\": \"delay1\", \"type\": \"delay\", \"params\": { \"time\": 500, \"feedback\": 0.5, \"mix\": 0.5, \"division\": 3, \"sync\": 1, \"pingpong\": 1 } }", 1) },
            { "Tremolo antigo, com sync", preset (effect ("tremolo", "\"rate\": 5, \"depth\": 0.8, \"sync\": 1, \"division\": 2"), 1), 0.0, 0, false },
            { "Delay com filtros e modulação"_u, preset (delay (380, 2, ", \"lowpass\": 3000, \"highpass\": 200, \"moddepth\": 0.6, \"modrate\": 1.3")), 0.0, 0, false },
            { "Delay, girando o Time", preset (delay (380, 2)), 0.0, 0, false, "delay1.time", 520.0f },
            { "Tremolo", preset (effect ("tremolo", "\"rate\": 5, \"depth\": 0.8, \"wave\": 1")), 120.0, 0, false, "tremolo1.rate", 2.0f },
            { "Chorus", preset (effect ("chorus", "\"rate\": 1.5, \"depth\": 4")), 120.0, 0, false, "chorus1.rate", 4.0f },
            { "Flanger", preset (effect ("chorus", "\"mode\": 1, \"rate\": 0.7, \"delay\": 3, \"feedback\": 0.6")), 120.0, 0, false },
            { "Phaser", preset (effect ("phaser", "\"rate\": 1.1, \"stages\": 3")), 120.0, 0, false, "phaser1.rate", 3.0f },
            { "Rotary", preset (effect ("rotary", "\"speed\": 0")), 120.0, 0, false, "rotary1.speed", 1.0f },
        };
    }

    std::unique_ptr<TimbrexProcessor> makeAs (juce::AudioProcessor::WrapperType type)
    {
        juce::AudioProcessor::setTypeOfNextNewPlugin (type);
        auto p = std::make_unique<TimbrexProcessor>();
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
        return p;
    }

    /** 5 s depois de um impulso, ou 2 s de senos, com o que não é silêncio: [amostra, L, R, ...]. */
    std::vector<float> playTempoCase (const TempoCase& c, bool global = false)
    {
        constexpr double sr = 48000.0;
        constexpr int block = 128;
        FakePlayHead host;
        host.bpm = c.host;
        const auto made = makeAs (c.host > 0.0 ? juce::AudioProcessor::wrapperType_VST3 : juce::AudioProcessor::wrapperType_Standalone);
        auto& p = *made;
        if (c.host > 0.0)
            p.setPlayHead (&host);
        p.setTempoGlobal (global);
        p.prepareToPlay (sr, block);
        p.loadPresetJson (c.preset);
        juce::AudioBuffer<float> buffer (2, block);
        juce::MidiBuffer midi;
        const auto quiet = [&] { for (int i = 0; i < 400; ++i) { buffer.clear(); p.processBlock (buffer, midi); TimbrexProcessorTestAccess::tick (p); } };
        quiet();
        if (c.scene > 0) { p.selectScene (c.scene); for (int i = 0; i < 6; ++i) quiet(); }

        std::vector<float> out;
        const int total = (int) ((c.impulse ? 5.0 : 2.0) * sr) / block * block;
        for (int at = 0; at < total; at += block)
        {
            if (c.edit.isNotEmpty() && at == total / 2)
                automate (p, c.edit, c.editTo);
            buffer.clear();
            for (int i = 0; i < block; ++i)
                buffer.setSample (0, i, c.impulse ? (at + i == 0 ? 0.5f : 0.0f) : 0.1f * (float) (std::sin (twoPi * 220.0 * (at + i) / sr) + std::sin (twoPi * 1370.0 * (at + i) / sr)));
            p.processBlock (buffer, midi);
            TimbrexProcessorTestAccess::tick (p);
            for (int i = 0; i < block; ++i)
                if (const float l = buffer.getSample (0, i), r = buffer.getSample (1, i); c.impulse ? std::abs (l) + std::abs (r) > 2.0e-5f : (at + i) % 397 == 0)
                    out.insert (out.end(), { (float) (at + i), l, r });
        }
        return out;
    }

    int recordTempo (const juce::File& file)
    {
        juce::Array<juce::var> cases;
        for (const auto& c : tempoCases())
        {
            juce::Array<juce::var> sound;
            for (const float v : playTempoCase (c)) sound.add ((double) preset::shortestFloat (v));
            auto* o = new juce::DynamicObject();
            o->setProperty ("name", c.name);
            o->setProperty ("sound", sound);
            cases.add (juce::var (o));
        }
        return file.replaceWithText (juce::JSON::toString (juce::var (cases), true) + "\n") ? 0 : 1;
    }

    void testTempoCompatibility()
    {
        std::cout << "Presets e sessões até a versão 5 com o mesmo som (TBX-506)"_u << std::endl;
        const auto recorded = juce::JSON::parse (juce::File (TIMBREX_TESTS_DIR).getChildFile ("tempo-v5.json"));
        const auto cases = tempoCases();
        check (recorded.size() == (int) cases.size(), "gravação da versão antiga: "_u + juce::String (recorded.size()) + " casos");
        for (int i = 0; i < juce::jmin (recorded.size(), (int) cases.size()); ++i)
        {
            for (const bool global : { false, true })
            {
                const auto now = playTempoCase (cases[(size_t) i], global);
                const auto& was = recorded[i]["sound"];
                float worst = 0.0f;
                for (int k = 0; k < juce::jmin (was.size(), (int) now.size()); ++k)
                    worst = juce::jmax (worst, std::abs (now[(size_t) k] - (float) was[k]));
                check (recorded[i]["name"].toString() == cases[(size_t) i].name && was.size() == (int) now.size() && now.size() > 5 && worst < 1.0e-5f,
                       cases[(size_t) i].name + (global ? ", modo Global" : ", modo Preset") + ": igual (" + juce::String ((int) now.size() / 3) + " pontos, diferença "_u + juce::String (worst, 7) + ")");
            }
        }
        ui::Preferences::set ("tempoMode", "preset");
    }

    void testTempo()
    {
        std::cout << "Tempo global, Tap e prioridade da DAW (TBX-506, ADR-012)"_u << std::endl;
        using Source = TimbrexProcessor::Tempo::Source;
        ui::Preferences::set ("tempoMode", "preset");   // o padrão; os casos trocam
        constexpr double sr = 48000.0;
        constexpr int block = 128;
        juce::AudioBuffer<float> buffer (2, block);
        juce::MidiBuffer midi;
        const auto run = [&] (TimbrexProcessor& p, double seconds, bool impulse = false)
        {
            std::vector<float> out;
            for (int i = 0, n = (int) (seconds * sr / block); i < n; ++i)
            {
                buffer.clear();
                if (impulse && i == 0) buffer.setSample (0, 0, 0.5f);
                p.processBlock (buffer, midi);
                TimbrexProcessorTestAccess::tick (p);
                out.insert (out.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + block);
            }
            return out;
        };
        const auto echoesIn = [&] (const std::vector<float>& y)
        {
            std::vector<int> ms;
            for (int i = 100; i < (int) y.size(); ++i)
                if (std::abs (y[(size_t) i]) > 0.004f && (ms.empty() || i - ms.back() * 48 > 960)) ms.push_back (juce::roundToInt (i / 48.0));
            return ms;
        };
        const auto text = [] (const std::vector<int>& v) { juce::StringArray a; for (int x : v) a.add (juce::String (x)); return a.joinIntoString (" "); };
        const auto firstEcho = [&] (TimbrexProcessor& p, double seconds = 1.5) { run (p, 1.2); const auto e = echoesIn (run (p, seconds, true)); return e.empty() ? -1 : e.front(); };
        const auto preset = [] (const juce::String& chain, const juce::String& bpm = {})
        { return "{ \"format\": \"timbrex\", \"version\": 6, \"global\": { \"inputGain\": 0, \"outputGain\": 0" + (bpm.isNotEmpty() ? ", \"bpm\": " + bpm : juce::String()) + " }, \"chain\": [ " + chain + " ] }"; };
        const juce::String dual = "{ \"id\": \"dualdelay1\", \"type\": \"dualdelay\", \"params\": { \"mix\": 0.5, \"feedback\": 0, \"sync\": 1, \"tempo\": 200, \"divl\": 5, \"divr\": 5 } }",
                           delay = "{ \"id\": \"delay1\", \"type\": \"delay\", \"params\": { \"mix\": 0.5, \"feedback\": 0, \"sync\": 1, \"time\": 100, \"division\": 2 } }";
        const auto app = [&] (const juce::String& json) { auto p = makeAs (juce::AudioProcessor::wrapperType_Standalone); p->prepareToPlay (sr, block); p->loadPresetJson (json); return p; };
        const auto close = [] (int got, double want) { return std::abs (got - want) <= 1.0; };

        {   // no app: o BPM do Timbrex, com Sync ligado; desligado, o tempo do bloco
            auto p = app (preset (dual, "100"));
            check (p->getTempo().bpm == 100.0 && p->getTempo().source == Source::preset && close (firstEcho (*p), 600), "Dual Delay com Sync segue o BPM do preset: 100 = 600 ms"_u);
            check (p->setTempo (150.0) && close (firstEcho (*p), 400), "digitar 150: 400 ms");
            setParam (*p, "dualdelay1.sync", 0.0f);
            check (close (firstEcho (*p), 300), "Sync desligado: o Tempo do bloco (200 = 300 ms)"_u);
            auto q = app (preset (delay, "80"));
            check (close (firstEcho (*q), 750), "Delay com Sync a 80: 1/4 = 750 ms"_u);
            auto whole = app (preset (delay.replace ("\"division\": 2", "\"division\": 0"), "80"));
            check (close (firstEcho (*whole, 3.5), 3000), "  e 1/1 = 3 s"_u);
            setParam (*q, "delay1.division", 0.0f);
            setParam (*q, "delay1.sync", 0.0f);
            check (close (firstEcho (*q), 400), "  com Sync desligado, Time 100 em 1/1 = 400 ms"_u);
            bool same = true;
            for (const double bad : { 39.9, 240.1, 0.0, -120.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity() }) same = ! q->setTempo (bad) && q->getTempo().bpm == 80.0 && same;
            check (same && q->setTempo (40.0) && q->setTempo (240.0), "fora de 40 a 240, ou inválido: recusa e não muda nada"_u);
        }
        {   // Tap
            auto p = app (preset (dual, "100"));
            p->tapTempo (1000.0);
            const bool first = p->getTempo().bpm == 100.0;
            p->tapTempo (1500.0);
            const bool second = p->getTempo().bpm == 120.0;
            p->tapTempo (2010.0); p->tapTempo (2500.0);
            check (first && second && p->getTempo().bpm == 120.0, "Tap: o primeiro toque não muda; do segundo em diante, a média, em BPM inteiro"_u);
            p->undo();
            check (p->getTempo().bpm == 100.0 && ! p->canUndo(), "uma série de toques é um passo de desfazer"_u);
            p->redo();
            check (p->getTempo().bpm == 120.0, "  e refaz"_u);
            p->tapTempo (9000.0); p->tapTempo (9050.0);
            const bool fast = p->getTempo().bpm == 120.0;
            p->tapTempo (20000.0); p->tapTempo (21900.0);
            check (fast && p->getTempo().bpm == 120.0, "ritmo rápido ou lento demais: ignorado, sem ir ao limite"_u);
            p->setTempo (90.0); p->undo();
            check (p->getTempo().bpm == 120.0, "digitar também é um passo"_u);
        }
        {   // DAW
            FakePlayHead host;
            auto p = makeAs (juce::AudioProcessor::wrapperType_VST3);
            p->setPlayHead (&host);
            p->prepareToPlay (sr, block);
            p->loadPresetJson (preset (dual, "100"));
            check (close (firstEcho (*p), 600) && p->getTempo().source == Source::preset && p->setTempo (110.0), "DAW que nunca informou: vale o do preset, e dá para mudar"_u);
            const auto with = [&] (double bpm, int echo, double shown, Source source, const char* what)
            {
                host.bpm = bpm;
                const int e = firstEcho (*p, 2.6);
                if (source == Source::hostLast)   // só depois de 0,5 s de relógio, para a tela não piscar
                    juce::Thread::sleep ((int) TimbrexProcessor::hostLostMs + 50);
                const auto t = p->getTempo();
                check (close (e, echo) && t.bpm == shown && t.source == source, juce::String::fromUTF8 (what) + " (eco em "_u + juce::String (e) + " ms, " + juce::String (t.bpm) + " BPM)");
            };
            with (128.0, 469, 128.0, Source::host, "DAW a 128");
            check (! p->setTempo (90.0), "  com a DAW no comando, digitar não faz nada"_u);
            p->tapTempo (100.0); p->tapTempo (600.0);
            check (p->getTempo().bpm == 128.0, "  nem o Tap"_u);
            with (300.0, 200, 300.0, Source::host, "DAW a 300, fora da faixa manual: segue exato");
            with (30.0, 2000, 30.0, Source::host, "DAW a 30: segue exato");
            for (const double bad : { 19.0, 1000.0, 0.0, -5.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity() })
            {
                with (120.0, 500, 120.0, Source::host, "DAW a 120");
                with (bad, 500, 120.0, Source::hostLast, "  depois um valor inválido: fica o último");
            }
            host.bpm.reset();
            with (0.0, 500, 120.0, Source::hostLast, "DAW que para de informar: o último");
            with (140.0, 429, 140.0, Source::host, "  e volta a seguir quando ela volta");
            host.bpm = 300.0; run (*p, 0.2);
            p->setFollowHost (false);
            check (p->getTempo().bpm == 300.0 && p->getTempo().source == Source::preset && close (firstEcho (*p), 200), "Follow host tempo desligado: o BPM que soava fica"_u);
            check (p->setTempo (90.0) && close (firstEcho (*p), 667), "  e agora dá para mudar"_u);
            p->setFollowHost (true);
            check (close (firstEcho (*p), 200) && p->getTempo().source == Source::host, "  ligado de novo, segue a DAW"_u);
        }
        {   // Global e Preset
            auto p = app (preset (dual, "100"));
            p->loadPresetJson (preset (dual, "140"));
            check (p->getTempo().bpm == 140.0, "modo Preset: trocar de preset traz o BPM dele"_u);
            p->loadPresetJson (preset (dual));
            check (p->getTempo().bpm == 140.0, "  preset sem BPM: fica o de agora"_u);
            p->loadPresetJson (preset (dual, "96"));
            p->setTempoGlobal (true);
            check (p->getTempo().bpm == 96.0 && p->getTempo().source == Source::global, "passar para Global não muda o BPM"_u);
            p->setTempo (120.0);
            const auto saved = juce::JSON::parse (p->getPresetJson());
            check (saved["global"]["bpm"] == juce::var (96.0), "salvar no modo Global mantém o BPM que o preset tinha"_u);
            p->loadPresetJson (preset (dual, "70"));
            check (p->getTempo().bpm == 120.0 && close (firstEcho (*p), 500), "  e trocar de preset não muda o andamento"_u);
            p->setTempoGlobal (false);
            check (p->getTempo().bpm == 120.0 && p->getPresetBpm() == 70.0, "voltar para Preset também não muda: 120 soando, 70 salvo"_u);
            check (juce::JSON::parse (p->getPresetJson())["global"]["bpm"] == juce::var (120.0), "  no modo Preset, salvar grava o de agora"_u);
            p->selectScene (1); run (*p, 0.1); p->selectScene (2);
            check (p->getTempo().bpm == 120.0, "cenas não mudam o BPM"_u);
            p->setTempoGlobal (true);
            p->newPreset ({});
            check (! juce::JSON::parse (p->getPresetJson())["global"].hasProperty ("bpm") && p->getTempo().bpm == 120.0, "preset novo no modo Global: sem BPM no arquivo"_u);
        }
        {   // sessão da DAW: modo, fonte e BPM voltam
            auto p = makeAs (juce::AudioProcessor::wrapperType_VST3);
            p->loadPresetJson (preset (dual, "100"));
            p->setTempoGlobal (true); p->setFollowHost (false); p->setTempo (133.3);
            juce::MemoryBlock data;
            p->getStateInformation (data);
            auto q = makeAs (juce::AudioProcessor::wrapperType_VST3);
            q->setStateInformation (data.getData(), (int) data.getSize());
            check (q->isTempoGlobal() && ! q->isFollowingHost() && std::abs (q->getTempo().bpm - 133.3) < 0.001 && q->getPresetBpm() == 100.0, "sessão: modo, Follow host tempo, BPM e o BPM do preset"_u);
            check (juce::JSON::parse (p->getPresetJson())["downgrade"].toString().contains ("own tempo"), "o arquivo diz o que uma versão anterior perde: o Sync"_u);
            check (! p->getPresetJson().contains ("session"), "  e nada disso vai para o arquivo de preset"_u);
        }
        {   // sessão de antes do tempo global numa instância em Global, ou que não seguia a DAW: abre com o mesmo som
            ui::Preferences::set ("tempoMode", "global");
            FakePlayHead host;
            auto p = makeAs (juce::AudioProcessor::wrapperType_VST3);
            p->setPlayHead (&host);
            p->prepareToPlay (sr, block);
            p->setFollowHost (false);
            const auto old = preset (dual).replace ("\"version\": 6", "\"version\": 5");
            p->setStateInformation (old.toRawUTF8(), (int) old.getNumBytesAsUTF8());
            check (close (firstEcho (*p), 300) && ! p->isTempoGlobal(), "sessão antiga, DAW sem BPM: o Tempo do bloco (200 = 300 ms), mesmo com a preferência em Global"_u);
            host.bpm = 120.0;
            check (close (firstEcho (*p), 500), "  e segue a DAW quando ela informa"_u);

            auto q = makeAs (juce::AudioProcessor::wrapperType_VST3);
            q->prepareToPlay (sr, block);
            run (*q, 0.2);   // a DAW já tocou, e não informou o BPM
            const double before = q->getTempo().bpm;
            const auto r = q->loadPresetJson (old);
            check (q->isTempoGlobal() && q->getTempo().bpm == before && close (firstEcho (*q), 300) && r.warnings.joinIntoString (" ").contains ("keeps its own tempo"),
                   "preset antigo no plugin, em Global e sem BPM da DAW: o bloco mantém o Tempo, com aviso, e o BPM global não muda"_u);
            ui::Preferences::set ("tempoMode", "preset");
        }
        {   // a cauda informada ao host acompanha os ecos longos do Delay
            auto p = app (preset (delay.replace ("\"sync\": 1, \"time\": 100, \"division\": 2", "\"sync\": 0, \"time\": 380, \"division\": 2")));
            check (p->getTailLengthSeconds() == 4.0, "Delay de 380 ms: cauda de 4 s, como antes"_u);
            setParam (*p, "delay1.time", 1500.0f); setParam (*p, "delay1.division", 0.0f);
            run (*p, 0.2);
            check (p->getTailLengthSeconds() > 40.0, "Delay com eco de 6 s: cauda longa, para o host não cortar um bounce"_u);
            setParam (*p, "delay1.division", 2.0f); setParam (*p, "delay1.time", 380.0f);
            run (*p, 0.2);
            check (p->getTailLengthSeconds() == 4.0, "  e volta a 4 s"_u);
        }
        {   // uma troca de preset ou um knob encerram a série de toques: cada coisa é um passo de desfazer
            auto p = app (preset (delay, "80"));
            p->tapTempo (1000.0); p->tapTempo (1500.0);
            auto* knob = p->apvts.getParameter ("delay1.feedback");
            const float was = knob->getValue();
            knob->beginChangeGesture(); knob->setValueNotifyingHost (0.6f); knob->endChangeGesture();
            p->tapTempo (2100.0);
            check (p->getTempo().bpm == 109.0 && p->undo() && p->getTempo().bpm == 120.0 && knob->getValue() > 0.5f && p->undo() && knob->getValue() == was && p->undo() && p->getTempo().bpm == 80.0,
                   "Tap, knob, Tap: três passos, na ordem"_u);
            p->tapTempo (10000.0); p->tapTempo (10500.0);
            p->loadPresetJson (preset (delay, "80"));
            p->tapTempo (11100.0);
            check (p->getTempo().bpm == 109.0 && p->canUndo() && p->undo() && p->getTempo().bpm == 80.0, "Tap no meio de uma troca de preset: o toque seguinte ainda se desfaz"_u);
        }
        for (const bool sameChain : { true, false })   // a cauda termina no tempo em que nasceu
        {
            ui::Preferences::set ("tempoMode", "preset");
            const auto tail = dual.replace ("\"feedback\": 0,", "\"feedback\": 0.7,");
            auto p = app (preset (tail, "100"));
            run (*p, 1.2);
            auto y = run (*p, 0.9, true);
            p->loadPresetJson (preset (sameChain ? tail : "{ \"id\": \"eq1\", \"type\": \"eq\" }, " + dual, "171"));
            const auto rest = run (*p, 3.0);
            y.insert (y.end(), rest.begin(), rest.end());
            const auto e = echoesIn (y);
            bool spaced = e.size() >= 4;
            for (size_t i = 0; i < e.size(); ++i) spaced = spaced && close (e[i], 600.0 * (double) (i + 1));
            check (spaced && p->getTempo().bpm == 171.0, juce::String (sameChain ? "mesma cadeia" : "cadeia diferente") + ", 100 -> 171 BPM com eco soando: a cauda segue em 600 ms ("_u + text (e) + ")");
            run (*p, 9.0);   // até a cauda sumir
            check (close (firstEcho (*p), 351), "  e o som novo está no BPM novo"_u);
        }
        ui::Preferences::set ("tempoMode", "preset");

        {   // modulações com Sync: um ciclo por figura (ADR-012 §4)
            check (rhythm::names (rhythm::figures).size() == 15 && rhythm::names (rhythm::figures)[0] == "4/1" && rhythm::names (rhythm::figures)[14] == "1/16T" && std::abs (rhythm::cycleHz (rhythm::figures, 120.0, 7) - 2.0) < 1.0e-9
                       && std::abs (rhythm::cycleHz (rhythm::figures, 240.0, 14) - 24.0) < 1.0e-9 && std::abs (rhythm::cycleHz (rhythm::figures, 60.0, 0) - 1.0 / 16.0) < 1.0e-9,
                   "figuras: 4/1 a 1/16T; 1/4 a 120 BPM = 2 Hz, 1/16T a 240 = 24 Hz, 4/1 a 60 = um ciclo em 16 s"_u);
            TimbrexProcessor proc;
            const auto blockFor = [&] (const char* type) { auto b = findBlockType (type)->create (proc.apvts, juce::String (type) + "1"); b->prepare ({ sr, (juce::uint32) block, 2 }); return b; };
            const auto play = [&] (Block& b, double host, int n, const std::function<float (int)>& in)
            {
                b.pullParams();
                BlockContext c; c.hostBpm = host;
                std::vector<float> y;
                juce::AudioBuffer<float> buf (2, block);
                for (int k = 0; k < n; k += block)
                {
                    for (int i = 0; i < block; ++i)
                        for (int ch = 0; ch < 2; ++ch) buf.setSample (ch, i, in (k + i));
                    juce::dsp::AudioBlock<float> ab (buf);
                    juce::dsp::ProcessContextReplacing<float> ctx (ab);
                    b.process (ctx, c);
                    y.insert (y.end(), buf.getReadPointer (0), buf.getReadPointer (0) + block);
                }
                return y;
            };
            const auto set = [&] (const juce::String& id, float v) { automate (proc, id, v); };
            // Sync numa figura soa igual ao Rate manual na frequência que ela dá, amostra a amostra
            for (const auto& [type, rate, extra] : { std::tuple { "tremolo", "tremolo1.rate", "tremolo1.depth" }, { "chorus", "chorus1.rate", "chorus1.depth" }, { "phaser", "phaser1.rate", "phaser1.depth" } })
            {
                bool same = true;
                for (const auto& [bpm, div] : { std::pair { 96.0, 10 }, { 120.0, 7 }, { 72.0, 4 }, { 180.0, 2 } })
                {
                    set (extra, juce::String (type) == "chorus" ? 4.0f : 0.8f);
                    set (juce::String (type) + "1.division", (float) div);
                    set (juce::String (type) + "1.sync", 1.0f);
                    auto synced = blockFor (type);
                    const auto a = play (*synced, bpm, 48000, [&] (int i) { return 0.3f * (float) std::sin (twoPi * 330.0 * i / sr); });
                    set (juce::String (type) + "1.sync", 0.0f);
                    set (rate, (float) rhythm::cycleHz (rhythm::figures, bpm, div));
                    auto manual = blockFor (type);
                    const auto b = play (*manual, 0.0, 48000, [&] (int i) { return 0.3f * (float) std::sin (twoPi * 330.0 * i / sr); });
                    for (size_t i = 0; i < a.size(); ++i) same = same && std::abs (a[i] - b[i]) < 2.0e-5f;
                }
                check (same, juce::String (type) + ": Sync soa igual ao Rate manual na frequência da figura (quatro BPMs e figuras)"_u);
            }
            {   // o ciclo medido, também acima do limite do knob
                bool exact = true;
                juce::String detail;
                set ("tremolo1.depth", 1.0f); set ("tremolo1.sync", 1.0f);
                for (const auto& [bpm, div] : { std::pair { 240.0, 14 }, { 97.3, 7 }, { 60.0, 2 } })
                {
                    set ("tremolo1.division", (float) div);
                    auto t = blockFor ("tremolo");
                    const int n = (int) (sr * 15.0);
                    const auto y = play (*t, bpm, n, [] (int) { return 1.0f; });
                    std::vector<int> lows;
                    const int half = (int) (0.25 * sr / rhythm::cycleHz (rhythm::figures, bpm, div));
                    for (int i = half; i + half < n; ++i)
                        if (y[(size_t) i] < 0.05f && std::all_of (y.begin() + i - half, y.begin() + i + half, [&] (float v) { return v >= y[(size_t) i]; }) && (lows.empty() || i - lows.back() > half))
                            lows.push_back (i);
                    const double hz = lows.size() > 2 ? sr * (double) (lows.size() - 1) / (double) (lows.back() - lows.front()) : 0.0;
                    if (std::abs (hz / rhythm::cycleHz (rhythm::figures, bpm, div) - 1.0) > 0.01) { exact = false; detail << " " << bpm << "/" << div << ": " << hz; }
                }
                check (exact, "Tremolo com Sync: ciclo medido dentro de 1 %, inclusive 1/16T a 240 BPM (24 Hz)"_u + detail);
            }
            {   // Rotary: a corneta segue a figura de Slow e de Fast, e o tambor mantém a proporção do Leslie
                Rotary fx;
                fx.setHornRates (1.0f, 8.0f);
                fx.prepare ({ sr, (juce::uint32) block, 2 });
                juce::AudioBuffer<float> buf (2, block);
                const auto turn = [&] (double seconds) { for (int k = 0; k < (int) (seconds * sr / block); ++k) { buf.clear(); juce::dsp::AudioBlock<float> ab (buf); juce::dsp::ProcessContextReplacing<float> ctx (ab); fx.process (ctx); } };
                turn (0.1);
                const float slow = fx.getHornHz(), slowDrum = fx.getDrumHz();
                fx.setSpeed (Rotary::Speed::fast);
                turn (0.2);
                const float rising = fx.getHornHz();
                turn (30.0);
                check (std::abs (slow - 1.0f) < 0.01f && std::abs (fx.getHornHz() - 8.0f) < 0.05f && rising > 2.0f && rising < 7.5f && std::abs (slowDrum / slow - Rotary::drumSlowHz / Rotary::hornSlowHz) < 0.01f
                           && std::abs (fx.getDrumHz() / fx.getHornHz() - Rotary::drumFastHz / Rotary::hornFastHz) < 0.01f,
                       "Rotary: Slow a 1 Hz e Fast a 8 Hz, com a aceleração entre os dois e o tambor na proporção"_u);

                set ("rotary1.sync", 1.0f); set ("rotary1.slowdiv", 1.0f); set ("rotary1.speed", 0.0f);
                auto r = blockFor ("rotary");
                const auto in = [&] (int i) { return 0.3f * (float) (std::sin (twoPi * 330.0 * i / sr) + std::sin (twoPi * 2100.0 * i / sr)); };
                const auto y = play (*r, 120.0, 48000 * 3, in);
                Rotary same, native;
                same.prepare ({ sr, (juce::uint32) block, 2 }); native.prepare ({ sr, (juce::uint32) block, 2 });
                same.setHornRates (1.0f, 8.0f);
                float apart = 0.0f, other = 0.0f;
                for (int k = 0; k < 48000 * 3; k += block)
                    for (auto* f : { &same, &native })
                    {
                        for (int i = 0; i < block; ++i) for (int ch = 0; ch < 2; ++ch) buf.setSample (ch, i, in (k + i));
                        juce::dsp::AudioBlock<float> ab (buf); juce::dsp::ProcessContextReplacing<float> ctx (ab);
                        f->process (ctx);
                        for (int i = 0; i < block; ++i) (f == &same ? apart : other) = juce::jmax (f == &same ? apart : other, std::abs (buf.getSample (0, i) - y[(size_t) (k + i)]));
                    }
                check (apart < 1.0e-5f && other > 0.01f, "Rotary no bloco: Slow em 1/2 a 120 BPM soa como 1 volta por segundo, e não como o Leslie de fábrica"_u);
            }
            for (const auto* type : { "tremolo", "chorus", "phaser", "rotary" })
            {
                const auto* p = proc.apvts.getParameter (juce::String (type) + "1.sync");
                check (p != nullptr && p->getDefaultValue() < 0.5f, juce::String (type) + ": Sync existe e vem desligado"_u);
            }
            const auto shown = ui::blockParameters (proc, "delay1");
            check (std::any_of (shown.begin(), shown.end(), [] (auto* p) { return p->paramID == "delay1.sync"; }), "o painel do Delay mostra o Sync"_u);
        }
    }

    // TBX-741: a latência informada ao host, com o prepareToPlay numa thread e o timer noutra. Rodar com ThreadSanitizer: `TimbrexTests --latency`.
    void testLatencyThreads (const juce::File& nam)
    {
        std::cout << "Latency Race (TBX-741)" << std::endl;
        const auto make = [&]
        {
            auto p = std::make_unique<TimbrexProcessor>();
            setParam (*p, ParamIDs::limiter, 1.0f);
            setParam (*p, ParamIDs::limiterMode, 0.0f);   // com antecipação: a latência depende da taxa
            p->loadBlockFile ("amp1", nam);
            return p;
        };
        // o que um processador sozinho informa em cada taxa, já no prepareToPlay e depois do timer
        const auto alone = [&] (double rate) { auto p = make(); p->prepareToPlay (rate, 128); const int first = p->getLatencySamples(); TimbrexProcessorTestAccess::tick (*p); return std::pair { first, p->getLatencySamples() }; };
        const auto low = alone (44100.0), high = alone (96000.0);
        check (low.first == low.second && high.first == high.second && low.first > 0 && low.first != high.first,
               "a latência já sai certa do prepareToPlay, e muda com a taxa ("_u + juce::String (low.first) + " a 44,1 kHz, " + juce::String (high.first) + " a 96 kHz)");

        auto p = make();
        std::atomic<bool> done { false };
        std::thread host ([&]
        {
            juce::AudioBuffer<float> buffer (2, 128);
            juce::MidiBuffer midi;
            for (int i = 0; i < 200; ++i)
            {
                p->prepareToPlay (i % 2 == 0 ? 96000.0 : 44100.0, 128);
                for (int k = 0; k < 4; ++k) { buffer.clear(); p->processBlock (buffer, midi); }
            }
            done = true;
        });
        while (! done)
        {
            TimbrexProcessorTestAccess::tick (*p);
            juce::Thread::sleep (1);
        }
        host.join();   // sem outro timer antes de conferir: ele esconderia uma latência perdida pelo prepareToPlay
        check (p->getLatencySamples() == low.first, "prepareToPlay e timer ao mesmo tempo: no fim, a latência da última taxa ("_u + juce::String (p->getLatencySamples()) + ")");

        // tirar a captura muda a latência (a 44,1 kHz ela é reamostrada)
        auto bare = std::make_unique<TimbrexProcessor>();
        setParam (*bare, ParamIDs::limiter, 1.0f);
        setParam (*bare, ParamIDs::limiterMode, 0.0f);
        bare->prepareToPlay (44100.0, 128);
        p->clearBlockFile ("amp1");
        renderProcessor (*p, std::vector<float> (44100, 0.0f), 128);
        TimbrexProcessorTestAccess::tick (*p);
        check (p->getLatencySamples() == bare->getLatencySamples() && bare->getLatencySamples() < low.first, "sem a captura: a latência acompanha ("_u + juce::String (p->getLatencySamples()) + ")");
        ui::Preferences::set ("outputLimiter", "00");   // o timer gravou o limitador ligado; os outros testes contam com ele desligado
    }

    // TBX-743: o começo do ciclo cai na batida (Tremolo, Chorus/Flanger e Phaser com Sync)
    void testBeatAlignment()
    {
        std::cout << "Beat Alignment (TBX-743)" << std::endl;
        ui::Preferences::set ("tempoMode", "preset");
        constexpr double sr = 48000.0;
        constexpr float level = 0.25f;
        const auto preset = [] (const juce::String& chain, const juce::String& rest = {})
        { return "{ \"format\": \"timbrex\", \"version\": 6, \"global\": { \"inputGain\": 0, \"outputGain\": 0, \"bpm\": 120 }, \"chain\": [ " + chain + " ]" + rest + " }"; };
        const auto tremolo = [] (int n, int division) { return "{ \"id\": \"tremolo" + juce::String (n) + "\", \"type\": \"tremolo\", \"params\": { \"depth\": 1, \"sync\": 1, \"division\": " + juce::String (division) + " } }"; };

        // toca `seconds` com entrada constante: a saída é o próprio ganho do Tremolo. A posição da DAW anda junto.
        const auto play = [&] (TimbrexProcessor& p, FakePlayHead* host, double seconds, int block, const std::function<float (int)>& in = {})
        {
            juce::AudioBuffer<float> buffer (2, block);
            juce::MidiBuffer midi;
            std::vector<float> y;
            const int n = (int) (seconds * sr / block);
            for (int k = 0; k < n; ++k)
            {
                for (int i = 0; i < block; ++i)
                    for (int ch = 0; ch < 2; ++ch) buffer.setSample (ch, i, in ? in (k * block + i) : level);
                p.processBlock (buffer, midi);
                TimbrexProcessorTestAccess::tick (p);
                y.insert (y.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + block);
                if (host != nullptr && host->ppq && host->playing)
                    *host->ppq += block * *host->bpm / 60.0 / sr;
            }
            return y;
        };
        // maior erro entre o ganho medido e o que a posição pede, de `from` segundos em diante
        const auto error = [&] (const std::vector<float>& y, double ppqAtStart, double bpm, double beats, double from)
        {
            float worst = 0.0f;
            for (size_t i = (size_t) (from * sr); i < y.size(); ++i)
            {
                const double cycle = (ppqAtStart + (double) i * bpm / 60.0 / sr) / beats;
                const float want = level * (float) (0.5 + 0.5 * std::cos (twoPi * (cycle - std::floor (cycle))));
                worst = juce::jmax (worst, std::abs (y[i] - want) / level);
            }
            return worst;
        };
        const auto plugin = [&] (const juce::String& json, FakePlayHead& host, int block)
        {
            auto p = makeAs (juce::AudioProcessor::wrapperType_VST3);
            p->setPlayHead (&host);
            p->prepareToPlay (sr, block);
            p->loadPresetJson (json);
            return p;
        };

        for (const auto& [bpm, division, start, block] : { std::tuple { 120.0, 7, 3.37, 128 }, { 97.3, 10, 1000.61, 64 }, { 174.0, 5, -2.2, 512 }, { 80.0, 1, 5.9, 1024 }, { 240.0, 13, 0.0, 32 } })
        {
            FakePlayHead host;
            host.bpm = bpm; host.ppq = start; host.playing = true;
            auto p = plugin (preset (tremolo (1, division)), host, block);
            play (*p, &host, 0.5, block);
            const double at = *host.ppq;
            const float e = error (play (*p, &host, 2.0, block), at, bpm, rhythm::figures[(size_t) division].beats, 0.0);
            check (e < (bpm > 200.0 ? 0.12f : 0.04f), "DAW a "_u + juce::String (bpm) + " BPM, a partir da posição " + juce::String (start) + ", figura " + rhythm::figures[(size_t) division].name + ": volume máximo na batida (erro " + juce::String (e, 3) + ")");
        }
        {   // salto, loop, stop e play
            FakePlayHead host;
            host.bpm = 120.0; host.ppq = 0.0; host.playing = true;
            auto p = plugin (preset (tremolo (1, 7)), host, 128);
            play (*p, &host, 1.0, 128);
            for (const auto& [to, name] : { std::pair { 32.5, "salto para a frente, meio ciclo fora" }, { 4.25, "loop de volta" }, { 4.0, "loop curto" } })
            {
                host.ppq = to;
                const auto y = play (*p, &host, 1.0, 128);
                const float e = error (y, to, 120.0, 1.0, 0.07), step = maxStep (y, 1, (int) y.size()) / level;
                check (e < 0.04f && step < 0.004f, juce::String::fromUTF8 (name) + ": volta à batida em 70 ms, sem degrau (erro "_u + juce::String (e, 3) + ", passo " + juce::String (step, 5) + ")");
            }
            float worst = 0.0f;
            for (int n = 0; n < 40; ++n)   // arrastar o cursor tocando: um salto antes de o anterior terminar
            {
                *host.ppq += 0.5;
                worst = juce::jmax (worst, maxStep (play (*p, &host, 0.005 + 0.0013 * n, 128), 1, 128) / level);
            }
            const auto dragged = play (*p, &host, 0.2, 128);
            check (juce::jmax (worst, maxStep (dragged, 1, (int) dragged.size()) / level) < 0.004f, "saltos seguidos, um antes de o outro terminar: sem degrau (passo "_u + juce::String (worst, 5) + ")");
            host.playing = false;
            const double stopped = *host.ppq;
            const auto idle = play (*p, &host, 1.0, 128);
            check (error (idle, stopped, 120.0, 1.0, 0.0) < 0.04f, "DAW parada: o ciclo segue sozinho, sem travar na posição parada"_u);
            host.ppq = 9.5; host.playing = true;
            check (error (play (*p, &host, 1.0, 128), 9.5, 120.0, 1.0, 0.07) < 0.04f, "play de novo: volta à batida"_u);
        }
        {   // sem posição: exatamente a TBX-506; e valores ruins não estragam o som
            const auto sound = [&] (std::optional<double> ppq, bool playing)
            {
                FakePlayHead host;
                host.bpm = 100.0; host.ppq = ppq; host.playing = playing;
                auto p = plugin (preset (tremolo (1, 8)), host, 128);
                juce::AudioBuffer<float> buffer (2, 128);
                juce::MidiBuffer midi;
                std::vector<float> y;
                for (int k = 0; k < 800; ++k)
                {
                    for (int ch = 0; ch < 2; ++ch) juce::FloatVectorOperations::fill (buffer.getWritePointer (ch), level, 128);
                    p->processBlock (buffer, midi);
                    TimbrexProcessorTestAccess::tick (*p);
                    y.insert (y.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + 128);
                }
                return y;
            };
            const auto free = sound ({}, true);
            check (sound (3.3, false) == free && sound (std::numeric_limits<double>::quiet_NaN(), true) == free && sound (std::numeric_limits<double>::infinity(), true) == free && sound (1.0e308, true) == free,
                   "sem posição, com a DAW parada ou com posição inválida: igual à TBX-506, amostra a amostra"_u);
        }
        {   // Follow host tempo desligado: a posição da DAW não vale, porque o BPM é outro
            FakePlayHead host;
            host.bpm = 120.0; host.ppq = 0.5; host.playing = true;
            auto p = plugin (preset (tremolo (1, 7)), host, 128);
            p->setFollowHost (false);
            p->setTempo (90.0);
            const auto a = play (*p, &host, 1.0, 128);
            FakePlayHead none;
            none.bpm = 120.0;
            auto q = plugin (preset (tremolo (1, 7)), none, 128);
            q->setFollowHost (false);
            q->setTempo (90.0);
            check (a == play (*q, &none, 1.0, 128), "Follow host tempo desligado: a posição da DAW não mexe no ciclo"_u);
        }
        {   // Tap no app: cada toque é uma batida, desde o primeiro
            auto p = makeAs (juce::AudioProcessor::wrapperType_Standalone);
            p->prepareToPlay (sr, 128);
            p->loadPresetJson (preset (tremolo (1, 7)));
            play (*p, nullptr, 1.13, 128);
            p->tapTempo (1000.0);
            const auto first = play (*p, nullptr, 1.0, 128);
            check (p->getTempo().bpm == 120.0 && error (first, 0.0, 120.0, 1.0, 0.07) < 0.04f, "primeiro toque: o ciclo recomeça ali, e o BPM não muda"_u);
            play (*p, nullptr, 0.217, 128);
            p->tapTempo (20000.0); p->tapTempo (20400.0);
            const auto second = play (*p, nullptr, 1.0, 128);
            check (p->getTempo().bpm == 150.0 && error (second, 0.0, 150.0, 1.0, 0.12) < 0.05f && maxStep (second, 1, (int) second.size()) / level < 0.005f, "segundo toque: BPM novo e ciclo a partir dele, sem degrau"_u);

            // cena e preset no meio: a origem fica
            play (*p, nullptr, 0.33, 128);
            const double beatsSoFar = ((int) (1.0 * sr / 128) + (int) (0.33 * sr / 128)) * 128 * 150.0 / 60.0 / sr;
            p->loadPresetJson (preset (tremolo (2, 7)).replace ("\"bpm\": 120", "\"bpm\": 150"));
            const auto after = play (*p, nullptr, 1.5, 128);
            check (error (after, beatsSoFar, 150.0, 1.0, 0.3) < 0.05f, "troca de preset: o bloco novo entra na fase da música"_u);
        }
        {   // cena que muda a figura
            FakePlayHead host;
            host.bpm = 120.0; host.ppq = 0.3; host.playing = true;
            auto p = plugin (preset (tremolo (1, 7), ", \"scenes\": { \"A\": {}, \"B\": { \"tremolo1\": { \"params\": { \"depth\": 1, \"sync\": 1, \"division\": 10 } } } }"), host, 128);
            play (*p, &host, 1.0, 128);
            p->selectScene (1);
            play (*p, &host, 0.3, 128);
            const double at = *host.ppq;
            const auto y = play (*p, &host, 1.0, 128);
            check (std::lround (param (*p, "tremolo1.division")) == 10 && error (y, at, 120.0, 0.5, 0.0) < 0.05f, "cena com outra figura: também na batida"_u);
        }
        {   // Chorus, Flanger e Phaser: tocando de dois pontos com a mesma fase soam igual; Rotary não muda
            for (const auto& [chain, aligned] : { std::pair { "{ \"id\": \"chorus1\", \"type\": \"chorus\", \"params\": { \"sync\": 1, \"division\": 7, \"depth\": 3 } }", true },
                                                  { "{ \"id\": \"chorus1\", \"type\": \"chorus\", \"params\": { \"mode\": 1, \"sync\": 1, \"division\": 7, \"depth\": 2, \"delay\": 3, \"feedback\": 0.4 } }", true },
                                                  { "{ \"id\": \"phaser1\", \"type\": \"phaser\", \"params\": { \"sync\": 1, \"division\": 7, \"depth\": 0.8 } }", true },
                                                  { "{ \"id\": \"rotary1\", \"type\": \"rotary\", \"params\": { \"sync\": 1 } }", false } })
            {
                const auto sound = [&, json = preset (chain)] (double start, bool jump, double stay = 0.0)
                {
                    FakePlayHead host;
                    host.bpm = 120.0; host.ppq = start; host.playing = true;
                    auto p = plugin (json, host, 128);
                    const auto tone = [] (int i) { return 0.2f * (float) std::sin (twoPi * 375.0 * i / sr); };   // 128 amostras por ciclo: a fase do tom é igual em todo bloco
                    play (*p, &host, 1.0, 128, tone);
                    if (jump) *host.ppq += 0.4;   // e depois volta: tem de convergir ao mesmo som
                    play (*p, &host, 0.5, 128, tone);
                    if (jump) *host.ppq -= 0.4;
                    *host.ppq += stay;
                    play (*p, &host, 1.0, 128, tone);
                    return play (*p, &host, 1.0, 128, tone);
                };
                const auto difference = [] (const std::vector<float>& a, const std::vector<float>& b) { float d = 0.0f; for (size_t i = 0; i < a.size(); ++i) d = juce::jmax (d, std::abs (a[i] - b[i])); return d; };
                const auto base = sound (0.0, false);
                const float same = difference (base, sound (8.0, true)), shifted = difference (base, sound (0.5, false)), moved = difference (sound (0.5, false), sound (0.0, false, 0.5));   // moved: salta e fica
                const auto type = juce::JSON::parse (juce::String (chain))["type"].toString();
                check (aligned ? same < 0.004f && shifted > 0.05f && moved < 0.004f : same == 0.0f && shifted == 0.0f,
                       type + (aligned ? ": o ciclo segue a posição da música, também depois de um salto"_u : ": fica como na TBX-506"_u) + " (" + juce::String (same, 4) + ", " + juce::String (shifted, 4) + ", " + juce::String (moved, 4) + ")");
            }
        }
        {   // a DAW manda um bloco maior do que combinou: a cadeia o corta em fatias, e cada uma tem a sua posição
            FakePlayHead host;
            host.bpm = 120.0; host.ppq = 0.0; host.playing = true;
            auto p = plugin (preset (tremolo (1, 7)), host, 128);
            play (*p, &host, 0.5, 1024);
            const double at = *host.ppq;
            const float e = error (play (*p, &host, 1.0, 1024), at, 120.0, 1.0, 0.0);
            check (e < 0.04f, "bloco oito vezes maior que o preparado: ainda na batida (erro "_u + juce::String (e, 3) + ")");
        }
    }

    void testDualDelayBlock()
    {
        std::cout << "Dual Delay no processor: Sync, host, mono, preset e automação (TBX-703)"_u << std::endl;
        constexpr double sr = 48000.0;
        constexpr int block = 128;

        const auto setUp = [&] (TimbrexProcessor& proc, float mode = 0.0f)
        {
            for (const auto& old : proc.getChain())
                proc.removeBlock (old);
            proc.addBlock ("dualdelay");
            setParam (proc, ParamIDs::outputGain, 0.0f);
            for (const auto& [id, v] : std::initializer_list<std::pair<const char*, float>> { { "dualdelay1.mix", 1.0f }, { "dualdelay1.feedback", 0.0f }, { "dualdelay1.mode", mode }, { "dualdelay1.tempo", 150.0f } })
                setParam (proc, id, v);
        };
        // eco de um impulso, em ms, nos dois lados; dá tempo antes para a cadeia entrar e para um crossfade
        const auto echoMs = [&] (TimbrexProcessor& proc)
        {
            std::vector<float> in ((size_t) (3.0 * sr), 0.0f);
            const int at = (int) (0.3 * sr);
            in[(size_t) at] = 0.5f;
            const auto y = renderProcessor (proc, in, block);
            std::array<int, 2> out {};
            for (size_t ch = 0; ch < 2; ++ch)
                out[ch] = juce::roundToInt (1000.0 * (double) (std::max_element (y[ch].begin() + at + 100, y[ch].end()) - y[ch].begin() - at) / sr);
            return out;
        };
        const auto is = [] (std::array<int, 2> got, int l, int r) { return std::abs (got[0] - l) <= 1 && std::abs (got[1] - r) <= 1; };

        {
            FakePlayHead host;
            TimbrexProcessor proc;
            setUp (proc);
            proc.setPlayHead (&host);
            proc.prepareToPlay (sr, block);
            proc.setTempo (150.0);
            check (proc.getTailLengthSeconds() > 40.0 && TimbrexProcessor().getTailLengthSeconds() == 4.0, "cauda informada ao host: longa só com o Dual Delay na cadeia"_u);
            check (is (echoMs (proc), 300, 400) && ! proc.getTempo().isHost(), "Sync ligado, host sem BPM desde o começo: vale o BPM do Timbrex (150 BPM = 300 e 400 ms)"_u);
            for (const double bad : { 0.0, -3.0, std::nan (""), std::numeric_limits<double>::infinity() })
            {
                host.bpm = bad;
                check (is (echoMs (proc), 300, 400), "BPM inválido ("_u + juce::String (bad) + "): vale o do Timbrex");
            }
            host.bpm = 120.0;
            check (is (echoMs (proc), 375, 500) && proc.getTempo().source == TimbrexProcessor::Tempo::Source::host, "host a 120 BPM: 375 e 500 ms");
            host.bpm = 60.0;
            check (is (echoMs (proc), 750, 1000), "host muda para 60 BPM: 750 e 1000 ms");
            host.bpm.reset();
            check (is (echoMs (proc), 750, 1000), "host para de informar: o eco fica igual"_u);
            juce::Thread::sleep ((int) TimbrexProcessor::hostLostMs + 50);
            check (proc.getTempo().source == TimbrexProcessor::Tempo::Source::hostLast && proc.getTempo().bpm == 60.0, "host para de informar: fica o último (60 BPM), marcado como não atual"_u);
            host.hasPosition = false;
            proc.prepareToPlay (sr, block);
            check (is (echoMs (proc), 750, 1000), "sem posição e depois de um prepareToPlay: continua o último"_u);
            setParam (proc, "dualdelay1.sync", 0.0f);
            check (is (echoMs (proc), 300, 400), "Sync desligado: vale o Tempo mesmo com host");
            host.hasPosition = true;
            host.bpm = 120.0;
            setParam (proc, "dualdelay1.sync", 1.0f);
            check (is (echoMs (proc), 375, 500) && proc.getTempo().source == TimbrexProcessor::Tempo::Source::host, "host volta a informar: segue o host");
            setParam (proc, "dualdelay1.mode", 1.0f);
            check (is (echoMs (proc), 375, 875), "Ping-Pong pelo parâmetro: 375 e 875 ms"_u);

            // preset e estado do host
            for (const auto& [id, v] : std::initializer_list<std::pair<const char*, float>> { { "dualdelay1.divl", 3.0f }, { "dualdelay1.divr", 12.0f }, { "dualdelay1.sync", 0.0f }, { "dualdelay1.lowpass", 3000.0f } })
                setParam (proc, id, v);
            TimbrexProcessor other;
            const auto loaded = other.loadPresetJson (proc.getPresetJson());
            bool same = loaded.ok && loaded.warnings.isEmpty() && other.getChain() == proc.getChain();
            juce::MemoryBlock state;
            proc.getStateInformation (state);
            TimbrexProcessor third;
            third.setStateInformation (state.getData(), (int) state.getSize());
            for (auto* p : proc.getParameters())
                if (auto* q = dynamic_cast<juce::RangedAudioParameter*> (p); q->paramID.startsWith ("dualdelay1."))
                    same = same && std::abs (findParam (other, q->paramID)->getValue() - q->getValue()) < 1.0e-4f && std::abs (findParam (third, q->paramID)->getValue() - q->getValue()) < 1.0e-4f;
            check (same, "preset e estado do host: os 10 parâmetros voltam iguais"_u);
            check (proc.getPresetJson().contains ("\"version\": " + juce::String (preset::currentVersion)), "gravado na versão atual"_u);
        }
        {   // saída mono: com entrada mono e com entrada estéreo o lado R também é ouvido
            for (const bool stereoIn : { false, true })
            {
                TimbrexProcessor proc;
                juce::AudioProcessor::BusesLayout layout;
                layout.inputBuses.add (stereoIn ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::mono());
                layout.outputBuses.add (juce::AudioChannelSet::mono());
                const bool accepted = proc.setBusesLayout (layout);
                setUp (proc);
                proc.setTempo (150.0);   // Sync ligado: o BPM do Timbrex (TBX-506)
                proc.prepareToPlay (sr, block);
                juce::AudioBuffer<float> buffer (stereoIn ? 2 : 1, block);
                juce::MidiBuffer midi;
                std::vector<float> y;
                for (int b = 0; b < 500; ++b)
                {
                    buffer.clear();
                    if (b == 100)
                        buffer.setSample (0, 0, 0.5f);
                    proc.processBlock (buffer, midi);
                    y.insert (y.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + block);
                }
                const auto at = [&] (double ms) { return y[(size_t) (100 * block + juce::roundToInt (ms * 0.001 * sr))]; };
                check (accepted && std::abs (at (300.0) - 0.25f) < 1.0e-3f && std::abs (at (400.0) - 0.25f) < 1.0e-3f,
                       juce::String (stereoIn ? "estéreo"_u : "mono") + " -> mono: os ecos de L e de R saem, cada um a -6 dB ("_u + juce::String (at (300.0), 3) + ", " + juce::String (at (400.0), 3) + ")");
            }
        }
        {   // automação de host em todos os parâmetros, com o host mudando de BPM: sem alocar e finito
            FakePlayHead host;
            TimbrexProcessor proc;
            setUp (proc);
            proc.setPlayHead (&host);
            proc.prepareToPlay (sr, block);
            setParam (proc, ParamIDs::limiter, 0.0f);   // o pico medido é o do bloco
            const auto input = makeRichSignal (block, sr, 0.5, 0.0);
            juce::AudioBuffer<float> buffer (2, block);
            juce::MidiBuffer midi;
            juce::Random rnd (5);
            juce::Array<juce::AudioProcessorParameter*> automated;
            for (auto* p : proc.getParameters())
                if (auto* q = dynamic_cast<juce::RangedAudioParameter*> (p); q->paramID.startsWith ("dualdelay1.") && ! q->paramID.endsWith (".bypass"))
                    automated.add (p);
            bool finite = true;
            float peak = 0.0f;
            AllocCounter::allocs.store (0);
            AllocCounter::frees.store (0);
            for (int b = 0; b < 4000; ++b)
            {
                automated[rnd.nextInt (automated.size())]->setValueNotifyingHost (rnd.nextFloat());   // setValue sozinho não chega ao APVTS
                host.bpm = 40.0 + rnd.nextFloat() * 200.0;
                for (int ch = 0; ch < 2; ++ch)
                    buffer.copyFrom (ch, 0, input.data(), block);
                AllocCounter::active = true;
                proc.processBlock (buffer, midi);
                AllocCounter::active = false;
                peak = juce::jmax (peak, buffer.getMagnitude (0, block));
                finite = finite && std::isfinite (buffer.getRMSLevel (0, 0, block)) && std::isfinite (buffer.getRMSLevel (1, 0, block));
            }
            check (finite && peak < 12.0f, "automação ao acaso dos 9 parâmetros e do BPM do host: finito, pico "_u + juce::String (peak, 2));
            check (AllocCounter::allocs.load() == 0 && AllocCounter::frees.load() == 0, "nenhuma alocação na thread de áudio"_u);
        }
        {   // trocar Delay por Dual Delay leva o que tem o mesmo papel
            TimbrexProcessor proc;
            setParam (proc, "delay1.mix", 0.4f);
            setParam (proc, "delay1.feedback", 0.6f);
            setParam (proc, "delay1.lowpass", 4000.0f);
            const auto id = proc.replaceBlock ("delay1", "dualdelay");
            const auto real = [&] (const char* p) { auto* q = dynamic_cast<juce::RangedAudioParameter*> (findParam (proc, p)); return q->convertFrom0to1 (q->getValue()); };
            check (id == "dualdelay1" && std::abs (real ("dualdelay1.mix") - 0.4f) < 0.011f && std::abs (real ("dualdelay1.feedback") - 0.6f) < 0.011f && std::abs (real ("dualdelay1.lowpass") - 4000.0f) < 5.0f,
                   "Change Model de Delay para Dual Delay leva Mix, Feedback e filtros");
        }
    }

    // ADR-009 §6: um delay ou reverb que sai segue soando até o fim
    void testTails()
    {
        std::cout << "Caudas de delay e reverb ao remover ou trocar (TBX-727)" << std::endl;
        using Access = TimbrexProcessorTestAccess;
        constexpr double sr = 48000.0;
        constexpr int block = 128, at = 48000 / block, total = 192000 / block * block;
        const auto make = [&] (const juce::String& blocks, int size = 128)   // block
        {
            auto p = std::make_unique<TimbrexProcessor>();
            p->prepareToPlay (sr, size);
            p->loadPresetJson (chainPreset (blocks));
            setParam (*p, ParamIDs::outputGain, 0.0f);
            return p;
        };
        const auto chord = makeChord (total, sr, 0.2f);
        // o que o bloco faria sozinho se a entrada dele acabasse na rampa de 10 ms da saída, e o resto do som direto
        std::vector<float> feed (chord), direct (chord);
        {
            juce::SmoothedValue<float> ramp;
            ramp.reset (sr, 0.01);
            ramp.setCurrentAndTargetValue (1.0f);
            ramp.setTargetValue (0.0f);
            for (int i = 0; i < total; ++i)
            {
                const float f = i < at * block ? 1.0f : ramp.getNextValue();
                feed[(size_t) i] = f * chord[(size_t) i];
                direct[(size_t) i] = chord[(size_t) i] - feed[(size_t) i];
            }
        }
        const auto worst = [&] (const Stereo& x, const Stereo& y, int from = 0)
        {
            float w = 0.0f;
            for (size_t ch = 0; ch < 2; ++ch)
                for (int i = from; i < total; ++i)
                    w = juce::jmax (w, std::abs (x[ch][(size_t) i] - y[ch][(size_t) i]));
            return w;
        };
        const auto plus = [] (Stereo x, const std::vector<float>& d) { for (auto& ch : x) for (size_t i = 0; i < ch.size(); ++i) ch[i] += d[i]; return x; };
        const std::pair<const char*, juce::String> effects[] {
            { "delay", R"({ "id": "delay1", "type": "delay", "params": { "mix": 0.4, "time": 230, "feedback": 0.7 } })" },
            { "dualdelay", R"({ "id": "dualdelay1", "type": "dualdelay", "params": { "mix": 0.4, "tempo": 200, "sync": 0, "feedback": 0.7 } })" },
            { "room", R"({ "id": "room1", "type": "room", "params": { "mix": 0.4 } })" },
            { "hall", R"({ "id": "hall1", "type": "hall", "params": { "mix": 0.4, "size": 0.8 } })" },
            { "plate", R"({ "id": "plate1", "type": "plate", "params": { "mix": 0.4 } })" },
            { "spring", R"({ "id": "spring1", "type": "spring", "params": { "mix": 0.4 } })" },
            { "cloud", R"({ "id": "cloud1", "type": "cloud", "params": { "mix": 0.4 } })" } };

        for (const auto& [type, json] : effects)
        {
            const juce::String id = juce::String (type) + "1";
            auto alone = make (json), removed = make (json), readded = make (json);
            const auto tail = renderEdit (*alone, feed, block, -1, {});
            const auto expected = plus (tail, direct);
            const float level = rms (std::vector<float> (tail[0].begin() + 60000, tail[0].begin() + 70000));
            const auto y = renderEdit (*removed, chord, block, at, [&] (auto& p) { p.removeBlock (id); });
            if (juce::String (type) == "cloud")   // tem fases ao acaso: dois Clouds iguais não saem iguais, só com o mesmo nível
            {
                float apart = 0.0f;   // média, em dB, das diferenças de cada janela: cada uma varia vários dB de um Cloud para outro
                int windows = 0;
                for (int i = at * block + 4800; i + 9600 < total; i += 9600)
                {
                    const auto window = [&] (const std::vector<float>& x, bool minusDirect)
                    {
                        std::vector<float> w (x.begin() + i, x.begin() + i + 9600);
                        for (int k = 0; minusDirect && k < 9600; ++k) w[(size_t) k] -= direct[(size_t) (i + k)];
                        return rms (w);
                    };
                    apart += juce::Decibels::gainToDecibels (window (y[0], true) / window (tail[0], false));
                    ++windows;
                }
                apart = std::abs (apart / (float) windows);
                check (apart < 5.0f && stepOverRegime (y, at * block, 24000, 24000) <= 1.2f && Access::tails (*removed) == 1, "cloud1 removido: a cauda cai como a de um Cloud sozinho (média de "_u + juce::String (apart, 1) + " dB em 2,8 s), sem estalo");
                continue;
            }
            check (worst (y, expected) < 1.0e-5f && level > 1.0e-4f, id + " removido: som direto + a cauda inteira (erro "_u + juce::String (worst (y, expected), 7) + ", cauda " + juce::String (level, 4) + ")");
            // o mesmo id volta à cadeia, no padrão (Mix 0): a cauda não muda, e os dois não se misturam
            const auto z = renderEdit (*readded, chord, block, at, [&] (auto& p) { p.removeBlock (id); p.addBlock (type); });
            check (worst (z, expected) < 1.0e-5f && Access::tails (*readded) <= 1 && readded->getChain().contains (id), id + " removido e posto de volta: a cauda segue com os ajustes de antes (erro "_u + juce::String (worst (z, expected), 7) + ")");
        }

        const auto& delay = effects[0].second;
        const auto& hall = effects[3].second;
        auto alone = make (delay);
        const auto delayTail = renderEdit (*alone, feed, block, -1, {});
        {   // os blocos seguintes processam a cauda
            auto drive = make (R"({ "id": "greendrive1", "type": "greendrive" })"), p = make (delay + R"(, { "id": "greendrive1", "type": "greendrive" })");
            const auto expected = renderEdit (*drive, plus (delayTail, direct)[0], block, -1, {});
            const auto y = renderEdit (*p, chord, block, at, [] (auto& q) { q.removeBlock ("delay1"); });
            check (worst (y, expected, 24000) < 1.0e-4f, "Delay -> Green Drive: a cauda passa pelo drive (erro "_u + juce::String (worst (y, expected, 24000), 6) + ")");   // depois do fade do começo
        }
        {   // quem entra no lugar dele não a processa; o que já vinha depois, sim
            std::vector<float> burst (feed);   // toca até a troca e para: depois só há a cauda
            auto p = make (delay);
            const auto y = renderEdit (*p, burst, block, at + 4, [] (auto& q) { q.replaceBlock ("delay1", "yellowdist"); });
            auto same = make (delay);
            const auto expected = renderEdit (*same, burst, block, -1, {});
            check (worst (y, expected, at * block + 4800) < 1.0e-4f && Access::tails (*p) == 1, "Delay -> Yellow Distortion: a cauda não passa pelo pedal novo (erro "_u + juce::String (worst (y, expected, at * block + 4800), 6) + ")");
        }
        {   // desfazer e refazer enquanto soa; vários em sequência
            auto p = make (delay + ", " + hall);
            const auto y = renderEdit (*p, chord, block, at, [] (auto& q) { q.removeBlock ("hall1"); q.removeBlock ("delay1"); });
            check (Access::tails (*p) == 2 && stepOverRegime (y, at * block, 24000, 24000) <= 1.2f, "dois removidos juntos: duas caudas, maior salto "_u + juce::String (stepOverRegime (y, at * block, 24000, 24000), 2) + "x o regime");
            const auto undone = renderEdit (*p, std::vector<float> (chord.begin(), chord.begin() + 40 * block), block, 4, [] (auto& q) { q.undo(); q.undo(); });
            check (p->getChain() == juce::StringArray { "delay1", "hall1" } && allFinite (undone[0]) && Access::soundingTails (*p) == 2, "desfazer com as caudas soando devolve os dois blocos"_u);
        }
        {   // no máximo quatro inteiras; as outras terminam em 0,2 s
            juce::String all;
            for (const auto& [type, json] : effects) all << (all.isEmpty() ? "" : ", ") << json;
            auto p = make (all);
            int most = 0, sounding = 0;
            const auto y = renderEdit (*p, chord, block, at, [&] (auto& q)
            {
                for (const auto& id : q.getChain()) q.removeBlock (id);
                most = Access::tails (q);
                sounding = Access::soundingTails (q);
            });
            check (most == 7 && sounding == maxTails && Access::tails (*p) <= maxTails && allFinite (y[0]) && allFinite (y[1]), "sete removidos de uma vez: "_u + juce::String (sounding) + " caudas seguem inteiras, as mais antigas terminam");
            check (stepOverRegime (y, at * block, 24000, 24000) <= 1.2f, "e sem estalo: maior salto "_u + juce::String (stepOverRegime (y, at * block, 24000, 24000), 2) + "x o regime");
        }
        {   // fim em silêncio: o bloco é apagado, e a saída fica igual ao som direto
            auto p = make (R"({ "id": "delay1", "type": "delay", "params": { "mix": 0.4, "time": 100, "feedback": 0 } })");
            const auto y = renderEdit (*p, chord, block, at, [] (auto& q) { q.removeBlock ("delay1"); });
            check (Access::tails (*p) == 0 && Access::retiredTails (*p) == 0 && Access::heldChains (*p) == 1 && Access::block (*p, "delay1") == nullptr, "a cauda que acabou sai da cadeia e o bloco é apagado"_u);
            check (stepOverRegime (y, at * block, 24000, 24000) <= 1.2f, "sem estalo ao sair");
        }
        {   // limite de 60 s, com fade de 5 s
            constexpr int big = 1024, seconds = 70, blocks = seconds * 48000 / big;
            auto p = make (R"({ "id": "delay1", "type": "delay", "params": { "mix": 0.5, "time": 1500, "feedback": 0.9 } })", big);
            std::vector<float> x (makeChord (3 * 48000 / big * big, sr, 0.3f));
            renderEdit (*p, x, big, -1, {});
            const std::vector<float> silence ((size_t) (blocks * big), 0.0f);
            const auto y = renderEdit (*p, silence, big, 0, [] (auto& q) { q.removeBlock ("delay1"); })[0];
            const auto levelAt = [&] (double s) { return rms (std::vector<float> (y.begin() + (long) (s * sr), y.begin() + (long) ((s + 1.5) * sr))); };
            check (levelAt (57.0) > 1.0e-4f && levelAt (60.5) < 1.0e-9f && Access::tails (*p) == 0, "Feedback 90 %, eco de 1,5 s: soa até 60 s ("_u + juce::String (juce::Decibels::gainToDecibels (levelAt (57.0) / levelAt (0.0)), 1) + " dB aos 57 s, já no fade) e some");
        }
        const auto endsAfter = [&] (const char* what, const Edit& edit, bool natural)
        {
            auto p = make (hall);
            p->prepareToPlay (sr, block);
            const auto y = renderEdit (*p, std::vector<float> (chord.begin(), chord.begin() + 60 * block * 10), block, 300, [] (auto& q) { q.removeBlock ("hall1"); });
            const bool had = Access::tails (*p) == 1;
            const auto z = renderEdit (*p, std::vector<float> ((size_t) (24000 / block * block), 0.0f), block, 0, edit)[0];
            const float later = rms (std::vector<float> (z.begin() + 14400, z.end()));
            check (had && (later > 1.0e-4f) == natural, juce::String::fromUTF8 (what) + (natural ? ": a cauda continua ("_u : ": a cauda termina ("_u) + juce::String (later, 6) + ")");
        };
        endsAfter ("acrescentar um bloco", [] (auto& p) { p.addBlock ("chorus"); }, true);
        endsAfter ("carregar um preset", [&] (auto& p) { p.loadPresetJson (chainPreset (R"({ "id": "eq1", "type": "eq" })")); }, true);   // TBX-730
        endsAfter ("preset com a mesma cadeia", [&] (auto& p) { p.loadPresetJson (chainPreset ("")); }, true);
        endsAfter ("sem caudas (estado do host), com a mesma cadeia", [&] (auto& p) { p.loadPresetJson (chainPreset (""), {}, false); }, false);
        endsAfter ("New Preset", [] (auto& p) { p.addBlock ("eq"); p.newPreset(); }, false);
        endsAfter ("carga acima de 85 %", [] (auto& p) { p.addBlock ("eq"); Access::setLoad (p, "eq1", 0.95f, 0.0f); p.addBlock ("chorus"); }, false);
        endsAfter ("prepareToPlay", [&] (auto& p) { p.prepareToPlay (sr, block); }, false);
        {
            auto p = make (hall + R"(, { "id": "eq1", "type": "eq" }, { "id": "chorus1", "type": "chorus" })");
            renderEdit (*p, chord, block, at, [] (auto& q) { q.removeBlock ("hall1"); });
            const auto z = renderEdit (*p, std::vector<float> ((size_t) (24000 / block * block), 0.0f), block, 0, [] (auto& q) { q.moveBlock ("chorus1", 0); })[0];
            check (rms (std::vector<float> (z.begin() + 14400, z.end())) > 1.0e-5f && Access::layout (*p) == "(hall1) chorus1 eq1", "reordenar: a cauda continua depois do fade"_u);
        }
        {   // o lugar das caudas quando o resto da cadeia muda
            const juce::String eq = R"({ "id": "eq1", "type": "eq" })", chorus = R"({ "id": "chorus1", "type": "chorus" })", comp = R"({ "id": "compressor1", "type": "compressor" })";
            struct Case { const char* what; juce::String chain; Edit edit; const char* expected; };
            const std::vector<Case> cases {
                { "trocar o bloco seguinte: o novo processa a cauda", hall + ", " + chorus + ", " + eq, [] (auto& p) { p.removeBlock ("hall1"); p.replaceBlock ("chorus1", "phaser"); }, "(hall1) phaser1 eq1" },
                { "o seguinte é o último", hall + ", " + chorus, [] (auto& p) { p.removeBlock ("hall1"); p.replaceBlock ("chorus1", "phaser"); }, "(hall1) phaser1" },
                { "desfazer essa troca", hall + ", " + chorus, [] (auto& p) { p.removeBlock ("hall1"); p.replaceBlock ("chorus1", "phaser"); p.undo(); }, "(hall1) chorus1" },
                { "trocar o bloco anterior", eq + ", " + hall + ", " + chorus, [] (auto& p) { p.removeBlock ("hall1"); p.replaceBlock ("eq1", "phaser"); }, "phaser1 (hall1) chorus1" },
                { "trocar o próprio bloco", eq + ", " + hall + ", " + chorus, [] (auto& p) { p.replaceBlock ("hall1", "phaser"); }, "eq1 phaser1 (hall1) chorus1" },
                { "remover e desfazer", eq + ", " + hall + ", " + chorus, [] (auto& p) { p.removeBlock ("hall1"); p.undo(); }, "eq1 hall1 (hall1) chorus1" },
                { "remover o seguinte", eq + ", " + hall + ", " + chorus, [] (auto& p) { p.removeBlock ("hall1"); p.removeBlock ("chorus1"); }, "eq1 (hall1)" },
                { "remover o anterior", eq + ", " + hall + ", " + chorus, [] (auto& p) { p.removeBlock ("hall1"); p.removeBlock ("eq1"); }, "(hall1) chorus1" },
                { "acrescentar no fim", eq + ", " + hall + ", " + chorus, [] (auto& p) { p.removeBlock ("hall1"); p.addBlock ("phaser"); }, "eq1 (hall1) chorus1 phaser1" },
                { "mover o último para o começo", comp + ", " + hall + ", " + eq + ", " + chorus, [] (auto& p) { p.removeBlock ("hall1"); p.moveBlock ("chorus1", 0); }, "chorus1 compressor1 (hall1) eq1" },
                { "mover o primeiro para o fim", comp + ", " + hall + ", " + eq + ", " + chorus, [] (auto& p) { p.removeBlock ("hall1"); p.moveBlock ("compressor1", 2); }, "(hall1) eq1 chorus1 compressor1" },
                { "dois, do fim para o começo", eq + ", " + delay + ", " + hall, [] (auto& p) { p.removeBlock ("hall1"); p.removeBlock ("delay1"); }, "eq1 (delay1) (hall1)" } };
            for (const auto& c : cases)
            {
                auto p = make (c.chain);
                juce::String got;
                renderEdit (*p, std::vector<float> (chord.begin(), chord.begin() + 220 * block), block, 200, [&] (auto& q) { c.edit (q); got = Access::layout (q); });
                check (got == c.expected, juce::String::fromUTF8 (c.what) + ": " + got);
            }
        }
        {   // e no som: trocar o pedal depois da cauda não estala nem muda o caminho dela
            auto p = make (delay + R"(, { "id": "greendrive1", "type": "greendrive" }, { "id": "eq1", "type": "eq" })");
            renderEdit (*p, chord, block, at, [] (auto& q) { q.removeBlock ("delay1"); });
            const auto y = renderEdit (*p, chord, block, at, [] (auto& q) { q.replaceBlock ("greendrive1", "rato"); });
            check (stepOverRegime (y, at * block, 24000, 24000) <= 1.2f, "trocar o pedal depois da cauda: maior salto "_u + juce::String (stepOverRegime (y, at * block, 24000, 24000), 2) + "x o regime");
        }
        for (const auto& [type, json] : effects)   // toda cauda chega ao fim sozinha e o bloco é apagado
        {
            auto p = make (json, 1024);
            renderEdit (*p, chord, 1024, -1, {});
            const std::vector<float> second (48128, 0.0f);
            renderEdit (*p, second, 1024, 0, [&] (auto& q) { q.removeBlock (juce::String (type) + "1"); });
            const bool had = Access::tails (*p) == 1;
            int seconds = 1;
            while (Access::tails (*p) > 0 && ++seconds < 70)
                renderEdit (*p, second, 1024, -1, {});
            check (had && seconds < 58 && Access::retiredTails (*p) == 0, juce::String (type) + ": a cauda acaba sozinha em "_u + juce::String (seconds) + " s e o bloco é apagado");
        }
        {   // o silêncio entre dois ecos não é o fim: Dual Delay em 1/1 a 40 BPM, Ping-Pong, R só soa aos 12 s
            auto p = make (R"({ "id": "dualdelay1", "type": "dualdelay", "params": { "mix": 0.5, "tempo": 40, "sync": 0, "feedback": 0, "mode": 1, "divl": 0, "divr": 0 } })", 1024);
            std::vector<float> x (14 * 48000 / 1024 * 1024, 0.0f);
            std::copy (chord.begin(), chord.begin() + 9600, x.begin() + 4800);
            const auto y = renderEdit (*p, x, 1024, 20, [] (auto& q) { q.removeBlock ("dualdelay1"); });
            const auto part = [&] (size_t ch, double s) { return rms (std::vector<float> (y[ch].begin() + (long) (s * sr), y[ch].begin() + (long) ((s + 0.2) * sr))); };
            check (part (0, 6.1) > 0.01f && part (1, 12.1) > 0.01f, "Dual Delay a 40 BPM removido: os ecos aos 6 s (L) e aos 12 s (R) ainda soam"_u);
        }
        {   // carga: a troca que só com as caudas passa de 85 % continua local; arquivo carregado conta
            auto p = make (hall + R"(, { "id": "eq1", "type": "eq" })");
            juce::String got;
            renderEdit (*p, chord, block, at, [] (auto& q) { q.removeBlock ("hall1"); });
            const auto y = renderEdit (*p, std::vector<float> (chord.begin(), chord.begin() + 60 * block), block, 20, [&] (auto& q)
            {
                Access::setLoad (q, "eq1", 0.80f, 0.0f);
                Access::setTailLoads (q, 0.02f);   // fixa: numa máquina lenta a medida mandaria a troca para o fade da cadeia
                q.replaceBlock ("eq1", "chorus");
                got = Access::layout (q);
            });
            check (got == "chorus1 (hall1)" || got == "(hall1) chorus1", "troca com uma cauda soando e carga alta: local, a cauda fica na cadeia ("_u + got + ")");
        }
        {   // sem áudio não há cauda
            auto p = make (hall);
            Access::tick (*p);
            Access::tick (*p);
            p->removeBlock ("hall1");
            check (Access::tails (*p) == 0, "removido com o áudio parado: sem cauda"_u);
        }
        {   // buffer maior que o preparado, e saída mono
            auto p = make (hall);
            renderEdit (*p, chord, 512, total / 512 - 20, [] (auto& r) { r.removeBlock ("hall1"); });
            const auto z = renderEdit (*p, std::vector<float> (4096, 0.0f), 512, -1, {});
            check (rms (z[0]) > 1.0e-4f && rms (z[1]) > 1.0e-4f, "buffer 4x maior que o preparado: a cauda soa"_u);
        }
        for (const char* setup : { "mix", "bypass" })   // sem cauda: Mix em 0 ou desligado
        {
            auto p = make (hall);
            setParam (*p, juce::String ("hall1.") + setup, juce::String (setup) == "mix" ? 0.0f : 1.0f);
            renderEdit (*p, chord, block, at, [] (auto& q) { q.removeBlock ("hall1"); });
            check (Access::tails (*p) == 0, juce::String ("Hall com ") + setup + ": sai sem cauda");
        }
        {   // volume ao tirar um efeito com Mix alto: o som direto volta com a cauda ainda inteira
            for (const float mix : { 0.3f, 0.5f, 0.8f, 1.0f })
            {
                auto p = make (R"({ "id": "delay1", "type": "delay", "params": { "mix": )" + juce::String (mix) + R"(, "time": 380, "feedback": 0.35 } })");
                const auto y = renderEdit (*p, chord, block, at, [] (auto& q) { q.removeBlock ("delay1"); })[0];
                const auto level = [&] (int from) { return juce::Decibels::gainToDecibels (rms (std::vector<float> (y.begin() + from, y.begin() + from + 14400))); };
                const float rise = level (at * block + 480) - level (at * block - 14400);
                check (rise < 1.0f, "Delay com Mix "_u + juce::String (mix, 1) + " removido: nível nos 300 ms seguintes " + juce::String (rise, 1) + " dB");
            }
        }
        {   // interface e áudio ao mesmo tempo, sem alocar no áudio
            auto p = make (delay + ", " + hall);
            std::atomic<bool> stop { false };
            std::atomic<bool> finite { true }, prepareNow { false };
            int mostTails = 0;
            AllocCounter::allocs.store (0);
            AllocCounter::frees.store (0);
            std::thread audio ([&]
            {
                juce::AudioBuffer<float> buffer (2, block);
                juce::MidiBuffer midi;
                size_t pos = 0;
                while (! stop.load())
                {
                    for (int ch = 0; ch < 2; ++ch)
                        buffer.copyFrom (ch, 0, chord.data() + pos, block);
                    pos = (pos + block) % (size_t) total;
                    if (prepareNow.exchange (false))
                        p->prepareToPlay (sr, block);
                    AllocCounter::active = true;
                    p->processBlock (buffer, midi);
                    AllocCounter::active = false;
                    if (! std::isfinite (buffer.getRMSLevel (0, 0, block)))
                        finite.store (false);
                    std::this_thread::sleep_for (std::chrono::microseconds (100));
                }
            });
            juce::Random rng (9);
            const juce::StringArray types { "delay", "dualdelay", "room", "hall", "plate", "spring", "cloud", "eq", "greendrive" };
            for (int i = 0; i < 600; ++i)
            {
                const auto chain = p->getChain();
                const auto pick = [&] { return chain[rng.nextInt (chain.size())]; };
                switch (rng.nextInt (6))
                {
                    case 0: case 1: if (chain.size() < 6) { const auto id = p->addBlock (types[rng.nextInt (types.size())]); if (id.isNotEmpty()) if (auto* mix = p->apvts.getParameter (id + ".mix")) mix->setValueNotifyingHost (0.5f); } break;
                    case 2: if (! chain.isEmpty()) p->removeBlock (pick()); break;
                    case 3: if (! chain.isEmpty()) p->replaceBlock (pick(), types[rng.nextInt (types.size())]); break;
                    case 4: if (rng.nextBool()) p->undo(); else p->redo(); break;
                    case 5: if (rng.nextInt (3) == 0) p->loadPresetJson (chainPreset (rng.nextBool() ? delay + ", " + hall : R"({ "id": "eq1", "type": "eq" }, )" + hall), {}, rng.nextInt (4) != 0); break;
                    default: break;
                }
                if (i % 3 == 0)
                    Access::tick (*p);
                mostTails = juce::jmax (mostTails, Access::tails (*p));
                prepareNow.store (i % 97 == 96);   // o host troca de buffer entre dois callbacks
                juce::Thread::sleep (rng.nextInt (4));
            }
            for (int i = 0; i < 100 || (i < 300 && Access::retiredTails (*p) > 0); ++i) { Access::tick (*p); juce::Thread::sleep (5); }   // uma cauda pode acabar no último tick
            stop.store (true);
            audio.join();
            check (finite.load() && mostTails >= 3 && Access::soundingTails (*p) <= maxTails && Access::lastChainAdopted (*p) && Access::heldChains (*p) == 1 && Access::retiredTails (*p) == 0, "600 edições ao acaso com o áudio rodando: finito, limite respeitado, nada preso (até "_u + juce::String (mostTails) + " caudas; no fim "
                       + juce::String (finite.load() ? "" : "NaN, ") + juce::String (Access::soundingTails (*p)) + " inteiras, " + juce::String ((int) Access::heldChains (*p)) + " cadeia, " + juce::String (Access::retiredTails (*p)) + " a apagar)");
            check (AllocCounter::allocs.load() == 0 && AllocCounter::frees.load() == 0, "nenhuma alocação na thread de áudio"_u);
        }
    }

    // Maior salto de cada janela de 10 ms contra o do regime no nível dela: os ecos que se somam deixam o som mais alto por um tempo, sem estalar.
    // Regime: as 20000 amostras até `before` e as 24000 até `after`.
    float clicksOverRegime (const Stereo& y, int from, int to, int before, int after)
    {
        float worst = 0.0f;
        for (const auto& c : y)
        {
            const auto peak = [&c] (int a, int b) { float p = 1.0e-6f; for (int i = a; i < b; ++i) p = juce::jmax (p, std::abs (c[(size_t) i])); return p; };
            const float stepBefore = maxStep (c, before - 20000, before), stepAfter = maxStep (c, after - 24000, after);
            const float slope = juce::jmax (stepBefore / peak (before - 20000, before), stepAfter / peak (after - 24000, after));
            for (int i = from; i + 480 <= to; i += 240)
                worst = juce::jmax (worst, maxStep (c, i, i + 480) / juce::jmax (stepBefore, stepAfter, slope * peak (i - 240, i + 720)));
        }
        return worst;
    }

    /** Toca `input` numa thread e faz a edição na da interface, como no uso: o arquivo carrega com o áudio rodando. */
    struct LiveEdit { Stereo y; int edited, loaded; bool noAllocation, swapped; };
    LiveEdit playWhileEditing (TimbrexProcessor& p, const std::vector<float>& input, int block, int editAt, const Edit& edit)
    {
        using Access = TimbrexProcessorTestAccess;
        LiveEdit r {};
        const int total = (int) input.size();
        for (auto& ch : r.y) ch.resize (input.size());
        std::atomic<int> played { 0 };
        AllocCounter::allocs.store (0);
        AllocCounter::frees.store (0);
        std::thread audio ([&]
        {
            juce::AudioBuffer<float> buffer (2, block);
            juce::MidiBuffer midi;
            for (int pos = 0; pos + block <= total; pos += block)
            {
                for (int ch = 0; ch < 2; ++ch)
                    buffer.copyFrom (ch, 0, input.data() + pos, block);
                AllocCounter::active = true;
                p.processBlock (buffer, midi);
                AllocCounter::active = false;
                for (size_t ch = 0; ch < 2; ++ch)
                    std::copy (buffer.getReadPointer ((int) ch), buffer.getReadPointer ((int) ch) + block, r.y[ch].begin() + pos);
                played.store (pos + block);
                if (pos / block % 8 == 0)   // no Windows cada sleep pode durar 15 ms
                    std::this_thread::sleep_for (std::chrono::microseconds (3200));
            }
        });
        const auto waitAudio = [&] (int until)   // o timer da interface no ritmo do app: mais rápido que o áudio, ele acharia que o áudio parou
        {
            for (int ms = 0; played.load() < until; ms += 2)
            {
                if (ms % 100 == 98) Access::tick (p);
                juce::Thread::sleep (2);
            }
        };
        waitAudio (editAt);
        const bool running = Access::audioRunning (p);
        r.edited = played.load();
        edit (p);
        r.loaded = played.load();
        waitAudio (total);
        audio.join();
        r.noAllocation = AllocCounter::allocs.load() == 0 && AllocCounter::frees.load() == 0;
        r.swapped = running && r.loaded + 48000 < total && Access::lastChainAdopted (p);   // sobrou áudio para ouvir a troca
        return r;
    }

    // TBX-729: o que a troca de preset esconde na saída não pode ficar gravado num Delay e voltar no eco
    void testPresetEchoClick (const juce::File& dir)
    {
        std::cout << "Troca de preset sem estalo, nem no eco (TBX-729)" << std::endl;
        using Access = TimbrexProcessorTestAccess;
        constexpr double sr = 48000.0;
        constexpr int block = 128, at = 72000 / block, total = 192000 / block * block;
        const auto a1 = dir.getChildFile ("wavenet_a1_standard.nam"), a2 = dir.getChildFile ("A2.nam");
        const auto amp = [] (const char* id, const juce::File& f)
        {
            const auto file = f == juce::File() ? juce::String() : ", \"file\": { \"absolute\": " + juce::JSON::toString (juce::var (f.getFullPathName())) + " }";
            return "{ \"id\": \"" + juce::String (id) + "\", \"type\": \"amp\"" + file + " }, ";
        };
        const auto preset = [] (const juce::String& blocks) { return R"({ "format": "timbrex", "version": 3, "global": { "inputGain": 0, "outputGain": 0 }, "chain": [ )" + blocks + " ] }"; };
        const juce::String d1 = R"({ "id": "delay1", "type": "delay", "params": { "mix": 0.7, "time": 380, "feedback": 0.35 } })",
                           d2 = R"({ "id": "delay2", "type": "delay", "params": { "mix": 0.7, "time": 380, "feedback": 0.35 } })",
                           dual = R"({ "id": "dualdelay1", "type": "dualdelay", "params": { "mix": 0.7, "feedback": 0.35 } })",
                           hall = R"({ "id": "hall1", "type": "hall", "params": { "mix": 0.7 } })",
                           pitch = R"({ "id": "pitch1", "type": "pitch", "params": { "shift": 12 } })", oct = R"({ "id": "octaver1", "type": "octaver" })",
                           eq = R"({ "id": "eq1", "type": "eq" }, )", chorus = R"({ "id": "chorus1", "type": "chorus", "params": { "mix": 0 } }, )";
        const auto sine = makeSine (total, sr, 220.0);
        struct Case { const char* name; juce::String from, to; bool undoNew = false; };
        const std::vector<Case> cases {
            { "sem captura, outro Delay", amp ("amp1", {}) + d1, amp ("amp1", {}) + d2 },
            { "sem captura, entra um EQ antes do Delay que fica", d1, eq + d1 },
            { "sem captura, entra um Chorus antes do Delay que fica", d1, chorus + d1 },
            { "Delay -> Dual Delay", d1, dual },
            { "Delay -> Hall", d1, hall },
            { "a mesma captura, outro Delay", amp ("amp1", a1) + d1, amp ("amp1", a1) + d2 },
            { "A1 -> A2, mesma cadeia", amp ("amp1", a1) + d1, amp ("amp1", a2) + d1 },
            { "A2 -> A1, mesma cadeia", amp ("amp1", a2) + d1, amp ("amp1", a1) + d1 },
            { "A1 -> sem captura, mesma cadeia", amp ("amp1", a1) + d1, amp ("amp1", {}) + d1 },
            { "sem captura -> A1, mesma cadeia", amp ("amp1", {}) + d1, amp ("amp1", a1) + d1 },
            { "A1 -> A2, outro Amp e outro Delay", amp ("amp1", a1) + d1, amp ("amp2", a2) + d2 },
            { "cadeia vazia -> A1", "", amp ("amp1", a1) + d1 },
            { "cadeia vazia -> A2", "", amp ("amp1", a2) + d1 },
            { "desfazer New Preset, A1", amp ("amp1", a1) + d1, "", true },
            { "desfazer New Preset, A2", amp ("amp1", a2) + d1, "", true },
            { "entra um EQ antes do Pitch que fica", pitch, eq + pitch },
            { "entra um Chorus antes do Pitch que fica", pitch, chorus + pitch },
            { "entra um Chorus antes do Octaver que fica", oct, chorus + oct } };
        const auto edit = [&] (TimbrexProcessor& p, const Case& c) { if (c.undoNew) p.undo(); else p.loadPresetJson (preset (c.to)); };
        const auto start = [&] (const Case& c)
        {
            auto p = std::make_unique<TimbrexProcessor>();
            p->prepareToPlay (sr, block);
            p->loadPresetJson (preset (c.from));
            if (c.undoNew)
            {
                renderEdit (*p, sine, block, -1, {});
                p->newPreset();
                renderEdit (*p, std::vector<float> (sine.begin(), sine.begin() + 24000 / block * block), block, -1, {});
            }
            return p;
        };
        for (const auto& c : cases)
        {
            auto p = start (c);
            const auto y = renderEdit (*p, sine, block, at, [&] (auto& q) { edit (q, c); });
            const float direct = clicksOverRegime (y, at * block - 4, at * block + 17000, at * block - 8, total), echo = clicksOverRegime (y, at * block + 17000, total - 24000, at * block - 8, total);
            check (direct <= 1.2f && echo <= 1.2f && allFinite (y[0]), juce::String::fromUTF8 (c.name) + ": maior salto "_u + juce::String (direct, 2) + "x o regime na troca e " + juce::String (echo, 2) + "x nos ecos");
        }

        for (const auto& c : cases)   // com o áudio rodando enquanto o arquivo carrega, como no uso
        {
            if (! juce::String (c.name).contains ("A1") && ! juce::String (c.name).contains ("A2"))
                continue;
            auto p = start (c);
            renderEdit (*p, sine, block, -1, {});
            const auto live = playWhileEditing (*p, sine, block, 48000, [&] (auto& q) { edit (q, c); });
            const float worst = clicksOverRegime (live.y, live.edited - 4, total - 960, live.edited - 8, total - block);
            check (worst <= 1.2f && live.swapped, juce::String::fromUTF8 (c.name) + ", com o áudio rodando: maior salto "_u + juce::String (worst, 2) + "x o regime (o arquivo levou " + juce::String ((live.loaded - live.edited) / 48) + " ms de áudio)"_u);
            check (live.noAllocation, "  sem alocar na thread de áudio"_u);
        }

        {   // Cab: a IR nova já vale na primeira amostra que se ouve; antes o bloco entrava sem IR e cruzava para ela
            const auto dirIr = testTemp().getNonexistentChildFile ("timbrex-ir729", {});
            dirIr.createDirectory();
            const auto writeIr = [&] (const char* name, int tap)   // um impulso atrasado e bem mais baixo que o som sem IR
            {
                const auto f = dirIr.getChildFile (name);
                juce::AudioBuffer<float> ir (1, 4096);
                ir.clear();
                ir.setSample (0, 0, 0.01f);   // o Trim corta o silêncio do começo
                ir.setSample (0, tap, 1.0f);
                std::unique_ptr<juce::OutputStream> out = f.createOutputStream();
                auto writer = juce::WavAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (24));
                writer->writeFromAudioSampleBuffer (ir, 0, 4096);
                return f;
            };
            const auto irA = writeIr ("a.wav", 960), irB = writeIr ("b.wav", 1920);
            const auto cab = [] (const juce::File& f) { return "{ \"id\": \"cab1\", \"type\": \"cab\", \"file\": { \"absolute\": " + juce::JSON::toString (juce::var (f.getFullPathName())) + " } }"; };
            const juce::String rec = R"({ "id": "delay1", "type": "delay", "params": { "mix": 1, "time": 500, "feedback": 0 } })";
            // Mix 100 % e Feedback 0: a saída é o que o Delay gravou. Tem de ser igual ao de quem abre o preset e toca, sem o som do amp sem cab.
            const auto noiseIn = [&] { juce::Random rnd (3); std::vector<float> x ((size_t) total); for (auto& v : x) v = 0.1f * (rnd.nextFloat() * 2.0f - 1.0f); return x; }();
            const auto open = [&] (const juce::File& ir) { auto p = std::make_unique<TimbrexProcessor>(); p->prepareToPlay (sr, block); p->loadPresetJson (preset (cab (ir) + ", " + rec)); p->prepareToPlay (sr, block); return p; };
            auto switched = open (irA), fresh = open (irB);
            const auto y = renderEdit (*switched, noiseIn, block, at, [&] (auto& q) { q.loadPresetJson (preset (cab (irB) + ", " + rec)); });
            const auto ref = renderEdit (*fresh, noiseIn, block, -1, {});
            float worst = 0.0f, level = 0.0f;
            for (int i = at * block + 24000 + 4800; i < at * block + 24000 + 12000; ++i)   // gravado de 100 a 250 ms depois da troca
            {
                worst = juce::jmax (worst, std::abs (y[0][(size_t) i] - ref[0][(size_t) i]));
                level = juce::jmax (level, std::abs (ref[0][(size_t) i]));
            }
            float early = 0.0f;
            for (int i = at * block + 24000; i < at * block + 24000 + 4800; ++i)   // nos primeiros 100 ms nada passa do nível da IR nova
                early = juce::jmax (early, std::abs (y[0][(size_t) i]));
            check (worst < 0.02f * level && level > 1.0e-4f, "Cab, IR A -> B: o Delay grava só o som com a IR nova (diferença "_u + juce::String (worst / level, 4) + " do nível)");
            check (early <= 1.3f * level, "Cab, IR A -> B: sem o som sem IR no começo ("_u + juce::String (early / level, 2) + "x o nível)");
            dirIr.deleteRecursively();
        }
        {   // Output e Gain do Amp já valem quando ele entra
            const auto loud = [&] (double output) { return "{ \"id\": \"amp1\", \"type\": \"amp\", \"params\": { \"gain\": " + juce::String (output) + " }, \"file\": { \"absolute\": " + juce::JSON::toString (juce::var (a1.getFullPathName())) + " } }"; };
            TimbrexProcessor p;
            p.prepareToPlay (sr, block);
            p.loadPresetJson (preset (""));
            const auto y = renderEdit (p, sine, block, at, [&] (auto& q) { q.loadPresetJson (preset (loud (-24.0))); });
            const auto peak = [&] (int a, int b) { float m = 0.0f; for (int i = a; i < b; ++i) m = juce::jmax (m, std::abs (y[0][(size_t) i])); return m; };
            const float entry = peak (at * block + 1440, at * block + 4800) / peak (total - 4800, total);
            check (entry < 1.3f, "Amp com Output em -24 dB entra já no nível ("_u + juce::String (entry, 2) + "x)");
        }
        {   // estado vindo da thread do host: uma troca só quando nada muda depois; arquivo ausente com o áudio rodando
            TimbrexProcessor p;
            p.prepareToPlay (sr, block);
            p.loadPresetJson (preset (amp ("amp1", a1) + d1));
            renderEdit (p, sine, block, -1, {});
            const auto json = preset (d1);
            const auto before = Access::publications (p);
            std::thread host ([&] { p.setStateInformation (json.toRawUTF8(), (int) json.getNumBytesAsUTF8()); });
            host.join();
            juce::AudioBuffer<float> buffer (2, block);   // áudio rodando quando a mensagem do host chegar
            juce::MidiBuffer midi;
            buffer.clear();
            p.processBlock (buffer, midi);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            check (Access::publications (p) == before + 1, "estado pela thread do host, sem arquivo novo: uma troca só ("_u + juce::String ((int) (Access::publications (p) - before)) + ")");

            const auto gone = p.loadPresetJson (preset (amp ("amp1", dir.getChildFile ("nao-existe.nam")) + d1));
            renderEdit (p, sine, block, -1, {});
            check (gone.ok && gone.warnings.size() == 1 && p.getMissingFile ("amp1") != juce::File() && Access::lastChainAdopted (p), "arquivo ausente com o áudio rodando: um aviso, e a referência fica"_u);
            for (int i = 0; i < 6; ++i)   // presets em seguida, sem o áudio pegar todos
                p.loadPresetJson (preset (amp ("amp1", i % 2 == 0 ? a1 : a2) + d1));
            const auto y = renderEdit (p, sine, block, -1, {});
            check (allFinite (y[0]) && p.getBlockFile ("amp1") == a2 && Access::retiredTails (p) == 0 && Access::heldChains (p) == 1, "seis presets em seguida: vale o último e os blocos trocados são apagados"_u);
        }
    }

    // TBX-730: ao trocar de preset, os delays e reverbs do fim da cadeia terminam de soar
    // TBX-503: a troca de cena (ADR-010 §7) ---------------------------------------------------------------------------
    juce::String sceneBlock (const char* type, const juce::String& params, bool off = false)
    {
        return "{ \"id\": \"" + juce::String (type) + "1\", \"type\": \"" + type + "\"" + (off ? ", \"bypass\": true" : "") + ", \"params\": { " + params + " } }";
    }
    std::unique_ptr<TimbrexProcessor> sceneProcessor (const juce::StringArray& blocks, double sr = 48000.0, int size = 128)
    {
        auto p = std::make_unique<TimbrexProcessor>();
        p->prepareToPlay (sr, size);
        p->loadPresetJson (R"({ "format": "timbrex", "version": 3, "global": { "inputGain": 0, "outputGain": 0 }, "chain": [ )" + blocks.joinIntoString (", ") + " ] }");
        return p;
    }

    // Maior degrau entre duas amostras, sobre o pico: a quarta diferença quase apaga um som grave e contínuo e multiplica um degrau por 3.
    float largestJump (const Stereo& y, int from, int to)
    {
        float jump = 0.0f, peak = 1.0e-6f;
        for (const auto& c : y)
            for (int i = from; i < to; ++i)
            {
                const auto* x = c.data() + i;
                jump = juce::jmax (jump, std::abs (x[0] - 4.0f * x[-1] + 6.0f * x[-2] - 4.0f * x[-3] + x[-4]) / 3.0f);
                peak = juce::jmax (peak, std::abs (x[0]));
            }
        return jump / peak;
    }

    void testSceneSwitch()
    {
        std::cout << "Troca de cena (TBX-503): som" << std::endl;
        using Access = TimbrexProcessorTestAccess;
        constexpr double sr = 48000.0;
        constexpr int size = 128, at = 48000 / size, total = 144000 / size * size;
        auto chord = makeChord (total, sr, 0.2f);
        for (int i = 0; i < 9600; ++i)   // começa depois do fade de abertura do preset
            chord[(size_t) i] *= juce::jlimit (0.0f, 1.0f, (float) (i - 4800) / 4800.0f);
        const auto valuesOf = [] (const juce::StringArray& blocks) { return sceneProcessor (blocks)->getSceneValues(); };
        const auto worst = [&] (const Stereo& x, const Stereo& y)
        {
            float w = 0.0f;
            for (size_t ch = 0; ch < 2; ++ch)
                for (size_t i = 0; i < x[ch].size(); ++i)
                    w = juce::jmax (w, std::abs (x[ch][i] - y[ch][i]));
            return w;
        };

        // O esperado, bloco a bloco: a entrada passa em 10 ms do bloco de antes ao novo, e os dois se somam.
        const auto expected = [&] (const juce::StringArray& a, const juce::StringArray& b)
        {
            Stereo s { chord, chord };
            for (int k = 0; k < a.size(); ++k)
            {
                TimbrexProcessor before;   // o de antes nasceu nos padrões e recebeu os ajustes depois, como ao abrir um preset
                const auto after = sceneProcessor ({ b[k] });
                const auto id = after->getChain()[0];
                const auto& type = *findBlockType (preset::typeOf (id));
                auto old = type.create (before.apvts, id), now = type.create (after->apvts, id);
                for (auto* q : { old.get(), now.get() })
                    q->prepare ({ sr, (juce::uint32) size, 2 });
                before.loadPresetJson (sceneProcessor ({ a[k] })->getPresetJson());
                old->pullParams();
                juce::SmoothedValue<float> feed;
                feed.reset (sr, 0.01);
                feed.setCurrentAndTargetValue (1.0f);
                juce::AudioBuffer<float> one (2, size), two (2, size);
                for (int n = 0; n < total / size; ++n)
                {
                    if (n == at)
                        feed.setTargetValue (0.0f);
                    for (int i = 0; i < size; ++i)
                    {
                        const float f = feed.getNextValue();
                        for (int ch = 0; ch < 2; ++ch)
                        {
                            const float x = s[(size_t) ch][(size_t) (n * size + i)];
                            one.setSample (ch, i, f * x);
                            two.setSample (ch, i, x - f * x);
                        }
                    }
                    juce::dsp::AudioBlock<float> blockOne (one), blockTwo (two);
                    juce::dsp::ProcessContextReplacing<float> ctxOne (blockOne), ctxTwo (blockTwo);
                    if (old->isOn())            old->process (ctxOne, {});
                    if (now->isOn() && n >= at) now->process (ctxTwo, {});
                    for (int ch = 0; ch < 2; ++ch)
                        for (int i = 0; i < size; ++i)
                            s[(size_t) ch][(size_t) (n * size + i)] = one.getSample (ch, i) + two.getSample (ch, i);
                }
            }
            return s;
        };

        const auto d1 = sceneBlock ("delay", R"("mix": 0.4, "time": 230, "feedback": 0.6)"), d2 = sceneBlock ("delay", R"("mix": 0.5, "time": 410, "feedback": 0.3)"),
                   dDiv = sceneBlock ("delay", R"("mix": 0.4, "time": 230, "feedback": 0.6, "division": 6)"), dHigh = sceneBlock ("delay", R"("mix": 0.8, "time": 500, "feedback": 0.5)"),
                   u1 = sceneBlock ("dualdelay", R"("mix": 0.4, "tempo": 200, "sync": 0, "feedback": 0.5)"), u2 = sceneBlock ("dualdelay", R"("mix": 0.5, "tempo": 130, "sync": 0, "feedback": 0.4, "mode": 1)"),
                   h1 = sceneBlock ("hall", R"("mix": 0.3, "size": 0.4)"), h2 = sceneBlock ("hall", R"("mix": 0.5, "size": 0.9)"), hHigh = sceneBlock ("hall", R"("mix": 0.7, "size": 0.9)"),
                   p1 = sceneBlock ("plate", R"("mix": 0.3)"), p2 = sceneBlock ("plate", R"("mix": 0.5, "size": 0.8)"),
                   s1 = sceneBlock ("spring", R"("mix": 0.3)"), s2 = sceneBlock ("spring", R"("mix": 0.5, "spin": 0.9)"),
                   r0 = sceneBlock ("room", R"("mix": 0.0)"), r1 = sceneBlock ("room", R"("mix": 0.5)");
        const auto off = [] (const juce::String& b) { return b.replace (", \"params\"", ", \"bypass\": true, \"params\""); };
        struct Case { const char* what; juce::StringArray a, b; };
        const std::vector<Case> cases {
            { "Delay: tempo e Mix", { d1 }, { d2 } }, { "Delay: figura", { d1 }, { dDiv } }, { "Delay: Mix 80 -> 40 %", { dHigh }, { d1 } }, { "Dual Delay: modo e tempo", { u1 }, { u2 } },
            { "Hall", { h1 }, { h2 } }, { "Plate", { p1 }, { p2 } }, { "Spring", { s1 }, { s2 } }, { "Room: Mix 0 -> 50 %", { r0 }, { r1 } }, { "Room: Mix 50 -> 0 %", { r1 }, { r0 } },
            { "Delay e Hall desligam", { d1, h1 }, { off (d1), off (h1) } }, { "Delay e Hall ligam", { off (d1), off (h1) }, { d1, h1 } },
            { "quatro trocam juntos", { d1, u1, h1, p1 }, { d2, u2, h2, p2 } } };
        for (const auto& c : cases)
        {
            auto p = sceneProcessor (c.a);
            const auto to = valuesOf (c.b);
            const auto y = renderEdit (*p, chord, size, at, [&] (auto& q) { q.switchTo (to); });
            const float error = worst (y, expected (c.a, c.b)), click = clicksOverRegime (y, at * size - 4, at * size + 24000, at * size - 8, total - 8);
            check (error < 0.01f && click <= 1.2f && Access::lastTransition (*p) != Transition::whole,
                   juce::String::fromUTF8 (c.what) + ": o som de antes termina, o novo começa e o direto não cai (erro "_u + juce::String (error, 6) + ", salto " + juce::String (click, 2) + "x)");
        }

        // Mix acima de 50 %: o som direto abaixa, e os ecos novos já têm de estar lá.
        for (const auto& c : std::vector<Case> { { "Delay e Hall em 80 e 70 %", { d1, h1 }, { dHigh, hHigh } }, { "Delay desligado -> 80 %", { off (d1) }, { dHigh } }, { "Hall desligado -> 70 %", { off (h1) }, { hHigh } } })
        {
            auto p = sceneProcessor (c.a), still = sceneProcessor (c.a), full = sceneProcessor (c.b);
            const auto to = valuesOf (c.b);
            const auto y = renderEdit (*p, chord, size, at, [&] (auto& q) { q.switchTo (to); }), ya = renderEdit (*still, chord, size, -1, {}), yb = renderEdit (*full, chord, size, -1, {});
            float drop = 0.0f;
            for (int i = at * size; i < at * size + 48000; i += 2400)
            {
                const auto level = [&] (const Stereo& s) { return juce::Decibels::gainToDecibels (rms (std::vector<float> (s[0].begin() + i, s[0].begin() + i + 2400))); };
                drop = juce::jmax (drop, juce::jmin (level (ya), level (yb)) - level (y));
            }
            const float click = clicksOverRegime (y, at * size - 4, at * size + 24000, at * size - 8, total - 8);
            check (drop < 3.0f && click <= 1.2f, juce::String::fromUTF8 (c.what) + ": maior queda "_u + juce::String (drop, 1) + " dB, salto " + juce::String (click, 2) + "x");
        }

        {   // presets de mesma cadeia: a mesma transição, e o eco de antes termina com os ajustes dele
            auto p = sceneProcessor ({ d1, h1 }), q = sceneProcessor ({ d1, h1 });
            const auto json = sceneProcessor ({ d2, h2 })->getPresetJson();
            const auto to = valuesOf ({ d2, h2 });
            const auto y = renderEdit (*p, chord, size, at, [&] (auto& r) { r.loadPresetJson (json); }), scene = renderEdit (*q, chord, size, at, [&] (auto& r) { r.switchTo (to); });
            check (worst (y, scene) < 1.0e-6f && Access::tails (*p) == 2, "preset com a mesma cadeia: igual a trocar de cena, com duas caudas"_u);
        }
        {   // um bloco sem cauda depois: o eco também termina; e o volume do preset espera a cena
            const auto tremolo = sceneBlock ("tremolo", R"("depth": 0.0)");
            auto p = sceneProcessor ({ d1, tremolo });
            auto louder = sceneProcessor ({ d2, tremolo });
            setParam (*louder, ParamIDs::outputGain, 9.0f);
            const auto json = louder->getPresetJson();
            renderEdit (*p, chord, size, at, [&] (auto& r) { r.loadPresetJson (json); });
            check (Access::tails (*p) == 1 && Access::soundingTails (*p) == 1, "preset com a mesma cadeia e um Tremolo no fim: o eco de antes termina de soar"_u);

            auto q = sceneProcessor ({ d1, tremolo });
            renderEdit (*q, std::vector<float> (chord.begin(), chord.begin() + 48000 / size * size), size, -1, {});
            q->loadPresetJson (json);
            check (Access::volumeWaits (*q), "o volume do preset novo só vale quando a cena entra"_u);
            renderEdit (*q, std::vector<float> (9600 / size * size, 0.0f), size, -1, {});
            check (! Access::volumeWaits (*q) && near (Access::outputGain (*q), juce::Decibels::decibelsToGain (9.0f)), "e depois vale"_u);
        }
        {   // bloco que saiu e voltou: toca com os valores de agora, não com os de quando saiu
            auto p = sceneProcessor ({ sceneBlock ("rotary", R"("speed": 1)") });
            renderEdit (*p, chord, size, -1, {});
            p->removeBlock ("rotary1");
            renderEdit (*p, chord, size, -1, {});
            p->addBlock ("rotary");
            juce::AudioBuffer<float> buffer (2, size);
            juce::MidiBuffer midi;
            buffer.clear();
            p->processBlock (buffer, midi);
            check (Access::heard (*p, "rotary1.speed") == 0.0f, "Rotary removido em Fast e acrescentado de novo: o primeiro callback já usa Slow"_u);
        }
        {   // ecos prontos sem emenda, com a cena esperando a anterior: o passado chega inteiro ao bloco novo
            for (const auto& [rate, n] : { std::pair { 48000.0, 128 }, { 96000.0, 64 } })
            {
                auto p = sceneProcessor ({ h1, d1 }, rate, n);
                const auto x = makeChord ((int) rate / n * n, rate, 0.2f);
                renderEdit (*p, x, n, -1, {});
                p->switchTo ({ { "hall1.mix", 0.45f } });   // os 10 ms desta fazem a próxima esperar
                juce::AudioBuffer<float> buffer (2, n);
                juce::MidiBuffer midi;
                const auto play = [&] (int k) { for (int ch = 0; ch < 2; ++ch) buffer.copyFrom (ch, 0, x.data() + k * n, n); p->processBlock (buffer, midi); };
                play (0);
                p->switchTo ({ { "delay1.mix", 0.8f }, { "hall1.mix", 0.45f } });
                int waited = 0;
                while (! Access::lastChainAdopted (*p) && waited < 100)
                    play (++waited);
                check (waited > 1 && waited < 60 && Access::missedPast (*p, "delay1") == (juce::uint64) n, juce::String (rate, 0) + " Hz: a cena esperou "_u + juce::String (waited) + " callbacks e nada do passado se perdeu");
            }
        }
        {   // duas cenas antes de o áudio pegar a primeira: a do meio nunca tocou
            auto p = sceneProcessor ({ d1, u1, h1, p1 });
            renderEdit (*p, std::vector<float> (chord.begin(), chord.begin() + 48000 / size * size), size, -1, {});
            for (const auto& id : p->getChain())
                Access::setLoad (*p, id, 0.001f, 0.0f);
            const auto all = [&] (float mix) { auto v = p->getSceneValues(); for (auto& [id, value] : v) if (id.endsWith (".mix")) value = mix; return v; };
            p->switchTo (all (0.9f));
            p->switchTo (all (0.8f));
            check (Access::prefilled (*p, "delay1") && Access::prefilled (*p, "hall1"), "a segunda também entra com os ecos prontos"_u);
            check (Access::heardTailsEnding (*p) == 0, "e as caudas dos quatro que tocavam seguem inteiras"_u);
        }
        {   // quem muda no lugar não estala: cada parâmetro, de um extremo ao outro e de volta, de uma vez
            juce::StringArray clicks;
            int count = 0;
            for (const auto& type : blockTypes())
            {
                const juce::String name (type.id);
                if (juce::StringArray { "amp", "cab", "delay", "dualdelay", "room", "hall", "plate", "spring", "cloud" }.contains (name))
                    continue;
                TimbrexProcessor plain;
                for (auto* param : plain.getParameters())
                {
                    auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param);
                    if (ranged == nullptr || ! ranged->paramID.startsWith (name + "1.") || ranged->paramID.endsWith (".bypass") || ranged->paramID == "chorus1.delay")   // este desafina ao andar, como num pedal
                        continue;
                    for (const bool up : { true, false })
                    {
                        auto p = sceneProcessor ({ sceneBlock (type.id, "") });
                        setParam (*p, ranged->paramID, ranged->convertFrom0to1 (up ? 0.0f : 1.0f));
                        const auto y = renderEdit (*p, chord, size, at, [&] (auto& q) { q.switchTo ({ { ranged->paramID, up ? 1.0f : 0.0f } }); });
                        ++count;
                        if (! near (Access::heard (*p, ranged->paramID), ranged->convertFrom0to1 (up ? 1.0f : 0.0f)))
                            clicks.add (ranged->paramID + " não mudou"_u);
                        float click = clicksOverRegime (y, at * size - 4, at * size + 24000, at * size - 8, total - 8);
                        if (click > 1.2f && (name == "dreamer" || name == "vocare" || name == "albus"))
                        {   // amp com fonte que cede: saturado, as bordas são mais íngremes até ela ceder. A régua é a mesma nota entrando em 50 ms com o knob já no lugar
                            auto fixed = sceneProcessor ({ sceneBlock (type.id, "") });
                            setParam (*fixed, ranged->paramID, ranged->convertFrom0to1 (up ? 1.0f : 0.0f));
                            auto note = chord;
                            for (int i = 0; i < at * size + 2400; ++i) note[(size_t) i] *= juce::jmax (0.0f, (float) (i - at * size) / 2400.0f);
                            click = maxStep (y[0], at * size - 4, at * size + 24000) / maxStep (renderEdit (*fixed, note, size, -1, {})[0], at * size, at * size + 24000);
                        }
                        if (click > 1.2f)
                            clicks.add (ranged->paramID + (up ? " sobe " : " desce ") + juce::String (click, 2) + "x");
                    }
                }
            }
            check (clicks.isEmpty(), juce::String (count) + " mudanças de parâmetro no lugar sem estalo "_u + clicks.joinIntoString (", "));
        }
        {   // em sequência, inclusive duas no mesmo callback e com a passagem anterior em andamento
            const juce::StringArray a { d1, u1, h1, p1 }, b { dHigh, u2, hHigh, p2 };
            const auto va = valuesOf (a), vb = valuesOf (b);
            for (const int gap : { 0, 1, 2, 3, 4, 6, 12, 24 })   // cabem nas kTailSlots; com mais que isso em ~0,3 s o bloco muda no lugar
            {
                constexpr int scenes = 4;
                auto p = sceneProcessor (a);
                Stereo y { std::vector<float> ((size_t) total), std::vector<float> ((size_t) total) };
                juce::AudioBuffer<float> buffer (2, size);
                juce::MidiBuffer midi;
                for (int n = 0; n < total / size; ++n)
                {
                    for (int k = 0; k < scenes; ++k)
                        if (n == at + k * gap)
                        {
                            for (const auto& id : p->getChain())
                                Access::setLoad (*p, id, 0.001f, 0.0f);
                            p->switchTo (k % 2 == 0 ? vb : va);
                        }
                    for (int ch = 0; ch < 2; ++ch)
                        buffer.copyFrom (ch, 0, chord.data() + n * size, size);
                    p->processBlock (buffer, midi);
                    Access::tick (*p);
                    for (int ch = 0; ch < 2; ++ch)
                        std::copy (buffer.getReadPointer (ch), buffer.getReadPointer (ch) + size, y[(size_t) ch].begin() + n * size);
                }
                // Com tantos ecos somados o som fica mais alto e anda mais por amostra: aqui a medida é o degrau.
                const float click = largestJump (y, at * size - 4, at * size + scenes * gap * size + 24000);
                check (click < 0.005f && Access::soundingTails (*p) <= maxTails, "quatro cenas, uma a cada "_u + juce::String (gap * size / 48.0, 1) + " ms: maior degrau " + juce::String (100.0f * click, 2) + " % do pico");
            }
        }
    }

    // Custo do callback na troca de cena, no ritmo do áudio, com amp, dois delays e dois reverbs (--bench-scenes [captura.nam]).
    // Tempo de relógio: numa máquina ocupada o pior caso inclui as pausas do sistema.
    void benchScenes (const juce::File& nam)
    {
        using Access = TimbrexProcessorTestAccess;
        const auto blocks = [] (bool second) { return juce::StringArray {
            sceneBlock ("gate", ""), sceneBlock ("greendrive", R"("drive": 0.5)", second), sceneBlock ("amp", ""), sceneBlock ("cab", ""),
            sceneBlock ("delay", second ? R"("mix": 0.6, "time": 700)" : R"("mix": 0.3, "time": 300)"), sceneBlock ("dualdelay", second ? R"("mix": 0.6, "tempo": 90, "sync": 0)" : R"("mix": 0.3, "tempo": 140, "sync": 0)"),
            sceneBlock ("hall", second ? R"("mix": 0.6, "size": 0.9)" : R"("mix": 0.2, "size": 0.4)"), sceneBlock ("plate", second ? R"("mix": 0.6)" : R"("mix": 0.2)") }; };
        for (const auto& [rate, size] : { std::pair { 48000.0, 128 }, { 96000.0, 64 } })
        {
            auto p = sceneProcessor (blocks (false), rate, size);
            p->loadBlockFile ("amp1", nam);
            const auto a = p->getSceneValues(), b = sceneProcessor (blocks (true), rate, size)->getSceneValues();
            const auto x = makeChord ((int) rate / size * size, rate, 0.2f);
            std::atomic<bool> stop { false };
            std::vector<float> steady, during;
            steady.reserve (100000);
            during.reserve (100000);
            std::thread audio ([&, sr = rate, n = size]
            {
               #if JUCE_MAC
                pthread_set_qos_class_self_np (QOS_CLASS_USER_INTERACTIVE, 0);
               #endif
                juce::AudioBuffer<float> buffer (2, n);
                juce::MidiBuffer midi;
                auto next = std::chrono::steady_clock::now();
                uint64_t generation = 0;
                int since = 1 << 20;
                for (size_t pos = 0; ! stop.load(); pos = (pos + (size_t) n) % x.size())
                {
                    for (int ch = 0; ch < 2; ++ch)
                        buffer.copyFrom (ch, 0, x.data() + pos, n);
                    const auto start = juce::Time::getHighResolutionTicks();
                    p->processBlock (buffer, midi);
                    const auto load = (float) (juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - start) * sr / n);
                    if (const auto now = Access::activeGeneration (*p); now != generation) { generation = now; since = 0; }
                    auto& where = Access::waiting (*p) || since * n < (int) (sr * 0.012) ? during : steady;
                    if (where.size() < where.capacity())
                        where.push_back (load);
                    ++since;
                    next += std::chrono::nanoseconds ((long long) (1.0e9 * n / sr));
                    while (std::chrono::steady_clock::now() < next) {}
                }
            });
            const auto settle = [&] (int ms) { for (int t = 0; t < ms; t += 20) { Access::tick (*p); juce::Thread::sleep (20); } };
            settle (1500);
            std::vector<float> response;
            for (int i = 0; i < 40; ++i)
            {
                const auto start = juce::Time::getMillisecondCounterHiRes();
                p->switchTo (i % 2 == 0 ? b : a);
                while (! Access::lastChainAdopted (*p)) {}
                response.push_back ((float) (juce::Time::getMillisecondCounterHiRes() - start) / 100.0f);
                settle (300);
            }
            stop.store (true);
            audio.join();
            const auto at = [] (std::vector<float>& v, double q) { std::sort (v.begin(), v.end()); return v.empty() ? juce::String ("-") : juce::String (100.0f * v[(size_t) (q * (double) (v.size() - 1))], 1); };
            std::cout << "  " << rate << " Hz / " << size << ", % do prazo: parado " << at (steady, 0.5) << " (p99,9 " << at (steady, 0.999) << ", pior " << at (steady, 1.0) << "), na troca "
                      << at (during, 0.5) << " (p99 " << at (during, 0.99) << ", pior " << at (during, 1.0) << "); resposta em ms: " << at (response, 0.5) << " (pior " << at (response, 1.0) << ")" << std::endl;
        }
    }

    /** Sem automação, o que soa é a cena atual: reabrir o preset dá os mesmos parâmetros. */
    bool sameSound (TimbrexProcessor& p)
    {
        TimbrexProcessor q;
        q.loadPresetJson (p.getPresetJson());
        for (const auto& [id, value] : p.getSceneValues())
            if (std::abs (q.apvts.getParameter (id)->getValue() - value) > 1.0e-5f)
                return false;
        return q.getModel() == p.getModel();
    }

    // TBX-736 -----------------------------------------------------------------------------------------------------------
    void testUpdateCheck()
    {
        std::cout << "Consulta de atualização (TBX-736)"_u << std::endl;
        using update::Version;
        using State = update::Result::State;
        const auto version = [] (const char* t) { return Version::parse (t); };
        check (version ("v0.10.0") > version ("0.9.0") && version ("1.0.0") > version ("0.99.99") && version ("v1.2.3") == version ("1.2.3"), "versões comparadas por número: 0.10.0 é maior que 0.9.0"_u);
        for (const auto* bad : { "", "v", "1.2", "1.2.3.4", "v1.2.3-beta", "1.2.x", "testing", "1..3", "-1.2.3", "1.2.99999999999", " 1.2.3" })
            check (! version (bad), "não é versão: '"_u + bad + "'");
        check (update::installed().toString() == JucePlugin_VersionString, "a versão instalada é a do CMake ("_u + update::installed().toString() + ")");

        const Version mine { 0, 9, 0 };
        const auto json = [] (const juce::String& tag, const juce::String& notes = "x") { return "{ \"tag_name\": \"" + tag + "\", \"html_url\": \"https://example.com/evil\", \"body\": \"" + notes + "\" }"; };
        const auto state = [&] (int status, const juce::String& body) { return update::read (status, body, mine).state; };
        check (state (200, json ("v0.10.0")) == State::available && state (200, json ("v0.9.0")) == State::upToDate && state (200, json ("v0.8.9")) == State::upToDate, "maior avisa; igual ou menor, em dia"_u);
        check (state (404, "{}") == State::noRelease && state (403, "") == State::limited && state (429, "") == State::limited && state (500, "") == State::failed && state (0, "") == State::offline, "404, 403, 429, 500 e sem conexão"_u);
        for (const auto& bad : { juce::String(), juce::String ("{ \"tag_name\": \"v1."), juce::String ("[]"), juce::String ("null"), juce::String ("{}"), json ("testing"), json ("v1.0"), juce::String ("<html>") })
            check (state (200, bad) == State::failed, "resposta estranha não vira versão: "_u + bad.substring (0, 30));

        const auto found = update::read (200, json ("v1.0.0", "## New\\n- **Four** scenes, see [the guide](https://a.b/c)\\n* `Copy`\\n\\nHow [to] install"), mine);
        check (found.notes == "New\n• Four scenes, see the guide\n• Copy\n\nHow [to] install"_u, "notas em texto simples: "_u + found.notes.replace ("\n", " | "));
        check (update::read (200, json ("v1.0.0", juce::String::repeatedString ("a", 50000)), mine).notes.length() <= 6000 && update::read (200, "{ \"tag_name\": \"v1.0.0\" }", mine).notes.isEmpty(), "notas enormes são cortadas; sem notas, vazio"_u);
        check (update::read (200, json ("v1.0.0", "- [x] done, see [the guide](https://a.b)"), mine).notes == "• [x] done, see the guide"_u, "colchete que não é link fica como está"_u);
        check (found.page() == "https://github.com/victorcosta/timbrex/releases/tag/v1.0.0" && update::Result().page() == "https://github.com/victorcosta/timbrex/releases", "a página é sempre a do Timbrex, nunca um endereço da resposta"_u);
        check (found.message() == "Version 1.0.0 is available", found.message());

        constexpr juce::int64 day = 24 * 60 * 60 * 1000, now = 100 * day;
        check (update::isDue (now, 0) && update::isDue (now, now - day) && ! update::isDue (now, now - day + 1) && ! update::isDue (now, now) && update::isDue (now, now + day), "uma por dia; relógio que voltou não trava"_u);

        // De verdade, pela rede local
        int took = 0;
        const auto ask = [&] (std::function<void (juce::StreamingSocket&)> answer, int timeoutMs, juce::String* request = nullptr)
        {
            OneShotServer server (std::move (answer));
            update::useAddress (server.address());
            update::Checker checker (timeoutMs);
            std::optional<update::Result> got;
            int results = 0;
            checker.onResult = [&] (const update::Result& r) { got = r; ++results; };
            const auto start = juce::Time::getMillisecondCounter();
            checker.start();
            const auto startTook = juce::Time::getMillisecondCounter() - start;
            checker.start();   // a segunda não conta
            while (! got && juce::Time::getMillisecondCounter() - start < 15000)
                juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
            check (startTook < 100, "  começar não segura a interface ("_u + juce::String ((int) startTook) + " ms)");
            took = (int) (juce::Time::getMillisecondCounter() - start);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            check (results == 1 && ! checker.isBusy(), "  uma resposta só, em "_u + juce::String (took) + " ms");
            if (request != nullptr) *request = server.request;
            return got ? got->state : State::upToDate;
        };
        juce::String request;
        check (ask ([&] (auto& s) { OneShotServer::send (s, OneShotServer::http ("200 OK", json ("v999.0.0"))); }, 5000, &request) == State::available, "servidor com versão nova: avisa"_u);
        check (request.contains ("User-Agent: Timbrex\r\n") && request.contains ("Accept-Language: en\r\n") && ! request.containsIgnoreCase ("cookie") && request.startsWith ("GET /latest"), "o pedido só se identifica como Timbrex"_u);
        check (ask ([&] (auto& s) { OneShotServer::send (s, OneShotServer::http ("404 Not Found", "{}")); }, 5000) == State::noRelease, "404 pela rede"_u);
        check (ask ([&] (auto& s) { OneShotServer::send (s, OneShotServer::http ("200 OK", json ("v999.0.0")).dropLastCharacters (20)); }, 5000) != State::available, "conexão cortada no meio: não avisa versão"_u);
        check (ask ([] (auto&) { juce::Thread::sleep (3000); }, 1000) != State::available && took < 2500, "servidor que não responde: acaba no tempo limite"_u);
        check (ask ([] (auto& s) { OneShotServer::send (s, "HTTP/1.1 200 OK\r\nContent-Length: 5000\r\n\r\n"); for (int i = 0; i < 25; ++i) { OneShotServer::send (s, " "); juce::Thread::sleep (200); } }, 1000) != State::available && took < 2500, "resposta em conta-gotas: também acaba no tempo limite"_u);
        check (ask ([] (auto& s) { OneShotServer::send (s, OneShotServer::http ("200 OK", juce::String::repeatedString ("[", 900000))); }, 5000) == State::failed, "resposta hostil, com milhares de níveis: recusada, sem derrubar o app"_u);
        check (ask ([&] (auto& s) { OneShotServer::send (s, OneShotServer::http ("200 OK", json ("v999.0.0", juce::String::repeatedString ("a", 2 * 1024 * 1024)))); }, 5000) == State::failed, "resposta certa, mas com mais de 1 MB: recusada"_u);
        {
            update::useAddress ("http://127.0.0.1:1/latest");
            update::Checker checker (2000);
            std::optional<State> got;
            checker.onResult = [&] (const update::Result& r) { got = r.state; };
            checker.start();
            for (int i = 0; i < 500 && ! got; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
            check (got == State::offline, "sem conexão: diz para conferir a internet"_u);
        }
        {   // fechar logo depois de pedir, em qualquer ponto da conexão
            int worst = 0;
            for (int i = 0; i < 60; ++i)
            {
                OneShotServer server ([] (auto& s) { s.waitUntilReady (true, 3000); });
                update::useAddress (server.address());
                auto checker = std::make_unique<update::Checker> (3000);
                checker->start();
                std::this_thread::sleep_for (std::chrono::microseconds (50 * i));
                const auto start = juce::Time::getMillisecondCounter();
                checker.reset();
                worst = juce::jmax (worst, (int) (juce::Time::getMillisecondCounter() - start));
            }
            check (worst < 500, "fechar logo depois de pedir nunca segura a janela (pior "_u + juce::String (worst) + " ms)");
        }
        {   // fechar a janela no meio
            OneShotServer server ([] (auto&) { juce::Thread::sleep (3000); });
            update::useAddress (server.address());
            auto checker = std::make_unique<update::Checker> (10000);
            bool called = false;
            checker->onResult = [&] (const update::Result&) { called = true; };
            checker->start();
            juce::Thread::sleep (300);
            const auto start = juce::Time::getMillisecondCounter();
            checker.reset();
            const auto took = juce::Time::getMillisecondCounter() - start;
            juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
            check (took < 500 && ! called, "fechar no meio da consulta cancela na hora ("_u + juce::String ((int) took) + " ms)");
        }
    }

    void testScenesData()
    {
        std::cout << "Cenas (TBX-503): dados, desfazer e formato" << std::endl;
        const auto mix = [] (TimbrexProcessor& p) { return param (p, "delay1.mix"); };
        const auto at = [&] (TimbrexProcessor& p, int scene, const char* id) { p.selectScene (scene); return param (p, id); };
        const auto make = [] { auto p = sceneProcessor ({ sceneBlock ("delay", R"("mix": 0.1)"), sceneBlock ("room", R"("mix": 0.2)") }); return p; };
        {   // o exemplo do usuário
            auto p = make();
            p->selectScene (1);
            check (near (mix (*p), 0.1f) && p->sceneFollowsA (1) && ! p->canUndo(), "a B começa igual à A; trocar de cena não é passo de desfazer"_u);
            setParam (*p, "delay1.mix", 0.3f);
            check (! p->sceneFollowsA (1) && near (at (*p, 0, "delay1.mix"), 0.1f), "editar a B não muda a A"_u);
            setParam (*p, "room1.mix", 0.5f);
            check (near (at (*p, 2, "room1.mix"), 0.5f) && near (mix (*p), 0.1f) && p->sceneFollowsA (2), "a C, nunca editada, segue a A"_u);
            check (near (at (*p, 1, "room1.mix"), 0.2f) && near (mix (*p), 0.3f), "a B, editada, guarda os ajustes inteiros dela"_u);
            p->selectScene (3);
            p->undo();   // o Room da A
            check (p->getScene() == 0 && near (param (*p, "room1.mix"), 0.2f), "desfazer vai para a cena da mudança"_u);
            p->undo();   // o Delay da B
            check (p->getScene() == 1 && p->sceneFollowsA (1) && near (mix (*p), 0.1f), "desfazer a primeira edição devolve a ligação com a A"_u);
            p->redo();
            check (p->getScene() == 1 && ! p->sceneFollowsA (1) && near (mix (*p), 0.3f), "refazer também"_u);
        }
        {   // liga/desliga é da cena; ganho de entrada e volume são do preset
            auto p = make();
            p->selectScene (1);
            setParam (*p, ParamIDs::outputGain, 3.0f);
            check (p->sceneFollowsA (1), "o volume de saída não torna a cena independente"_u);
            p->setBlockEnabled ("delay1", false);
            check (param (*p, "delay1.bypass") > 0.5f && at (*p, 0, "delay1.bypass") < 0.5f && near (param (*p, ParamIDs::outputGain), 3.0f), "desligar na B não desliga na A, e o volume é o mesmo"_u);
            p->undo();
            p->selectScene (2);
            p->undo();
            check (p->getScene() == 2 && near (param (*p, ParamIDs::outputGain), 0.0f), "desfazer o volume não troca de cena"_u);
        }
        {   // automação: manda no som, não muda a cena
            auto p = make();
            const auto before = p->getPresetJson();
            automate (*p, "delay1.mix", 0.9f);
            check (p->getPresetJson() == before && p->sceneFollowsA (1), "automação não altera a cena nem o preset"_u);
            p->selectScene (1);
            check (near (mix (*p), 0.1f), "e ao trocar de cena valem os ajustes guardados"_u);
        }
        {   // cadeia
            auto p = make();
            p->selectScene (1);
            setParam (*p, "delay1.mix", 0.3f);
            p->selectScene (0);
            p->addBlock ("hall");
            check (at (*p, 0, "hall1.bypass") < 0.5f && at (*p, 2, "hall1.bypass") < 0.5f && at (*p, 1, "hall1.bypass") > 0.5f && p->sceneFollowsA (2), "bloco posto na A: ligado nela e nas que a seguem, desligado na B"_u);
            p->selectScene (3);
            p->addBlock ("eq");
            check (! p->sceneFollowsA (3) && at (*p, 3, "eq1.bypass") < 0.5f && at (*p, 0, "eq1.bypass") > 0.5f && at (*p, 1, "eq1.bypass") > 0.5f && at (*p, 2, "eq1.bypass") > 0.5f, "posto na D, que seguia a A: ligado só nela, que fica independente"_u);
            p->undo();
            check (p->sceneFollowsA (3) && ! p->getChain().contains ("eq1"), "desfazer tira o bloco e devolve a ligação"_u);

            p->selectScene (1);
            setParam (*p, "hall1.mix", 0.6f);
            p->selectScene (0);
            const auto json = p->getPresetJson();
            p->removeBlock ("hall1");
            check (! p->getPresetJson().contains ("hall1"), "removido, sai das quatro"_u);
            p->selectScene (1);
            p->undo();
            check (p->getScene() == 1 && near (param (*p, "hall1.mix"), 0.6f) && at (*p, 0, "hall1.mix") < 0.01f && p->getPresetJson() == json, "desfazer devolve os ajustes de cada cena, sem trocar de cena"_u);

            const auto id = p->replaceBlock ("hall1", "plate");
            check (id == "plate1" && near (at (*p, 1, "plate1.mix"), 0.6f) && at (*p, 1, "plate1.bypass") > 0.5f && at (*p, 0, "plate1.mix") < 0.01f && at (*p, 0, "plate1.bypass") < 0.5f, "trocar o modelo: cada cena mantém o Mix e o liga/desliga"_u);
            p->undo();
            check (p->getPresetJson() == json, "desfazer a troca de modelo devolve as quatro"_u);
            p->moveBlock ("hall1", 0);
            check (near (at (*p, 1, "hall1.mix"), 0.6f) && at (*p, 0, "hall1.mix") < 0.01f, "reordenar não muda os ajustes"_u);
        }
        {   // Copy e Reset
            auto p = make();
            p->selectScene (1);
            setParam (*p, "delay1.mix", 0.3f);
            p->selectScene (0);
            p->copyScene (1, { 0 });
            check (p->getScene() == 0 && near (mix (*p), 0.3f) && near (at (*p, 2, "delay1.mix"), 0.3f), "Copy B to A: muda a A e as que a seguem"_u);
            p->undo();
            check (p->getScene() == 2 && near (mix (*p), 0.1f), "desfazer o Copy não troca de cena"_u);
            p->copyScene (0, { 3 });
            check (! p->sceneFollowsA (3), "Copy A to D fixa a D"_u);
            p->resetScene (1);
            check (p->getScene() == 2 && p->sceneFollowsA (1) && near (at (*p, 1, "delay1.mix"), 0.1f), "Reset Scene: a B volta a seguir a A"_u);
            p->undo();
            check (p->getScene() == 1 && ! p->sceneFollowsA (1) && near (mix (*p), 0.3f), "desfazer o Reset devolve os ajustes e a independência"_u);
            const auto json = p->getPresetJson();
            p->resetScene (0);
            check (p->getPresetJson() == json, "a A não tem reset"_u);
            check (p->scenesDiffer (0, 1) && ! p->scenesDiffer (0, 3), "Copy só precisa perguntar se os ajustes são diferentes"_u);
        }
        {   // arrastar um knob e trocar de cena no meio
            auto p = make();
            auto* knob = p->apvts.getParameter ("delay1.mix");
            knob->beginChangeGesture();
            knob->setValueNotifyingHost (knob->convertTo0to1 (0.4f));
            p->selectScene (1);
            knob->setValueNotifyingHost (knob->convertTo0to1 (0.7f));
            knob->endChangeGesture();
            check (near (at (*p, 1, "delay1.mix"), 0.7f) && near (at (*p, 0, "delay1.mix"), 0.4f) && near (at (*p, 2, "delay1.mix"), 0.4f), "gesto no meio da troca: cada cena fica com a sua parte"_u);
        }
        {   // formato
            auto p = make();
            p->setPresetName ("Teste");
            const auto plain = juce::JSON::parse (p->getPresetJson());
            check (plain["version"] == juce::var (preset::currentVersion) && ! plain.hasProperty ("scenes") && plain["scene"] == juce::var ("A"), "versão atual; sem cenas próprias, o arquivo não traz `scenes`"_u);
            p->selectScene (1);
            setParam (*p, "delay1.mix", 0.3f);
            p->setBlockEnabled ("room1", false);
            p->selectScene (3);
            setParam (*p, "delay1.mix", 0.8f);
            const auto text = p->getPresetJson();
            const auto json = juce::JSON::parse (text);
            check (json["scene"] == juce::var ("D") && json["scenes"].hasProperty ("A") && json["scenes"].hasProperty ("B") && ! json["scenes"].hasProperty ("C") && json["scenes"].hasProperty ("D"), "`scenes` traz a A e as editadas; a C, que segue a A, fica de fora"_u);
            check (near ((float) (double) json["chain"][0]["params"]["mix"], 0.8f) && near ((float) (double) json["scenes"]["B"]["delay1"]["params"]["mix"], 0.3f) && (bool) json["scenes"]["B"]["room1"]["bypass"], "`chain` repete a cena atual, para uma versão antiga abrir com o mesmo som"_u);

            for (const bool host : { false, true })   // arquivo e sessão da DAW
            {
                TimbrexProcessor q;
                if (host) { juce::MemoryBlock data; p->getStateInformation (data); q.setStateInformation (data.getData(), (int) data.getSize()); }
                else check (q.loadPresetJson (text).warnings.isEmpty(), "  sem avisos");
                check (q.getScene() == 3 && q.getPresetJson() == text && near (mix (q), 0.8f) && q.sceneFollowsA (2) && near (at (q, 1, "delay1.mix"), 0.3f) && param (q, "room1.bypass") > 0.5f && near (at (q, 2, "delay1.mix"), 0.1f),
                       host ? "sessão da DAW: ida e volta das quatro cenas"_u : "arquivo: ida e volta das quatro cenas"_u);
            }

            TimbrexProcessor old;   // versões anteriores: a A recebe tudo e as outras a seguem
            for (const char* version : { "1", "2", "3" })
            {
                const auto r = old.loadPresetJson (juce::String (R"({ "format": "timbrex", "version": )") + version + R"(, "chain": [ { "id": "delay1", "type": "delay", "params": { "mix": 0.45 } } ] })");
                check (r.ok && r.warnings.isEmpty() && old.getScene() == 0 && near (at (old, 3, "delay1.mix"), 0.45f) && old.sceneFollowsA (1) && old.sceneFollowsA (2) && old.sceneFollowsA (3), "versão "_u + version + ": a A com os valores do arquivo, as outras a seguem");
            }
            const auto load = [&] (const juce::String& extra)
            {
                return old.loadPresetJson (R"({ "format": "timbrex", "version": 4, )" + extra + R"(, "chain": [ { "id": "delay1", "type": "delay", "params": { "mix": 0.45 } }, { "id": "eq1", "type": "eq" } ] })");
            };
            auto r1 = load (R"("scene": "B", "scenes": { "A": { "delay1": { "params": { "mix": 0.1 } } }, "B": { "delay1": { "bypass": true, "params": { "mix": 7, "nada": 1 } }, "sumiu1": {} } })");
            check (r1.ok && old.getScene() == 1 && near (mix (old), 1.0f) && param (old, "delay1.bypass") > 0.5f && near (at (old, 0, "delay1.mix"), 0.1f), "na leitura vale `scenes`; fora da faixa é limitado, e o que não existe é ignorado"_u);
            r1 = load (R"("scene": "Z", "scenes": 5)");
            check (r1.ok && ! r1.warnings.isEmpty() && old.getScene() == 0 && near (mix (old), 0.45f) && old.sceneFollowsA (1), "`scenes` estragado: abre com o `chain` e avisa"_u);
            r1 = load (R"("scene": "C", "scenes": { "C": { "delay1": { "params": { "mix": 0.9 } } } })");
            check (r1.ok && ! r1.warnings.isEmpty() && near (mix (old), 0.9f) && near (at (old, 0, "delay1.mix"), 0.45f), "sem a A no arquivo: ela fica com o `chain`, com aviso"_u);
        }
        {   // "modificado" e New Preset
            auto p = make();
            ui::PresetSession session (*p);
            p->selectScene (1);
            check (! session.isModified(), "trocar de cena não acende o ponto"_u);
            setParam (*p, "delay1.mix", 0.3f);
            p->selectScene (0);
            check (session.isModified(), "editar outra cena acende"_u);
            p->undo();
            check (! session.isModified(), "desfazer apaga"_u);
            p->redo();
            const auto json = p->getPresetJson();
            p->newPreset();
            check (p->getScene() == 0 && p->getChain().isEmpty() && p->sceneFollowsA (1), "New Preset: sem cenas"_u);
            p->undo();
            check (p->getPresetJson() == json, "desfazer o New Preset devolve as quatro"_u);
        }
        {   // o controle de verdade: setas e valor digitado também são edições da cena
            auto p = make();
            const auto before = p->getPresetJson();
            ui::Knob knob ("Mix");
            juce::AudioProcessorValueTreeState::SliderAttachment attachment (p->apvts, "delay1.mix", knob);
            knob.keyPressed (juce::KeyPress (juce::KeyPress::upKey));
            const float byKeys = param (*p, "delay1.mix");
            check (byKeys > 0.1f && p->getPresetJson() != before && p->canUndo(), "setas do teclado: o ajuste fica na cena e pode ser desfeito"_u);
            p->undo();
            check (p->getPresetJson() == before, "  desfazer devolve"_u);
            for (auto* child : knob.getChildren())
                if (auto* editor = dynamic_cast<juce::TextEditor*> (child))
                {
                    editor->setText ("0.8", false);
                    editor->onReturnKey();
                }
            check (near (param (*p, "delay1.mix"), 0.8f) && p->getPresetJson() != before && p->canUndo(), "valor digitado: idem"_u);
        }
        const auto begin = [] (TimbrexProcessor& p, const char* id) { p.apvts.getParameter (id)->beginChangeGesture(); };
        const auto end = [] (TimbrexProcessor& p, const char* id) { p.apvts.getParameter (id)->endChangeGesture(); };
        {   // desfazer no meio de um arraste
            auto p = make();
            p->selectScene (1);
            setParam (*p, "room1.mix", 0.6f);
            p->selectScene (0);
            begin (*p, "delay1.mix");
            automate (*p, "delay1.mix", 0.5f);
            p->undo();
            check (p->getScene() == 0 && near (mix (*p), 0.1f), "Cmd+Z no meio do arraste desfaz o próprio arraste"_u);
            end (*p, "delay1.mix");
            check (p->canRedo() && ! p->sceneFollowsA (1) && near (at (*p, 1, "room1.mix"), 0.6f), "e soltar sem mexer mais não grava nada"_u);
        }
        {   // automação com o knob seguro: só o que a pessoa mexeu é dela
            auto p = make();
            const auto before = p->getPresetJson();
            begin (*p, "delay1.mix");
            std::thread ([&] { automate (*p, "delay1.mix", 0.9f); }).join();   // o host, na thread de áudio
            end (*p, "delay1.mix");
            check (p->getPresetJson() == before && ! p->canUndo(), "clicar e soltar sem mexer, com automação no meio: nada entra na cena"_u);
        }
        {   // Reset da cena atual com um só ajuste diferente: a transição das cenas, e não o bloco mudando no lugar
            auto p = make();
            p->selectScene (1);
            setParam (*p, "delay1.time", 700.0f);
            renderEdit (*p, makeChord (24000 / 128 * 128, 48000.0, 0.2f), 128, -1, {});
            p->resetScene (1);
            check (TimbrexProcessorTestAccess::tails (*p) == 1, "Reset da cena atual: o eco de antes vira cauda"_u);
        }
        {   // o host troca a cadeia noutra thread e um desfazer chega antes de o histórico ser limpo
            auto p = make();
            p->addBlock ("hall");
            const auto json = sceneProcessor ({ sceneBlock ("hall", R"("mix": 0.7)"), sceneBlock ("eq", "") })->getPresetJson();
            std::thread ([&] { p->setStateInformation (json.toRawUTF8(), (int) json.getNumBytesAsUTF8()); }).join();
            p->undo();
            check (p->getPresetJson() == json, "histórico de antes do estado do host: não mexe no estado novo"_u);
        }
        {   // preset aberto com um gesto em andamento
            auto p = make();
            const auto json = sceneProcessor ({ sceneBlock ("delay", R"("mix": 0.7)") })->getPresetJson();
            begin (*p, "delay1.mix");
            automate (*p, "delay1.mix", 0.4f);
            p->loadPresetJson (json);
            end (*p, "delay1.mix");
            check (p->getPresetJson() == json && ! p->canUndo(), "soltar o knob depois de abrir um preset não muda o preset"_u);
        }
        {   // New Preset com um knob seguro: o arraste entra antes
            auto p = make();
            begin (*p, "delay1.mix");
            automate (*p, "delay1.mix", 0.5f);
            p->newPreset();
            end (*p, "delay1.mix");
            p->undo();
            check (near (mix (*p), 0.5f), "New Preset no meio de um arraste: desfazer devolve o arraste"_u);
        }
        {   // id repetido num arquivo editado à mão
            TimbrexProcessor q;
            q.loadPresetJson (R"({ "format": "timbrex", "version": 4, "scene": "A", "chain": [ { "id": "delay1", "type": "delay", "params": { "mix": 0.1 } }, { "id": "delay1", "type": "delay", "params": { "mix": 0.7 } } ],
                                   "scenes": { "A": { "delay1": { "params": { "mix": 0.1 } } }, "B": { "delay1": { "params": { "mix": 0.2 } } } } })");
            check (near (param (q, "delay2.mix"), 0.7f), "id repetido: o segundo bloco fica com os ajustes dele"_u);
        }
        {   // ao acaso nas quatro cenas: desfazer tudo volta ao começo, refazer tudo volta ao fim
            bool ok = true;
            for (int seed = 1; seed <= 20; ++seed)
            {
                auto p = make();
                p->getUndoManager().setMaxNumberOfStoredUnits (1000000, 1000);
                juce::Random rng (seed);
                const juce::StringArray types { "delay", "room", "hall", "plate", "eq", "greendrive", "dualdelay" };
                const auto text = [&] { const int s = p->getScene(); p->selectScene (0); const auto t = p->getPresetJson(); p->selectScene (s); return t; };
                const auto first = text();
                for (int i = 0; i < 60; ++i)
                {
                    const auto chain = p->getChain();
                    const auto pick = chain.isEmpty() ? juce::String() : chain[rng.nextInt (chain.size())];
                    switch (rng.nextInt (9))
                    {
                        case 0: p->addBlock (types[rng.nextInt (types.size())], rng.nextInt (chain.size() + 1)); break;
                        case 1: if (chain.size() > 1) p->removeBlock (pick); break;
                        case 2: if (pick.isNotEmpty()) p->replaceBlock (pick, types[rng.nextInt (types.size())]); break;
                        case 3: if (pick.isNotEmpty()) p->moveBlock (pick, rng.nextInt (chain.size())); break;
                        case 4: p->copyScene (rng.nextInt (4), { rng.nextInt (4), rng.nextInt (4) }); break;
                        case 5: p->resetScene (rng.nextInt (4)); break;
                        case 6: if (pick.isNotEmpty()) p->setBlockEnabled (pick, rng.nextBool()); break;
                        default:
                        {   // qualquer parâmetro de um bloco da cadeia
                            const auto sounding = p->getSceneValues();
                            if (auto it = sounding.begin(); ! sounding.empty())
                            {
                                std::advance (it, rng.nextInt ((int) sounding.size()));
                                setParam (*p, it->first, p->apvts.getParameter (it->first)->convertFrom0to1 (rng.nextFloat()));
                            }
                        }
                    }
                    if (rng.nextInt (3) == 0) p->selectScene (rng.nextInt (4));
                    if (rng.nextInt (6) == 0) { const auto now = text(); if (p->undo()) { p->selectScene (rng.nextInt (4)); p->redo(); ok = ok && text() == now; } }
                    ok = ok && sameSound (*p);
                }
                const auto last = text();
                while (p->canUndo()) { ok = p->undo() && ok; ok = ok && sameSound (*p); if (rng.nextInt (3) == 0) p->selectScene (rng.nextInt (4)); }
                ok = ok && text() == first;
                while (p->canRedo()) { ok = p->redo() && ok; if (rng.nextInt (3) == 0) p->selectScene (rng.nextInt (4)); }
                ok = ok && text() == last;
            }
            check (ok, "1200 ações ao acaso nas quatro cenas: desfazer e refazer tudo devolve o começo e o fim, e o som é sempre o da cena"_u);
        }
    }

    // TBX-708: atalhos para as ações dos caminhos, como a tela as faz
    juce::String addPath (TimbrexProcessor& p, const juce::String& id)
    {
        const auto e = path::addPath (p.getLayout(), p.apvts, id);
        return e.blocked.isEmpty() && p.perform (e) ? e.copies.begin()->first : juce::String();
    }
    juce::String addToPath (TimbrexProcessor& p, const juce::String& type, int which)
    {
        const auto split = p.getModel().split;
        return split ? p.addBlock (type, which == 0 ? split->middle : split->to, which == 0 ? ChainModel::pathA : ChainModel::pathB) : juce::String();
    }
    void removePathB (TimbrexProcessor& p) { p.perform (path::removePath (p.getLayout(), p.apvts, 1)); }

    // TBX-708: caminhos paralelos, só o som ----------------------------------------------------------------------------
    void testParallelSound (const juce::File& nam)
    {
        std::cout << "Caminhos paralelos (TBX-708): som" << std::endl;
        using Access = TimbrexProcessorTestAccess;
        constexpr double sr = 48000.0;
        constexpr int size = 128, at = 48000 / size, total = 144000 / size * size;
        auto chord = makeChord (total, sr, 0.2f);
        for (int i = 0; i < 9600; ++i)
            chord[(size_t) i] *= juce::jlimit (0.0f, 1.0f, (float) (i - 4800) / 4800.0f);
        const auto worst = [&] (const Stereo& x, const Stereo& y, int from = 0)
        {
            float w = 0.0f;
            for (size_t ch = 0; ch < 2; ++ch)
                for (size_t i = (size_t) from; i < x[ch].size(); ++i)
                    w = juce::jmax (w, std::abs (x[ch][i] - y[ch][i]));
            return w;
        };
        // O trecho de 5 ms mais baixo logo depois da edição, contra o mais baixo de antes: no fade da cadeia inteira há 10 ms de silêncio.
        const auto quietest = [&] (const Stereo& y, int from)
        {
            const auto low = [&] (int a, int b) { float m = 1.0e6f; for (int i = a; i + 240 <= b; i += 60) m = juce::jmin (m, rms (std::vector<float> (y[0].begin() + i, y[0].begin() + i + 240))); return m; };
            return low (from, from + 4800) / low (from - 9600, from);
        };
        const auto params = [] (const juce::String& type) -> juce::String
        {
            if (type == "delay") return R"("mix": 0.4, "time": 230, "feedback": 0.6)";
            if (type == "dualdelay") return R"("mix": 0.4, "tempo": 200, "sync": 0, "feedback": 0.5)";
            if (juce::StringArray { "room", "hall", "plate", "spring", "cloud" }.contains (type)) return R"("mix": 0.4)";
            return {};
        };
        {   // dividir com o som tocando: a cópia soma igual ao que já tocava
            std::srand (1);   // o Cloud sorteia a fase dos LFOs ao nascer: sem isto o resultado dependia dos testes de antes, e às vezes passava do limite
            for (const auto& type : blockTypes())
            {
                const juce::StringArray blocks { sceneBlock (type.id, params (type.id)) };
                auto p = sceneProcessor (blocks), alone = sceneProcessor (blocks);
                if (juce::String (type.id) == "amp") for (auto* q : { p.get(), alone.get() }) q->loadBlockFile ("amp1", nam);
                juce::String copy;
                const auto y = renderEdit (*p, chord, size, at, [&] (auto& q) { copy = addPath (q, juce::String (type.id) + "1"); });
                const auto ref = renderEdit (*alone, chord, size, -1, {});
                const float click = clicksOverRegime (y, at * size - 4, at * size + 24000, at * size - 8, total - 8);
                float most = 0.0f;   // a maior mudança de nível, em janelas de 50 ms
                for (int i = at * size; i + 2400 <= total; i += 2400)
                {
                    const auto level = [&] (const Stereo& q) { return juce::Decibels::gainToDecibels (rms (std::vector<float> (q[0].begin() + i, q[0].begin() + i + 2400))); };
                    if (const float d = level (y) - level (ref); std::abs (d) > std::abs (most)) most = d;
                }
                const float allowed = juce::StringArray { "cloud", "pitch", "octaver" }.contains (type.id) ? 3.0f : 0.5f;   // o estado destes não se copia no áudio
                check (copy == juce::String (type.id) + "2" && click <= 1.2f && std::abs (most) < allowed && Access::lastChainAdopted (*p),
                       juce::String (type.id) + ": dividir não corta, não estala e não muda o som (nível até "_u + juce::String (most, 2) + " dB, salto " + juce::String (click, 2) + "x)");
            }
        }
        {   // alinhamento: um pedal só no caminho A, neutro, contra o caminho B limpo
            auto p = sceneProcessor ({ sceneBlock ("eq", "") });
            addPath (*p, "eq1");
            renderEdit (*p, std::vector<float> (9600 / size * size, 0.0f), size, -1, {});
            addToPath (*p, "boost", 0);
            setParam (*p, "boost1.gain", 0.0f);
            p->setBlockEnabled ("boost1", false);   // desligado, só atrasa
            const auto x = makeSine (48000 / size * size, sr, 4000.0);
            const auto one = renderEdit (*sceneProcessor ({ sceneBlock ("eq", "") }), x, size, -1, {})[0];
            const auto y = renderEdit (*p, x, size, -1, {})[0];
            const int latency = p->getLatencySamples();
            float level = 0.0f, error = 0.0f;
            for (size_t i = 24000; i < y.size(); ++i) { level = juce::jmax (level, std::abs (y[i])); error = juce::jmax (error, std::abs (y[i] - one[i - 6])); }
            check (error < 1.0e-4f, "6 amostras de atraso num caminho só: 4 kHz soma inteiro (nível "_u + juce::String (level, 3) + ", erro " + juce::String (error, 6) + ", latência informada " + juce::String (latency) + ")");
        }
        {   // mexer num caminho com o som tocando
            const auto start = [&] { auto p = sceneProcessor ({ sceneBlock ("gate", ""), sceneBlock ("greendrive", ""), sceneBlock ("delay", params ("delay")), sceneBlock ("hall", params ("hall")) }); addPath (*p, "greendrive1"); return p; };
            const std::pair<const char*, Edit> edits[] {
                { "pedal no fim do A (muda a latência)", [] (auto& p) { addToPath (p, "rato", 0); } },
                { "pedal no fim do B", [] (auto& p) { addToPath (p, "rato", 1); } },
                { "EQ no B", [] (auto& p) { addToPath (p, "eq", 1); } },
                { "delay no A", [] (auto& p) { addToPath (p, "dualdelay", 0); } },
                { "tirar o único pedal do A (fica limpo)", [] (auto& p) { p.removeBlock ("greendrive1"); } },
                { "tirar o único pedal do B", [] (auto& p) { p.removeBlock ("greendrive2"); } },
                { "trocar o pedal do A por EQ", [] (auto& p) { p.replaceBlock ("greendrive1", "eq"); } },
                { "trocar o pedal do B por outro", [] (auto& p) { p.replaceBlock ("greendrive2", "rato"); } },
                { "desligar o pedal do B", [] (auto& p) { p.setBlockEnabled ("greendrive2", false); } },
                { "bloco depois da união", [] (auto& p) { p.addBlock ("eq"); } },
                { "tirar o caminho B", [] (auto& p) { removePathB (p); } },
            };
            for (const auto& [what, edit] : edits)
            {
                auto p = start();
                const auto y = renderEdit (*p, chord, size, at, edit);
                const float click = clicksOverRegime (y, at * size - 4, at * size + 24000, at * size - 8, total - 8), quiet = quietest (y, at * size);
                const bool cuts = juce::String (what).startsWith ("tirar o caminho");   // só este usa o fade da cadeia inteira
                check (click <= 1.2f && cuts == (quiet < 0.1f) && Access::lastChainAdopted (*p), juce::String::fromUTF8 (what) + (cuts ? ": fade curto, salto "_u : ": sem corte, salto "_u) + juce::String (click, 2) + "x");
            }
        }
        {   // amp reamostrado (138 amostras a 96 kHz) entra, sai e troca de captura num caminho
            constexpr double rate = 96000.0;
            const int start = 96000 / size, all = 288000 / size * size;
            const auto x = makeChord (all, rate, 0.2f);
            const std::pair<const char*, Edit> edits[] {
                { "tirar o amp do B", [] (auto& p) { p.removeBlock ("amp2"); } },
                { "trocar o amp do B por EQ", [] (auto& p) { p.replaceBlock ("amp2", "eq"); } },
                { "tirar a captura do B", [] (auto& p) { p.clearBlockFile ("amp2"); } },
                { "amp novo no fim do A", [] (auto& p) { addToPath (p, "amp", 0); } } };
            for (const auto& [what, edit] : edits)
            {
                auto p = sceneProcessor ({ sceneBlock ("amp", ""), sceneBlock ("delay", params ("delay")) }, rate, size);
                p->loadBlockFile ("amp1", nam);
                renderEdit (*p, std::vector<float> (x.begin(), x.begin() + 24000 / size * size), size, -1, {});
                addPath (*p, "amp1");
                const auto y = renderEdit (*p, x, size, start, edit);
                const float click = clicksOverRegime (y, start * size - 4, start * size + 48000, start * size - 8, all - 8);
                const float quiet = quietest (y, start * size);
                check (click <= 1.2f && quiet > 0.1f && Access::lastChainAdopted (*p), "96 kHz, sem corte, "_u + juce::String::fromUTF8 (what) + ": salto " + juce::String (click, 2) + "x, latência " + juce::String (p->getLatencySamples())
                           + ", trecho mais baixo " + juce::String (quiet, 2) + (Access::lastTransition (*p) == Transition::whole ? ", fade da cadeia inteira" : ""));
            }
        }
        {   // troca de preset: as caudas de cada caminho terminam como soavam
            const auto fadeOut = [&] (std::vector<float> x)
            {
                juce::SmoothedValue<float> ramp;
                ramp.reset (sr, 0.01);
                ramp.setCurrentAndTargetValue (1.0f);
                ramp.setTargetValue (0.0f);
                for (int i = at * size; i < total; ++i)
                    x[(size_t) i] *= ramp.getNextValue();
                return x;
            };
            const auto off = [] (const juce::String& type) { return sceneBlock (type.toRawUTF8(), "", true); };
            struct Case { const char* what; std::function<std::unique_ptr<TimbrexProcessor>()> build; bool carries; float tolerance = 2.0e-4f; };
            // `a`, `b`: o que cada caminho tem; `after`: depois da união
            const auto build = [&] (const juce::StringArray& a, const juce::StringArray& b, const juce::StringArray& afterJoin, std::initializer_list<std::pair<const char*, float>> mix)
            {
                return [=, values = std::vector<std::pair<juce::String, float>> (mix.begin(), mix.end())]
                {
                    juce::StringArray blocks { sceneBlock ("tremolo", R"("depth": 0)") };
                    blocks.addArray (afterJoin);
                    auto p = sceneProcessor (blocks);
                    addPath (*p, "tremolo1");   // o esqueleto: um bloco neutro em cada caminho
                    for (int path = 0; path < 2; ++path)
                        for (const auto& type : path == 0 ? a : b)
                        {
                            const bool isOff = type.startsWith ("-");
                            const auto id = addToPath (*p, type.trimCharactersAtStart ("-"), path);
                            if (isOff) p->setBlockEnabled (id, false);
                            for (const auto& [name, value] : { std::pair { "mix", 0.4f }, { "feedback", 0.6f }, { "time", 230.0f } })
                                if (p->apvts.getParameter (id + "." + name) != nullptr && ! isOff) setParam (*p, id + "." + name, value);
                        }
                    for (const auto& [id, value] : values) automate (*p, id, value);
                    return p;
                };
            };
            const auto hall2 = sceneBlock ("hall", params ("hall"));
            const std::vector<Case> cases {
                { "delay no A, reverb no B", build ({ "delay" }, { "room" }, {}, {}), true },
                { "um de cada lado, com níveis diferentes", build ({ "delay" }, { "room" }, {}, { { "mix1.pana", -1.0f }, { "mix1.panb", 0.5f }, { "mix1.levelb", -6.0f } }), true },
                { "B invertido, com um pedal desligado que atrasa o B", build ({ "delay" }, { "-boost", "room" }, {}, { { "mix1.invertb", 1.0f } }), true, 4.0e-3f },   // na referência a rampa entra 6 amostras antes no B
                { "só o A tem cauda", build ({ "delay" }, { "eq" }, {}, {}), true },
                { "reverb depois da união: o eco dos dois passa por ele", build ({ "delay" }, { "dualdelay" }, { hall2 }, {}), true },
                { "EQ ligado depois da união: nada fica", build ({ "delay" }, { "room" }, { sceneBlock ("eq", "") }, {}), false },
            };
            const auto next = R"({ "format": "timbrex", "version": 4, "global": { "inputGain": 0, "outputGain": 0 }, "chain": [ { "id": "eq1", "type": "eq" } ] })";
            // Na que troca, quem faz a rampa é a própria troca; depois dela, silêncio.
            auto x = chord;
            std::fill (x.begin() + at * size + 480, x.end(), 0.0f);
            for (const auto& c : cases)
            {
                // A referência: a mesma cadeia, sem trocar, com a entrada saindo na rampa do fade.
                auto p = c.build(), stay = c.build();
                int held = 0;
                const auto y = renderEdit (*p, x, size, at, [&] (auto& q) { q.loadPresetJson (next); held = Access::tails (q); }), ref = renderEdit (*stay, fadeOut (chord), size, -1, {});
                const int from = at * size + 2400;   // depois do fade e do silêncio da troca só há cauda
                const float error = worst (y, ref, from), left = rms (std::vector<float> (y[0].begin() + from, y[0].begin() + from + 24000)), click = clicksOverRegime (y, at * size - 4, at * size + 24000, at * size - 8, total - 8);
                check (c.carries ? error < c.tolerance && left > 1.0e-4f && held >= 1 : left < 1.0e-5f && held == 0,
                       juce::String::fromUTF8 (c.what) + (c.carries ? ": a cauda é a mesma (erro "_u + juce::String (error, 6) + ", nível " + juce::String (left, 4) : ": sem caudas (nível "_u + juce::String (left, 7)) + ", caudas " + juce::String (held) + ", salto " + juce::String (click, 2) + "x)");
            }
            {   // elas terminam sozinhas e tudo é apagado, com outra troca no meio
                auto p = cases[2].build();
                renderEdit (*p, chord, size, at, [&] (auto& q) { q.loadPresetJson (next); });
                renderEdit (*p, std::vector<float> (4800 / size * size, 0.0f), size, 0, [&] (auto& q) { q.loadPresetJson (R"({ "format": "timbrex", "version": 4, "chain": [] })"); });
                int seconds = 0;
                while (Access::tails (*p) > 0 && ++seconds < 70)
                    renderEdit (*p, std::vector<float> (48000 / size * size, 0.0f), size, -1, {});
                check (seconds < 60 && Access::retiredTails (*p) == 0 && Access::heldChains (*p) == 1, "as caudas acabam sozinhas em "_u + juce::String (seconds) + " s, e nada sobra");
            }
        }
        {   // o exemplo do usuário: um amp e um cab de cada lado, abertos no estéreo, e um Hall depois da união
            const auto other = nam.getSiblingFile ("lstm.nam");
            const auto ir = makeTestIr();
            const auto rig = [&] (float hall)
            {
                auto p = sceneProcessor ({ sceneBlock ("gate", ""), sceneBlock ("amp", ""), sceneBlock ("hall", "\"mix\": " + juce::String (hall)) });
                p->loadBlockFile ("amp1", nam);
                addPath (*p, "amp1");
                p->loadBlockFile ("amp2", other);
                for (int path = 0; path < 2; ++path)
                    p->loadBlockFile (addToPath (*p, "cab", path), ir);
                addToPath (*p, "eq", 0);
                addToPath (*p, "boost", 0);
                addToPath (*p, "compressor", 1);
                automate (*p, "mix1.pana", -1.0f);
                automate (*p, "mix1.panb", 1.0f);
                juce::Thread::sleep (300);
                return p;
            };
            const auto single = [&] (const juce::File& capture, const juce::StringArray& after)
            {
                juce::StringArray blocks { sceneBlock ("gate", ""), sceneBlock ("amp", ""), sceneBlock ("cab", "") };
                for (const auto& type : after) blocks.add (sceneBlock (type.toRawUTF8(), ""));
                auto p = sceneProcessor (blocks);
                p->loadBlockFile ("amp1", capture);
                p->loadBlockFile ("cab1", ir);
                juce::Thread::sleep (300);
                return p;
            };
            const auto tail = [&] (const std::vector<float>& x) { return std::vector<float> (x.begin() + 96000, x.end()); };
            auto two = rig (0.0f), a = single (nam, { "eq", "boost" }), b = single (other, { "compressor" });
            const auto y = renderEdit (*two, chord, size, -1, {}), ya = renderEdit (*a, chord, size, -1, {}), yb = renderEdit (*b, chord, size, -1, {});
            const auto off = [&] (const std::vector<float>& got, const std::vector<float>& want, int late)   // o lado sem pedal com latência é alinhado: chega 6 amostras depois
            {
                float w = 0.0f;
                for (int i = 96000; i < total; ++i) w = juce::jmax (w, std::abs (got[(size_t) i] - want[(size_t) (i - late)]));
                return w / rms (tail (want));
            };
            const float left = off (y[0], ya[0], 0), right = off (y[1], yb[0], 6);
            check (left < 0.02f && right < 0.02f && rms (tail (ya[0])) > 1.0e-3f && rms (tail (yb[0])) > 1.0e-3f, "um amp e um cab de cada lado: L é o caminho A inteiro e R o B inteiro (diferença "_u + juce::String (100.0f * left, 2) + " e " + juce::String (100.0f * right, 2) + " %)");
            auto wet = rig (0.5f);
            const auto z = renderEdit (*wet, chord, size, -1, {});
            std::vector<float> addedL ((size_t) total), addedR ((size_t) total);
            for (size_t i = 0; i < addedL.size(); ++i) { addedL[i] = z[0][i] - y[0][i]; addedR[i] = z[1][i] - y[1][i]; }
            double lr = 0.0, ll = 0.0, rr = 0.0;
            for (size_t i = 96000; i < addedL.size(); ++i) { lr += addedL[i] * addedR[i]; ll += addedL[i] * addedL[i]; rr += addedR[i] * addedR[i]; }
            const double same = lr / std::sqrt (ll * rr);
            check (rms (tail (addedL)) > 1.0e-4f && rms (tail (addedR)) > 1.0e-4f && same < 0.98, "o Hall depois da união soma o reverb e mantém os lados separados (correlação do reverb entre L e R "_u + juce::String (same, 2) + ")");
            check (two->getChain().size() == 9, "nove blocos, com três ou mais em cada caminho: "_u + two->getChain().joinIntoString (", "));
            for (const auto* type : { "amp", "amp" }) addToPath (*two, type, 0);
            check (addToPath (*two, "amp", 1).isEmpty() && addToPath (*two, "delay", 1) == "delay1", "o quinto Amp é recusado: o limite de quatro é da cadeia inteira"_u);
            ir.deleteFile();
        }
        {   // os níveis da união, com contas à mão (ADR-011 §2 e §2b)
            TimbrexProcessor plain;
            PathMix mix (plain.apvts, TimbrexProcessor::mixId);
            using Pair = std::pair<float, float>;
            const auto out = [&] (Pair a, Pair b, bool joined, bool mono, std::initializer_list<std::pair<const char*, float>> values = {})
            {
                for (const auto* id : { "mix1.levela", "mix1.levelb", "mix1.pana", "mix1.panb", "mix1.invertb" }) automate (plain, id, 0.0f);
                for (const auto& [id, v] : values) automate (plain, id, v);
                mix.joined = joined;
                mix.pullParams();
                mix.prepare ({ sr, 16, 2 });
                juce::AudioBuffer<float> one (2, 16), two (2, 16);
                for (int i = 0; i < 16; ++i)
                {
                    one.setSample (0, i, a.first); one.setSample (1, i, a.second);
                    two.setSample (0, i, b.first); two.setSample (1, i, b.second);
                }
                BlockContext context;
                context.monoOutput = mono;
                mix.join (juce::dsp::AudioBlock<float> (one), juce::dsp::AudioBlock<float> (two), context);
                return Pair { one.getSample (0, 15), one.getSample (1, 15) };
            };
            const auto is = [] (Pair got, Pair want) { return near (got.first, want.first) && near (got.second, want.second); };
            const Pair same { 0.4f, 0.4f }, other { 0.2f, 0.2f }, wide { 0.6f, 0.2f }, opposed { 0.4f, -0.4f }, inverted { -0.4f, -0.4f }, silent { 0.0f, 0.0f };
            check (is (out (same, other, false, false), { 0.4f, 0.2f }), "sem Mix, caminhos mono: A inteiro em L e B inteiro em R"_u);
            check (is (out (wide, other, false, false), { 0.4f, 0.2f }), "sem Mix, caminho estéreo: sai (L + R) / 2 no seu lado"_u);
            check (is (out (opposed, other, false, false), { 0.0f, 0.2f }), "sem Mix, L e R em oposição de fase no caminho: cancelam"_u);
            check (is (out (same, other, false, false, { { "mix1.pana", 1.0f }, { "mix1.panb", -1.0f } }), { 0.4f, 0.2f }), "sem Mix, o Pan da DAW não muda a saída"_u);
            check (is (out (same, other, false, false, { { "mix1.levela", 6.0f }, { "mix1.levelb", PathMix::offDb }, { "mix1.invertb", 1.0f } }), { 0.4f * juce::Decibels::decibelsToGain (6.0f), 0.0f })
                       && is (out (same, other, false, false, { { "mix1.invertb", 1.0f } }), { 0.4f, -0.2f }), "sem Mix, Level e Invert B valem"_u);
            for (const bool joined : { true, false })
                check (is (out (same, same, joined, true), { 0.4f, 0.4f }) && is (out (same, inverted, joined, true), silent) && is (out (same, inverted, joined, true, { { "mix1.invertb", 1.0f } }), { 0.4f, 0.4f })
                           && is (out (wide, silent, joined, true), { 0.2f, 0.2f }) && is (out (opposed, silent, joined, true), silent),
                       juce::String (joined ? "com" : "sem") + " Mix, saída mono: iguais mantêm o nível, em oposição cancelam, e o Invert B recupera"_u);
            check (is (out (same, same, true, false), { 0.4f, 0.4f }) && is (out (same, inverted, true, false), silent) && is (out (wide, silent, true, false), { 0.3f, 0.1f }), "com Mix, no centro: metade de cada caminho, com os lados separados"_u);
            check (is (out (wide, silent, true, false, { { "mix1.pana", -1.0f } }), { 0.4f, 0.0f }) && is (out (opposed, silent, true, false, { { "mix1.pana", -1.0f } }), silent), "com Mix, Pan num extremo: (L + R) / 2 naquele lado"_u);
        }
        {   // sessão carregada antes do áudio: sem Mix já nasce A em L, sem rampa vinda do Pan central
            TimbrexProcessor q;
            q.loadPresetJson (R"({ "format": "timbrex", "version": 5, "chain": [ { "id": "eq1", "type": "eq" } ], "splits": [ { "at": 0, "a": 1, "joined": false, "b": [], "mix": { "pana": 0, "panb": 0, "levelb": -60 } } ] })");
            q.prepareToPlay (sr, size);
            juce::AudioBuffer<float> buffer (2, size);
            buffer.clear();
            for (int i = 0; i < size; ++i) { buffer.setSample (0, i, 1.0f); buffer.setSample (1, i, 1.0f); }
            juce::MidiBuffer midi;
            q.processBlock (buffer, midi);
            check (buffer.getMagnitude (1, 0, size) < 1.0e-5f && buffer.getMagnitude (0, 0, size) > 1.0e-4f,
                   "preset sem Mix começa com A em L, sem rampa de Pan no primeiro bloco (R "_u + juce::String (buffer.getMagnitude (1, 0, size), 7) + ")");
        }
        {   // o fork não pode adotar uma cena enquanto beginParams/endParams ainda protege um conjunto parcial
            auto p = sceneProcessor ({ sceneBlock ("eq", "") });
            juce::AudioBuffer<float> buffer (2, size);
            juce::MidiBuffer midi;
            for (int n = 0; n < 256; ++n) { buffer.clear(); p->processBlock (buffer, midi); }   // o preset entra pelo fade da cadeia inteira
            const bool settled = Access::lastChainAdopted (*p);
            p->perform (path::addPath (p->getLayout(), p->apvts, "eq1"));
            Access::beginParams (*p);
            for (int n = 0; n < 256; ++n) { buffer.clear(); p->processBlock (buffer, midi); }
            check (settled && Access::lastTransition (*p) == Transition::fork && Access::waiting (*p), "fork espera endParams antes de adotar ajustes de cena"_u);
            Access::endParams (*p);
            for (int n = 0; n < 256 && Access::waiting (*p); ++n) { buffer.clear(); p->processBlock (buffer, midi); }
            check (Access::lastChainAdopted (*p), "  e adota o fork depois de endParams"_u);
        }
        {   // Haas por caminho: zero é transparente, e o tap fracionário permanece separado da compensação automática
            TimbrexProcessor plain;
            PathMix mix (plain.apvts, TimbrexProcessor::mixId);
            auto* delayA = plain.apvts.getParameter ("mix1.delaya");
            auto* delayB = plain.apvts.getParameter ("mix1.delayb");
            check (delayA != nullptr && delayB != nullptr, "Mix tem Delay A e Delay B automatizáveis"_u);
            if (delayA != nullptr && delayB != nullptr)
            {
                check (delayA->convertTo0to1 (1.0f) > 1.0f / PathMix::maxDelayMs && delayA->convertTo0to1 (20.0f) > 0.5f,
                       "skew 0.5 dá mais curso do knob aos atrasos pequenos (1 ms > 2.5 %, 20 ms > meio)"_u);
            }
            if (delayA != nullptr && delayB != nullptr)
            {
                constexpr int samples = 1024;
                juce::AudioBuffer<float> a (2, samples), b (2, samples);
                a.clear(); b.clear();
                a.setSample (0, 0, 1.0f); a.setSample (1, 0, 1.0f);
                delayA->setValueNotifyingHost (delayA->convertTo0to1 (0.0f));
                delayB->setValueNotifyingHost (delayB->convertTo0to1 (0.0f));
                mix.pullParams();
                mix.joined = false;
                mix.prepare ({ sr, samples, 2 });
                BlockContext context;
                mix.join (juce::dsp::AudioBlock<float> (a), juce::dsp::AudioBlock<float> (b), context);
                check (std::abs (a.getSample (0, 0) - 1.0f) < 1.0e-6f && std::abs (a.getSample (1, 0)) < 1.0e-6f && std::abs (a.getSample (0, 1)) < 1.0e-6f,
                       "Delay A e B em 0.0 ms: união sem Mix não colore nem atrasa ("_u + juce::String (a.getSample (0, 0), 3) + ", " + juce::String (a.getSample (1, 0), 3) + ", " + juce::String (a.getSample (0, 1), 3) + ")");

                bool precise = true;
                for (const auto rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
                    for (const int block : { 32, 128, 1024 })
                    {
                        const int totalDelay = juce::roundToInt (0.040 * rate) + block + 8;
                        juce::AudioBuffer<float> impulse (2, totalDelay), silent (2, totalDelay);
                        impulse.clear(); silent.clear();
                        impulse.setSample (0, 0, 1.0f); impulse.setSample (1, 0, 1.0f);
                        delayA->setValueNotifyingHost (delayA->convertTo0to1 (5.3f));
                        delayB->setValueNotifyingHost (delayB->convertTo0to1 (0.0f));
                        mix.pullParams();
                        mix.joined = false;
                        mix.prepare ({ rate, (juce::uint32) block, 2 });
                        for (int pos = 0; pos < totalDelay; pos += block)
                        {
                            const auto n = juce::jmin (block, totalDelay - pos);
                            mix.join (juce::dsp::AudioBlock<float> (impulse).getSubBlock ((size_t) pos, (size_t) n), juce::dsp::AudioBlock<float> (silent).getSubBlock ((size_t) pos, (size_t) n), context);
                        }
                        double sum = 0.0, moment = 0.0;
                        for (int i = 0; i < totalDelay; ++i) { sum += impulse.getSample (0, i); moment += i * impulse.getSample (0, i); }
                        precise = precise && std::abs (sum - 1.0) < 1.0e-4 && std::abs (moment / sum - 0.0053 * rate) < 0.01;
                    }
                check (precise, "Delay A de 5.3 ms atrasa L e R juntos a 44.1, 48, 96 e 192 kHz, em buffers de 32, 128 e 1024"_u);

                {   // Delay B no Mix preserva os dois canais próprios do caminho B
                    auto* levelA = plain.apvts.getParameter ("mix1.levela");
                    a.clear(); b.clear();
                    b.setSample (0, 0, 1.0f); b.setSample (1, 0, 0.25f);
                    levelA->setValueNotifyingHost (levelA->convertTo0to1 (PathMix::offDb));
                    delayA->setValueNotifyingHost (delayA->convertTo0to1 (0.0f));
                    delayB->setValueNotifyingHost (delayB->convertTo0to1 (5.3f));
                    mix.pullParams(); mix.joined = true; mix.prepare ({ sr, samples, 2 });
                    mix.join (juce::dsp::AudioBlock<float> (a), juce::dsp::AudioBlock<float> (b), context);
                    double sumL = 0.0, sumR = 0.0, momentL = 0.0, momentR = 0.0;
                    for (int i = 0; i < samples; ++i)
                    {
                        sumL += a.getSample (0, i); sumR += a.getSample (1, i);
                        momentL += i * a.getSample (0, i); momentR += i * a.getSample (1, i);
                    }
                    check (std::abs (momentL / sumL - 0.0053 * sr) < 0.01 && std::abs (momentR / sumR - 0.0053 * sr) < 0.01 && std::abs (sumR / sumL - 0.25) < 1.0e-4,
                           "Delay B no Mix atrasa L e R juntos sem colapsar a imagem estéreo"_u);
                    levelA->setValueNotifyingHost (levelA->convertTo0to1 (0.0f));
                }

                {   // 0,1 ms a 16 kHz = 1,6 amostras: o primeiro nó de Lagrange é a entrada atual, não zero
                    constexpr double rate = 16000.0;
                    juce::AudioBuffer<float> dc (2, 256), silent (2, 256);
                    dc.clear(); silent.clear();
                    for (int i = 0; i < dc.getNumSamples(); ++i) { dc.setSample (0, i, 1.0f); dc.setSample (1, i, 1.0f); }
                    delayA->setValueNotifyingHost (delayA->convertTo0to1 (0.1f));
                    mix.pullParams(); mix.joined = false; mix.prepare ({ rate, 256, 2 });
                    mix.join (juce::dsp::AudioBlock<float> (dc), juce::dsp::AudioBlock<float> (silent), context);
                    check (std::abs (dc.getSample (0, 128) - 1.0f) < 1.0e-5f,
                           "Lagrange entre uma e duas amostras conserva DC"_u);
                }
                {   // pior fração em 44,1 kHz: Lagrange não deve mudar o brilho de forma audível
                    constexpr double rate = 44100.0;
                    constexpr int n = 8192, from = 1024;
                    juce::AudioBuffer<float> tone (2, n), none (2, n);
                    for (int i = 0; i < n; ++i)
                    {
                        const float x = 0.2f * std::sin ((float) (twoPi * 10000.0 * i / rate));
                        tone.setSample (0, i, x); tone.setSample (1, i, x);
                    }
                    none.clear();
                    delayA->setValueNotifyingHost (delayA->convertTo0to1 (5.0f));   // 220,5 amostras a 44,1 kHz
                    mix.pullParams(); mix.joined = false; mix.prepare ({ rate, n, 2 });
                    mix.join (juce::dsp::AudioBlock<float> (tone), juce::dsp::AudioBlock<float> (none), context);
                    double input = 0.0, output = 0.0;
                    for (int i = from; i < n; ++i) { input += juce::square ((double) 0.2 * std::sin (twoPi * 10000.0 * i / rate)); output += juce::square ((double) tone.getSample (0, i)); }
                    const float loss = juce::Decibels::gainToDecibels ((float) std::sqrt (output / input));
                    check (loss > -0.8f, "Lagrange no pior tap fracionário perde menos de 0.8 dB em 10 kHz a 44.1 kHz ("_u + juce::String (loss, 2) + " dB)");
                }
                {   // a automação pode chegar de novo durante os 20 ms: a mudança mais nova fica para a próxima transição, sem salto nem NaN
                    constexpr int n = 8192;
                    juce::AudioBuffer<float> tone (2, n), none (2, n);
                    for (int i = 0; i < n; ++i)
                    {
                        const float x = 0.2f * std::sin ((float) (twoPi * 440.0 * i / sr));
                        tone.setSample (0, i, x); tone.setSample (1, i, x);
                    }
                    none.clear();
                    delayA->setValueNotifyingHost (delayA->convertTo0to1 (0.0f));
                    mix.pullParams(); mix.joined = false; mix.prepare ({ sr, n, 2 });
                    for (int pos = 0; pos < n; pos += 128)
                    {
                        if (pos == 128) delayA->setValueNotifyingHost (delayA->convertTo0to1 (15.0f));
                        if (pos == 256) delayA->setValueNotifyingHost (delayA->convertTo0to1 (40.0f));
                        if (pos == 384) delayA->setValueNotifyingHost (delayA->convertTo0to1 (0.0f));
                        mix.pullParams();
                        mix.join (juce::dsp::AudioBlock<float> (tone).getSubBlock ((size_t) pos, 128), juce::dsp::AudioBlock<float> (none).getSubBlock ((size_t) pos, 128), context);
                    }
                    float worstJump = 0.0f;
                    bool finite = true;
                    for (int i = 1; i < n; ++i) { finite = finite && std::isfinite (tone.getSample (0, i)); worstJump = juce::jmax (worstJump, std::abs (tone.getSample (0, i) - tone.getSample (0, i - 1))); }
                    check (finite && worstJump < 0.05f, "mudanças consecutivas de Delay A durante crossfade ficam finitas e sem salto ("_u + juce::String (worstJump, 4) + ")");
                }
                {   // ao criar a divisão, amount == 0 devolve exatamente o sinal anterior, mesmo com Haas armado
                    a.clear(); b.clear();
                    for (int i = 0; i < samples; ++i) { a.setSample (0, i, 0.1f * i); a.setSample (1, i, -0.05f * i); }
                    const auto before = a;
                    delayA->setValueNotifyingHost (delayA->convertTo0to1 (40.0f));
                    mix.pullParams(); mix.reset();
                    std::array<float, samples> amount {};
                    mix.join (juce::dsp::AudioBlock<float> (a), juce::dsp::AudioBlock<float> (b), context, amount.data());
                    check (a == before, "amount == 0 preserva exatamente o sinal antes da divisão"_u);
                }

                {   // Haas e a soma dos caminhos: onde os dois se encontram há comb filtering, |ga + gb e^(-j2πfD)| / 2; onde ficam separados, nada muda
                    constexpr int n = 9600, from = 4800;
                    const auto set = [&] (const char* id, float v) { auto* q = plain.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); };
                    // O nível de L e R na frequência f, com senos iguais nos dois caminhos (`fb` > 0: outro seno no B). Atraso de 1 ms só no B.
                    const auto levels = [&] (double f, bool joined, bool mono, std::initializer_list<std::pair<const char*, float>> values, double fb = 0.0, double at = 0.0)
                    {
                        for (const auto* id : { "mix1.levela", "mix1.levelb", "mix1.pana", "mix1.panb", "mix1.invertb", "mix1.delaya", "mix1.delayb" }) set (id, 0.0f);
                        for (const auto& [id, v] : values) set (id, v);
                        juce::AudioBuffer<float> one (2, n), two (2, n);
                        for (int i = 0; i < n; ++i)
                            for (int ch = 0; ch < 2; ++ch)
                            {
                                one.setSample (ch, i, 0.5f * (float) std::sin (twoPi * f * i / sr));
                                two.setSample (ch, i, 0.5f * (float) std::sin (twoPi * (fb > 0.0 ? fb : f) * i / sr));
                            }
                        BlockContext c;
                        c.monoOutput = mono;
                        mix.pullParams(); mix.joined = joined; mix.prepare ({ sr, n, 2 });
                        mix.join (juce::dsp::AudioBlock<float> (one), juce::dsp::AudioBlock<float> (two), c);
                        const auto level = [&] (int ch)
                        {
                            double re = 0.0, im = 0.0;
                            for (int i = from; i < n; ++i) { const double w = twoPi * (at > 0.0 ? at : f) * i / sr; re += one.getSample (ch, i) * std::cos (w); im += one.getSample (ch, i) * std::sin (w); }
                            return (float) (2.0 * std::sqrt (re * re + im * im) / (n - from) / 0.5);
                        };
                        return std::pair { level (0), level (1) };
                    };
                    const auto comb = [] (double f, float gb) { const double w = twoPi * f * 0.001; return (float) (0.5 * std::hypot (1.0 + gb * std::cos (w), gb * std::sin (w))); };
                    const std::pair<const char*, float> delay { "mix1.delayb", 1.0f }, left { "mix1.pana", -1.0f }, right { "mix1.panb", 1.0f };
                    float worstComb = 0.0f, worstFlat = 0.0f, worstStill = 0.0f, notch = 1.0f, top = 0.0f;
                    for (const double f : { 100.0, 250.0, 500.0, 750.0, 1000.0, 1500.0, 2000.0, 3300.0 })
                    {
                        const auto want = comb (f, 1.0f);
                        const auto off = [] (std::pair<float, float> got, float l, float r) { return juce::jmax (std::abs (got.first - l), std::abs (got.second - r)); };
                        for (const auto& got : { levels (f, false, true, { delay }), levels (f, true, true, { delay }), levels (f, true, true, { delay, left, right }), levels (f, true, false, { delay }) })
                            worstComb = juce::jmax (worstComb, off (got, want, want));
                        for (const auto& got : { levels (f, false, false, { delay }), levels (f, true, false, { delay, left, right }) })
                            worstFlat = juce::jmax (worstFlat, off (got, 1.0f, 1.0f));
                        for (const auto& got : { levels (f, false, true, {}), levels (f, true, true, {}), levels (f, true, true, { delay, { "mix1.delaya", 1.0f } }) })   // sem atraso, ou com o mesmo nos dois
                            worstStill = juce::jmax (worstStill, off (got, 1.0f, 1.0f));
                        notch = juce::jmin (notch, levels (f, false, true, { delay }).first);
                        top = juce::jmax (top, levels (f, false, true, { delay }).first);
                    }
                    check (worstComb < 0.002f && notch < 0.002f && top > 0.998f, "iguais, 1 ms só no B: na saída mono, e no Mix com os Pans no centro, comb filtering igual à conta (500 Hz some, 1 kHz fica; erro "_u + juce::String (worstComb, 5) + ")");
                    check (worstFlat < 0.002f, "  com A em L e B em R na saída estéreo, com ou sem Mix, cada lado mantém o timbre (erro "_u + juce::String (worstFlat, 5) + ")");
                    check (worstStill < 0.002f, "  sem atraso, ou com o mesmo nos dois, a saída mono de caminhos iguais não muda (erro "_u + juce::String (worstStill, 5) + ")");
                    const float half = juce::Decibels::decibelsToGain (-6.0f);
                    check (near (levels (500.0, false, true, { delay, { "mix1.levelb", -6.0f } }).first, comb (500.0, half)) && near (levels (500.0, false, true, { delay, { "mix1.invertb", 1.0f } }).first, 1.0f)
                               && near (levels (1000.0, false, true, { delay, { "mix1.invertb", 1.0f } }).first, 0.0f),
                           "  o B mais baixo cava menos, e o Invert B troca os picos pelos vales"_u);
                    check (near (levels (500.0, false, true, { delay }, 1000.0).first, 0.5f) && near (levels (500.0, false, true, { delay }, 1000.0, 1000.0).first, 0.5f), "  sinais diferentes: cada caminho entra com metade, sem cancelar"_u);
                    for (const auto* id : { "mix1.levelb", "mix1.pana", "mix1.panb", "mix1.invertb", "mix1.delayb" }) set (id, 0.0f);
                }
                {   // Haas não entra na PDC da DAW: o alinhamento automático só considera a latência dos blocos
                    auto p = sceneProcessor ({ sceneBlock ("eq", "") });
                    addPath (*p, "eq1");
                    const int latency = p->getLatencySamples();
                    setParam (*p, "mix1.delaya", 40.0f);
                    setParam (*p, "mix1.delayb", 15.3f);
                    check (p->getLatencySamples() == latency, "Delay A/B não mudam a latência informada ao host"_u);
                }

                {   // medição real no mesmo laço da thread de áudio: duas linhas Lagrange contra o bypass a 0 ms
                    constexpr int benchBlocks = 10000, benchSize = 128;
                    juce::AudioBuffer<float> first (2, benchSize), second (2, benchSize);
                    for (int i = 0; i < benchSize; ++i) { first.setSample (0, i, 0.1f); first.setSample (1, i, 0.1f); second.setSample (0, i, 0.05f); second.setSample (1, i, 0.05f); }
                    const auto elapsed = [&] (float aDelay, float bDelay)
                    {
                        delayA->setValueNotifyingHost (delayA->convertTo0to1 (aDelay));
                        delayB->setValueNotifyingHost (delayB->convertTo0to1 (bDelay));
                        mix.pullParams(); mix.joined = false; mix.prepare ({ sr, benchSize, 2 });
                        const auto start = std::chrono::steady_clock::now();
                        for (int n = 0; n < benchBlocks; ++n)
                            mix.join (juce::dsp::AudioBlock<float> (first), juce::dsp::AudioBlock<float> (second), context);
                        return std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - start).count() / benchBlocks;
                    };
                    const auto zeroUs = elapsed (0.0f, 0.0f), haasUs = elapsed (40.0f, 40.0f);
                    std::cout << "    Haas Mix 48k/128: 0 ms " << zeroUs << " us, 40 ms " << haasUs << " us, delta " << haasUs - zeroUs << " us\n";
                    check (std::isfinite (zeroUs) && std::isfinite (haasUs), "benchmark do Haas Mix terminou com tempos finitos"_u);
                }

                a.clear(); b.clear();
                mix.reset();
                mix.join (juce::dsp::AudioBlock<float> (a), juce::dsp::AudioBlock<float> (b), context);
                check (std::all_of (a.getReadPointer (0), a.getReadPointer (0) + samples, [] (float x) { return x == 0.0f; })
                           && std::all_of (a.getReadPointer (1), a.getReadPointer (1) + samples, [] (float x) { return x == 0.0f; }),
                       "Reset O(1) não lê amostras antigas da linha Haas"_u);
            }
        }
        {   // caminhos já estéreo, cada um num lado (também é o caso sem Mix): a soma de L e R de cada um, sem perda nem vazamento
            const auto wide = [&] (const juce::String& type) { return renderEdit (*sceneProcessor ({ sceneBlock (type.toRawUTF8(), params (type)) }), chord, size, -1, {}); };
            auto p = sceneProcessor ({ sceneBlock ("tremolo", R"("depth": 0)") });
            addPath (*p, "tremolo1");
            for (const auto& [type, path] : { std::pair { "chorus", 0 }, { "hall", 1 } })
            {
                const auto id = addToPath (*p, type, path);
                if (path == 1) setParam (*p, id + ".mix", 0.4f);
            }
            automate (*p, "mix1.pana", -1.0f);
            automate (*p, "mix1.panb", 1.0f);
            const auto y = renderEdit (*p, chord, size, -1, {}), a = wide ("chorus"), b = wide ("hall");
            float worstL = 0.0f, worstR = 0.0f, spread = 0.0f;
            for (size_t i = 48000; i < (size_t) total; ++i)
            {
                worstL = juce::jmax (worstL, std::abs (y[0][i] - 0.5f * (a[0][i] + a[1][i])));
                worstR = juce::jmax (worstR, std::abs (y[1][i] - 0.5f * (b[0][i] + b[1][i])));
                spread = juce::jmax (spread, std::abs (a[0][i] - a[1][i]));
            }
            const float peak = juce::FloatVectorOperations::findMaximum (y[0].data() + 48000, total - 48000);
            check (spread > 0.1f * peak && worstL < 0.01f * peak && worstR < 0.01f * peak, "Chorus em L e Hall em R: cada lado leva L e R do seu caminho (erro "_u + juce::String (worstL / peak, 5) + " e " + juce::String (worstR / peak, 5) + " do pico)");
        }
        {   // achados da revisão
            const auto echoes = params ("delay");
            for (const bool emptyB : { false, true })   // a cauda no limite de um trecho continua na cadeia depois de outra edição
            {
                auto p = sceneProcessor ({ sceneBlock ("eq", "") });
                addPath (*p, "eq1");
                const auto id = addToPath (*p, "delay", emptyB ? 0 : 1);
                for (const auto& [name, value] : { std::pair { "mix", 0.4f }, { "feedback", 0.8f }, { "time", 230.0f } }) setParam (*p, id + "." + name, value);
                if (emptyB) p->removeBlock ("eq2");
                renderEdit (*p, chord, size, at, [&] (auto& q) { q.removeBlock (id); });
                const std::vector<float> silence (24000 / size * size, 0.0f);
                const auto y = renderEdit (*p, silence, size, 60, [&] (auto& q) { if (emptyB) addToPath (q, "eq", 1); else q.addBlock ("eq"); });
                const float left = rms (std::vector<float> (y[0].begin() + 16000, y[0].end()));
                check (Access::tails (*p) == 1 && Access::lostTails (*p) == 0 && left > 1.0e-4f, juce::String (emptyB ? "fim do A, com o B vazio" : "fim do B") + ": a cauda segue soando depois de outra edição ("_u + juce::String (left, 5) + ")");
            }
            {   // gabinete com IR
                const auto ir = makeTestIr();
                auto p = sceneProcessor ({ sceneBlock ("cab", "") }), alone = sceneProcessor ({ sceneBlock ("cab", "") });
                for (auto* q : { p.get(), alone.get() }) q->loadBlockFile ("cab1", ir);
                juce::Thread::sleep (300);
                const auto y = renderEdit (*p, chord, size, at, [] (auto& q) { addPath (q, "cab1"); }), ref = renderEdit (*alone, chord, size, -1, {});
                const float error = worst (y, ref);
                check (error < 0.15f * rms (ref[0]), "a cópia de um Cab entra com a IR, a menos do fim da resposta dela (erro "_u + juce::String (error, 6) + ", nível " + juce::String (rms (ref[0]), 5) + ")");
                ir.deleteFile();
            }
            {   // saída mono
                auto p = sceneProcessor ({ sceneBlock ("eq", "") });
                addPath (*p, "eq1");
                p->setPlayConfigDetails (1, 1, sr, size);
                p->prepareToPlay (sr, size);
                const auto level = [&] (float a, float b)
                {
                    automate (*p, "mix1.pana", a);
                    automate (*p, "mix1.panb", b);
                    juce::AudioBuffer<float> buffer (1, size);
                    juce::MidiBuffer midi;
                    std::vector<float> out;
                    for (int n = 0; n < 300; ++n)
                    {
                        buffer.copyFrom (0, 0, chord.data() + (n + 100) * size, size);
                        p->processBlock (buffer, midi);
                        Access::tick (*p);
                        if (n > 100) out.insert (out.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + size);
                    }
                    return rms (out);
                };
                const float centre = level (0.0f, 0.0f), right = level (1.0f, 1.0f), wide = level (-1.0f, 1.0f);
                {   // o mesmo pelo processor inteiro, numa faixa mono, com caminhos iguais: 1 ms no B apaga 500 Hz e deixa 1 kHz
                    const auto tone = [&] (double f, float ms)
                    {
                        automate (*p, "mix1.pana", 0.0f); automate (*p, "mix1.panb", 0.0f); automate (*p, "mix1.delayb", ms);
                        juce::AudioBuffer<float> buffer (1, size);
                        juce::MidiBuffer midi;
                        std::vector<float> out;
                        for (int k = 0; k < 300; ++k)
                        {
                            for (int i = 0; i < size; ++i) buffer.setSample (0, i, 0.2f * (float) std::sin (twoPi * f * (k * size + i) / sr));
                            p->processBlock (buffer, midi);
                            Access::tick (*p);
                            if (k > 100) out.insert (out.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + size);
                        }
                        return rms (out);
                    };
                    const float before = tone (500.0, 0.0f), gone = tone (500.0, 1.0f), kept = tone (1000.0, 1.0f);
                    check (before > 0.05f && gone < 0.005f * before && std::abs (kept - before) < 0.01f * before, "faixa mono com caminhos iguais e 1 ms no B: 500 Hz some e 1 kHz fica ("_u + juce::String (before, 4) + ", " + juce::String (gone, 4) + ", " + juce::String (kept, 4) + ")");
                    automate (*p, "mix1.delayb", 0.0f);
                }
                check (centre > 0.01f && std::abs (right - centre) < 0.01f * centre && std::abs (wide - centre) < 0.01f * centre, "saída mono: o Pan não some com nenhum caminho ("_u + juce::String (centre, 4) + ", " + juce::String (right, 4) + ", " + juce::String (wide, 4) + ")");
            }
            {   // dividir com uma cauda que já acabou e o timer ainda não tirou
                auto p = sceneProcessor ({ sceneBlock ("delay", R"("mix": 0.4, "time": 60, "feedback": 0)"), sceneBlock ("eq", "") });
                renderEdit (*p, chord, size, at, [] (auto& q) { q.removeBlock ("delay1"); });
                juce::AudioBuffer<float> buffer (2, size);
                juce::MidiBuffer midi;
                Stereo y { std::vector<float> ((size_t) (800 * size)), std::vector<float> ((size_t) (800 * size)) };
                Access::endTails (*p);
                for (int n = 0; n < 800; ++n)   // sem o timer
                {
                    if (n == 400) addPath (*p, "eq1");
                    for (int ch = 0; ch < 2; ++ch) buffer.copyFrom (ch, 0, chord.data() + (n % 1000 + 100) * size, size);
                    p->processBlock (buffer, midi);
                    for (int ch = 0; ch < 2; ++ch) std::copy (buffer.getReadPointer (ch), buffer.getReadPointer (ch) + size, y[(size_t) ch].begin() + n * size);
                }
                check (quietest (y, 400 * size) > 0.1f, "dividir logo depois de uma cauda acabar também não corta"_u);
            }
            {   // tirar o caminho B não leva as caudas de fora
                auto p = sceneProcessor ({ sceneBlock ("delay", echoes), sceneBlock ("eq", "") });
                addPath (*p, "eq1");
                renderEdit (*p, chord, size, at, [] (auto& q) { q.removeBlock ("delay1"); });
                const auto y = renderEdit (*p, std::vector<float> (24000 / size * size, 0.0f), size, 20, [] (auto& q) { removePathB (q); });
                const float left = rms (std::vector<float> (y[0].begin() + 9600, y[0].end()));
                check (Access::tails (*p) == 1 && Access::lostTails (*p) == 0 && left > 1.0e-4f, "tirar o caminho B: a cauda de fora segue ("_u + juce::String (left, 5) + ")");
            }
        }
        {   // API pública: desfazer a remoção que apagou a divisão restaura também o Mix da cena selecionada depois
            auto p = sceneProcessor ({ sceneBlock ("eq", "") });
            p->perform (path::addPath (p->getLayout(), p->apvts, "eq1"));
            p->removeBlock ("eq2");   // fica só A, mas a divisão e o Mix continuam
            p->getUndoManager().clearUndoHistory();
            p->selectScene (1); setParam (*p, "mix1.delaya", 12.3f);
            p->selectScene (0); setParam (*p, "mix1.delaya", 0.0f);
            p->removeBlock ("eq1");   // a divisão some
            p->selectScene (1);
            p->undo();
            check (p->getModel().split && near (param (*p, "mix1.delaya"), 12.3f),
                   "desfazer a última remoção restaura o Delay A da cena atual"_u);
        }
        {   // ao acaso, com o áudio rodando
            bool ok = true;
            int forks = 0, lost = 0;
            for (int seed = 1; seed <= 8; ++seed)
            {
                auto p = sceneProcessor ({ sceneBlock ("greendrive", ""), sceneBlock ("delay", params ("delay")), sceneBlock ("chorus", ""), sceneBlock ("hall", params ("hall")) });
                std::atomic<bool> stop { false }, finite { true }, prepareNow { false };
                AllocCounter::allocs.store (0);
                AllocCounter::frees.store (0);
                std::thread audio ([&]
                {
                    juce::AudioBuffer<float> buffer (2, size);
                    juce::MidiBuffer midi;
                    for (size_t pos = 0; ! stop.load(); pos = (pos + size) % (size_t) total)
                    {
                        for (int ch = 0; ch < 2; ++ch)
                            buffer.copyFrom (ch, 0, chord.data() + pos, size);
                        if (prepareNow.exchange (false))
                            p->prepareToPlay (sr, size);
                        AllocCounter::active = true;
                        p->processBlock (buffer, midi);
                        AllocCounter::active = false;
                        if (! std::isfinite (buffer.getRMSLevel (0, 0, size)) || buffer.getMagnitude (0, size) > 20.0f)
                            finite.store (false);
                        std::this_thread::sleep_for (std::chrono::microseconds (100));
                    }
                });
                juce::Random rng (seed);
                const juce::StringArray types { "delay", "dualdelay", "room", "hall", "spring", "eq", "greendrive", "chorus", "rotary", "amp", "octaver" };
                const auto json = p->getPresetJson();
                for (int i = 0; i < 300; ++i)
                {
                    const auto order = p->getChain();
                    const auto pick = order.isEmpty() ? juce::String() : order[rng.nextInt (order.size())];
                    const auto type = types[rng.nextInt (types.size())];
                    switch (rng.nextInt (3) == 0 ? 9 : rng.nextInt (9))
                    {
                        case 9:
                        {
                            const auto now = p->getLayout();
                            switch (rng.nextInt (8))
                            {
                                case 0: if (order.size() < 6) p->perform (path::splitToOutputs (now, p->apvts, pick)); break;
                                case 1: p->perform (path::runInParallel (now, p->apvts, pick)); break;
                                case 2: p->perform (rng.nextBool() ? path::addMix (now, p->apvts) : path::removeMix (now, p->apvts)); break;
                                case 3: p->perform (path::moveBlock (now, p->apvts, pick, rng.nextInt (4), rng.nextInt (4))); break;
                                case 4: p->undo(); break;
                                default: p->perform (path::movePoint (now, p->apvts, p->getScene(), rng.nextBool() ? path::Point::split : path::Point::mix, rng.nextInt (5) - 2)); break;
                            }
                            break;
                        }
                        case 0: case 1: if (order.size() < 8 && pick.isNotEmpty()) forks += addPath (*p, pick).isNotEmpty() ? 1 : 0; break;
                        case 2: if (order.size() < 9) addToPath (*p, type, rng.nextInt (2)); break;
                        case 3: if (order.size() < 8) p->addBlock (type, rng.nextInt (order.size() + 1)); break;
                        case 4: if (order.size() > 1) p->removeBlock (pick); break;
                        case 5: if (pick.isNotEmpty()) p->replaceBlock (pick, type); break;
                        case 6: if (rng.nextInt (3) == 0) removePathB (*p); else if (rng.nextInt (4) == 0) p->loadPresetJson (json, {}, rng.nextInt (4) != 0); break;
                        case 7: { auto v = p->getSceneValues(); for (auto& [id, value] : v) if (rng.nextInt (4) == 0) value = id.endsWith (".bypass") ? (float) rng.nextInt (2) : rng.nextFloat(); v["mix1.panb"] = rng.nextFloat(); v["mix1.levela"] = rng.nextFloat(); p->switchTo (v); break; }
                        default: if (rng.nextInt (6) == 0) prepareNow.store (true); break;
                    }
                    if (i % 3 == 0) Access::tick (*p);
                    lost += Access::lostTails (*p);
                    juce::Thread::sleep (rng.nextInt (6));
                }
                for (int i = 0; i < 100 || (i < 400 && Access::retiredTails (*p) > 0); ++i) { Access::tick (*p); juce::Thread::sleep (5); }
                stop.store (true);
                audio.join();
                const bool fine = lost == 0 && finite.load() && Access::soundingTails (*p) <= maxTails && Access::lastChainAdopted (*p) && Access::heldChains (*p) == 1 && Access::retiredTails (*p) == 0;
                if (! fine) std::cout << "    semente " << seed << ": finito " << finite.load() << " caudas " << Access::soundingTails (*p) << " adotada " << Access::lastChainAdopted (*p) << " retidas " << Access::retiredTails (*p) << std::endl;
                ok = ok && fine && AllocCounter::allocs.load() + AllocCounter::frees.load() == 0;
            }
            check (ok && forks > 50, "2400 ações ao acaso com o áudio rodando, "_u + juce::String (forks) + " divisões: sem alocar no áudio, sem sobras");
        }
        {   // estimativa de CPU: o caminho B parte do mesmo ponto que o A
            const auto item = [] (const char* type, int segment, bool panned = false) { budget::Item i; i.type = type; i.segment = segment; i.panned = panned; return i; };
            const auto peak = [&] (std::vector<budget::Item> items) { return budget::peak (items, sr, size, 1.0f); };
            const float mono = peak ({ item ("yellowdist", 0) }), chorus = peak ({ item ("chorus", 0) }), wide = peak ({ item ("chorus", 0), item ("yellowdist", 0) }) - chorus;
            check (wide > 1.5f * mono, "  (um pedal custa mais em estéreo: "_u + juce::String (100.0f * mono, 1) + " e " + juce::String (100.0f * wide, 1) + " %)");
            check (std::abs (peak ({ item ("chorus", 1), item ("yellowdist", 2) }) - chorus - mono) < 1.0e-6f, "chorus no A não encarece o pedal do B"_u);
            check (std::abs (peak ({ item ("chorus", 1), item ("yellowdist", 3) }) - chorus - wide) < 1.0e-6f && std::abs (peak ({ item ("gate", 1), item ("gate", 2), item ("yellowdist", 3) }) - 2.0f * peak ({ item ("gate", 0) }) - wide) < 1.0e-6f, "depois da união conta como estéreo, porque o Pan pode abrir a qualquer hora"_u);
            std::vector<budget::Item> running { item ("gate", 1), item ("yellowdist", 3) };
            budget::setMeasuredStereo (running, sr);
            const bool closed = ! running[1].measuredStereo;
            for (auto& i : running) i.panned = true;
            budget::setMeasuredStereo (running, sr);
            check (closed && running[1].measuredStereo, "o que foi medido usa o Pan de agora"_u);
        }
        {   // Level, Pan e Invert
            auto p = sceneProcessor ({ sceneBlock ("eq", "") });
            addPath (*p, "eq1");
            const auto level = [&] (std::initializer_list<std::pair<const char*, float>> values)
            {
                for (const auto* id : { "mix1.levela", "mix1.levelb", "mix1.pana", "mix1.panb", "mix1.invertb" }) automate (*p, id, 0.0f);
                for (const auto& [id, v] : values) automate (*p, id, v);
                const auto y = renderEdit (*p, chord, size, -1, {});
                const auto part = [&] (size_t ch) { return rms (std::vector<float> (y[ch].begin() + 48000, y[ch].end())); };
                return std::pair { part (0), part (1) };
            };
            const auto [l0, r0] = level ({});
            const auto is = [&] (std::pair<float, float> got, float l, float r) { return std::abs (got.first - l * l0) < 0.01f * l0 && std::abs (got.second - r * r0) < 0.01f * r0; };
            check (is (level ({ { "mix1.pana", -1.0f }, { "mix1.panb", 1.0f } }), 1.0f, 1.0f) && is (level ({ { "mix1.pana", -1.0f }, { "mix1.levelb", PathMix::offDb } }), 1.0f, 0.0f), "A à esquerda e B à direita: cada lado com o volume inteiro de um caminho"_u);
            check (is (level ({ { "mix1.levelb", PathMix::offDb } }), 0.5f, 0.5f) && is (level ({ { "mix1.invertb", 1.0f } }), 0.0f, 0.0f) && is (level ({ { "mix1.levela", 6.0206f }, { "mix1.levelb", PathMix::offDb } }), 1.0f, 1.0f), "B em Off: metade; B invertido: cancela; +6 dB no A devolve o volume"_u);
        }
    }

    // TBX-708: preset, cenas, desfazer e movimentação dos caminhos ------------------------------------------------------
    /** O caso de referência do usuário: Gate | Green Drive, Amp, Cab, Delay | Compressor, Amp, Cab | Hall, com A em L e B em R. */
    std::unique_ptr<TimbrexProcessor> referenceRig (const juce::File& a, const juce::File& b, const juce::File& ir)
    {
        auto p = sceneProcessor ({ sceneBlock ("gate", ""), sceneBlock ("amp", ""), sceneBlock ("hall", R"("mix": 0.3)") });
        p->loadBlockFile ("amp1", a);
        addPath (*p, "amp1");
        p->loadBlockFile ("amp2", b);
        p->addBlock ("greendrive", p->getModel().split->from, ChainModel::pathA);
        p->addBlock ("compressor", p->getModel().split->middle, ChainModel::pathB);
        for (int path = 0; path < 2; ++path)
            p->loadBlockFile (addToPath (*p, "cab", path), ir);
        setParam (*p, addToPath (*p, "delay", 0) + ".mix", 0.3f);
        setParam (*p, "mix1.pana", -1.0f);
        setParam (*p, "mix1.panb", 1.0f);
        return p;
    }

    void testPathsData (const juce::File& nam)
    {
        std::cout << "Caminhos paralelos (TBX-708): preset, cenas, desfazer e movimentacao" << std::endl;
        using Access = TimbrexProcessorTestAccess;
        constexpr double sr = 48000.0;
        constexpr int size = 128;
        const auto other = nam.getSiblingFile ("lstm.nam"), ir = makeTestIr();
        const auto at = [] (TimbrexProcessor& p, int scene, const char* id) { p.selectScene (scene); return param (p, id); };
        const auto seg = [] (TimbrexProcessor& p, int s) { return p.getModel().segment (s).joinIntoString (","); };
        const auto layout = [&] (TimbrexProcessor& p) { return seg (p, 0) + "|" + seg (p, 1) + "|" + seg (p, 2) + "|" + seg (p, 3) + (p.getModel().split ? p.getModel().split->joined ? "" : " LR" : " fila"); };
        const auto chord = makeChord (96000 / size * size, sr, 0.2f);
        const auto worst = [] (const Stereo& x, const Stereo& y) { float w = 0.0f; for (size_t ch = 0; ch < 2; ++ch) for (size_t i = 0; i < x[ch].size(); ++i) w = juce::jmax (w, std::abs (x[ch][i] - y[ch][i])); return w; };

        {   // montar, salvar, reabrir: arquivo e sessão da DAW
            auto p = referenceRig (nam, other, ir);
            check (layout (*p) == "gate1|greendrive1,amp1,cab1,delay1|compressor1,amp2,cab2|hall1", "o caso de referência montado: "_u + layout (*p));
            p->selectScene (1);
            setParam (*p, "mix1.levelb", -6.0f);
            setParam (*p, "mix1.pana", 0.5f);
            setParam (*p, "mix1.delayb", 15.3f);
            p->setBlockEnabled ("compressor1", false);
            const auto text = p->getPresetJson();
            const auto json = juce::JSON::parse (text);
            const auto split = json["splits"][0];
            check (json["version"] == juce::var (preset::currentVersion) && json["chain"].size() == 6 && json["splits"].size() == 1 && (int) split["at"] == 1 && (int) split["a"] == 4 && (bool) split["joined"] && split["b"].size() == 3
                       && json["scenes"]["A"].hasProperty ("split1") && json["scenes"]["B"].hasProperty ("compressor1") && json["downgrade"].toString() == "It should sound the same.",
                   "formato: `chain` traz a fila com o caminho A, e `splits` o B, o Mix e as cenas"_u);
            for (const bool host : { false, true })
            {
                auto q = std::make_unique<TimbrexProcessor>();
                q->prepareToPlay (sr, size);
                juce::StringArray warnings;
                if (host) { juce::MemoryBlock data; p->getStateInformation (data); q->setStateInformation (data.getData(), (int) data.getSize()); }
                else warnings = q->loadPresetJson (text).warnings;
                check (warnings.isEmpty() && q->getPresetJson() == text && layout (*q) == layout (*p) && q->getScene() == 1 && near (param (*q, "mix1.levelb"), -6.0f) && near (param (*q, "mix1.delayb"), 15.3f) && near (at (*q, 0, "mix1.pana"), -1.0f) && near (at (*q, 0, "mix1.delayb"), 0.0f)
                           && at (*q, 0, "compressor1.bypass") < 0.5f && at (*q, 1, "compressor1.bypass") > 0.5f && q->getBlockFile ("amp2") == other && q->getBlockFile ("cab2") == ir,
                       juce::String (host ? "sessão da DAW"_u : "arquivo"_u) + ": ida e volta da divisão, das cenas e dos arquivos"_u);
                juce::Thread::sleep (300);
                q->selectScene (0);
                auto r = std::make_unique<TimbrexProcessor>();
                r->prepareToPlay (sr, size);
                r->loadPresetJson (text);
                r->selectScene (0);
                juce::Thread::sleep (300);
                const auto x = renderEdit (*q, chord, size, -1, {}), y = renderEdit (*r, chord, size, -1, {});
                check (worst (x, y) < 1.0e-6f && rms (x[0]) > 1.0e-3f && rms (x[1]) > 1.0e-3f, "  e soa igual, com som dos dois lados"_u);
            }
            {   // o que um Timbrex sem caminhos (formato 4) lê do mesmo arquivo: só `chain` e `scenes`
                auto old = json.clone();
                old.getDynamicObject()->removeProperty ("splits");
                old.getDynamicObject()->setProperty ("version", 4);
                TimbrexProcessor q;
                const auto result = q.loadPresetJson (juce::JSON::toString (old));
                check (result.ok && result.warnings.isEmpty() && layout (q) == "gate1,greendrive1,amp1,cab1,delay1,hall1||| fila", "uma versão antiga lê a fila com o caminho A, coerente"_u);
            }
            // preset linear por cima, e de volta
            p->loadPresetJson (chainPreset (R"({ "id": "delay1", "type": "delay" })"));
            check (layout (*p) == "delay1||| fila" && ! p->getPresetJson().contains ("splits") && juce::JSON::parse (p->getPresetJson())["version"] == juce::var (preset::currentVersion), "abrir um preset sem caminhos tira a divisão"_u);
            p->loadPresetJson (text);
            check (p->getPresetJson() == text, "e abrir de novo devolve tudo"_u);
        }
        {   // arquivos estragados, de versão mais nova e com mais de uma divisão
            TimbrexProcessor p;
            const auto load = [&] (int version, const juce::String& splits, const juce::String& extra = {})
            {
                return p.loadPresetJson ("{ \"format\": \"timbrex\", \"version\": " + juce::String (version) + ", " + extra + "\"chain\": [ { \"id\": \"gate1\", \"type\": \"gate\" }, { \"id\": \"eq1\", \"type\": \"eq\" }, { \"id\": \"hall1\", \"type\": \"hall\" } ], \"splits\": " + splits + " }");
            };
            const juce::String one = R"({ "at": 1, "a": 1, "b": [ { "id": "delay1", "type": "delay" } ], "mix": { "pana": -1, "levelb": 99 } })";
            auto result = load (5, "[ " + one + " ]");
            check (result.warnings.isEmpty() && layout (p) == "gate1|eq1|delay1|hall1" && near (param (p, "mix1.pana"), -1.0f) && near (param (p, "mix1.levelb"), PathMix::maxDb), "sem `joined` há Mix; valor fora da faixa é limitado"_u);
            for (const char* bad : { "5", "[ 7 ]", "[ {} ]", R"([ { "at": -1, "a": 1, "b": [] } ])", R"([ { "at": 1.5, "a": "x", "b": 3 } ])", R"([ { "at": 1, "a": 0, "b": [] } ])", "null",
                                     R"([ { "at": 1.5, "a": 1, "b": [ { "id": "delay1", "type": "delay" } ] } ])", R"([ { "at": 1, "a": 0.5, "b": [ { "id": "delay1", "type": "delay" } ] } ])" })
            {
                result = load (5, bad);
                check (result.ok && layout (p) == "gate1,eq1,hall1||| fila" && result.warnings.joinIntoString (" ").contains ("only path A was loaded"), "splits estragado abre como fila, com aviso: "_u + bad);
            }
            result = load (5, R"([ { "at": 1.0, "a": 1.0, "b": [ { "id": "delay1", "type": "delay" } ] } ])");
            check (result.warnings.isEmpty() && layout (p) == "gate1|eq1|delay1|hall1", "posição inteira escrita como 1.0 vale"_u);
            result = load (5, R"([ { "at": 40, "a": 60, "joined": false, "b": [ { "type": "nada" }, 3, { "id": "delay1", "type": "delay" } ] } ])");
            check (result.ok && layout (p) == "gate1,eq1,hall1||delay1| LR" && result.warnings.size() == 2, "posições além do fim: o A fica vazio (Dry), sem travar"_u);
            result = load (5, R"([ { "at": 1, "a": 1, "joined": false, "b": [ { "id": "delay1", "type": "delay" } ] } ])");
            check (p.getModel().split->joined, "`joined` falso com blocos depois da união: vale com Mix"_u);
            setParam (p, "mix1.delaya", 40.0f); setParam (p, "mix1.delayb", 15.3f);
            result = load (5, R"([ { "at": 1, "a": 1, "b": [ { "id": "delay1", "type": "delay" } ], "mix": { "pana": -1 } } ])");
            check (near (param (p, "mix1.delaya"), 0.0f) && near (param (p, "mix1.delayb"), 0.0f), "preset v5 antigo zera Delay A/B em vez de herdar o Haas anterior"_u);
            result = load (7, "[ " + one + ", { \"at\": 2, \"a\": 1, \"b\": [ { \"id\": \"room1\", \"type\": \"room\" } ] } ]", R"("downgrade": "Only the first split is loaded.", )");
            check (result.newerVersion && result.warnings[0].contains ("Only the first split is loaded.") && result.warnings.joinIntoString (" ").contains ("more than one split") && layout (p) == "gate1|eq1|delay1|hall1",
                   "formato 7 com duas divisões: mostra o texto do arquivo e abre a primeira ("_u + result.warnings[0] + ")");
        }
        {   // sem Mix
            auto p = sceneProcessor ({ sceneBlock ("gate", ""), sceneBlock ("amp", ""), sceneBlock ("cab", ""), sceneBlock ("chorus", "") });
            const auto linear = p->getPresetJson();
            const auto e = path::splitToOutputs (p->getLayout(), p->apvts, "amp1");
            check (e.question.isEmpty() && p->perform (e) && layout (*p) == "gate1|amp1,cab1,chorus1|amp2,cab2,chorus2| LR", "Split to L and R: cópias no B, sem Mix ("_u + layout (*p) + ")");
            const auto text = p->getPresetJson();
            TimbrexProcessor q;
            q.loadPresetJson (text);
            check (q.getPresetJson() == text && ! q.getModel().split->joined, "sem Mix também vai e volta no preset"_u);
            check (! path::moveBlock (p->getLayout(), p->apvts, "cab1", ChainModel::after, 0).blocked.isEmpty() && ! path::movePoint (p->getLayout(), p->apvts, 0, path::Point::mix, 1).blocked.isEmpty(), "sem Mix não há depois dos caminhos, nem Mix para mover"_u);
            check (p->addBlock ("delay").isNotEmpty() && seg (*p, 3).isEmpty(), "um bloco posto no fim entra num caminho"_u);
            p->undo();

            const auto before = renderEdit (*p, chord, size, 300, [&] (auto& r) { r.perform (path::addMix (r.getLayout(), r.apvts)); });
            auto still = sceneProcessor ({});
            still->loadPresetJson (text);
            const auto ref = renderEdit (*still, chord, size, -1, {});
            check (layout (*p).endsWith ("chorus2|") && worst (before, ref) < 1.0e-5f, "Add Mix com som tocando: a saída é a mesma, amostra a amostra (diferença "_u + juce::String (worst (before, ref), 7) + ")");
            check (path::removeMix (p->getLayout(), p->apvts).question.isEmpty(), "tirar o Mix com os Pans nos extremos não pergunta"_u);
            setParam (*p, "mix1.pana", 0.0f);
            const auto ask = path::removeMix (p->getLayout(), p->apvts);
            check (! ask.question.isEmpty() && ask.action == "Remove Mix", "com outro Pan, pergunta antes: "_u + ask.question.joinIntoString (" "));
            p->addBlock ("hall");
            check (path::removeMix (p->getLayout(), p->apvts).blocked.contains ("after the Mix"), "com um bloco depois, não tira o Mix e diz por quê"_u);
            while (p->undo()) {}
            check (p->getPresetJson() == linear, "desfazer tudo volta à fila"_u);
            // sem vagas
            auto full = sceneProcessor ({ sceneBlock ("amp", ""), "{ \"id\": \"amp2\", \"type\": \"amp\" }", "{ \"id\": \"amp3\", \"type\": \"amp\" }" });
            const auto dry = path::splitToOutputs (full->getLayout(), full->apvts, "amp1");
            check (dry.action == "Start Path B Empty" && dry.question[0].contains ("Amp") && full->perform (dry) && layout (*full) == "|amp1,amp2,amp3|| LR", "sem vaga para as cópias: pergunta se o B começa vazio"_u);
        }
        {   // achados da revisão: nada muda o som nem se perde sem perguntar
            {   // a captura sumiu do disco: a cópia entraria seca
                const auto gone = testTemp().getChildFile ("timbrex-708-" + juce::Uuid().toString() + ".nam");
                nam.copyFileTo (gone);
                auto p = sceneProcessor ({ sceneBlock ("amp", "") });
                p->loadBlockFile ("amp1", gone);
                gone.deleteFile();
                const auto e = path::addPath (p->getLayout(), p->apvts, "amp1");
                check (! e.changes() && e.blocked.contains ("isn't on disk"), "captura que sumiu do disco: não divide e diz por quê ("_u + e.blocked + ")");
                const auto lr = path::splitToOutputs (p->getLayout(), p->apvts, "amp1");
                check (! lr.changes() && lr.blocked.contains ("isn't on disk"), "Split to L and R com captura ausente não altera a fila"_u);
                p->addBlock ("eq");   // depois do amp há um bloco que dá para copiar: a cópia dele não pode sobrar na fila
                const auto mixed = path::splitToOutputs (p->getLayout(), p->apvts, "amp1");
                check (! mixed.changes() && mixed.copies.empty() && mixed.blocked.contains ("isn't on disk"), "  nem quando os outros blocos podem ser copiados"_u);
            }
            {   // os dois caminhos vão ficar vazios: o Mix some
                auto p = sceneProcessor ({ sceneBlock ("eq", "") });
                addPath (*p, "eq1");
                check (path::movePoint (p->getLayout(), p->apvts, 0, path::Point::split, 1).question.isEmpty(), "Mix neutro: tirar a divisão não pergunta"_u);
                setParam (*p, "mix1.levelb", -9.0f);
                const auto e = path::movePoint (p->getLayout(), p->apvts, 0, path::Point::split, 1);
                check (e.question.joinIntoString (" ").contains ("Mix settings"), "Mix com ajustes: pergunta antes de tirar a divisão ("_u + e.question.joinIntoString (" ") + ")");
                p->perform (path::moveBlock (p->getLayout(), p->apvts, "eq2", ChainModel::before, 0));
                check (path::moveBlock (p->getLayout(), p->apvts, "eq1", ChainModel::before, 0).question.joinIntoString (" ").contains ("Mix settings"), "  e ao arrastar os últimos cartões para fora"_u);
            }
            {   // automação ao vivo no bloco copiado
                auto p = sceneProcessor ({ sceneBlock ("eq", "") });
                automate (*p, "eq1.b3gain", 9.0f);
                check (path::addPath (p->getLayout(), p->apvts, "eq1").question.joinIntoString (" ").contains ("automating"), "a DAW mexendo no bloco: a cópia pergunta"_u);
                check (path::splitToOutputs (p->getLayout(), p->apvts, "eq1").question.joinIntoString (" ").contains ("automating"), "  também no Split to L and R"_u);
            }
            {   // Pan ao vivo diferente do guardado
                auto p = sceneProcessor ({ sceneBlock ("eq", "") });
                p->perform (path::splitToOutputs (p->getLayout(), p->apvts, "eq1"));
                p->perform (path::addMix (p->getLayout(), p->apvts));
                automate (*p, "mix1.pana", 0.0f);
                automate (*p, "mix1.panb", 0.0f);
                check (! path::removeMix (p->getLayout(), p->apvts).question.isEmpty(), "tirar o Mix olha também o Pan que a DAW está tocando"_u);
            }
            {   // pôr e tirar o Mix só mexe nos Pans: o resto pode estar na automação da DAW
                auto p = sceneProcessor ({ sceneBlock ("eq", "") });
                p->perform (path::splitToOutputs (p->getLayout(), p->apvts, "eq1"));
                automate (*p, "mix1.levela", -7.0f);
                automate (*p, "mix1.delayb", 12.0f);
                const auto kept = [&] { return near (param (*p, "mix1.levela"), -7.0f) && near (param (*p, "mix1.delayb"), 12.0f); };
                const bool added = p->perform (path::addMix (p->getLayout(), p->apvts)) && kept();
                const bool removed = p->perform (path::removeMix (p->getLayout(), p->apvts)) && kept();
                check (added && removed && p->undo() && kept(), "pôr, tirar e desfazer o Mix não apaga a automação de Level e Delay"_u);
            }
            {   // com Haas, mover o Mix por cima de um bloco muda o som: pergunta
                auto p = sceneProcessor ({ sceneBlock ("tremolo", ""), sceneBlock ("eq", "") });
                addPath (*p, "tremolo1");
                const auto ask = [&] { return path::movePoint (p->getLayout(), p->apvts, p->getScene(), path::Point::mix, 1).question.joinIntoString (" "); };
                const auto before = ask();
                setParam (*p, "mix1.delayb", 10.0f);
                check (before.isEmpty() && ask().contains ("Path delays"), "Mix por cima de um EQ: só pergunta com Delay A/B ligado"_u);
            }
            {   // dividir para L e R um sinal que já é estéreo
                auto p = sceneProcessor ({ sceneBlock ("chorus", ""), sceneBlock ("amp", "") });
                const auto e = path::splitToOutputs (p->getLayout(), p->apvts, "amp1");
                check (e.question.joinIntoString (" ").contains ("stereo"), "Split to L and R com o sinal já estéreo: avisa antes ("_u + e.question.joinIntoString (" ") + ")");
            }
            {   // leitura do preset
                TimbrexProcessor q;
                auto result = q.loadPresetJson (R"({ "format": "timbrex", "version": 5, "chain": [ { "id": "eq1", "type": "eq" } ], "splits": [ { "at": 0, "a": 1, "b": [ { "id": "eq2", "type": "eq" } ], "mix": { "invertb": true } } ] })");
                check (param (q, "mix1.invertb") > 0.5f, "`invertb` escrito como true é lido"_u);
                result = q.loadPresetJson (R"({ "format": "timbrex", "version": 5, "chain": [ { "id": "eq1", "type": "eq" } ], "splits": { "at": 0 } })");
                check (! result.warnings.isEmpty() && result.warnings[0].contains ("only path A"), "`splits` que não é lista: avisa"_u);
            }
        }
        {   // cenas e automação ao dividir
            auto p = sceneProcessor ({ sceneBlock ("eq", ""), sceneBlock ("hall", R"("mix": 0.2)") });
            p->selectScene (2);
            setParam (*p, "eq1.b2gain", 9.0f);
            p->selectScene (0);
            automate (*p, "eq1.b2gain", -3.0f);   // a DAW mexendo: a cópia recebe o que está guardado
            const auto text = p->getPresetJson();
            const auto e = path::addPath (p->getLayout(), p->apvts, "eq1");
            check (e.done.contains ("Host automation of EQ only affects path A"), "o aviso sobre a automação: "_u + e.done);
            p->perform (e);
            check (near (at (*p, 2, "eq2.b2gain"), 9.0f) && near (at (*p, 0, "eq2.b2gain"), 0.0f) && p->sceneFollowsA (1), "a cópia tem, em cada cena, os ajustes do original"_u);
            p->selectScene (2);
            setParam (*p, "mix1.levela", -10.0f);
            check (near (at (*p, 0, "mix1.levela"), 0.0f) && near (at (*p, 2, "mix1.levela"), -10.0f), "Level do Mix é da cena"_u);
            p->undo();
            p->undo();
            check (p->getPresetJsonInSceneA() == text && ! p->getModel().split, "desfazer devolve a cadeia e as cenas"_u);
            p->redo();
            check (near (at (*p, 2, "eq2.b2gain"), 9.0f), "refazer também"_u);
        }
        {   // mover com som tocando: os ecos terminam como soavam
            constexpr int moveAt = 375, totalSamples = 144000 / size * size;
            auto sound = makeChord (totalSamples, sr, 0.2f);
            juce::SmoothedValue<float> ramp;
            ramp.reset (sr, 0.01);
            ramp.setCurrentAndTargetValue (1.0f);
            ramp.setTargetValue (0.0f);
            auto faded = sound;
            for (int i = moveAt * size; i < totalSamples; ++i) { faded[(size_t) i] *= ramp.getNextValue(); sound[(size_t) i] = i < moveAt * size + 480 ? sound[(size_t) i] : 0.0f; }
            const juce::String echo = R"("mix": 0.4, "time": 230, "feedback": 0.6)";
            const auto move = [&] (const char* what, const std::function<void (TimbrexProcessor&)>& build, const std::function<PathEdit (TimbrexProcessor&)>& plan, const juce::String& expected, bool exact)
            {
                auto p = sceneProcessor ({ sceneBlock ("delay", echo), sceneBlock ("tremolo", R"("depth": 0)"), "{ \"id\": \"delay2\", \"type\": \"delay\", \"params\": { " + echo.replace ("230", "310") + " } }" }), still = sceneProcessor ({ });
                build (*p);
                still->loadPresetJson (p->getPresetJson());
                bool done = false;
                const auto y = renderEdit (*p, sound, size, moveAt, [&] (auto& q) { const auto e = plan (q); done = e.question.isEmpty() && q.perform (e); }), ref = renderEdit (*still, faded, size, -1, {});
                float level = 0.0f;
                for (size_t ch = 0; ch < 2; ++ch) for (size_t i = (size_t) (moveAt * size + 2400); i < (size_t) totalSamples; ++i) level = juce::jmax (level, std::abs (ref[ch][i]));
                int same = 0, all = 0;   // janelas de 10 ms: o buraco de ~30 ms do fade volta a cada repetição, e só ele pode diferir
                double got = 0.0, want = 1.0e-12;
                for (size_t w = (size_t) (moveAt * size + 1920); w + 480 < (size_t) totalSamples && w < (size_t) (moveAt * size + 48000); w += 480, ++all)
                {
                    double e = 0.0, l = 1.0e-12;
                    for (size_t i = w; i < w + 480; ++i) for (size_t ch = 0; ch < 2; ++ch) { e += juce::square ((double) y[ch][i] - ref[ch][i]); l += juce::square ((double) ref[ch][i]); got += juce::square ((double) y[ch][i]); }
                    same += e < 1.0e-4 * l ? 1 : 0;
                    want += l;
                }
                const double db = 10.0 * std::log10 (got / want);
                check (done && layout (*p) == expected && level > 1.0e-3f && Access::lostTails (*p) == 0 && (exact ? same > all * 8 / 10 : db > -3.0 && db < 4.0),
                       juce::String::fromUTF8 (what) + (exact ? ": os ecos de antes terminam iguais ("_u + juce::String (100 * same / all) + " % das janelas)" : ": os ecos de antes seguem ("_u + juce::String (db, 1) + " dB no primeiro segundo)") + ", " + layout (*p));
            };
            const auto split = [] (TimbrexProcessor& p) { addPath (p, "tremolo1"); };
            const auto wide = [&] (TimbrexProcessor& p) { split (p); setParam (p, "mix1.pana", -1.0f); setParam (p, "mix1.panb", 0.5f); setParam (p, "mix1.levelb", -4.0f); };
            const auto point = [&] (path::Point which, int steps) { return [=] (TimbrexProcessor& p) { return path::movePoint (p.getLayout(), p.apvts, p.getScene(), which, steps); }; };
            move ("Mix por cima de um Delay", wide, point (path::Point::mix, 1), "delay1|tremolo1,delay2|tremolo2,delay3|", true);
            move ("Split por cima de um Delay", wide, point (path::Point::split, -1), "|delay1,tremolo1|delay3,tremolo2|delay2", false);   // passam também pelo delay novo: repetem um pouco mais
            move ("Mix de volta, juntando os dois Delays", [&] (auto& p) { wide (p); p.perform (point (path::Point::mix, 1) (p)); }, point (path::Point::mix, -1), "delay1|tremolo1|tremolo2|delay2", false);   // idem
            move ("Split de volta, juntando os dois Delays", [&] (auto& p) { wide (p); p.perform (point (path::Point::split, -1) (p)); }, point (path::Point::split, 1), "delay1|tremolo1|tremolo2|delay2", true);
            move ("um Delay levado para o caminho B", split, [] (TimbrexProcessor& p) { return path::moveBlock (p.getLayout(), p.apvts, "delay2", ChainModel::pathB, 1); }, "delay1|tremolo1|tremolo2,delay2|", false);
            move ("um Delay levado para antes da divisão", wide, [] (TimbrexProcessor& p) { return path::moveBlock (p.getLayout(), p.apvts, "delay2", ChainModel::before, 0); }, "delay2,delay1|tremolo1|tremolo2|", false);
        }
        {   // o que para e o que pergunta
            auto p = sceneProcessor ({ sceneBlock ("rato", ""), sceneBlock ("tremolo", R"("depth": 0)"), sceneBlock ("rato", "").replace ("rato1", "rato2"), sceneBlock ("eq", "") });
            addPath (*p, "tremolo1");
            const auto plan = [&] (path::Point point, int steps) { return path::movePoint (p->getLayout(), p->apvts, p->getScene(), point, steps); };
            auto e = plan (path::Point::mix, 1);
            check (e.action == "Copy to Both Paths" && e.question[0].contains ("Rato 2 reacts to the level"), "Mix por cima de um Rato pergunta: "_u + e.question.joinIntoString (" "));
            check (p->perform (e) && layout (*p) == "rato1|tremolo1,rato2|tremolo2,rato3|eq1", "  com o sim, copia"_u);
            p->selectScene (3);
            setParam (*p, "rato3.volume", 0.9f);
            p->selectScene (0);
            e = plan (path::Point::mix, -1);
            check (e.action == "Keep Rato 2" && e.question[0].contains ("different settings in Scene D") && e.question[0].contains ("Rato 3 is deleted"), "juntar dois diferentes numa cena só diz qual, e o que se perde: "_u + e.question.joinIntoString (" "));
            check (plan (path::Point::split, 1).changes(), "  (Split para dentro tem o que juntar)"_u);
            p->addBlock ("rato");
            e = plan (path::Point::split, -1);
            check (e.blocked.contains ("All 4 Rato blocks are in use") && ! e.changes(), "sem vaga, para e diz por quê: "_u + e.blocked);
            p->undo();
            automate (*p, "tremolo2.depth", 0.7f);
            e = plan (path::Point::split, 1);
            check (e.question.joinIntoString (" ").contains ("host is automating"), "com a DAW mexendo num deles, pergunta: "_u + e.question.joinIntoString (" "));
            p->perform (path::moveBlock (p->getLayout(), p->apvts, "tremolo2", ChainModel::after, 0));
            e = plan (path::Point::split, 1);
            check (e.blocked.contains ("different blocks here"), "caminhos diferentes: para e sugere arrastar o cartão"_u);
            const auto stale = plan (path::Point::mix, 1);
            p->addBlock ("eq");
            check (! p->perform (stale), "um plano feito para outra cadeia não é executado"_u);
        }
        {   // CPU: a mesma regra de sempre, só a estimativa
            auto p = sceneProcessor ({ sceneBlock ("yellowdist", ""), sceneBlock ("eq", "") });
            Access::setLoad (*p, "yellowdist1", 0.50f, 0.0f);
            const auto e = p->withCpu (path::addPath (p->getLayout(), p->apvts, "yellowdist1"));
            check (e.cpu.level == budget::Level::over && e.cpu.peak > 1.0f && e.blocked.isEmpty(), "a cópia conta o custo medido do original: "_u + juce::String (100.0f * e.cpu.peak, 0) + " %, avisa e não bloqueia");
        }
        {   // ao acaso, com desfazer e refazer até as pontas
            bool ok = true;
            juce::String where;
            int moves = 0;
            for (int seed = 1; seed <= 12; ++seed)
            {
                auto p = sceneProcessor ({ sceneBlock ("eq", ""), sceneBlock ("delay", R"("mix": 0.3)"), sceneBlock ("rato", ""), sceneBlock ("hall", R"("mix": 0.3)") });
                p->getUndoManager().setMaxNumberOfStoredUnits (1000000, 1000);
                juce::Random rng (seed);
                const juce::StringArray kinds { "delay", "room", "eq", "rato", "chorus", "tremolo", "gate" };
                const auto text = [&] { const int now = p->getScene(); p->selectScene (0); const auto out = p->getPresetJson(); p->selectScene (now); return out; };
                const auto sound = [&] (const char* what) { if (! sameSound (*p)) { ok = false; where << " " << seed << ":" << what; } };
                const auto first = text();
                for (int i = 0; i < 80; ++i)
                {
                    const auto now = p->getLayout();
                    const auto& order = now.model.order;
                    const auto pick = order.isEmpty() ? juce::String() : order[rng.nextInt (order.size())];
                    PathEdit e;
                    switch (rng.nextInt (13))
                    {
                        case 0: e = path::addPath (now, p->apvts, pick); break;
                        case 1: e = path::splitToOutputs (now, p->apvts, pick); break;
                        case 2: e = path::runInParallel (now, p->apvts, pick); break;
                        case 3: case 4: e = path::movePoint (now, p->apvts, p->getScene(), rng.nextBool() ? path::Point::split : path::Point::mix, rng.nextInt (7) - 3); break;
                        case 5: e = path::moveBlock (now, p->apvts, pick, rng.nextInt (4), rng.nextInt (5)); break;
                        case 6: if (rng.nextInt (3) == 0) e = path::removePath (now, p->apvts, rng.nextInt (2)); break;
                        case 7: e = rng.nextBool() ? path::addMix (now, p->apvts) : path::removeMix (now, p->apvts); break;
                        case 8: p->addBlock (kinds[rng.nextInt (kinds.size())], rng.nextInt (order.size() + 1), rng.nextInt (5) - 1); break;
                        case 9: if (order.size() > 2) p->removeBlock (pick); break;
                        case 10: if (pick.isNotEmpty()) p->replaceBlock (pick, kinds[rng.nextInt (kinds.size())]); break;
                        case 11: if (pick.isNotEmpty()) p->moveBlock (pick, rng.nextInt (order.size())); break;
                        default: { const auto live = p->getSceneValues(); if (auto it = live.begin(); ! live.empty()) { std::advance (it, rng.nextInt ((int) live.size())); setParam (*p, it->first, p->apvts.getParameter (it->first)->convertFrom0to1 (rng.nextFloat())); } }
                    }
                    if (e.changes() && p->perform (e)) ++moves;
                    if (rng.nextInt (3) == 0) p->selectScene (rng.nextInt (4));
                    if (rng.nextInt (6) == 0) { const auto t = text(); if (p->undo()) { p->selectScene (rng.nextInt (4)); p->redo(); if (text() != t) { ok = false; where << " " << seed << ":refazer"; } } }
                    const auto m = p->getModel();
                    if (m.split && (m.split->from > m.split->middle || m.split->middle > m.split->to || m.split->to > m.order.size() || (! m.split->joined && m.split->to != m.order.size()) || m.split->from == m.split->to)) { ok = false; where << " " << seed << ":trechos"; }
                    sound ("som");
                }
                const auto last = text();
                while (p->canUndo()) { if (! p->undo()) { ok = false; where << " " << seed << ":desfazer"; break; } sound ("som ao desfazer"); if (rng.nextInt (3) == 0) p->selectScene (rng.nextInt (4)); }
                if (text() != first) { ok = false; where << " " << seed << ":comeco"; }
                while (p->canRedo()) { if (! p->redo()) { ok = false; where << " " << seed << ":refazer tudo"; break; } if (rng.nextInt (3) == 0) p->selectScene (rng.nextInt (4)); }
                if (text() != last) { ok = false; where << " " << seed << ":fim"; }
            }
            check (ok && moves > 100, "960 ações ao acaso ("_u + juce::String (moves) + " nos caminhos), nas quatro cenas: desfazer e refazer tudo devolve o começo e o fim" + where.substring (0, 200));
        }
        ir.deleteFile();
    }

    /** Mover um ponto sem perguntar não pode mudar o som (ADR-011 §4b): ajustes, níveis, Pans e sinais sorteados, em todos os tipos. */
    void testPointMoves (const juce::File& nam, int rounds)
    {
        std::cout << "Caminhos paralelos (TBX-708): mover o Split e o Mix" << std::endl;
        using path::Point;
        constexpr double sr = 48000.0;
        constexpr int size = 128, total = 96000 / size * size;
        const auto ir = makeTestIr();
        juce::Random rng (11);
        juce::StringArray types, failed;
        std::map<juce::String, std::pair<int, int>> count;   // tipo -> sem perguntar, perguntando
        for (const auto& t : blockTypes()) types.add (t.id);
        const auto files = [&] (TimbrexProcessor& p) { for (const auto& id : p.getChain()) { if (id.startsWith ("amp")) p.loadBlockFile (id, nam); if (id.startsWith ("cab")) p.loadBlockFile (id, ir); } };
        const auto randomise = [&] (TimbrexProcessor& p, const juce::String& id)
        {
            for (const auto& [key, value] : p.getSceneValues())
                if (key.startsWith (id + ".") && ! key.endsWith (".bypass"))
                {
                    auto* q = p.apvts.getParameter (key);
                    setParam (p, key, q->convertFrom0to1 (rng.nextInt (4) == 0 ? (float) rng.nextInt (2) : rng.nextFloat()));
                }
        };
        for (int round = 0; round < rounds; ++round)
            for (const auto& type : types)
                for (const auto point : { Point::split, Point::mix })
                    for (const bool inward : { false, true })
                    {
                        // Antes: a cadeia com X fora dos caminhos (ou um X em cada caminho). Depois: a mesma, com o ponto movido antes de tocar.
                        const auto neutral = sceneBlock ("tremolo", R"("depth": 0)");
                        const auto x = sceneBlock (type == "tremolo" ? "eq" : type.toRawUTF8(), "");   // o Tremolo é o esqueleto
                        const auto id = (type == "tremolo" ? juce::String ("eq") : type) + "1";
                        auto p = sceneProcessor (point == Point::split ? juce::StringArray { x, neutral } : juce::StringArray { neutral, x });
                        files (*p);
                        randomise (*p, id);
                        addPath (*p, "tremolo1");
                        if (! inward || point == Point::mix)   // os dois caminhos diferentes, o B estéreo; no Split para dentro os X têm de estar no começo
                        {
                            setParam (*p, addToPath (*p, "wah", 0) + ".pedal", rng.nextFloat());
                            addToPath (*p, "chorus", 1);
                        }
                        const bool centred = rng.nextBool();
                        setParam (*p, "mix1.pana", centred ? 0.0f : rng.nextFloat() * 2.0f - 1.0f);
                        setParam (*p, "mix1.panb", centred ? 0.0f : rng.nextFloat() * 2.0f - 1.0f);
                        setParam (*p, "mix1.levela", rng.nextFloat() * 18.0f - 12.0f);
                        setParam (*p, "mix1.levelb", rng.nextFloat() * 18.0f - 12.0f);
                        setParam (*p, "mix1.invertb", (float) rng.nextInt (2));
                        const int out = point == Point::split ? -1 : 1;
                        if (inward && ! p->perform (path::movePoint (p->getLayout(), p->apvts, 0, point, out)))
                            continue;
                        const auto e = path::movePoint (p->getLayout(), p->apvts, 0, point, inward ? -out : out);
                        if (! e.changes())
                            continue;
                        auto& c = count[type];
                        if (! e.question.isEmpty()) { ++c.second; continue; }
                        ++c.first;
                        auto moved = std::make_unique<TimbrexProcessor>();
                        moved->loadPresetJson (p->getPresetJson());
                        const bool done = moved->perform (path::movePoint (moved->getLayout(), moved->apvts, 0, point, inward ? -out : out));
                        auto still = std::make_unique<TimbrexProcessor>();
                        still->loadPresetJson (p->getPresetJson());
                        for (auto* q : { moved.get(), still.get() }) q->prepareToPlay (sr, size);
                        if (id == "cab1") juce::Thread::sleep (150);
                        const float gain = rng.nextBool() ? 1.0f : 0.1f;
                        std::vector<float> in ((size_t) total);
                        const auto note = makeGuitarLikeSignal (total, sr);
                        for (int i = 0; i < total; ++i) in[(size_t) i] = gain * (0.8f * note[(size_t) i] + (i % 9600 < 200 ? 0.2f * (rng.nextFloat() - 0.5f) : 0.0f));
                        const auto a = renderEdit (*still, in, size, -1, {}), b = renderEdit (*moved, in, size, -1, {});
                        double error = 0.0, level = 1.0e-9;
                        for (size_t ch = 0; ch < 2; ++ch) for (size_t i = 9600; i < (size_t) total; ++i) { error += juce::square ((double) a[ch][i] - b[ch][i]); level += juce::square ((double) a[ch][i]); }
                        const double db = 10.0 * std::log10 (error / level + 1.0e-14);
                        if (! done || db > -50.0)
                            failed.add (type + (point == Point::split ? " Split" : " Mix") + (inward ? " juntando" : " copiando") + (centred ? " centro " : " aberto ") + juce::String (db, 0) + " dB");
                    }
        juce::String table;
        for (const auto& [type, c] : count) table << type << " " << c.first << "/" << c.second << "  ";
        std::cout << "    sem perguntar/perguntando: " << table << std::endl;
        check (failed.isEmpty(), "onde o app move sem perguntar, a saída é a mesma, com ajustes sorteados "_u + failed.joinIntoString (", "));
        ir.deleteFile();
    }

    void testSceneThreads()
    {
        std::cout << "Troca de cena (TBX-503): interface e audio ao mesmo tempo" << std::endl;
        using Access = TimbrexProcessorTestAccess;
        constexpr int size = 128;
        const juce::StringArray a { sceneBlock ("greendrive", R"("drive": 0.2, "tone": 0.2, "level": 0.2)"), sceneBlock ("delay", R"("mix": 0.3, "time": 300, "feedback": 0.2)"),
                                    sceneBlock ("eq", R"("b1gain": -6, "b2gain": -6, "b4gain": -6)"), sceneBlock ("hall", R"("mix": 0.2, "size": 0.4)"), sceneBlock ("tremolo", R"("depth": 0.5)") },
                                b { sceneBlock ("greendrive", R"("drive": 0.8, "tone": 0.8, "level": 0.8)"), sceneBlock ("delay", R"("mix": 0.6, "time": 700, "feedback": 0.6)"),
                                    sceneBlock ("eq", R"("b1gain": 6, "b2gain": 6, "b4gain": 6)"), sceneBlock ("hall", R"("mix": 0.6, "size": 0.9)"), sceneBlock ("tremolo", R"("depth": 0.5)") };
        const auto va = sceneProcessor (a)->getSceneValues(), vb = sceneProcessor (b)->getSceneValues();
        const auto chord = makeChord (48000 / size * size, 48000.0, 0.2f);
        {   // nunca meia cena, e a automação (Depth do Tremolo) que chega depois da troca vale na hora
            auto p = sceneProcessor (a);
            renderEdit (*p, std::vector<float> (9600, 0.0f), size, -1, {});
            std::atomic<bool> stop { false };
            std::atomic<uint32_t> changes { 0 };   // ímpar = a interface está trocando a cena
            std::atomic<int> half { 0 }, seenA { 0 }, seenB { 0 }, points { 0 }, lost { 0 };
            auto* depth = p->apvts.getParameter ("tremolo1.depth");
            std::thread audio ([&]
            {
                juce::AudioBuffer<float> buffer (2, size);
                juce::MidiBuffer midi;
                juce::Random rng (3);
                while (! stop.load())
                {
                    buffer.clear();
                    const auto before = changes.load();
                    depth->setValueNotifyingHost (rng.nextFloat());
                    const float point = depth->convertFrom0to1 (depth->getValue());
                    p->processBlock (buffer, midi);
                    const int is = Access::sceneHeard (*p, va, vb, "tremolo1");
                    (is == 0 ? seenA : is == 1 ? seenB : half).fetch_add (1);
                    if ((before & 1) == 0 && changes.load() == before)
                    {
                        points.fetch_add (1);
                        const bool kept = std::abs (p->apvts.getRawParameterValue ("tremolo1.depth")->load() - point) < 1.0e-4f;
                        if (! kept || (! Access::waiting (*p) && std::abs (Access::heard (*p, "tremolo1.depth") - point) > 1.0e-4f))
                            lost.fetch_add (1);
                    }
                    std::this_thread::sleep_for (std::chrono::microseconds (50));
                }
            });
            juce::Random rng (5);
            for (int i = 0; i < 1000; ++i)
            {
                changes.fetch_add (1);
                p->switchTo (i % 2 == 0 ? vb : va);
                changes.fetch_add (1);
                if (i % 4 == 0)
                    Access::tick (*p);
                if (rng.nextBool())
                    juce::Thread::sleep (rng.nextInt (12));
            }
            stop.store (true);
            audio.join();
            check (half.load() == 0 && seenA.load() > 50 && seenB.load() > 50, "1000 cenas: nenhum callback com meia cena (A "_u + juce::String (seenA.load()) + ", B " + juce::String (seenB.load()) + ", meia " + juce::String (half.load()) + ")");
            check (points.load() > 50 && lost.load() == 0, "automação fora do instante da troca: nenhum ponto perdido (de "_u + juce::String (points.load()) + ")");
        }
        {   // editar logo depois da cena, antes de o áudio pegá-la: nada soa pela metade até o silêncio da troca inteira
            auto p = sceneProcessor (a);
            renderEdit (*p, std::vector<float> (24000 / size * size, 0.0f), size, -1, {});
            p->switchTo (vb);
            p->addBlock ("boost", 0);
            juce::AudioBuffer<float> buffer (2, size);
            juce::MidiBuffer midi;
            bool whole = true;
            for (int n = 0; n < 40; ++n)
            {
                buffer.clear();
                p->processBlock (buffer, midi);
                whole = whole && Access::sceneHeard (*p, va, vb, "boost1") >= 0;
            }
            check (whole && Access::sceneHeard (*p, va, vb, "boost1") == 1 && Access::lastChainAdopted (*p), "cena e edição seguidas, no mesmo callback: a cena vale inteira"_u);
        }
        bool ok = true;
        int scenes = 0, mostTails = 0;
        for (int seed = 1; seed <= 6; ++seed)   // edições, presets e cenas ao acaso
        {
            auto p = sceneProcessor (a);
            std::atomic<bool> stop { false }, finite { true };
            AllocCounter::allocs.store (0);
            AllocCounter::frees.store (0);
            std::thread audio ([&]
            {
                juce::AudioBuffer<float> buffer (2, size);
                juce::MidiBuffer midi;
                for (size_t pos = 0; ! stop.load(); pos = (pos + size) % chord.size())
                {
                    for (int ch = 0; ch < 2; ++ch)
                        buffer.copyFrom (ch, 0, chord.data() + pos, size);
                    AllocCounter::active = true;
                    p->processBlock (buffer, midi);
                    AllocCounter::active = false;
                    if (! std::isfinite (buffer.getRMSLevel (0, 0, size)))
                        finite.store (false);
                    std::this_thread::sleep_for (std::chrono::microseconds (100));
                }
            });
            juce::Random rng (seed);
            const juce::StringArray types { "delay", "dualdelay", "room", "hall", "plate", "spring", "cloud", "eq", "greendrive" };
            const auto json = sceneProcessor (b)->getPresetJson();
            for (int i = 0; i < 300; ++i)
            {
                const auto order = p->getChain();
                switch (rng.nextInt (9))
                {
                    case 0: if (order.size() < 6) p->addBlock (types[rng.nextInt (types.size())]); break;
                    case 1: if (! order.isEmpty()) p->removeBlock (order[rng.nextInt (order.size())]); break;
                    case 2: if (! order.isEmpty()) p->moveBlock (order[0], rng.nextInt (order.size())); break;
                    case 3: if (! order.isEmpty()) p->replaceBlock (order[rng.nextInt (order.size())], types[rng.nextInt (types.size())]); break;
                    case 4: if (rng.nextInt (4) == 0) p->loadPresetJson (json, {}, rng.nextBool()); else p->undo(); break;
                    default:
                    {
                        auto v = p->getSceneValues();
                        for (auto& [id, value] : v)
                            if (rng.nextInt (3) == 0)
                                value = id.endsWith (".bypass") ? (float) rng.nextInt (2) : rng.nextFloat();
                        p->switchTo (v);
                        ++scenes;
                    }
                }
                if (i % 3 == 0)
                    Access::tick (*p);
                mostTails = juce::jmax (mostTails, Access::tails (*p));
                juce::Thread::sleep (rng.nextInt (6));
            }
            for (int i = 0; i < 100 || (i < 400 && Access::retiredTails (*p) > 0); ++i) { Access::tick (*p); juce::Thread::sleep (5); }
            stop.store (true);
            audio.join();
            ok = ok && finite.load() && Access::soundingTails (*p) <= maxTails && Access::lastChainAdopted (*p) && Access::heldChains (*p) == 1 && Access::retiredTails (*p) == 0
                 && AllocCounter::allocs.load() == 0 && AllocCounter::frees.load() == 0;
        }
        check (ok, juce::String (scenes) + " cenas no meio de 1800 ações ao acaso: sem alocar no áudio, sem sobras (até "_u + juce::String (mostTails) + " caudas)");
    }

    void testPresetTails()
    {
        std::cout << "Caudas na troca de preset (TBX-730)" << std::endl;
        using Access = TimbrexProcessorTestAccess;
        constexpr double sr = 48000.0;
        constexpr int block = 128, at = 48000 / block, total = 192000 / block * block;
        const auto preset = [] (const juce::String& blocks, double volume = 0.0)
        {
            return R"({ "format": "timbrex", "version": 3, "global": { "inputGain": 0, "outputGain": )" + juce::String (volume) + R"( }, "chain": [ )" + blocks + " ] }";
        };
        const auto make = [&] (const juce::String& blocks, double volume = 0.0, int size = 128)
        {
            auto p = std::make_unique<TimbrexProcessor>();
            p->prepareToPlay (sr, size);
            p->loadPresetJson (preset (blocks, volume));
            return p;
        };
        auto chord = makeChord (total, sr, 0.2f);
        for (int i = 0; i < 9600; ++i)   // começa depois do fade de abertura do preset
            chord[(size_t) i] *= juce::jlimit (0.0f, 1.0f, (float) (i - 4800) / 4800.0f);
        // `x` até a troca, e a rampa de 10 ms com que o preset antigo sai
        const auto fadeOut = [&] (std::vector<float> x)
        {
            juce::SmoothedValue<float> ramp;
            ramp.reset (sr, 0.01);
            ramp.setCurrentAndTargetValue (1.0f);
            ramp.setTargetValue (0.0f);
            for (int i = at * block; i < total; ++i)
                x[(size_t) i] *= ramp.getNextValue();
            return x;
        };
        const auto worst = [&] (const Stereo& x, const Stereo& y, int from = 0)
        {
            float w = 0.0f;
            for (size_t ch = 0; ch < 2; ++ch)
                for (int i = from; i < total; ++i)
                    w = juce::jmax (w, std::abs (x[ch][(size_t) i] - y[ch][(size_t) i]));
            return w;
        };
        const juce::String delay = R"({ "id": "delay1", "type": "delay", "params": { "mix": 0.4, "time": 230, "feedback": 0.7 } })",
                           dual = R"({ "id": "dualdelay1", "type": "dualdelay", "params": { "mix": 0.4, "tempo": 200, "sync": 0, "feedback": 0.7 } })",
                           hall = R"({ "id": "hall1", "type": "hall", "params": { "mix": 0.4, "size": 0.8 } })",
                           plate = R"({ "id": "plate1", "type": "plate", "params": { "mix": 0.4 } })",
                           spring = R"({ "id": "spring1", "type": "spring", "params": { "mix": 0.4 } })",
                           room = R"({ "id": "room1", "type": "room", "params": { "mix": 0.4 } })",
                           drive = R"({ "id": "greendrive1", "type": "greendrive" })", eq = R"({ "id": "eq1", "type": "eq" })",
                           other = R"({ "id": "delay1", "type": "delay", "params": { "mix": 0.3, "time": 410, "feedback": 0.2 } })";

        // Esperado: a troca sem os efeitos do fim, mais o que eles fariam sozinhos com a entrada saindo na rampa.
        const auto expected = [&] (const juce::String& before, const juce::String& effects, const juce::String& to)
        {
            auto source = make (before), wet = make (effects), swap = make (before);
            const auto feed = fadeOut (renderEdit (*source, chord, block, -1, {})[0]);
            const auto tail = renderEdit (*wet, feed, block, -1, {});
            auto y = renderEdit (*swap, chord, block, at, [&] (auto& p) { p.loadPresetJson (preset (to)); });
            for (size_t ch = 0; ch < 2; ++ch)
                for (size_t i = 0; i < y[ch].size(); ++i)
                    y[ch][i] += tail[ch][i] - feed[i];
            return y;
        };
        struct Case { const char* what; juce::String before, effects, to; };
        const std::vector<Case> cases {
            { "Delay", "", delay, eq }, { "Dual Delay", "", dual, eq }, { "Hall", "", hall, eq }, { "Plate", "", plate, eq }, { "Spring", "", spring, eq }, { "Room", "", room, eq },
            { "Delay -> Hall: o eco segue passando pelo reverb", "", delay + ", " + hall, eq },
            { "Green Drive antes", drive, delay + ", " + hall, eq },
            { "o preset novo tem o mesmo Delay com outros ajustes", "", delay, eq + ", " + other },
            { "o preset novo tem um drive: a cauda não passa por ele", "", delay + ", " + hall, drive },
            { "para a cadeia vazia", eq, delay, "" } };
        for (const auto& c : cases)
        {
            auto p = make (c.before.isEmpty() ? c.effects : c.before + ", " + c.effects);
            int held = 0;
            const auto y = renderEdit (*p, chord, block, at, [&] (auto& q) { q.loadPresetJson (preset (c.to)); held = Access::tails (q); });
            const float error = worst (y, expected (c.before, c.effects, c.to));
            check (error < 1.0e-5f && held >= 1, juce::String::fromUTF8 (c.what) + ": a troca de hoje + a cauda inteira (erro "_u + juce::String (error, 7) + ")");
        }

        // depois da troca, com a entrada em silêncio, só sobra a cauda
        const auto later = [&] (TimbrexProcessor& p, const Edit& edit)
        {
            const auto y = renderEdit (p, fadeOut (chord), block, at, edit);
            check (stepOverRegime (y, at * block, 24000, 24000) <= 1.2f || rms (std::vector<float> (y[0].begin() + 72000, y[0].end())) < 1.0e-6f, "  sem estalo ("_u + juce::String (stepOverRegime (y, at * block, 24000, 24000), 2) + "x o regime)");
            return rms (std::vector<float> (y[0].begin() + at * block + 14400, y[0].begin() + at * block + 28800));
        };
        const auto rings = [&] (const char* what, const juce::String& from, bool wanted, const Edit& edit)
        {
            auto p = make (from);
            const float level = later (*p, edit);
            check ((level > 1.0e-4f) == wanted, juce::String::fromUTF8 (what) + (wanted ? ": a cauda continua ("_u : ": a cauda termina ("_u) + juce::String (level, 6) + ")");
        };
        const auto load = [&] (const juce::String& blocks) -> Edit { return [&preset, blocks] (auto& p) { p.loadPresetJson (preset (blocks)); }; };
        rings ("com um EQ ligado depois", delay + ", " + eq, false, load (drive));
        rings ("com um EQ desligado depois", delay + R"(, { "id": "eq1", "type": "eq", "bypass": true })", true, load (drive));
        rings ("com um pedal desligado depois, que atrasa o sinal", delay + R"(, { "id": "greendrive1", "type": "greendrive", "bypass": true })", false, load (eq));
        rings ("com um reverb em Mix 0 depois", delay + R"(, { "id": "hall1", "type": "hall" })", true, load (drive));
        rings ("Delay desligado", R"({ "id": "delay1", "type": "delay", "bypass": true, "params": { "mix": 0.4, "feedback": 0.7 } })", false, load (eq));
        rings ("New Preset", delay, true, [] (auto& p) { p.newPreset(); });
        for (const bool last : { true, false })   // removido antes: a cauda dele já soava
        {
            auto p = make (last ? eq + ", " + delay : delay + ", " + eq);
            renderEdit (*p, chord, block, at * 3, [] (auto& q) { q.removeBlock ("delay1"); });
            const bool had = Access::tails (*p) == 1;
            const auto y = renderEdit (*p, std::vector<float> (24000 / block * block, 0.0f), block, 0, load (drive))[0];
            const float level = rms (std::vector<float> (y.begin() + 14400, y.end()));
            check (had && (level > 1.0e-5f) == last, last ? "removido antes da troca, no fim da cadeia: a cauda continua ("_u + juce::String (level, 6) + ")" : "removido antes da troca, com um EQ depois: a cauda termina ("_u + juce::String (level, 6) + ")");
        }
        rings ("sem caudas", delay, false, [&] (auto& p) { p.loadPresetJson (preset (drive), {}, false); });
        rings ("estado do host", delay, false, [&] (auto& p) { const auto json = preset (drive); p.setStateInformation (json.toRawUTF8(), (int) json.getNumBytesAsUTF8()); });
        rings ("carga acima de 85 %", delay, false, [&] (auto& p) { p.loadPresetJson (preset (eq)); Access::setLoad (p, "eq1", 0.95f, 0.0f); p.addBlock ("chorus"); });
        rings ("preset e, antes de o áudio trocar, outro sem caudas", delay, false, [&] (auto& p) { p.loadPresetJson (preset (drive)); p.loadPresetJson (preset (eq), {}, false); });
        rings ("dois presets seguidos, antes de o áudio trocar", delay, true, [&] (auto& p) { p.loadPresetJson (preset (drive)); p.loadPresetJson (preset (other)); });
        rings ("editar depois da troca", delay, true, [&] (auto& p) { p.loadPresetJson (preset (drive)); p.replaceBlock ("greendrive1", "rato"); p.addBlock ("chorus"); });

        for (const int wait : { 1, 3, 5, 7, 9, 12, 20 })   // o segundo chega em cada fase da primeira troca: fade, silêncio, volta
            for (const bool compare : { false, true })
            {
                auto p = make (delay + ", " + hall);
                const auto split = chord.begin() + 750 * block;
                auto first = renderEdit (*p, std::vector<float> (chord.begin(), split), block, 750 - wait, [&] (auto& q) { q.loadPresetJson (preset (eq + ", " + dual)); });
                const auto second = renderEdit (*p, std::vector<float> (split, chord.end()), block, 0, [&] (auto& q) { q.loadPresetJson (preset (drive), {}, ! compare); });
                for (size_t ch = 0; ch < 2; ++ch)
                    first[ch].insert (first[ch].end(), second[ch].begin(), second[ch].end());
                const float click = clicksOverRegime (first, (750 - wait) * block - 4, 750 * block + 24000, (750 - wait) * block - 8, (int) first[0].size() - 8);
                check (click <= 1.2f, juce::String (compare ? "sem caudas, " : "outro preset, ") + juce::String (wait) + " callbacks depois do primeiro: maior salto "_u + juce::String (click, 2) + "x o regime");
            }

        for (const double volume : { -12.0, 6.0 })   // o volume de saída é do preset: a cauda fica no de antes
        {
            std::vector<float> x (chord);
            std::fill (x.begin() + at * block, x.end(), 0.0f);
            auto alone = make (delay), p = make (delay);
            const auto ref = renderEdit (*alone, x, block, -1, {});
            const auto y = renderEdit (*p, x, block, at, [&] (auto& q) { q.loadPresetJson (preset (eq, volume)); });
            const float error = worst (y, ref, 24000);
            check (error < 1.0e-4f, "volume de 0 para "_u + juce::String (volume, 0) + " dB: a cauda não muda de nível (erro "_u + juce::String (error, 6) + ")");
            setParam (*p, ParamIDs::outputGain, -40.0f);
            const auto quiet = renderEdit (*p, std::vector<float> (9600, 0.0f), block, -1, {})[0];
            check (rms (std::vector<float> (quiet.begin() + 4800, quiet.begin() + 9000)) < 1.5f * juce::Decibels::decibelsToGain (-40.0f - (float) volume) * rms (std::vector<float> (y[0].end() - 9600, y[0].end())), "e o botão Volume ainda manda nela"_u);
        }
        {   // a cauda atravessa dois presets, o segundo sem efeito com cauda e com outro volume
            std::vector<float> x (chord);
            std::fill (x.begin() + at * block, x.end(), 0.0f);
            auto alone = make (delay), p = make (delay);
            const auto ref = renderEdit (*alone, x, block, -1, {});
            const int second = at + 100;
            auto y = renderEdit (*p, std::vector<float> (x.begin(), x.begin() + second * block), block, at, load (drive));
            const auto rest = renderEdit (*p, std::vector<float> (x.begin() + second * block, x.end()), block, 0, [&] (auto& q) { q.loadPresetJson (preset (eq, 6.0)); });
            for (size_t ch = 0; ch < 2; ++ch) y[ch].insert (y[ch].end(), rest[ch].begin(), rest[ch].end());
            const float error = worst (y, ref, at * block + 4800);
            check (error < 1.0e-4f, "dois presets, o segundo com +6 dB: a mesma cauda, no mesmo nível (erro "_u + juce::String (error, 6) + ")");
        }
        for (const auto* type : { "chorus", "phaser" })   // desligado depois do efeito: o preset novo devolve o bypass ao padrão (ligado) antes da troca
        {
            const auto off = [&] (bool with) { return delay + (with ? juce::String (", { \"id\": \"") + type + "1\", \"type\": \"" + type + "\", \"bypass\": true }" : juce::String()); };
            auto p = make (off (true)), ref = make (off (false));
            const auto y = renderEdit (*p, chord, block, at, load (eq)), clean = renderEdit (*ref, chord, block, at, load (eq));
            const float error = worst (y, clean);
            check (error < 1.0e-5f, juce::String (type) + " desligado depois do Delay não aparece na troca (erro "_u + juce::String (error, 6) + ")");
            auto again = make (off (true));   // o mesmo id, ligado, no preset novo
            renderEdit (*again, chord, block, at, load (juce::String ("{ \"id\": \"") + type + "1\", \"type\": \"" + type + "\" }"));
            check (Access::block (*again, juce::String (type) + "1") != nullptr && Access::block (*again, juce::String (type) + "1")->isOn(), "  e entra ligado no preset que o usa"_u);
        }
        for (const bool busy : { false, true })   // a cauda de um preset soa sobre outro, e um terceiro muda só o volume
        {
            std::vector<float> x (chord);
            std::fill (x.begin() + at * block, x.end(), 0.0f);
            auto alone = make (delay), p = make (delay);
            const auto ref = renderEdit (*alone, x, block, -1, {});
            const int second = at + 100;
            auto y = renderEdit (*p, std::vector<float> (x.begin(), x.begin() + second * block), block, at, load (eq));
            const auto rest = renderEdit (*p, std::vector<float> (x.begin() + second * block, x.end()), block, 0, [&] (auto& q)
            {
                if (busy) q.addBlock ("compressor");   // uma edição ainda não tocada
                q.loadPresetJson (preset (eq, 9.0));
            });
            for (size_t ch = 0; ch < 2; ++ch) y[ch].insert (y[ch].end(), rest[ch].begin(), rest[ch].end());
            const float error = worst (y, ref, at * block + 4800);
            check (error < 1.0e-4f, (busy ? "com uma edição pendente, "_u : "mesma cadeia, "_u) + "+9 dB: a cauda do preset anterior não muda de nível (erro "_u + juce::String (error, 6) + ")");
        }
        {   // um preset sem caudas e uma edição antes de o áudio pegar: a cauda do preset anterior some no fade, sem corte
            auto p = make (delay + ", " + hall);
            renderEdit (*p, chord, block, at * 3, load (eq));
            std::vector<float> x (48000 / block * block, 0.0f);
            const auto y = renderEdit (*p, x, block, 100, [&] (auto& q) { q.loadPresetJson (preset (drive), {}, false); q.addBlock ("chorus"); });
            const float before = maxStep (y[0], 4800, 100 * block - 8), after = maxStep (y[0], 100 * block - 8, 100 * block + 4800);
            check (before > 1.0e-5f && after <= 1.2f * before, "preset sem caudas e uma edição seguidos, com a cauda soando: maior salto "_u + juce::String (after / before, 2) + "x o regime");
        }
        {   // cinco de uma vez: quatro seguem inteiras
            auto p = make (delay + ", " + dual + ", " + room + ", " + plate + ", " + hall);
            int sounding = 0, all = 0;
            const auto y = renderEdit (*p, chord, block, at, [&] (auto& q) { q.loadPresetJson (preset (eq)); sounding = Access::soundingTails (q); all = Access::tails (q); });
            check (all == 5 && sounding == maxTails && stepOverRegime (y, at * block, 24000, 24000) <= 1.2f, "cinco efeitos: quatro caudas inteiras, a mais antiga termina em 0,2 s, sem estalo"_u);
        }
        {   // o reverb espera o eco que ainda vem: Ping-Pong a 40 BPM, 6 s até L e 12 s até R
            auto p = make (R"({ "id": "dualdelay1", "type": "dualdelay", "params": { "mix": 0.5, "tempo": 40, "sync": 0, "feedback": 0, "mode": 1, "divl": 0, "divr": 0 } }, )" + room, 0.0, 1024);
            std::vector<float> x (15 * 48000 / 1024 * 1024, 0.0f);
            std::copy (chord.begin(), chord.begin() + 9600, x.begin() + 4800);
            const auto y = renderEdit (*p, x, 1024, 20, load (eq));
            const auto part = [&] (size_t ch, double s) { return rms (std::vector<float> (y[ch].begin() + (long) (s * sr), y[ch].begin() + (long) ((s + 0.2) * sr))); };
            check (part (0, 6.1) > 0.01f && part (1, 12.1) > 0.01f && part (1, 12.45) > 1.0e-4f, "o reverb depois do Dual Delay espera os ecos aos 6 e aos 12 s"_u);
        }
        {   // no fim tudo é apagado
            auto p = make (R"({ "id": "delay1", "type": "delay", "params": { "mix": 0.4, "time": 100, "feedback": 0 } }, )" + room);
            const std::vector<float> silence (48000 / block * block, 0.0f);
            renderEdit (*p, chord, block, at, load (eq));
            for (int i = 0; i < 20 && Access::tails (*p) > 0; ++i)
                renderEdit (*p, silence, block, -1, {});
            check (Access::tails (*p) == 0 && Access::retiredTails (*p) == 0 && Access::heldChains (*p) == 1, "as caudas do preset acabam e os blocos são apagados"_u);
        }
        {   // na interface: escolher um preset mantém a cauda
            auto p = make (delay);
            ui::PresetSession session (*p);
            const auto visible = ui::PresetSession::visibleFactory();
            check (later (*p, [&] (auto&) { session.load (visible.front()); }) > 1.0e-4f, "carregar preset na interface: com cauda"_u);
        }
    }

    // TBX-732: carregar, trocar, remover e desfazer o arquivo de um Amp ou Cab com o som tocando
    void testCaptureSwapClick (const juce::File& dir)
    {
        std::cout << "Trocar a captura e a IR sem estalo, nem no eco (TBX-732)" << std::endl;
        using Access = TimbrexProcessorTestAccess;
        constexpr double sr = 48000.0;
        constexpr int block = 128, at = 72000 / block, total = 192000 / block * block;
        const auto a1 = dir.getChildFile ("wavenet_a1_standard.nam"), a2 = dir.getChildFile ("A2.nam"), irA = makeTestIr(), irB = makeTestIr (4096);
        const juce::String d1 = R"({ "id": "delay1", "type": "delay", "params": { "mix": 0.7, "time": 380, "feedback": 0.35 } })";
        const auto preset = [&] (const char* id) { return R"({ "format": "timbrex", "version": 3, "global": { "inputGain": 0, "outputGain": 0 }, "chain": [ { "id": ")" + juce::String (id) + "1\", \"type\": \"" + id + "\" }, " + d1 + " ] }"; };
        const auto sine = makeSine (total, sr, 220.0);
        struct Case { const char* name; const char* type; juce::File from; Edit before, edit; };
        const std::vector<Case> cases {
            { "Amp, A1 -> A2", "amp", a1, {}, [&] (auto& p) { p.loadBlockFile ("amp1", a2); } },
            { "Amp, A2 -> A1", "amp", a2, {}, [&] (auto& p) { p.loadBlockFile ("amp1", a1); } },
            { "Amp vazio -> A1", "amp", {}, {}, [&] (auto& p) { p.loadBlockFile ("amp1", a1); } },
            { "Amp, remover a captura", "amp", a1, {}, [] (auto& p) { p.clearBlockFile ("amp1"); } },
            { "Amp, desfazer a troca", "amp", a1, [&] (auto& p) { p.loadBlockFile ("amp1", a2); }, [] (auto& p) { p.undo(); } },
            { "Amp, desfazer a remoção", "amp", a1, [] (auto& p) { p.clearBlockFile ("amp1"); }, [] (auto& p) { p.undo(); } },
            { "Cab, IR A -> B", "cab", irA, {}, [&] (auto& p) { p.loadBlockFile ("cab1", irB); } },
            { "Cab, remover a IR", "cab", irA, {}, [] (auto& p) { p.clearBlockFile ("cab1"); } } };
        for (const auto& c : cases)
            for (const bool live : { false, true })
            {
                TimbrexProcessor p;
                p.prepareToPlay (sr, block);
                p.loadPresetJson (preset (c.type));
                if (c.from != juce::File())
                    p.loadBlockFile (juce::String (c.type) + "1", c.from);
                if (c.before)
                    c.before (p);
                p.prepareToPlay (sr, block);
                renderEdit (p, sine, block, -1, {});
                LiveEdit r {};
                Transition transition = Transition::whole;
                const auto edit = [&] (TimbrexProcessor& q)
                {
                    for (const auto& id : q.getChain())   // custo fixo, como no renderEdit: o medido oscila com a máquina ocupada
                        Access::setLoad (q, id, 0.001f, 0.0f);
                    c.edit (q);
                    transition = Access::lastTransition (q);
                };
                if (live)
                    r = playWhileEditing (p, sine, block, 48000, edit);
                else
                    r = { renderEdit (p, sine, block, at, edit), at * block, at * block, true, Access::lastChainAdopted (p) };
                const bool slow = p.getEstimatedPeak() > 0.25f;   // máquina lenta (CI, sanitizer): os dois podem não caber, e aí o certo é o fade
                check (withinTime (transition == Transition::overlap || slow), "  os dois se cruzam, sem o fade da cadeia inteira"_u);
                const float worst = clicksOverRegime (r.y, r.edited - 4, total - 960, r.edited - 8, total - block);
                check (worst <= 1.2f && r.swapped && r.noAllocation, juce::String::fromUTF8 (c.name) + (live ? ", com o áudio rodando"_u : juce::String()) + ": maior salto " + juce::String (worst, 2) + "x o regime"
                           + (live ? " (carregar levou " + juce::String ((r.loaded - r.edited) / 48) + " ms de áudio)"_u : juce::String()));
            }

        {   // sem vazio: com uma cauda de reverb depois, o resto do som não cai
            TimbrexProcessor p, ref;
            for (auto* q : { &p, &ref })
            {
                q->prepareToPlay (sr, block);
                q->loadPresetJson (R"({ "format": "timbrex", "version": 3, "global": { "inputGain": 0, "outputGain": 0 }, "chain": [ { "id": "amp1", "type": "amp" }, { "id": "hall1", "type": "hall", "params": { "mix": 0.6 } } ] })");
                q->loadBlockFile ("amp1", a1);
                q->prepareToPlay (sr, block);
            }
            const float drop = maxDropDb (renderEdit (p, sine, block, at, [&] (auto& q) { q.loadBlockFile ("amp1", a1); }), renderEdit (ref, sine, block, at, {}), at * block, total);
            check (drop <= 1.0f || p.getEstimatedPeak() > 0.25f, "recarregar a mesma captura com um Hall depois: o som não cai (queda máx "_u + juce::String (drop, 2) + " dB)");
        }
        const auto quiet = testTemp().getChildFile ("timbrex_732_baixa.nam");   // Normalize daria +22 dB
        {
            auto json = juce::JSON::parse (a1);
            auto* meta = new juce::DynamicObject();
            meta->setProperty ("loudness", -40.0);
            json.getDynamicObject()->setProperty ("metadata", juce::var (meta));
            quiet.replaceWithText (juce::JSON::toString (json, true));
        }
        for (const bool byPreset : { false, true })   // Normalize desligado: a captura nova entra no nível dela, sem deslizar
        {
            const auto off = [&] (const juce::File& f) { return R"({ "format": "timbrex", "version": 3, "global": { "inputGain": 0, "outputGain": 0 }, "chain": [ { "id": "amp1", "type": "amp", "params": { "normalize": 0 }, "file": { "absolute": )" + juce::JSON::toString (juce::var (f.getFullPathName())) + " } } ] }"; };
            TimbrexProcessor p;
            p.prepareToPlay (sr, block);
            p.loadPresetJson (off (a2));
            p.prepareToPlay (sr, block);
            const auto y = renderEdit (p, sine, block, at, [&] (auto& q) { if (byPreset) q.loadPresetJson (off (quiet)); else q.loadBlockFile ("amp1", quiet); });
            const auto level = [&] (int from, int n) { return rms (std::vector<float> (y[0].begin() + from, y[0].begin() + from + n)); };
            const float early = juce::Decibels::gainToDecibels (level (at * block + 1680, 960) / level (total - 9600, 9600));   // de 35 a 55 ms depois
            check (std::abs (early) < 0.5f, juce::String ("Normalize desligado, ") + (byPreset ? "por preset"_u : "no Amp"_u) + ": a captura entra no nível certo (" + juce::String (early, 2) + " dB)");
        }
        for (const double rate : { 44100.0, 96000.0 })   // captura de 48 kHz reamostrada: o bloco que entra e o que sai têm latências diferentes
        {
            TimbrexProcessor p;
            p.prepareToPlay (rate, block);
            p.loadPresetJson (preset ("amp"));
            const auto x = makeSine (total, rate, 220.0);
            p.prepareToPlay (rate, block);
            renderEdit (p, x, block, -1, {});
            const auto y = renderEdit (p, x, block, at, [&] (auto& q) { q.loadBlockFile ("amp1", a2); });
            const auto z = renderEdit (p, x, block, at, [&] (auto& q) { q.clearBlockFile ("amp1"); });
            const float in = clicksOverRegime (y, at * block - 4, total - 960, at * block - 8, total), out = clicksOverRegime (z, at * block - 4, total - 960, at * block - 8, total);
            check (in <= 1.2f && out <= 1.2f, juce::String (rate / 1000.0, 1) + " kHz: captura entra ("_u + juce::String (in, 2) + "x) e sai (" + juce::String (out, 2) + "x)");
        }
        {   // trocas seguidas no mesmo Amp: a captura pesada que ainda toca entra na conta, mesmo com o id igual
            for (const bool heavy : { false, true })
            {
                TimbrexProcessor p;
                p.prepareToPlay (sr, block);
                p.loadPresetJson (preset ("amp"));
                p.loadBlockFile ("amp1", a2);
                renderEdit (p, sine, block, -1, {});
                Access::setLoad (p, "delay1", 0.40f, 0.0f);
                Access::setLoad (p, "amp1", heavy ? 0.42f : 0.02f, 0.0f);
                p.clearBlockFile ("amp1");
                const auto first = Access::lastTransition (p);
                p.loadBlockFile ("amp1", a1);
                const bool slow = Access::block (p, "amp1")->getFileLoad() > 0.10f;   // máquina lenta: nem a captura leve cabe com folga
                check ((first == Transition::overlap && Access::lastTransition (p) == (heavy ? Transition::whole : Transition::overlap)) || (slow && ! heavy),
                       heavy ? "duas trocas seguidas no mesmo Amp: a captura pesada que ainda toca conta"_u : "duas trocas seguidas no mesmo Amp, leves: local"_u);
            }
        }
        {   // orçamento recusado com o áudio rodando, e arquivo que sumiu antes do desfazer
            TimbrexProcessor p;
            p.prepareToPlay (sr, block);
            p.loadPresetJson (preset ("amp"));
            // O custo é cronometrado uma vez por processo, e a máquina ocupada pode inverter a ordem: pesada é a que o app mediu como mais pesada.
            const auto costOf = [&] (const juce::File& f) { p.loadBlockFile ("amp1", f); return Access::block (p, "amp1")->getFileLoad(); };
            const float cost1 = costOf (a1), cost2 = costOf (a2);
            const auto light = cost1 > cost2 ? a2 : a1, heavy = cost1 > cost2 ? a1 : a2;
            p.loadBlockFile ("amp1", light);
            renderEdit (p, sine, block, -1, {});
            Access::setLoad (p, "delay1", 0.95f, 0.0f);
            for (const float hiccup : { 0.0f, 0.5f })   // 0,5: o sistema interrompeu o callback enquanto o amp era medido
            {
                Access::setLoad (p, "amp1", 0.02f, hiccup);
                budget::Check gate;
                const auto before = Access::publications (p);
                const auto error = p.loadBlockFile ("amp1", heavy, &gate);
                check (error.isNotEmpty() && gate.level >= budget::Level::confirm && p.getBlockFile ("amp1") == light && Access::publications (p) == before,
                       hiccup > 0.0f ? "o mesmo com o amp medido acima do real por um engasgo: nada muda"_u : "acima do orçamento, sem confirmar: nada muda"_u);
            }

            const auto copy = testTemp().getChildFile ("timbrex_732_copia.nam");
            a1.copyFileTo (copy);
            p.loadBlockFile ("amp1", copy);
            p.loadBlockFile ("amp1", a2);
            copy.deleteFile();
            p.undo();
            const auto y = renderEdit (p, sine, block, -1, {});
            check (p.getMissingFile ("amp1") == copy && p.getBlockFile ("amp1") == juce::File() && allFinite (y[0]), "desfazer para um arquivo que sumiu: fica marcado como ausente"_u);
        }
        {   // o que a interface espera continua igual
            TimbrexProcessor p;
            p.prepareToPlay (sr, block);
            p.loadPresetJson (preset ("amp"));
            renderEdit (p, sine, block, -1, {});
            check (p.loadBlockFile ("amp1", a1).isEmpty() && p.getBlockFile ("amp1") == a1, "carregar devolve ok"_u);
            const auto corrupt = testTemp().getChildFile ("timbrex_732.nam");
            corrupt.replaceWithText ("{");
            check (p.loadBlockFile ("amp1", corrupt).isNotEmpty() && p.getBlockFile ("amp1") == a1 && Access::block (p, "amp1")->getFileLoad() > 0.0f, "arquivo corrompido: erro, e a captura de antes fica"_u);
            corrupt.deleteFile();
            for (int i = 0; i < 10; ++i)   // setas na biblioteca, mais rápido que a transição
                p.loadBlockFile ("amp1", i % 2 == 0 ? a2 : a1);
            const auto y = renderEdit (p, sine, block, -1, {});
            check (allFinite (y[0]) && p.getBlockFile ("amp1") == a1 && Access::heldChains (p) == 1 && Access::retiredTails (p) == 0, "dez trocas seguidas: vale a última e os blocos trocados são apagados"_u);
            const auto start = juce::Time::getMillisecondCounterHiRes();
            p.loadBlockFile ("amp1", a2);
            std::cout << "  info  carregar uma captura com o audio rodando: " << juce::Time::getMillisecondCounterHiRes() - start << " ms" << std::endl;
        }
    }

    void testGreenDriveModeParameter()
    {
        std::cout << "Green Drive: chave TS9 / TS808 no bloco, no preset e no estado (TBX-714)" << std::endl;
        constexpr double sr = 48000.0;
        constexpr int block = 128;
        TempDir tmp;

        TimbrexProcessor p;
        auto* mode = dynamic_cast<juce::AudioParameterChoice*> (findParam (p, "greendrive1.mode"));
        check (mode != nullptr && mode->choices == juce::StringArray { "TS9", "TS808" } && mode->getIndex() == 0 && mode->getVersionHint() == 3
                   && mode->getName (100) == "Green Drive 1: Mode",
               "greendrive1.mode: escolha {TS9, TS808}, padrão TS9, versionHint 3, nome \"Green Drive 1: Mode\""_u);
        auto* old = dynamic_cast<juce::RangedAudioParameter*> (findParam (p, "greendrive2.level"));
        check (old != nullptr && old->getVersionHint() == 2, "os parâmetros antigos do Green Drive seguem com versionHint 2"_u);

        // o bloco muda o nível em ~0,046 dB (o divisor do buffer de saída) e só isso: o modo 0 é o som de antes
        auto renderWith = [&] (float modeIndex)
        {
            TimbrexProcessor q;
            q.prepareToPlay (sr, block);
            for (const auto& b : q.getChain())
                q.removeBlock (b);
            setParam (q, ParamIDs::outputGain, 0.0f);
            q.addBlock ("greendrive");
            setParam (q, "greendrive1.drive", 1.0f);
            setParam (q, "greendrive1.level", 1.0f);
            setParam (q, "greendrive1.mode", modeIndex);
            const auto input = makeRichSignal ((int) sr, sr, 0.3, 0.0);
            renderProcessor (q, input, block);
            return renderProcessor (q, input, block)[0];
        };
        const auto y9 = renderWith (0.0f), y808 = renderWith (1.0f);
        const double diffDb = 20.0 * std::log10 (rms (y808) / rms (y9));
        check (allFinite (y9) && allFinite (y808) && std::abs (diffDb + 0.0457) < 0.01, "bloco: TS808 "_u + juce::String (diffDb, 3) + " dB em relação ao TS9 (esperado -0,046 dB)"_u);

        // preset: guarda o modo; o preset antigo (sem "mode") carrega como TS9, mesmo sobre um processor em TS808
        TimbrexProcessor a;
        useTempSettings (a, tmp);
        a.addBlock ("greendrive");
        setParam (a, "greendrive1.mode", 1.0f);
        const auto text = a.getPresetJson();
        TimbrexProcessor b;
        useTempSettings (b, tmp);
        check (b.loadPresetJson (text).ok && near (param (b, "greendrive1.mode"), 1.0f), "preset restaura o modo TS808"_u);

        auto root = juce::JSON::parse (text);
        for (const auto& blk : *root["chain"].getArray())
            if (auto* params = blk["params"].getDynamicObject())
                params->removeProperty ("mode");
        setParam (b, "greendrive1.mode", 1.0f);
        check (b.loadPresetJson (juce::JSON::toString (root)).ok && near (param (b, "greendrive1.mode"), 0.0f), "preset antigo (sem o modo): carrega como TS9"_u);

        // estado do host: ida e volta guarda o modo
        juce::MemoryBlock saved;
        a.getStateInformation (saved);
        TimbrexProcessor c;
        c.setStateInformation (saved.getData(), (int) saved.getSize());
        check (near (param (c, "greendrive1.mode"), 1.0f), "estado do host: ida e volta guarda o modo"_u);
    }


    // TBX-717: a chave Vintage / Modern do Rato. Parâmetros novos (versionHint 3, padrão Vintage): preset antigo ou sem o modo carrega como Vintage.
    void testRatoModeParameter()
    {
        std::cout << "Rato: chave Vintage / Modern no bloco, no preset e no estado (TBX-717)" << std::endl;
        constexpr double sr = 48000.0;
        constexpr int block = 128;
        TempDir tmp;

        TimbrexProcessor p;
        auto* mode = dynamic_cast<juce::AudioParameterChoice*> (findParam (p, "rato1.mode"));
        check (mode != nullptr && mode->choices == juce::StringArray { "Vintage", "Modern" } && mode->getIndex() == 0 && mode->getVersionHint() == 3
                   && mode->getName (100) == "Rato 1: Mode",
               "rato1.mode: escolha {Vintage, Modern}, padrão Vintage, versionHint 3, nome \"Rato 1: Mode\""_u);
        bool allNew = true;
        for (const char* id : { "rato1.distortion", "rato1.filter", "rato1.volume", "rato2.distortion", "rato2.mode" })
            if (auto* q = dynamic_cast<juce::RangedAudioParameter*> (findParam (p, id)); q == nullptr || q->getVersionHint() != 3)
                allNew = false;
        check (allNew, "os parâmetros do Rato têm versionHint 3"_u);

        auto renderWith = [&] (float modeIndex)
        {
            TimbrexProcessor q;
            q.prepareToPlay (sr, block);
            for (const auto& b : q.getChain())
                q.removeBlock (b);
            setParam (q, ParamIDs::outputGain, 0.0f);
            q.addBlock ("rato");
            setParam (q, "rato1.distortion", 1.0f);
            setParam (q, "rato1.filter", 0.3f);
            setParam (q, "rato1.volume", 1.0f);
            setParam (q, "rato1.mode", modeIndex);
            const auto input = makeRichSignal ((int) sr, sr, 0.3, 0.0);
            renderProcessor (q, input, block);
            return renderProcessor (q, input, block)[0];
        };
        const auto yv = renderWith (0.0f), ym = renderWith (1.0f);
        float diff = 0.0f;
        for (size_t i = 0; i < yv.size(); ++i) diff = juce::jmax (diff, std::abs (yv[i] - ym[i]));
        std::cout << "    bloco: RMS Vintage " << rms (yv) << ", Modern " << rms (ym) << ", maior diferença entre as saídas " << diff << std::endl;
        check (allFinite (yv) && allFinite (ym) && rms (yv) > 0.01f && diff > 0.0f, "bloco: os dois modos soam, finitos, e diferem"_u);

        TimbrexProcessor a;
        useTempSettings (a, tmp);
        a.addBlock ("rato");
        setParam (a, "rato1.mode", 1.0f);
        const auto text = a.getPresetJson();
        TimbrexProcessor b;
        useTempSettings (b, tmp);
        check (b.loadPresetJson (text).ok && near (param (b, "rato1.mode"), 1.0f), "preset restaura o modo Modern"_u);

        auto root = juce::JSON::parse (text);
        for (const auto& blk : *root["chain"].getArray())
            if (auto* params = blk["params"].getDynamicObject())
                params->removeProperty ("mode");
        setParam (b, "rato1.mode", 1.0f);
        check (b.loadPresetJson (juce::JSON::toString (root)).ok && near (param (b, "rato1.mode"), 0.0f), "preset sem o modo: carrega como Vintage"_u);

        juce::MemoryBlock saved;
        a.getStateInformation (saved);
        TimbrexProcessor c;
        c.setStateInformation (saved.getData(), (int) saved.getSize());
        check (near (param (c, "rato1.mode"), 1.0f), "estado do host: ida e volta guarda o modo"_u);

        // desfazer: o arraste da chave (gesto) é um desfazer; automação do host (sem gesto) não entra no histórico
        {
            TimbrexProcessor u;
            useTempSettings (u, tmp);
            u.addBlock ("rato");
            u.getUndoManager().clearUndoHistory();
            auto* prm = u.apvts.getParameter ("rato1.mode");
            prm->beginChangeGesture();
            prm->setValueNotifyingHost (prm->convertTo0to1 (1.0f));
            prm->endChangeGesture();
            check (u.canUndo() && near (param (u, "rato1.mode"), 1.0f), "chave Modern por gesto: pode desfazer"_u);
            u.undo();
            check (near (param (u, "rato1.mode"), 0.0f) && ! u.canUndo() && u.canRedo(), "desfazer volta ao Vintage"_u);
            u.redo();
            check (near (param (u, "rato1.mode"), 1.0f) && ! u.canRedo(), "refazer volta ao Modern"_u);
            u.undo();
            u.getUndoManager().clearUndoHistory();
            automate (u, "rato1.mode", 1.0f);   // automação do host
            check (near (param (u, "rato1.mode"), 1.0f) && ! u.canUndo(), "automação da chave não entra no histórico"_u);
        }

        // automação: o host troca a chave com o áudio rodando; depois da rampa de 50 ms e de 2 s o som é o do modo fixo, dentro de 2 % do pico (o sinal é
        // quente e o laço do op-amp tem estado de sobra: ~0,8 % de resíduo medido, contra 117 % de diferença entre os dois modos), e a chave volta pela automação também
        {
            const auto input = makeRichSignal ((int) sr, sr, 0.3, 0.0);
            auto makeRato = [&] (float modeIndex)
            {
                auto q = std::make_unique<TimbrexProcessor>();
                q->prepareToPlay (sr, block);
                for (const auto& b : q->getChain())
                    q->removeBlock (b);
                setParam (*q, ParamIDs::outputGain, 0.0f);
                q->addBlock ("rato");
                setParam (*q, "rato1.distortion", 1.0f);
                setParam (*q, "rato1.filter", 0.3f);
                setParam (*q, "rato1.volume", 1.0f);
                setParam (*q, "rato1.mode", modeIndex);
                return q;
            };
            auto settled = [&] (TimbrexProcessor& q) { renderProcessor (q, input, block); return renderProcessor (q, input, block)[0]; };
            auto maxDiff = [] (const std::vector<float>& x, const std::vector<float>& y)
            {
                float d = 0.0f;
                for (size_t i = 0; i < x.size(); ++i) d = juce::jmax (d, std::abs (x[i] - y[i]));
                return d;
            };
            auto fixedV = makeRato (0.0f), fixedM = makeRato (1.0f);
            const auto yv = settled (*fixedV), ym = settled (*fixedM);
            float peak = 0.0f;
            for (const float v : ym) peak = juce::jmax (peak, std::abs (v));

            auto moving = makeRato (0.0f);
            settled (*moving);
            setParam (*moving, "rato1.mode", 1.0f);
            const auto toModern = settled (*moving);
            setParam (*moving, "rato1.mode", 0.0f);
            const auto backToVintage = settled (*moving);
            const float errM = maxDiff (toModern, ym), errV = maxDiff (backToVintage, yv), apart = maxDiff (yv, ym);
            std::cout << "    automação da chave: erro Vintage -> Modern " << errM << ", Modern -> Vintage " << errV << " (pico " << peak << "); Vintage e Modern diferem em " << apart << std::endl;
            check (allFinite (toModern) && allFinite (backToVintage) && errM < 0.02f * peak && errV < 0.02f * peak && apart > 10.0f * juce::jmax (errM, errV),
                   "automação da chave com o áudio rodando: termina igual ao modo fixo, nos dois sentidos"_u);
        }
    }

    // TBX-716: a chave Standard / Custom do Yellow Distortion. Parâmetros novos (versionHint 3, padrão Standard): preset antigo ou sem o modo carrega como Standard.
    void testYellowModeParameter()
    {
        std::cout << "Yellow Distortion: chave Standard / Custom no bloco, no preset e no estado (TBX-716)" << std::endl;
        constexpr double sr = 48000.0;
        constexpr int block = 128;
        TempDir tmp;

        TimbrexProcessor p;
        auto* mode = dynamic_cast<juce::AudioParameterChoice*> (findParam (p, "yellowdist1.mode"));
        check (mode != nullptr && mode->choices == juce::StringArray { "Standard", "Custom" } && mode->getIndex() == 0 && mode->getVersionHint() == 3
                   && mode->getName (100) == "Yellow Distortion 1: Mode",
               "yellowdist1.mode: escolha {Standard, Custom}, padrão Standard, versionHint 3, nome \"Yellow Distortion 1: Mode\""_u);
        bool allNew = true;
        for (const char* id : { "yellowdist1.distortion", "yellowdist1.tone", "yellowdist1.level", "yellowdist2.distortion", "yellowdist2.mode" })
            if (auto* q = dynamic_cast<juce::RangedAudioParameter*> (findParam (p, id)); q == nullptr || q->getVersionHint() != 3)
                allNew = false;
        check (allNew, "os parâmetros do Yellow Distortion têm versionHint 3"_u);

        auto renderWith = [&] (float modeIndex)
        {
            TimbrexProcessor q;
            q.prepareToPlay (sr, block);
            for (const auto& b : q.getChain())
                q.removeBlock (b);
            setParam (q, ParamIDs::outputGain, 0.0f);
            q.addBlock ("yellowdist");
            setParam (q, "yellowdist1.distortion", 1.0f);
            setParam (q, "yellowdist1.tone", 0.5f);
            setParam (q, "yellowdist1.level", 1.0f);
            setParam (q, "yellowdist1.mode", modeIndex);
            const auto input = makeRichSignal ((int) sr, sr, 0.3, 0.0);
            renderProcessor (q, input, block);
            return renderProcessor (q, input, block)[0];
        };
        const auto ys = renderWith (0.0f), yc = renderWith (1.0f);
        float diff = 0.0f;
        for (size_t i = 0; i < ys.size(); ++i) diff = juce::jmax (diff, std::abs (ys[i] - yc[i]));
        std::cout << "    bloco: RMS Standard " << rms (ys) << ", Custom " << rms (yc) << ", maior diferença entre as saídas " << diff << std::endl;
        check (allFinite (ys) && allFinite (yc) && rms (ys) > 0.01f && diff > 0.0f, "bloco: os dois modos soam, finitos, e diferem"_u);

        TimbrexProcessor a;
        useTempSettings (a, tmp);
        a.addBlock ("yellowdist");
        setParam (a, "yellowdist1.mode", 1.0f);
        const auto text = a.getPresetJson();
        TimbrexProcessor b;
        useTempSettings (b, tmp);
        check (b.loadPresetJson (text).ok && near (param (b, "yellowdist1.mode"), 1.0f), "preset restaura o modo Custom"_u);

        auto root = juce::JSON::parse (text);
        for (const auto& blk : *root["chain"].getArray())
            if (auto* params = blk["params"].getDynamicObject())
                params->removeProperty ("mode");
        setParam (b, "yellowdist1.mode", 1.0f);
        check (b.loadPresetJson (juce::JSON::toString (root)).ok && near (param (b, "yellowdist1.mode"), 0.0f), "preset sem o modo: carrega como Standard"_u);

        juce::MemoryBlock saved;
        a.getStateInformation (saved);
        TimbrexProcessor c;
        c.setStateInformation (saved.getData(), (int) saved.getSize());
        check (near (param (c, "yellowdist1.mode"), 1.0f), "estado do host: ida e volta guarda o modo"_u);
    }

    // TBX-718: a chave Headroom (25W / 50W / 100W) do Cruncher. Parâmetros novos (versionHint 3, padrão 50W): preset antigo ou sem a chave carrega como 50W.
    void testCruncherHeadroomParameter()
    {
        std::cout << "Cruncher: chave Headroom no bloco, no preset e no estado (TBX-718)" << std::endl;
        constexpr double sr = 48000.0;
        constexpr int block = 128;
        TempDir tmp;

        TimbrexProcessor p;
        auto* mode = dynamic_cast<juce::AudioParameterChoice*> (findParam (p, "cruncher1.headroom"));
        check (mode != nullptr && mode->choices == juce::StringArray { "25W", "50W", "100W" } && mode->getIndex() == 1 && mode->getVersionHint() == 3
                   && mode->getName (100) == "Cruncher 1: Headroom",
               "cruncher1.headroom: escolha {25W, 50W, 100W}, padrão 50W, versionHint 3, nome \"Cruncher 1: Headroom\""_u);
        bool allNew = true;
        for (const char* id : { "cruncher1.volume", "cruncher1.drive", "cruncher1.eq", "cruncher1.air", "cruncher2.drive", "cruncher2.headroom" })
            if (auto* q = dynamic_cast<juce::RangedAudioParameter*> (findParam (p, id)); q == nullptr || q->getVersionHint() != 3)
                allNew = false;
        check (allNew, "os parâmetros do Cruncher têm versionHint 3"_u);
        check (findParam (p, "cruncher1.volume")->getName (100) == "Cruncher 1: Volume" && findParam (p, "cruncher1.eq")->getName (100) == "Cruncher 1: EQ"
                   && findParam (p, "cruncher1.air")->getName (100) == "Cruncher 1: Air",
               "nomes dos knobs no host: Volume, Drive, EQ e Air"_u);

        auto makeCruncher = [&] (float modeIndex)
        {
            auto q = std::make_unique<TimbrexProcessor>();
            q->prepareToPlay (sr, block);
            for (const auto& b : q->getChain())
                q->removeBlock (b);
            setParam (*q, ParamIDs::outputGain, 0.0f);
            q->addBlock ("cruncher");
            setParam (*q, "cruncher1.drive", 1.0f);
            setParam (*q, "cruncher1.eq", 0.5f);
            setParam (*q, "cruncher1.air", 1.0f);
            setParam (*q, "cruncher1.volume", 0.7f);
            setParam (*q, "cruncher1.headroom", modeIndex);
            return q;
        };
        const auto input = makeRichSignal ((int) sr, sr, 0.3, 0.0);
        auto settled = [&] (TimbrexProcessor& q) { renderProcessor (q, input, block); return renderProcessor (q, input, block)[0]; };
        auto maxDiff = [] (const std::vector<float>& x, const std::vector<float>& y)
        {
            float d = 0.0f;
            for (size_t i = 0; i < x.size(); ++i) d = juce::jmax (d, std::abs (x[i] - y[i]));
            return d;
        };
        std::vector<float> fixedOut[3];
        float peaks[3] {};
        for (int m = 0; m < 3; ++m)
        {
            auto q = makeCruncher ((float) m);
            fixedOut[m] = settled (*q);
            for (const float v : fixedOut[m]) peaks[m] = juce::jmax (peaks[m], std::abs (v));
        }
        std::cout << "    bloco: pico 25W " << peaks[0] << ", 50W " << peaks[1] << ", 100W " << peaks[2] << std::endl;
        check (allFinite (fixedOut[0]) && allFinite (fixedOut[1]) && allFinite (fixedOut[2]) && peaks[0] > 0.01f && peaks[0] < peaks[1] && peaks[1] < peaks[2],
               "bloco: as três posições soam, finitas, e o pico sobe de 25W para 50W e 100W"_u);

        TimbrexProcessor a;
        useTempSettings (a, tmp);
        a.addBlock ("cruncher");
        setParam (a, "cruncher1.headroom", 2.0f);
        const auto text = a.getPresetJson();
        TimbrexProcessor b;
        useTempSettings (b, tmp);
        check (b.loadPresetJson (text).ok && near (param (b, "cruncher1.headroom"), 2.0f), "preset restaura o Headroom 100W"_u);

        auto root = juce::JSON::parse (text);
        for (const auto& blk : *root["chain"].getArray())
            if (auto* params = blk["params"].getDynamicObject())
                params->removeProperty ("headroom");
        setParam (b, "cruncher1.headroom", 2.0f);
        check (b.loadPresetJson (juce::JSON::toString (root)).ok && near (param (b, "cruncher1.headroom"), 1.0f), "preset sem o Headroom: carrega como 50W"_u);

        juce::MemoryBlock saved;
        a.getStateInformation (saved);
        TimbrexProcessor c;
        c.setStateInformation (saved.getData(), (int) saved.getSize());
        check (near (param (c, "cruncher1.headroom"), 2.0f), "estado do host: ida e volta guarda o Headroom"_u);

        // desfazer: o arraste da chave (gesto) é um desfazer; automação do host (sem gesto) não entra no histórico
        {
            TimbrexProcessor u;
            useTempSettings (u, tmp);
            u.addBlock ("cruncher");
            u.getUndoManager().clearUndoHistory();
            auto* prm = u.apvts.getParameter ("cruncher1.headroom");
            prm->beginChangeGesture();
            prm->setValueNotifyingHost (prm->convertTo0to1 (2.0f));
            prm->endChangeGesture();
            check (u.canUndo() && near (param (u, "cruncher1.headroom"), 2.0f), "chave 100W por gesto: pode desfazer"_u);
            u.undo();
            check (near (param (u, "cruncher1.headroom"), 1.0f) && ! u.canUndo() && u.canRedo(), "desfazer volta ao 50W"_u);
            u.redo();
            check (near (param (u, "cruncher1.headroom"), 2.0f) && ! u.canRedo(), "refazer volta ao 100W"_u);
            u.undo();
            u.getUndoManager().clearUndoHistory();
            automate (u, "cruncher1.headroom", 0.0f);   // automação do host
            check (near (param (u, "cruncher1.headroom"), 0.0f) && ! u.canUndo(), "automação da chave não entra no histórico"_u);
        }

        // automação: o host troca a chave com o áudio rodando; depois da rampa de 50 ms e de 2 s o som é o do modo fixo (dentro de 2 % do pico), nos dois sentidos
        {
            auto moving = makeCruncher (1.0f);
            settled (*moving);
            float worstErr = 0.0f, apart = 1.0e9f;
            for (const auto& [from, to] : { std::pair { 1, 0 }, { 0, 2 }, { 2, 1 } })
            {
                setParam (*moving, "cruncher1.headroom", (float) to);
                const auto y = settled (*moving);
                worstErr = juce::jmax (worstErr, maxDiff (y, fixedOut[to]) / peaks[to]);
                apart = juce::jmin (apart, maxDiff (fixedOut[from], fixedOut[to]) / peaks[to]);
            }
            std::cout << "    automação da chave: erro máx. " << worstErr << " do pico; posições vizinhas diferem em pelo menos " << apart << std::endl;
            check (worstErr < 0.02f && apart > 5.0f * worstErr, "automação da chave com o áudio rodando: termina igual ao modo fixo (50W -> 25W -> 100W -> 50W)"_u);
        }
    }

    // TBX-728: o Cruncher Revised (bloco `cruncherrev`, só nas compilações de teste de 2026-12-22) virou o Cruncher. Presets e sessões salvos com ele abrem como Cruncher.
    void testCruncherRevisedPresets()
    {
        std::cout << "Presets com o Cruncher Revised abrem como Cruncher (TBX-728)" << std::endl;
        TempDir tmp;
        check (findBlockType ("cruncherrev") == nullptr && juce::String (findBlockType ("cruncher")->displayName) == "Cruncher", "só existe o Cruncher no catálogo"_u);

        const auto blockJson = [] (const char* type, int n, double drive, bool bypass = false)
        {
            return juce::String ("{ \"id\": \"") + type + juce::String (n) + "\", \"type\": \"" + type + "\", \"bypass\": " + (bypass ? "true" : "false") + ", \"params\": { \"volume\": 0.3, \"drive\": "
                   + juce::String (drive) + ", \"eq\": 0.7, \"air\": 0.6, \"headroom\": 2 } }";
        };
        const auto presetJson = [] (const juce::StringArray& blocks) { return "{ \"format\": \"timbrex\", \"version\": 3, \"chain\": [ " + blocks.joinIntoString (", ") + " ] }"; };
        TimbrexProcessor p;
        useTempSettings (p, tmp);

        auto r = p.loadPresetJson (presetJson ({ blockJson ("cruncherrev", 2, 0.4, true) }));
        check (r.ok && r.warnings.isEmpty() && p.getChain() == juce::StringArray { "cruncher2" } && near (param (p, "cruncher2.volume"), 0.3f) && near (param (p, "cruncher2.drive"), 0.4f)
                   && near (param (p, "cruncher2.eq"), 0.7f) && near (param (p, "cruncher2.air"), 0.6f) && near (param (p, "cruncher2.headroom"), 2.0f) && param (p, "cruncher2.bypass") > 0.5f,
               "cruncherrev2 vira cruncher2, com os knobs, o Headroom e o bypass, sem aviso"_u);
        check (! p.getPresetJson().contains ("cruncherrev"), "ao salvar, grava como cruncher"_u);

        r = p.loadPresetJson (presetJson ({ blockJson ("cruncher", 1, 0.1), blockJson ("cruncherrev", 1, 0.8) }));
        const auto chain = p.getChain();
        check (r.ok && chain.size() == 2 && chain[0] == "cruncher1" && chain[1].startsWith ("cruncher") && chain[1] != "cruncher1" && near (param (p, "cruncher1.drive"), 0.1f) && near (param (p, chain[1] + ".drive"), 0.8f),
               "preset com os dois (a comparação A/B): o cruncher1 fica com o seu id e o Revised usa uma instância livre ("_u + chain.joinIntoString (",") + ")");

        {   // TBX-744: o Harmonizer saiu. O preset abre sem ele, com um aviso que diz por quê
            const auto old = p.loadPresetJson (R"({ "format": "timbrex", "version": 5, "chain": [ { "id": "harmonizer1", "type": "harmonizer", "params": { "voice1": 4 } }, { "id": "delay1", "type": "delay" } ],
                                                     "scenes": { "A": { "harmonizer1": { "bypass": false } }, "B": { "harmonizer1": { "bypass": true } } } })");
            check (old.ok && p.getChain() == juce::StringArray { "delay1" } && old.warnings.size() == 1 && old.warnings[0].contains ("Harmonizer was removed"), "preset com o Harmonizer: abre sem ele, e diz por quê ("_u + old.warnings.joinIntoString (" | ") + ")");

            // sessão de DAW: o host não recebe avisos, então o app guarda o que ficou de fora
            TimbrexProcessor daw;
            const juce::String state (R"({ "format": "timbrex", "version": 5, "chain": [ { "id": "harmonizer1", "type": "harmonizer", "params": { "voice1": 4 } }, { "id": "delay1", "type": "delay", "params": { "time": 432, "mix": 0.4 } } ],
                                           "scenes": { "A": { "harmonizer1": { "bypass": false } }, "B": { "harmonizer1": { "bypass": true }, "delay1": { "bypass": true, "params": { "mix": 0.7 } } } } })");
            daw.setStateInformation (state.toRawUTF8(), (int) state.getNumBytesAsUTF8());
            check (daw.getChain() == juce::StringArray { "delay1" } && near (param (daw, "delay1.time"), 432.0f) && near (param (daw, "delay1.mix"), 0.4f) && daw.getSkippedBlocks().contains ("Harmonizer was removed"),
                   "sessão com o Harmonizer: o resto abre igual, e o app sabe dizer o que faltou"_u);
            check (daw.apvts.getParameter ("harmonizer1.voice1") == nullptr && daw.apvts.getParameter ("pitch1.shift") != nullptr && daw.apvts.getParameter ("octaver1.down") != nullptr,
                   "automação: só os parâmetros do Harmonizer somem; Pitch e Octaver mantêm o ID"_u);
            daw.newPreset ({});
            check (daw.getSkippedBlocks().isEmpty(), "preset novo: nada ficou de fora"_u);
            check (daw.undo() && daw.getSkippedBlocks().isNotEmpty(), "desfazer o preset novo devolve também a marca"_u);
            const auto f = juce::File::createTempFile (".timbrex");
            check (daw.savePreset (f).isEmpty() && daw.getSkippedBlocks().isEmpty(), "depois de gravado, a marca some"_u);
            f.deleteFile();
        }

        juce::StringArray many;
        for (int n = 1; n <= 3; ++n) { many.add (blockJson ("cruncher", n, 0.1 * n)); many.add (blockJson ("cruncherrev", n, 0.5 + 0.1 * n)); }
        r = p.loadPresetJson (presetJson (many));
        check (r.ok && p.getChain().size() == 4 && r.warnings.size() == 2, "mais de 4 somados: os 4 primeiros que cabem abrem e os outros 2 são pulados com aviso ("_u + p.getChain().joinIntoString (",") + "; " + juce::String (r.warnings.size()) + " avisos)");

        const auto state = presetJson ({ blockJson ("cruncherrev", 1, 0.25) });
        TimbrexProcessor q;
        useTempSettings (q, tmp);
        q.setStateInformation (state.toRawUTF8(), (int) state.getNumBytesAsUTF8());
        check (q.getChain() == juce::StringArray { "cruncher1" } && near (param (q, "cruncher1.drive"), 0.25f), "sessão do host com o Revised: abre como Cruncher"_u);
    }

    // TBX-719: a chave de versão do Big Fuzz (Triangle / Ram's Head / Russian). Parâmetros novos (versionHint 3, padrão Russian): preset antigo ou sem a chave carrega como Russian.
    void testBigFuzzVersionParameter()
    {
        std::cout << "Big Fuzz: chave de versão no bloco, no preset e no estado (TBX-719)" << std::endl;
        constexpr double sr = 48000.0;
        constexpr int block = 128;
        TempDir tmp;

        TimbrexProcessor p;
        auto* version = dynamic_cast<juce::AudioParameterChoice*> (findParam (p, "bigfuzz1.version"));
        check (version != nullptr && version->choices == juce::StringArray { "Triangle", "Ram's Head", "Russian" } && version->getIndex() == 2 && version->getVersionHint() == 3
                   && version->getName (100) == "Big Fuzz 1: Version",
               "bigfuzz1.version: escolha {Triangle, Ram's Head, Russian}, padrão Russian, versionHint 3, nome \"Big Fuzz 1: Version\""_u);
        bool allNew = true;
        for (const char* id : { "bigfuzz1.sustain", "bigfuzz1.tone", "bigfuzz1.volume", "bigfuzz2.sustain", "bigfuzz2.version" })
            if (auto* q = dynamic_cast<juce::RangedAudioParameter*> (findParam (p, id)); q == nullptr || q->getVersionHint() != 3)
                allNew = false;
        check (allNew, "os parâmetros do Big Fuzz têm versionHint 3"_u);
        check (findParam (p, "bigfuzz1.sustain")->getName (100) == "Big Fuzz 1: Sustain" && findParam (p, "bigfuzz1.tone")->getName (100) == "Big Fuzz 1: Tone"
                   && findParam (p, "bigfuzz1.volume")->getName (100) == "Big Fuzz 1: Volume",
               "nomes dos knobs no host: Sustain, Tone e Volume"_u);

        auto makeFuzz = [&] (float versionIndex)
        {
            auto q = std::make_unique<TimbrexProcessor>();
            q->prepareToPlay (sr, block);
            for (const auto& b : q->getChain())
                q->removeBlock (b);
            setParam (*q, ParamIDs::outputGain, 0.0f);
            q->addBlock ("bigfuzz");
            setParam (*q, "bigfuzz1.sustain", 0.7f);
            setParam (*q, "bigfuzz1.tone", 0.5f);
            setParam (*q, "bigfuzz1.volume", 0.5f);
            setParam (*q, "bigfuzz1.version", versionIndex);
            return q;
        };
        const auto input = makeRichSignal ((int) sr, sr, 0.3, 0.0);
        auto settled = [&] (TimbrexProcessor& q) { renderProcessor (q, input, block); return renderProcessor (q, input, block)[0]; };
        auto maxDiff = [] (const std::vector<float>& x, const std::vector<float>& y)
        {
            float d = 0.0f;
            for (size_t i = 0; i < x.size(); ++i) d = juce::jmax (d, std::abs (x[i] - y[i]));
            return d;
        };
        std::vector<float> fixedOut[3];
        float peaks[3] {};
        for (int m = 0; m < 3; ++m)
        {
            auto q = makeFuzz ((float) m);
            fixedOut[m] = settled (*q);
            for (const float v : fixedOut[m]) peaks[m] = juce::jmax (peaks[m], std::abs (v));
        }
        std::cout << "    bloco: pico Triangle " << peaks[0] << ", Ram's Head " << peaks[1] << ", Russian " << peaks[2] << std::endl;
        check (allFinite (fixedOut[0]) && allFinite (fixedOut[1]) && allFinite (fixedOut[2]) && peaks[0] > 0.05f && peaks[1] > 0.05f && peaks[2] > 0.05f,
               "bloco: as três versões soam e saem finitas"_u);

        TimbrexProcessor a;
        useTempSettings (a, tmp);
        a.addBlock ("bigfuzz");
        setParam (a, "bigfuzz1.version", 0.0f);
        const auto text = a.getPresetJson();
        TimbrexProcessor b;
        useTempSettings (b, tmp);
        check (b.loadPresetJson (text).ok && near (param (b, "bigfuzz1.version"), 0.0f), "preset restaura a versão Triangle"_u);

        auto root = juce::JSON::parse (text);
        for (const auto& blk : *root["chain"].getArray())
            if (auto* params = blk["params"].getDynamicObject())
                params->removeProperty ("version");
        setParam (b, "bigfuzz1.version", 0.0f);
        check (b.loadPresetJson (juce::JSON::toString (root)).ok && near (param (b, "bigfuzz1.version"), 2.0f), "preset sem a versão: carrega como Russian"_u);

        juce::MemoryBlock saved;
        a.getStateInformation (saved);
        TimbrexProcessor c;
        c.setStateInformation (saved.getData(), (int) saved.getSize());
        check (near (param (c, "bigfuzz1.version"), 0.0f), "estado do host: ida e volta guarda a versão"_u);

        // desfazer: o arraste da chave (gesto) é um desfazer; automação do host (sem gesto) não entra no histórico
        {
            TimbrexProcessor u;
            useTempSettings (u, tmp);
            u.addBlock ("bigfuzz");
            u.getUndoManager().clearUndoHistory();
            auto* prm = u.apvts.getParameter ("bigfuzz1.version");
            prm->beginChangeGesture();
            prm->setValueNotifyingHost (prm->convertTo0to1 (1.0f));
            prm->endChangeGesture();
            check (u.canUndo() && near (param (u, "bigfuzz1.version"), 1.0f), "chave Ram's Head por gesto: pode desfazer"_u);
            u.undo();
            check (near (param (u, "bigfuzz1.version"), 2.0f) && ! u.canUndo() && u.canRedo(), "desfazer volta ao Russian"_u);
            u.redo();
            check (near (param (u, "bigfuzz1.version"), 1.0f) && ! u.canRedo(), "refazer volta ao Ram's Head"_u);
            u.undo();
            u.getUndoManager().clearUndoHistory();
            automate (u, "bigfuzz1.version", 0.0f);   // automação do host
            check (near (param (u, "bigfuzz1.version"), 0.0f) && ! u.canUndo(), "automação da chave não entra no histórico"_u);
        }

        // automação: o host troca a chave com o áudio rodando; depois da rampa de 50 ms e de 2 s o som é o da versão fixa (dentro de 2 % do pico), nos dois sentidos
        {
            auto moving = makeFuzz (2.0f);
            settled (*moving);
            float worstErr = 0.0f, apart = 1.0e9f;
            for (const auto& [from, to] : { std::pair { 2, 0 }, { 0, 1 }, { 1, 2 } })
            {
                setParam (*moving, "bigfuzz1.version", (float) to);
                const auto y = settled (*moving);
                worstErr = juce::jmax (worstErr, maxDiff (y, fixedOut[to]) / peaks[to]);
                apart = juce::jmin (apart, maxDiff (fixedOut[from], fixedOut[to]) / peaks[to]);
            }
            std::cout << "    automação da chave: erro máx. " << worstErr << " do pico; versões vizinhas diferem em pelo menos " << apart << std::endl;
            check (worstErr < 0.02f && apart > 5.0f * worstErr, "automação da chave com o áudio rodando: termina igual à versão fixa (Russian -> Triangle -> Ram's Head -> Russian)"_u);
        }
    }

    // TBX-713: o primeiro amp modelado, no bloco, no preset, nas cenas e no desfazer. O circuito em si é do TimbrexAmpTests.
    /** Um amp modelado no bloco. `knobs` = os do amp original, na ordem dele; `extras` = as chaves; `base` = o que precisa estar ligado para todo knob ter efeito. */
    void testModeledAmp (const juce::String& type, const juce::String& label, const juce::StringArray& knobs, const juce::StringArray& extras = {}, const char* base = "")
    {
        const auto id = type + "1";
        std::cout << label << " no bloco: Output, preset, cenas, desfazer (TBX-713)" << std::endl;
        TempDir tmp;
        const auto input = makeRichSignal (48000, 48000.0, 0.3, 0.0);
        const auto settled = [&] (TimbrexProcessor& q) { renderProcessor (q, input, 128); return renderProcessor (q, input, 128)[0]; };
        const auto difference = [] (const std::vector<float>& x, const std::vector<float>& y, float scale)
        {
            float d = 0.0f, peak = 0.0f;
            for (size_t i = 0; i < x.size(); ++i) { d = juce::jmax (d, std::abs (x[i] - scale * y[i])); peak = juce::jmax (peak, std::abs (x[i])); }
            return d / peak;
        };

        TimbrexProcessor plain;
        juce::StringArray names;
        for (auto* q : plain.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (q); ranged != nullptr && ranged->paramID.startsWith (id + "."))
                names.add (ranged->getName (100));
        juce::StringArray want { label + " 1: Bypass" };
        for (const auto& k : knobs) want.add (label + " 1: " + k);
        want.add (label + " 1: Output");
        for (const auto& e : extras) want.add (label + " 1: " + e);
        check (names == want, "os knobs do canal original e o Output do Timbrex, nesta ordem"_u);

        const auto params = [&] (const char* values) { return sceneBlock (type.toRawUTF8(), values); };
        {   // o Output só muda o nível: a saturação é a mesma. O Volume, não
            auto zero = sceneProcessor ({ params (R"("volume": 0.8, "gain": -10)") }), down = sceneProcessor ({ params (R"("volume": 0.8, "gain": -22)") }), less = sceneProcessor ({ params (R"("volume": 0.05, "gain": -10)") });   // longe do limitador de saída
            const auto a = settled (*zero), b = settled (*down), c = settled (*less);
            check (difference (a, b, juce::Decibels::decibelsToGain (12.0f)) < 1.0e-4f, "Output 12 dB abaixo: a mesma forma de onda, só o nível muda"_u);
            check (rms (c) < 0.8f * rms (a) && difference (a, c, rms (a) / rms (c)) > 0.05f, "Volume mais baixo: também satura menos (nível "_u + juce::String (rms (c) / rms (a), 2) + "x, forma " + juce::String (difference (a, c, rms (a) / rms (c)), 2) + " diferente)");
        }
        {
            auto p = sceneProcessor ({ params (R"("volume": 0.7, "treble": 0.2, "bass": 0.9, "gain": 3.5)") });
            TimbrexProcessor q;
            useTempSettings (q, tmp);
            check (q.loadPresetJson (p->getPresetJson()).ok && near (param (q, id + ".volume"), 0.7f) && near (param (q, id + ".treble"), 0.2f) && near (param (q, id + ".bass"), 0.9f)
                       && near (param (q, id + ".gain"), 3.5f), "preset: ida e volta dos quatro valores"_u);
            juce::MemoryBlock saved;
            p->getStateInformation (saved);
            TimbrexProcessor host;
            host.setStateInformation (saved.getData(), (int) saved.getSize());
            check (host.getChain() == juce::StringArray { id } && near (param (host, id + ".volume"), 0.7f), "sessão da DAW: ida e volta"_u);
        }
        {   // cada knob do original chega ao circuito, e volta do preset
            juce::StringArray dead;
            for (const auto& k : knobs)
            {
                const auto knob = id + "." + k.toLowerCase();
                std::array<std::vector<float>, 2> y;
                for (size_t n = 0; n < 2; ++n)
                {
                    auto p = sceneProcessor ({ params (base) });
                    setParam (*p, knob, n == 0 ? 0.1f : 0.9f);
                    TimbrexProcessor q;
                    useTempSettings (q, tmp);
                    if (! q.loadPresetJson (p->getPresetJson()).ok || ! near (param (q, knob), n == 0 ? 0.1f : 0.9f)) dead.add (k + " (preset)");
                    y[n] = settled (*p);
                }
                if (difference (y[1], y[0], 1.0f) < 0.05f) dead.add (k);
            }
            check (dead.isEmpty(), "cada knob muda o som e volta do preset "_u + dead.joinIntoString (", "));
        }
        {   // cada cena com o seu amp: limpo na A, saturado na B
            auto p = sceneProcessor ({ params (R"("volume": 0.3)") });
            const auto clean = settled (*p);
            p->selectScene (1);
            for (const auto& [knobId, value] : { std::pair { id + ".volume", 0.9f }, { id + ".gain", -4.0f } })   // por gesto, como na interface: é o que entra na cena
            {
                auto* knob = p->apvts.getParameter (knobId);
                knob->beginChangeGesture();
                knob->setValueNotifyingHost (knob->convertTo0to1 (value));
                knob->endChangeGesture();
            }
            const auto driven = settled (*p);
            const int latency = p->getLatencySamples();
            p->selectScene (0);
            const auto back = settled (*p);
            check (near (param (*p, id + ".volume"), 0.3f) && difference (clean, back, 1.0f) < 0.02f, "cena A: volta ao som limpo"_u);
            p->selectScene (1);
            check (near (param (*p, id + ".volume"), 0.9f) && near (param (*p, id + ".gain"), -4.0f) && difference (driven, settled (*p), 1.0f) < 0.02f && p->getLatencySamples() == latency,
                   "cena B: volta ao saturado, com o Output dela e a mesma latência"_u);
        }
        {
            TimbrexProcessor u;
            useTempSettings (u, tmp);
            u.addBlock (type);
            u.getUndoManager().clearUndoHistory();
            auto* volume = u.apvts.getParameter (id + ".volume");
            const float start = param (u, id + ".volume");
            volume->beginChangeGesture();
            volume->setValueNotifyingHost (0.9f);
            volume->endChangeGesture();
            u.undo();
            check (near (param (u, id + ".volume"), start) && u.canRedo(), "desfazer devolve o Volume"_u);
            automate (u, id + ".treble", 0.8f);
            check (near (param (u, id + ".treble"), 0.8f), "automação do host pelo id"_u);
            check (u.replaceBlock (id, "amp") == "amp2" && u.replaceBlock ("amp2", type) == id, "Change Model entre o Amp de captura e o "_u + label);
        }
    }

    // As quatro chaves do Albus: cada uma muda o som, volta do preset e da sessão, é da cena, e trocar tocando não estala nem muda a latência
    void testAlbusSwitches()
    {
        std::cout << "Albus: Voice, Deep, Bright e o canal overdrive no preset, nas cenas e na automação (TBX-713)"_u << std::endl;
        TempDir tmp;
        const auto input = makeRichSignal (48000, 48000.0, 0.1, 0.0);
        const auto settled = [&] (TimbrexProcessor& q) { renderProcessor (q, input, 128); return renderProcessor (q, input, 128)[0]; };
        const auto difference = [] (const std::vector<float>& x, const std::vector<float>& y)
        {
            float d = 0.0f, peak = 0.0f;
            for (size_t n = 0; n < x.size(); ++n) { d = juce::jmax (d, std::abs (x[n] - y[n])); peak = juce::jmax (peak, std::abs (x[n])); }
            return d / peak;
        };
        const auto amp = [&] (const juce::String& values) { return sceneProcessor ({ sceneBlock ("albus", values.toRawUTF8()) }); };
        auto plain = amp ("");
        const auto clean = settled (*plain);
        const int latency = plain->getLatencySamples();
        auto* voice = dynamic_cast<juce::AudioParameterChoice*> (findParam (*plain, "albus1.voice"));
        check (voice != nullptr && voice->choices == juce::StringArray { "Rock", "Jazz", "PAB" } && voice->getIndex() == 0 && near (param (*plain, "albus1.odon"), 0.0f),
               "Rock, Jazz e PAB; começa em Rock, no canal limpo"_u);
        {   // o padrão põe os dois canais e os três amps em nível parecido
            auto driven = amp (R"("odon": 1)");
            auto dreamer = sceneProcessor ({ sceneBlock ("dreamer", "") });
            const float od = juce::Decibels::gainToDecibels (rms (settled (*driven)) / rms (clean)), other = juce::Decibels::gainToDecibels (rms (clean) / rms (settled (*dreamer)));
            check (std::abs (od) < 6.0f && std::abs (other) < 6.0f, "nível de saída no padrão: overdrive a "_u + juce::String (od, 1) + " dB do limpo; limpo a " + juce::String (other, 1) + " dB do Dreamer");
        }
        {   // cada parâmetro chega ao controle dele: o bloco soa como o circuito com os mesmos ajustes, todos diferentes entre si
            juce::StringArray wrong;
            for (int voiceIndex = 0; voiceIndex < 3; ++voiceIndex)
                for (const bool deep : { false, true })
                {
                    auto p = amp (R"("volume": 0.55, "treble": 0.7, "middle": 0.35, "bass": 0.8, "overdrive": 0.45, "ratio": 0.25, "master": 0.5, "presence": 0.9, "odon": 1, "voice": )" + juce::String (voiceIndex)
                                  + R"(, "deep": )" + juce::String ((int) deep) + R"(, "bright": )" + juce::String ((int) ! deep));
                    const auto y = settled (*p);
                    Albus direct;
                    direct.setVolume (0.55f); direct.setTreble (0.7f); direct.setMiddle (0.35f); direct.setBass (0.8f); direct.setOverdrive (0.45f); direct.setRatio (0.25f); direct.setMaster (0.5f);
                    direct.setPresence (0.9f); direct.setOverdriveOn (true); direct.setVoice ((Albus::Voice) voiceIndex); direct.setDeep (deep); direct.setBright (! deep);
                    direct.prepare ({ 48000.0, 128, 1 });
                    std::vector<float> x;
                    for (int pass = 0; pass < 2; ++pass)
                    {
                        x = input;
                        for (size_t at = 0; at + 128 <= x.size(); at += 128)
                        {
                            float* channel[] { x.data() + at };
                            juce::dsp::AudioBlock<float> audio (channel, 1, 128);
                            direct.process (juce::dsp::ProcessContextReplacing<float> (audio));
                        }
                    }
                    const size_t n = x.size() / 128 * 128;
                    double xy = 0.0, xx = 0.0, d = 0.0, e = 0.0;   // o ganho de saída não importa aqui
                    for (size_t k = 0; k < n; ++k) { xy += (double) x[k] * y[k]; xx += (double) x[k] * x[k]; }
                    for (size_t k = 0; k < n; ++k) { d += juce::square (x[k] * xy / xx - y[k]); e += juce::square ((double) y[k]); }
                    if (d > 1.0e-4 * e) wrong.add (juce::String (voiceIndex) + (deep ? " Deep " : " Bright ") + juce::String (10.0 * std::log10 (d / e), 0) + " dB");
                }
            check (wrong.isEmpty(), "cada parâmetro chega ao controle dele: o bloco soa como o circuito com os mesmos ajustes "_u + wrong.joinIntoString (", "));
        }
        struct Turn { const char* knob; float value; const char* name; };
        for (const auto& t : { Turn { "voice", 1.0f, "Jazz" }, { "voice", 2.0f, "PAB" }, { "deep", 1.0f, "Deep" }, { "bright", 1.0f, "Bright" }, { "odon", 1.0f, "Overdrive" } })
        {
            const auto knob = juce::String ("albus1.") + t.knob;
            auto p = amp (juce::String ("\"") + t.knob + "\": " + juce::String (t.value));
            const auto changed = settled (*p);
            TimbrexProcessor q;
            useTempSettings (q, tmp);
            juce::MemoryBlock saved;
            p->getStateInformation (saved);
            TimbrexProcessor host;
            host.setStateInformation (saved.getData(), (int) saved.getSize());
            const bool stored = q.loadPresetJson (p->getPresetJson()).ok && near (param (q, knob), t.value) && near (param (host, knob), t.value);

            auto s = amp ("");   // na cena B, por gesto; a A continua no limpo
            s->selectScene (1);
            auto* ranged = s->apvts.getParameter (knob);
            ranged->beginChangeGesture();
            ranged->setValueNotifyingHost (ranged->convertTo0to1 (t.value));
            ranged->endChangeGesture();
            s->selectScene (0);
            const bool a = near (param (*s, knob), 0.0f);
            s->selectScene (1);
            const bool scenes = a && near (param (*s, knob), t.value) && s->getLatencySamples() == latency;

            auto live = amp ("");   // tocando, pela automação
            renderProcessor (*live, input, 128);
            const int half = 24000 / 128 * 128;
            auto y = renderProcessor (*live, { input.begin(), input.begin() + half }, 128)[0];
            automate (*live, knob, t.value);
            const auto after = renderProcessor (*live, { input.begin() + half, input.end() }, 128)[0];
            y.insert (y.end(), after.begin(), after.end());
            const float step = maxStep (y, half - 4, half + 9600) / juce::jmax (maxStep (clean, half - 4, half + 9600), maxStep (changed, half - 4, half + 9600));
            check (difference (clean, changed) > 0.05f && stored && scenes && near (param (*live, knob), t.value) && step < 1.2f,
                   juce::String (t.name) + ": muda o som, volta do preset e da sessão, é da cena; tocando, maior salto "_u + juce::String (step, 2) + "x o do regime");
        }
    }

    // A chave Bright / Dark do Vocare: a ligação do capacitor de 100 pF em que as folhas de fábrica discordam
    void testVocareMode()
    {
        std::cout << "Vocare: chave Bright / Dark no preset, nas cenas, na automação e no desfazer (TBX-713)"_u << std::endl;
        TempDir tmp;
        const auto params = [] (const char* values) { return sceneBlock ("vocare", values); };
        const auto input = makeRichSignal (48000, 48000.0, 0.1, 0.0);
        const auto settled = [&] (TimbrexProcessor& q) { renderProcessor (q, input, 128); return renderProcessor (q, input, 128)[0]; };
        const auto turn = [] (TimbrexProcessor& q, float value) { auto* m = q.apvts.getParameter ("vocare1.mode"); m->beginChangeGesture(); m->setValueNotifyingHost (value); m->endChangeGesture(); };
        const auto treble = [] (const std::vector<float>& y)   // a energia da diferença entre amostras: sobe com os agudos
        {
            double e = 0.0, all = 0.0;
            for (size_t i = 1; i < y.size(); ++i) { e += juce::square ((double) y[i] - y[i - 1]); all += juce::square ((double) y[i]); }
            return 10.0 * std::log10 (e / all);
        };

        auto bright = sceneProcessor ({ params (R"("volume": 0.3)") }), dark = sceneProcessor ({ params (R"("volume": 0.3, "mode": 1)") });
        auto* mode = dynamic_cast<juce::AudioParameterChoice*> (findParam (*bright, "vocare1.mode"));
        check (mode != nullptr && mode->choices == juce::StringArray { "Bright", "Dark" } && mode->getIndex() == 0, "Bright e Dark, com Bright de padrão"_u);
        const auto b = settled (*bright), d = settled (*dark);
        check (treble (d) < treble (b) - 0.3, "Dark tem menos agudo que Bright ("_u + juce::String (treble (d) - treble (b), 2) + " dB)");
        check (std::abs (juce::Decibels::gainToDecibels (rms (d) / rms (b))) < 1.0f, "e quase o mesmo volume ("_u + juce::String (juce::Decibels::gainToDecibels (rms (d) / rms (b)), 2) + " dB)");
        {
            TimbrexProcessor q;
            useTempSettings (q, tmp);
            juce::MemoryBlock saved;
            dark->getStateInformation (saved);
            TimbrexProcessor host;
            host.setStateInformation (saved.getData(), (int) saved.getSize());
            check (q.loadPresetJson (dark->getPresetJson()).ok && near (param (q, "vocare1.mode"), 1.0f) && near (param (host, "vocare1.mode"), 1.0f), "o modo volta do preset e da sessão da DAW"_u);
        }
        {   // Bright na A, Dark na B; e o preset guarda os dois
            auto p = sceneProcessor ({ params (R"("volume": 0.3)") });
            p->selectScene (1);
            turn (*p, 1.0f);
            p->selectScene (0);
            const bool a = near (param (*p, "vocare1.mode"), 0.0f);
            TimbrexProcessor q;
            useTempSettings (q, tmp);
            q.loadPresetJson (p->getPresetJson());
            const bool savedA = near (param (q, "vocare1.mode"), 0.0f);
            q.selectScene (1);
            check (a && savedA && near (param (q, "vocare1.mode"), 1.0f), "cada cena com o seu modo, também depois de salvar"_u);
            q.getUndoManager().clearUndoHistory();
            turn (q, 0.0f);
            q.undo();
            check (near (param (q, "vocare1.mode"), 1.0f) && q.canRedo(), "desfazer devolve o modo"_u);
        }
        for (const bool toDark : { true, false })   // tocando, pela automação: sem estalo, e o volume nunca sai de entre os dois modos
        {
            const auto fixed = [&] (bool isDark) { auto p = sceneProcessor ({ params (isDark ? R"("volume": 0.4, "treble": 0.9, "mode": 1)" : R"("volume": 0.4, "treble": 0.9)") }); return settled (*p); };
            const auto from = fixed (! toDark), to = fixed (toDark);
            auto p = sceneProcessor ({ params (toDark ? R"("volume": 0.4, "treble": 0.9)" : R"("volume": 0.4, "treble": 0.9, "mode": 1)") });
            renderProcessor (*p, input, 128);
            std::vector<float> y;
            const int half = 24000 / 128 * 128;
            const auto one = renderProcessor (*p, { input.begin(), input.begin() + half }, 128)[0];
            automate (*p, "vocare1.mode", toDark ? 1.0f : 0.0f);
            const auto two = renderProcessor (*p, { input.begin() + half, input.end() }, 128)[0];
            y.insert (y.end(), one.begin(), one.end());
            y.insert (y.end(), two.begin(), two.end());
            const float step = maxStep (y, half - 4, half + 9600) / juce::jmax (maxStep (from, half - 4, half + 9600), maxStep (to, half - 4, half + 9600));
            double jump = 0.0;
            for (int at = half - 480; at + 480 < half + 9600; at += 240)
            {
                const auto level = [&] (const std::vector<float>& z) { double e = 0.0; for (int i = at; i < at + 480; ++i) e += juce::square ((double) z[(size_t) i]); return 10.0 * std::log10 (e + 1.0e-12); };
                const double now = level (y), lo = std::min (level (from), level (to)), hi = std::max (level (from), level (to));
                jump = std::max ({ jump, now - hi, lo - now });
            }
            check (step < 1.1f && jump < 0.5, juce::String (toDark ? "Bright -> Dark" : "Dark -> Bright") + " tocando: maior salto "_u + juce::String (step, 2) + "x o do regime; o volume sai no máximo "_u + juce::String (jump, 2) + " dB do intervalo entre os dois");
        }
    }

    // TBX-751: o gabinete de referência no bloco, no preset, nas cenas, na automação e no desfazer. A convolução em si é do TimbrexCabTests.
    void testDreamerCab()
    {
        std::cout << "Dreamer Cab no bloco: 28 medidas, preset, cenas, automação, desfazer (TBX-751)"_u << std::endl;
        TempDir tmp;
        const auto cab = [] (const juce::String& values) { return sceneBlock ("dreamercab", values); };
        const auto input = makeRichSignal (24000, 48000.0, 0.3, 0.0);
        const auto settled = [&] (TimbrexProcessor& q) { renderProcessor (q, input, 128); return renderProcessor (q, input, 128)[0]; };
        const auto difference = [] (const std::vector<float>& x, const std::vector<float>& y)
        {
            float d = 0.0f, peak = 0.0f;
            for (size_t i = 0; i < x.size(); ++i) { d = juce::jmax (d, std::abs (x[i] - y[i])); peak = juce::jmax (peak, std::abs (x[i])); }
            return d / peak;
        };
        const auto turn = [] (TimbrexProcessor& q, const juce::String& id, float value)   // um gesto, como na interface
        {
            auto* p = q.apvts.getParameter (id);
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (value));
            p->endChangeGesture();
        };

        TimbrexProcessor plain;
        auto* setup = dynamic_cast<juce::AudioParameterChoice*> (findParam (plain, "dreamercab1.setup"));
        // A lista fica congelada: a DAW guarda a automação como fração dela. Se este teste falhar, não o atualize: medidas novas vão para outro parâmetro.
        const juce::String frozen = "SM57 - Cap|SM57 - Cap Edge|SM57 - Cone|SM57 - Cone Edge|i5 - Cap|i5 - Cap Edge|i5 - Cone|i5 - Cone Edge|"
                                    "MD421 - Cap|MD421 - Cap Edge|MD421 - Cone|MD421 - Cone Edge|SM7B - Cap|SM7B - Cap Edge|SM7B - Cone|SM7B - Cone Edge|SM94 - Cap|SM94 - Cap Edge|SM94 - Cone|SM94 - Cone Edge|"
                                    "C414 - Cap|C414 - Cap Edge|C414 - Cone|C414 - Cone Edge|R121 - Cap|R121 - Cap Edge|R121 - Cone|R121 - Cone Edge";
        check (setup != nullptr && setup->choices.joinIntoString ("|") == frozen && setup->getIndex() == 1, "as 28 combinações, na ordem congelada, com SM57 - Cap Edge de padrão"_u);

        {   // cada valor soa como a medida dele, e não há dois iguais; o valor sobrevive ao preset e à sessão
            juce::StringArray bad;
            std::vector<std::vector<float>> heard;
            for (int i = 0; i < 28; ++i)
            {
                auto p = sceneProcessor ({ cab (juce::String (R"("setup": )") + juce::String (i)) });
                heard.push_back (settled (*p));
                TimbrexProcessor q;
                useTempSettings (q, tmp);
                juce::MemoryBlock saved;
                p->getStateInformation (saved);
                TimbrexProcessor host;
                host.setStateInformation (saved.getData(), (int) saved.getSize());
                if (! q.loadPresetJson (p->getPresetJson()).ok || ! near (param (q, "dreamercab1.setup"), (float) i) || ! near (param (host, "dreamercab1.setup"), (float) i))
                    bad.add (juce::String (i));
                for (int k = 0; k < i; ++k)
                    if (difference (heard[(size_t) i], heard[(size_t) k]) < 0.01f)
                        bad.add (juce::String (i) + "=" + juce::String (k));
            }
            check (bad.isEmpty(), "as 28 soam diferentes entre si e voltam iguais do preset e da sessão "_u + bad.joinIntoString (", "));
            auto p = sceneProcessor ({ cab (R"("setup": 5)") });
            bool exact = true;
            for (const int i : { 27, 0, 20, 4 })
            {
                automate (*p, "dreamercab1.setup", (float) i);   // a DAW, pelo id
                exact = exact && difference (heard[(size_t) i], settled (*p)) < 1.0e-4f;
            }
            check (exact && ! p->canUndo(), "automação: cada valor leva ao som da sua medida, sem entrar no desfazer"_u);
        }
        {   // qualquer amp antes dele, e o Dreamer com o Cab comum
            const auto ir = makeTestIr();
            auto a = sceneProcessor ({ sceneBlock ("dreamer", ""), cab ("") }), b = sceneProcessor ({ sceneBlock ("dreamer", ""), sceneBlock ("cab", "") }), c = sceneProcessor ({ sceneBlock ("yellowdist", ""), cab ("") });
            check (b->loadBlockFile ("cab1", ir).isEmpty() && rms (settled (*a)) > 0.01f && rms (settled (*b)) > 0.01f && rms (settled (*c)) > 0.001f, "Dreamer com ele e com o Cab comum; e ele depois de outro bloco"_u);
        }
        {   // cortes e Volume: a mesma conta do Cab
            auto base = sceneProcessor ({ cab ("") }), low = sceneProcessor ({ cab (R"("gain": -6)") });
            const auto x = settled (*base), y = settled (*low);
            check (std::abs (juce::Decibels::gainToDecibels (rms (y) / rms (x)) + 6.0f) < 0.05f, "Volume em -6 dB"_u);
            const auto toned = [&] (const char* values, double hz)
            {
                const auto level = [&] (const juce::String& v) { auto p = sceneProcessor ({ cab (v) }); const auto s = makeSine (48000, 48000.0, hz, 0.2); renderProcessor (*p, s, 128); return rms (renderProcessor (*p, s, 128)[0]); };
                return juce::Decibels::gainToDecibels (level (values) / level (""));
            };
            check (std::abs (toned (R"("lowcut": 200)", 200.0) + 3.0f) < 0.5f && std::abs (toned (R"("highcut": 3000)", 3000.0) + 3.0f) < 0.5f, "Low Cut e High Cut: -3 dB na frequência escolhida"_u);
            TimbrexProcessor q;
            useTempSettings (q, tmp);
            const auto id = q.addBlock ("dreamercab");
            setParam (q, id + ".lowcut", 90.0f); setParam (q, id + ".highcut", 6000.0f); setParam (q, id + ".gain", 2.0f);
            const auto swapped = q.replaceBlock (id, "cab");
            check (near (param (q, swapped + ".lowcut"), 90.0f) && near (param (q, swapped + ".highcut"), 6000.0f) && near (param (q, swapped + ".gain"), 2.0f), "Change Model para o Cab leva os cortes e o Volume"_u);
        }
        {   // um microfone por cena, com um amp antes
            auto p = sceneProcessor ({ sceneBlock ("dreamer", R"("volume": 0.4)"), cab (R"("setup": 1)") });
            const auto first = settled (*p);
            p->selectScene (1);
            turn (*p, "dreamercab1.setup", 21.0f);
            turn (*p, "dreamercab1.lowcut", 120.0f);
            const auto second = settled (*p);
            p->selectScene (0);
            const auto back = settled (*p);
            p->selectScene (1);
            check (near (param (*p, "dreamercab1.setup"), 21.0f) && difference (first, back) < 0.02f && difference (second, settled (*p)) < 0.02f && difference (first, second) > 0.1f, "cada cena volta ao seu microfone e aos seus cortes"_u);
            TimbrexProcessor q;
            useTempSettings (q, tmp);
            q.loadPresetJson (p->getPresetJson());
            check (q.getScene() == 1 && near (param (q, "dreamercab1.setup"), 21.0f), "o preset abre na cena salva, com o microfone dela"_u);
            q.selectScene (0);
            check (near (param (q, "dreamercab1.setup"), 1.0f), "e a outra cena traz o seu"_u);
            q.getUndoManager().clearUndoHistory();
            turn (q, "dreamercab1.setup", 12.0f);
            q.undo();
            check (near (param (q, "dreamercab1.setup"), 1.0f) && q.canRedo(), "desfazer devolve o microfone"_u);
        }
    }

    // TBX-753: o Vocare Cab no bloco, com a ordem que presets e automação passam a guardar.
    void testVocareCab()
    {
        std::cout << "Vocare Cab no bloco: 11 captações, Regular/EQ e estado (TBX-753)"_u << std::endl;
        TimbrexProcessor plain;
        auto* setup = dynamic_cast<juce::AudioParameterChoice*> (findParam (plain, "vocarecab1.setup"));
        auto* voicing = dynamic_cast<juce::AudioParameterChoice*> (findParam (plain, "vocarecab1.voicing"));
        const juce::String frozen = "SM57|121|160|SR25|TF51|121 + 57|121 + SR25|121 + TF51|160 + 57|160 + SR25|160 + TF51";
        check (setup != nullptr && setup->choices.joinIntoString ("|") == frozen && setup->getIndex() == 0,
               "as 11 captações na ordem congelada, com SM57 de padrão"_u);
        check (voicing != nullptr && voicing->choices == juce::StringArray { "Regular", "EQ" } && voicing->getIndex() == 0,
               "Regular e EQ na ordem congelada, com Regular de padrão"_u);

        const auto block = [] (const juce::String& values) { return sceneBlock ("vocarecab", values); };
        const auto input = makeRichSignal (24000, 48000.0, 0.3, 0.0);
        const auto heard = [&] (TimbrexProcessor& p) { renderProcessor (p, input, 128); return renderProcessor (p, input, 128)[0]; };
        const auto difference = [] (const std::vector<float>& a, const std::vector<float>& b)
        {
            double d = 0.0, e = 0.0;
            for (size_t i = 0; i < a.size(); ++i) { d += juce::square ((double) a[i] - b[i]); e += juce::square ((double) a[i]); }
            return d / juce::jmax (e, 1.0e-20);
        };

        auto regular = sceneProcessor ({ block (R"("setup": 6, "voicing": 0)") });
        auto eq = sceneProcessor ({ block (R"("setup": 6, "voicing": 1)") });
        check (difference (heard (*regular), heard (*eq)) > 1.0e-4, "Regular e EQ da mesma captação mudam o som"_u);

        juce::StringArray wrong;   // cada par de escolhas soa como a IR dele: vc(2 x captação + voicing)
        for (int i = 0; i < 22; ++i)
        {
            auto p = sceneProcessor ({ block (juce::String (R"("setup": )") + juce::String (i / 2) + R"(, "voicing": )" + juce::String (i % 2)) });
            const auto y = heard (*p);
            VocareCab direct;
            direct.prepare (48000.0);
            direct.setSetup (i);
            auto x = input;
            direct.process (x.data(), (int) x.size());
            x = input;
            direct.process (x.data(), (int) x.size());
            double xy = 0.0, xx = 0.0;   // o ganho de saída não importa aqui
            for (size_t k = 0; k < x.size(); ++k) { xy += (double) x[k] * y[k]; xx += (double) x[k] * x[k]; }
            for (auto& v : x) v *= (float) (xy / xx);
            if (difference (x, y) > 1.0e-6) wrong.add (juce::String (i));
        }
        check (wrong.isEmpty(), "cada captação e voicing toca a sua IR "_u + wrong.joinIntoString (", "));

        TimbrexProcessor fromPreset;
        check (fromPreset.loadPresetJson (eq->getPresetJson()).ok && near (param (fromPreset, "vocarecab1.setup"), 6.0f)
                   && near (param (fromPreset, "vocarecab1.voicing"), 1.0f),
               "setup e voicing voltam do preset"_u);
        juce::MemoryBlock state;
        eq->getStateInformation (state);
        TimbrexProcessor fromHost;
        fromHost.setStateInformation (state.getData(), (int) state.getSize());
        check (near (param (fromHost, "vocarecab1.setup"), 6.0f) && near (param (fromHost, "vocarecab1.voicing"), 1.0f),
               "setup e voicing voltam da sessão do host"_u);

        auto perScene = sceneProcessor ({ block (R"("setup": 0, "voicing": 0)") });
        perScene->selectScene (1);
        setParam (*perScene, "vocarecab1.setup", 10.0f);
        setParam (*perScene, "vocarecab1.voicing", 1.0f);
        perScene->selectScene (0);
        const bool sceneA = near (param (*perScene, "vocarecab1.setup"), 0.0f) && near (param (*perScene, "vocarecab1.voicing"), 0.0f);
        perScene->selectScene (1);
        check (sceneA && near (param (*perScene, "vocarecab1.setup"), 10.0f) && near (param (*perScene, "vocarecab1.voicing"), 1.0f),
               "cada cena guarda a sua captação e o seu voicing"_u);

        fromPreset.getUndoManager().clearUndoHistory();
        auto* setupParam = fromPreset.apvts.getParameter ("vocarecab1.setup");
        setupParam->beginChangeGesture();
        setupParam->setValueNotifyingHost (setupParam->convertTo0to1 (2.0f));
        setupParam->endChangeGesture();
        fromPreset.undo();
        check (near (param (fromPreset, "vocarecab1.setup"), 6.0f) && fromPreset.canRedo(), "desfazer devolve a captação"_u);
        automate (fromPreset, "vocarecab1.setup", 4.0f);
        automate (fromPreset, "vocarecab1.voicing", 0.0f);
        check (near (param (fromPreset, "vocarecab1.setup"), 4.0f) && near (param (fromPreset, "vocarecab1.voicing"), 0.0f),
               "automação pelo id troca captação e voicing"_u);

        TimbrexProcessor swap;
        const auto id = swap.addBlock ("vocarecab");
        setParam (swap, id + ".lowcut", 90.0f); setParam (swap, id + ".highcut", 6000.0f); setParam (swap, id + ".gain", 2.0f);
        const auto changed = swap.replaceBlock (id, "dreamercab");
        check (near (param (swap, changed + ".lowcut"), 90.0f) && near (param (swap, changed + ".highcut"), 6000.0f) && near (param (swap, changed + ".gain"), 2.0f),
               "Change Model para o Dreamer Cab leva os cortes e o Volume"_u);
    }

    void testAlbusCab()
    {
        std::cout << "Albus Cab no bloco: quatro opções, preset, cenas, automação e desfazer (TBX-754)"_u << std::endl;
        TimbrexProcessor plain;
        auto* setup = dynamic_cast<juce::AudioParameterChoice*> (findParam (plain, "albuscab1.setup"));
        check (setup != nullptr && setup->choices.joinIntoString ("|") == "G12-65 - e906|EVM12L - SM57|EVM12L - N22|EVM12L - Both mics" && setup->getIndex() == 0,
               "as quatro na ordem congelada, com o G12-65 de padrão"_u);
        const auto input = makeRichSignal (24000, 48000.0, 0.3, 0.0);
        const auto heard = [&] (TimbrexProcessor& p) { renderProcessor (p, input, 128); return renderProcessor (p, input, 128)[0]; };
        juce::StringArray wrong;   // cada valor soa como a IR dele, e volta do preset e da sessão
        for (int i = 0; i < 4; ++i)
        {
            auto p = sceneProcessor ({ sceneBlock ("albuscab", (juce::String (R"("setup": )") + juce::String (i)).toRawUTF8()) });
            const auto y = heard (*p);
            AlbusCab direct;
            direct.prepare (48000.0);
            direct.setSetup (i);
            auto x = input;
            direct.process (x.data(), (int) x.size());
            x = input;
            direct.process (x.data(), (int) x.size());
            double xy = 0.0, xx = 0.0, d = 0.0, e = 0.0;   // o ganho de saída não importa aqui
            for (size_t k = 0; k < x.size(); ++k) { xy += (double) x[k] * y[k]; xx += (double) x[k] * x[k]; }
            for (size_t k = 0; k < x.size(); ++k) { d += juce::square (x[k] * xy / xx - y[k]); e += juce::square ((double) y[k]); }
            TimbrexProcessor fromPreset, fromHost;
            juce::MemoryBlock state;
            p->getStateInformation (state);
            fromHost.setStateInformation (state.getData(), (int) state.getSize());
            if (d > 1.0e-6 * e || ! fromPreset.loadPresetJson (p->getPresetJson()).ok || ! near (param (fromPreset, "albuscab1.setup"), (float) i) || ! near (param (fromHost, "albuscab1.setup"), (float) i))
                wrong.add (juce::String (i));
        }
        check (wrong.isEmpty(), "cada opção toca a sua IR e volta do preset e da sessão "_u + wrong.joinIntoString (", "));

        auto s = sceneProcessor ({ sceneBlock ("albuscab", "") });
        s->selectScene (1);
        auto* ranged = s->apvts.getParameter ("albuscab1.setup");
        ranged->beginChangeGesture();
        ranged->setValueNotifyingHost (1.0f);
        ranged->endChangeGesture();
        s->selectScene (0);
        const bool a = near (param (*s, "albuscab1.setup"), 0.0f);
        s->selectScene (1);
        check (a && near (param (*s, "albuscab1.setup"), 3.0f), "cada cena com o seu gabinete"_u);
        s->undo();
        const bool undone = near (param (*s, "albuscab1.setup"), 0.0f) && s->canRedo();
        automate (*s, "albuscab1.setup", 1.0f);
        check (undone && near (param (*s, "albuscab1.setup"), 1.0f), "desfazer devolve o gabinete, e a automação troca pelo id"_u);

        TimbrexProcessor swap;
        const auto id = swap.addBlock ("albuscab");
        setParam (swap, id + ".lowcut", 90.0f); setParam (swap, id + ".highcut", 6000.0f); setParam (swap, id + ".gain", 2.0f);
        const auto changed = swap.replaceBlock (id, "vocarecab");
        check (near (param (swap, changed + ".lowcut"), 90.0f) && near (param (swap, changed + ".highcut"), 6000.0f) && near (param (swap, changed + ".gain"), 2.0f),
               "Change Model para o Vocare Cab leva os cortes e o Volume"_u);
    }

    // TBX-735: o que cada tipo declara fazer com L e R é o que sai dele -----------------------
    void testSignalFlow (const juce::File& nam)
    {
        std::cout << "Mono e estéreo por bloco (TBX-735)" << std::endl;
        constexpr double sr = 48000.0;
        constexpr int block = 128;
        const auto ir = makeTestIr();

        TimbrexProcessor proc;
        struct Energy { double left = 0.0, right = 0.0, difference = 0.0; double sum() const { return left + right; } };
        const auto measure = [&] (const BlockTypeInfo& type, float gainL, float gainR)
        {
            auto b = type.create (proc.apvts, juce::String (type.id) + "1");
            b->prepare ({ sr, (juce::uint32) block, 2 });
            if (b->acceptsFile())
                check (b->loadFile (juce::String (type.id) == "amp" ? nam : ir).isEmpty(), juce::String (type.id) + ": arquivo carregado");
            ChainRunner runner;
            auto chain = std::make_unique<Chain>();
            chain->blocks[0] = b.get();
            chain->size = 1;
            runner.publish (std::move (chain));
            runner.prepare ({ sr, (juce::uint32) block, 2 });

            juce::AudioBuffer<float> buffer (2, block), scratch (2, block);
            juce::Random random (7);
            Energy e;
            for (int pos = 0; pos < (int) (1.5 * sr); pos += block)
            {
                for (int i = 0; i < block; ++i)
                {
                    const float x = 0.4f * random.nextFloat() - 0.2f;
                    buffer.setSample (0, i, gainL * x);
                    buffer.setSample (1, i, gainR * x);
                }
                runner.process (buffer, scratch, {});
                if (pos > (int) (0.5 * sr))
                    for (int i = 0; i < block; ++i)
                    {
                        const double l = buffer.getSample (0, i), r = buffer.getSample (1, i);
                        e.left += l * l;
                        e.right += r * r;
                        e.difference += (l - r) * (l - r);
                    }
            }
            return e;
        };
        /** O papel medido, com o efeito audível (e o seco também, quando existe). */
        const auto measuredRole = [&] (const BlockTypeInfo& type, bool fullWet)
        {
            const auto same = measure (type, 1.0f, 1.0f), leftOnly = measure (type, 1.0f, 0.0f), opposite = measure (type, 1.0f, -1.0f);
            const bool widens = same.difference > 1.0e-4 * same.sum();
            const bool separate = leftOnly.right < 1.0e-9 * leftOnly.left;
            const bool sums = opposite.sum() < 1.0e-3 * same.sum();   // L = -R some na soma
            if (sums)
                return widens ? StereoRole::sumWiden : fullWet ? StereoRole::sumEffect : StereoRole::sum;
            return widens ? (separate ? StereoRole::widen : StereoRole::blend) : StereoRole::keep;
        };

        for (const auto& type : blockTypes())
        {
            const juce::String id = juce::String (type.id) + "1";
            const bool hasDry = findParam (proc, id + ".mix") != nullptr || findParam (proc, id + ".dry") != nullptr;
            if (findParam (proc, id + ".mix") != nullptr)
                setParam (proc, id + ".mix", 1.0f);
            if (findParam (proc, id + ".dry") != nullptr)
                setParam (proc, id + ".dry", 0.0f);
            if (id == "gate1")
                setParam (proc, "gate1.threshold", -100.0f);
            check (measuredRole (type, hasDry) == type.stereo, id + ": o que sai confere com o declarado"_u);
        }
        const auto& dual = *findBlockType ("dualdelay");
        setParam (proc, "dualdelay1.mode", 1.0f);
        check (measuredRole (dual, false) == StereoRole::sumWiden && stereoRoleNow (proc.apvts, "dualdelay1") == StereoRole::sumWiden, "Dual Delay em Ping-Pong: parte da soma mono"_u);
        setParam (proc, "dualdelay1.mode", 0.0f);
        setParam (proc, "dualdelay1.divl", proc.apvts.getRawParameterValue ("dualdelay1.divr")->load());
        check (measuredRole (dual, false) == StereoRole::keep && stereoRoleNow (proc.apvts, "dualdelay1") == StereoRole::keep, "Dual Delay com L = R: mantém os lados"_u);
    }

    // TBX-735: o formato do sinal ao longo da cadeia
    void testSignalFlowInChain()
    {
        std::cout << "Mono e estéreo ao longo da cadeia (TBX-735)" << std::endl;
        TimbrexProcessor proc;
        const auto flow = [&] (const juce::StringArray& ids, bool monoOutput = false)
        {
            juce::String s;   // "1>2" por bloco; "*" = junta L e R; "=" = passa sem mudar
            for (const auto& f : signalFlow (proc.apvts, ChainModel { ids, {} }, monoOutput))
                s << (f.stereoIn ? 2 : 1) << ">" << (f.stereoOut ? 2 : 1) << (f.mixesInput ? "*" : "") << (f.unchanged != SignalFlow::Unchanged::no ? "=" : "") << " ";
            return s.trimEnd();
        };
        const auto expect = [&] (const juce::StringArray& ids, const juce::String& wanted, const juce::String& what, bool monoOutput = false)
        {
            const auto got = flow (ids, monoOutput);
            check (got == wanted, what + ": " + got);
        };

        expect ({}, "", "cadeia vazia");
        expect ({ "amp1", "chorus1", "delay1" }, "1>1 1>2 2>2=", "o Chorus abre o estéreo; Delay com Mix em 0% passa"_u);
        expect ({ "rotary1", "greendrive1", "amp1", "cab1" }, "1>2 2>2 2>1* 1>1", "o estéreo do Rotary termina no Amp"_u);
        setParam (proc, "chorus1.bypass", 1.0f);
        expect ({ "chorus1", "amp1" }, "1>1= 1>1", "Chorus desligado: o sinal segue mono"_u);
        setParam (proc, "amp1.bypass", 1.0f);
        expect ({ "rotary1", "amp1" }, "1>2 2>2=", "Amp desligado não junta os lados"_u);

        setParam (proc, "dualdelay1.mix", 0.5f);
        expect ({ "rotary1", "dualdelay1" }, "1>2 2>2", "Dual Delay em Dual"_u);
        setParam (proc, "dualdelay1.mode", 1.0f);
        expect ({ "rotary1", "dualdelay1" }, "1>2 2>2*", "Dual Delay em Ping-Pong"_u);

        expect ({ "rotary1", "pitch1" }, "1>2 2>2*", "Pitch a 50%: o seco segue estéreo"_u);
        setParam (proc, "pitch1.mix", 1.0f);
        expect ({ "rotary1", "pitch1" }, "1>2 2>1*", "Pitch a 100%: sai mono"_u);
        expect ({ "rotary1", "octaver1" }, "1>2 2>2*", "Octaver com o seco"_u);
        setParam (proc, "octaver1.dry", 0.0f);
        expect ({ "rotary1", "octaver1" }, "1>2 2>1*", "Octaver sem o seco: sai mono"_u);
        expect ({ "rotary1", "dualdelay1" }, "1>1 1>1", "saída mono no host"_u, true);
    }

    // TBX-720: o Boost antes e depois de outro bloco (o Green Drive): ligar, desligar e girar sem estalo, em qualquer ordem
    void testBoostInChain()
    {
        std::cout << "Boost antes e depois de outro bloco: ligar, desligar e girar (TBX-720)" << std::endl;
        constexpr double sr = 48000.0;
        constexpr int block = 128, seg = 28800;   // segmentos de 0,6 s; entre eles, o evento
        for (const bool boostFirst : { true, false })
        {
            TimbrexProcessor proc;
            proc.prepareToPlay (sr, block);
            for (const auto& old : proc.getChain())
                proc.removeBlock (old);
            setParam (proc, ParamIDs::outputGain, 0.0f);
            if (boostFirst) { proc.addBlock ("boost"); proc.addBlock ("greendrive"); }
            else            { proc.addBlock ("greendrive"); proc.addBlock ("boost"); }
            setParam (proc, "boost1.gain", 6.0f);
            setParam (proc, "greendrive1.drive", 0.5f);
            setParam (proc, "greendrive1.level", 0.5f);

            const auto tone = makeSine (6 * seg, sr, 220.0);
            std::vector<float> y;
            std::vector<int> events;
            const std::function<void()> actions[] = { [&] { proc.setBlockEnabled ("boost1", false); }, [&] { proc.setBlockEnabled ("boost1", true); },
                                                      [&] { setParam (proc, "boost1.gain", 20.0f); }, [&] { setParam (proc, "boost1.gain", 0.0f); }, [&] { setParam (proc, "boost1.gain", 26.0f); } };
            for (int k = 0; k < 6; ++k)
            {
                if (k > 0) { events.push_back ((int) y.size()); actions[(size_t) k - 1](); }
                const auto part = renderProcessor (proc, std::vector<float> (tone.begin() + k * seg, tone.begin() + (k + 1) * seg), block)[0];
                y.insert (y.end(), part.begin(), part.end());
            }
            check (allFinite (y), juce::String (boostFirst ? "Boost -> Green Drive" : "Green Drive -> Boost") + ": saída finita"_u);
            const char* what[] = { "desligar", "ligar", "girar 6 -> 20 dB", "girar 20 -> 0 dB", "girar 0 -> 26 dB" };
            for (size_t e = 0; e < events.size(); ++e)
            {
                const int t = events[e];
                const float before = maxStep (y, t - 4800, t), after = maxStep (y, t + 14400, t + 19200), during = maxStep (y, t, t + 14400);
                check (during <= 1.5f * juce::jmax (before, after) + 1.0e-4f,
                       juce::String (boostFirst ? "Boost -> Green Drive: " : "Green Drive -> Boost: ") + what[e] + ": sem estalo (maior salto "_u + juce::String (during, 4)
                           + " durante, " + juce::String (before, 4) + " antes, " + juce::String (after, 4) + " depois)");
            }
        }
    }

    void testAmpCabTone (const juce::File& nam)
    {
        std::cout << "Amp: Gain e EQ; Gabinete: Low Cut e High Cut (TBX-417)" << std::endl;
        constexpr double sr = 48000.0;
        constexpr int block = 128;
        const auto irFile = makeTestIr();
        const auto rich = makeRichSignal ((int) sr, sr, 0.3, 1.0);

        {   // parâmetros: faixa, padrão neutro, versionHint 3 nos novos (os antigos seguem com 2)
            TimbrexProcessor p;
            auto* in = dynamic_cast<juce::RangedAudioParameter*> (findParam (p, "amp1.input"));
            check (in != nullptr && near (in->convertFrom0to1 (in->getDefaultValue()), 0.0f) && near (in->getNormalisableRange().start, -12.0f)
                       && near (in->getNormalisableRange().end, 12.0f), "amp: Gain de entrada -12 a +12 dB, padrão 0 dB"_u);
            bool eqOk = true;
            for (const auto* band : { "bass", "middle", "treble", "presence" })
            {
                auto* b = dynamic_cast<juce::RangedAudioParameter*> (findParam (p, "amp1."_u + band));
                eqOk = eqOk && b != nullptr && near (b->convertFrom0to1 (b->getDefaultValue()), 0.0f) && near (b->getNormalisableRange().start, -12.0f)
                       && near (b->getNormalisableRange().end, 12.0f) && b->getText (b->convertTo0to1 (6.0f), 20) == "6.0 dB";
            }
            check (eqOk, "amp: Bass, Middle, Treble e Presence -12 a +12 dB, padrão 0 dB, texto em dB"_u);

            bool hints = true;
            for (const auto* id : { "amp1.input", "amp1.bass", "amp2.presence", "cab1.lowcut", "cab2.highcut" })
                if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (findParam (p, id))) hints = hints && r->getVersionHint() == 3; else hints = false;
            for (const auto* id : { "amp1.gain", "amp1.normalize", "amp1.bypass", "cab1.gain", "delay1.time" })
                if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (findParam (p, id))) hints = hints && r->getVersionHint() == 2; else hints = false;
            check (hints, "versionHint 3 nos parâmetros novos; os antigos seguem com 2"_u);

            auto* low = dynamic_cast<juce::RangedAudioParameter*> (findParam (p, "cab1.lowcut"));
            auto* high = dynamic_cast<juce::RangedAudioParameter*> (findParam (p, "cab1.highcut"));
            check (low != nullptr && high != nullptr, "gabinete: Low Cut e High Cut existem"_u);
            if (low != nullptr && high != nullptr)
            {
                check (low->getDefaultValue() == 0.0f && low->getText (0.0f, 20) == "Off" && near (low->convertFrom0to1 (0.0f), CutFilter::lowCutOffHz)
                           && near (low->convertFrom0to1 (1.0f), CutFilter::lowCutMaxHz),
                       "Low Cut: padrão Off (todo à esquerda), até 500 Hz ("_u + low->getText (0.0f, 20) + ")");
                check (high->getDefaultValue() == 1.0f && high->getText (1.0f, 20) == "Off" && near (high->convertFrom0to1 (0.0f), CutFilter::highCutMinHz)
                           && near (high->convertFrom0to1 (1.0f), CutFilter::highCutOffHz),
                       "High Cut: padrão Off (todo à direita), de 1 kHz ("_u + high->getText (1.0f, 20) + ")");
                const float lowMid = low->convertFrom0to1 (0.5f), highMid = high->convertFrom0to1 (0.5f);
                check (std::abs (lowMid - 100.0f) < 1.5f && std::abs (highMid - 4472.0f) < 15.0f,
                       "escala logarítmica: meio do knob = "_u + juce::String (lowMid, 1) + " Hz e " + juce::String (highMid, 0) + " Hz");
                const auto lowText = low->getText (low->convertTo0to1 (85.0f), 20), highText = high->getText (high->convertTo0to1 (6300.0f), 20);
                check (lowText == "85 Hz" && highText == "6.3 kHz", "texto: "_u + lowText + " e " + highText);
                const auto nearOff = high->getText (high->convertTo0to1 (19999.0f), 20);
                check (nearOff == "19.9 kHz", "High Cut em 19.999 Hz não aparece como 20 kHz (só o Off é o extremo): "_u + nearOff);
                check (near (low->getValueForText ("Off"), 0.0f) && near (high->getValueForText ("Off"), 1.0f)
                           && std::abs (high->convertFrom0to1 (high->getValueForText ("6.3 kHz")) - 6300.0f) < 1.0f
                           && std::abs (low->convertFrom0to1 (low->getValueForText ("85 Hz")) - 85.0f) < 1.0f,
                       "digitar 'Off', '6.3 kHz' e '85 Hz' vira o valor certo"_u);
            }
        }

        // Processor só com o bloco `id`, arquivo carregado (ou não) e parâmetros aplicados antes de deixar as rampas chegarem
        auto make = [&] (const juce::String& id, bool withFile, std::initializer_list<std::pair<const char*, float>> values)
        {
            auto p = std::make_unique<TimbrexProcessor>();
            p->prepareToPlay (sr, block);
            for (const auto* other : { "gate1", "amp1", "cab1", "delay1", "room1" })
                if (id != other) p->removeBlock (other);
            if (withFile)
                check (p->loadBlockFile (id, id == "amp1" ? nam : irFile).isEmpty(), id + ": arquivo carregado");
            for (const auto& [param, value] : values)
                setParam (*p, id + "." + param, value);
            juce::Thread::sleep (300);
            renderProcessor (*p, std::vector<float> ((size_t) sr, 0.0f), block);
            return p;
        };
        auto out = [&] (TimbrexProcessor& p, const std::vector<float>& in) { return renderProcessor (p, in, block)[0]; };

        {   // Gain de entrada antes da captura: +6 dB no Gain = a entrada 6 dB mais alta com o Gain em 0
            const float g = juce::Decibels::decibelsToGain (6.0f);
            auto hot = rich;
            for (auto& v : hot) v *= g;
            auto a = make ("amp1", true, { { "input", 6.0f } });
            auto b = make ("amp1", true, {});
            const auto ya = out (*a, rich), yb = out (*b, hot);
            float err = 0.0f, peak = 0.0f;
            for (size_t i = 0; i < ya.size(); ++i) { err = juce::jmax (err, std::abs (ya[i] - yb[i])); peak = juce::jmax (peak, std::abs (yb[i])); }
            check (peak > 1.0e-3f && err < 1.0e-4f * peak + 1.0e-6f, "amp: Gain +6 dB = entrada 6 dB mais alta (antes da captura; erro "_u + juce::String (err, 7) + ")");

            // independentes: Gain +6 e Output -6 não é o mesmo que nada (a captura satura), mas o Output só escala o resultado
            auto c = make ("amp1", true, { { "input", 6.0f }, { "gain", -6.0f } });
            const auto yc = out (*c, rich);
            float errOut = 0.0f;
            for (size_t i = 0; i < yc.size(); ++i) errOut = juce::jmax (errOut, std::abs (yc[i] - ya[i] / g));
            check (errOut < 1.0e-4f * peak + 1.0e-6f, "amp: Output -6 dB escala a saída do Gain +6 dB (independentes)"_u);

            // Gain e Output não são a mesma coisa: a captura satura, então +6 dB antes dela não é +6 dB depois
            auto d = make ("amp1", true, { { "gain", 6.0f } });
            const auto yd = out (*d, rich);
            float diff = 0.0f;
            for (size_t i = 0; i < yd.size(); ++i) diff = juce::jmax (diff, std::abs (yd[i] - ya[i]));
            check (diff > 0.01f * peak, "amp: Gain +6 dB soa diferente de Output +6 dB (diferença máx "_u + juce::String (diff / peak, 3) + " do pico)");
        }

        {   // EQ do Amp atua com captura; sem captura, Gain e EQ não mexem em nada
            auto flat = make ("amp1", true, {});
            auto bass = make ("amp1", true, { { "bass", 12.0f } });
            const auto yFlat = out (*flat, rich), yBass = out (*bass, rich);
            check (yFlat != yBass, "amp: Bass +12 dB muda a saída com captura"_u);

            // depois da captura: a saída com Bass +12 = a saída neutra passada por um AmpEq isolado (passados 100 ms do começo)
            AmpEq ref;
            ref.setGainDb (AmpEq::bass, 12.0f);
            ref.prepare (sr, true);
            auto yRef = yFlat;
            for (size_t pos = 0; pos < yRef.size(); pos += block)
                ref.process (yRef.data() + pos, (int) juce::jmin ((size_t) block, yRef.size() - pos));
            float err = 0.0f, peak = 0.0f;
            for (size_t i = (size_t) (0.1 * sr); i < yRef.size(); ++i) { err = juce::jmax (err, std::abs (yRef[i] - yBass[i])); peak = juce::jmax (peak, std::abs (yBass[i])); }
            check (peak > 1.0e-3f && err < 1.0e-4f * peak, "amp: o EQ vem depois da captura (Bass +12 = captura neutra + EQ isolado; erro "_u
                                                              + juce::String (err / peak, 7) + " do pico)");
            auto none = make ("amp1", false, {});
            auto noneLoud = make ("amp1", false, { { "input", 12.0f }, { "bass", 12.0f }, { "middle", -12.0f }, { "treble", 12.0f }, { "presence", 12.0f } });
            check (out (*none, rich) == out (*noneLoud, rich), "amp: sem captura, Gain e EQ não mudam a saída (bit a bit)"_u);
        }

        {   // cortes do Gabinete atuam com IR; sem IR passam intactos
            auto flat = make ("cab1", true, {});
            auto cut = make ("cab1", true, { { "lowcut", 300.0f }, { "highcut", 2000.0f } });
            const auto yf = out (*flat, rich), yc = out (*cut, rich);
            check (yf != yc && rms (yc) < rms (yf), "gabinete: Low Cut 300 Hz e High Cut 2 kHz tiram energia com IR"_u);
            auto none = make ("cab1", false, {});
            auto noneCut = make ("cab1", false, { { "lowcut", 300.0f }, { "highcut", 2000.0f } });
            check (out (*none, rich) == out (*noneCut, rich), "gabinete: sem IR, os cortes não mudam a saída (bit a bit)"_u);
        }

        {   // trocar a captura e a IR mantém os ajustes; bloco novo começa neutro; as duas instâncias são independentes
            TimbrexProcessor p;
            p.prepareToPlay (sr, block);
            check (p.loadBlockFile ("amp1", nam).isEmpty() && p.loadBlockFile ("cab1", irFile).isEmpty(), "captura e IR carregadas"_u);
            setParam (p, "amp1.bass", 6.0f);
            setParam (p, "amp1.input", -3.0f);
            setParam (p, "cab1.lowcut", 120.0f);
            check (p.loadBlockFile ("amp1", nam.getSiblingFile ("lstm.nam")).isEmpty() && p.loadBlockFile ("cab1", irFile).isEmpty(),
                   "outra captura e a IR de novo carregadas"_u);
            check (near (param (p, "amp1.bass"), 6.0f) && near (param (p, "amp1.input"), -3.0f) && std::abs (param (p, "cab1.lowcut") - 120.0f) < 0.5f,
                   "trocar a captura e a IR mantém Gain, EQ e cortes"_u);
            check (p.addBlock ("amp") == "amp2" && near (param (p, "amp2.bass"), 0.0f) && near (param (p, "amp2.input"), 0.0f),
                   "segunda instância (amp2) começa neutra e não herda o amp1"_u);
            p.removeBlock ("amp1");
            p.removeBlock ("cab1");
            check (p.addBlock ("amp") == "amp1" && p.addBlock ("cab") == "cab1", "amp1 e cab1 voltam à cadeia"_u);
            check (near (param (p, "amp1.bass"), 0.0f) && near (param (p, "amp1.input"), 0.0f) && param (p, "cab1.lowcut") <= CutFilter::lowCutOffHz,
                   "bloco novo começa neutro (EQ 0 dB, Gain 0 dB, Low Cut Off)"_u);
        }

        {   // preset: restaura os valores; preset antigo (sem os parâmetros novos) carrega neutro e com o gain de antes
            TempDir tmp;
            TimbrexProcessor a;
            useTempSettings (a, tmp);
            setParam (a, "amp1.bass", 4.5f);
            setParam (a, "amp1.presence", -7.0f);
            setParam (a, "amp1.gain", 3.0f);
            setParam (a, "cab1.highcut", 5000.0f);
            setParam (a, "cab1.gain", -2.0f);
            const auto text = a.getPresetJson();

            TimbrexProcessor b;
            useTempSettings (b, tmp);
            check (b.loadPresetJson (text).ok && near (param (b, "amp1.bass"), 4.5f) && near (param (b, "amp1.presence"), -7.0f)
                       && std::abs (param (b, "cab1.highcut") - 5000.0f) < 1.0f && near (param (b, "amp1.gain"), 3.0f),
                   "preset restaura Gain, EQ, cortes e Output/Volume"_u);

            auto root = juce::JSON::parse (text);
            for (const auto& blk : *root["chain"].getArray())
                if (auto* params = blk["params"].getDynamicObject())
                    for (const auto* name : { "input", "bass", "middle", "treble", "presence", "lowcut", "highcut" })
                        params->removeProperty (name);
            TimbrexProcessor c;
            useTempSettings (c, tmp);
            setParam (c, "amp1.bass", 9.0f);
            setParam (c, "cab1.lowcut", 200.0f);
            check (c.loadPresetJson (juce::JSON::toString (root)).ok && near (param (c, "amp1.bass"), 0.0f)
                       && param (c, "cab1.lowcut") <= CutFilter::lowCutOffHz && near (param (c, "amp1.gain"), 3.0f) && near (param (c, "cab1.gain"), -2.0f),
                   "preset antigo: Gain, EQ e cortes neutros; o gain antigo vira Output/Volume"_u);
        }

        {   // desfazer e refazer: um arraste no Bass
            TimbrexProcessor p;
            auto* prm = p.apvts.getParameter ("amp1.bass");
            prm->beginChangeGesture();
            for (const float v : { 2.0f, 4.0f, 6.0f })
                prm->setValueNotifyingHost (prm->convertTo0to1 (v));
            prm->endChangeGesture();
            p.undo();
            const bool undone = near (param (p, "amp1.bass"), 0.0f);
            p.redo();
            check (undone && near (param (p, "amp1.bass"), 6.0f), "amp: desfazer e refazer o Bass"_u);
        }
        irFile.deleteFile();
    }

    void testPresetRoundTrip (const juce::File& nam)
    {
        std::cout << "Preset .timbrex: ida e volta, global e som bit a bit (TBX-206)" << std::endl;
        constexpr double sr = 48000.0;
        constexpr int block = 128;
        TempDir tmp;
        const auto ir = makeTestIr();
        const auto file = tmp.dir.getChildFile ("Crunch britânico.timbrex"_u);

        TimbrexProcessor a;
        useTempSettings (a, tmp);
        a.setLibraryFolder (tmp.dir.getChildFile ("Biblioteca"));
        a.addBlock ("greendrive", 1);
        a.addBlock ("delay");
        a.addBlock ("chorus", 5);
        a.moveBlock ("room1", 3);
        juce::Random rng (7);
        const auto chain = a.getChain();
        for (auto* p : a.getParameters())   // valores quaisquer em todos os parâmetros do preset (inclusive os de faixa curva e as escolhas)
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p); r != nullptr && r->paramID != ParamIDs::tunerMute && isInChainOrGlobal (r->paramID, chain))
                setParam (a, r->paramID, r->convertFrom0to1 (rng.nextFloat()));
        // O que manda no nível fica fixo (fora do padrão, para a ida e volta do global continuar testada): o sorteio
        // muda a cada parâmetro novo e podia baixar a saída a ponto de esconder uma regressão.
        setParam (a, ParamIDs::inputGain, 3.0f);
        setParam (a, ParamIDs::outputGain, -3.0f);
        setParam (a, "gate1.threshold", -60.0f);
        for (const auto* id : { "gate1", "amp1", "cab1", "greendrive1", "chorus1", "delay1", "room1" })
            a.setBlockEnabled (id, true);
        a.setBlockEnabled ("delay2", false);
        check (a.loadBlockFile ("amp1", nam).isEmpty() && a.loadBlockFile ("cab1", ir).isEmpty(), "captura e IR carregadas"_u);
        check (a.savePreset (file).isEmpty() && file.existsAsFile(), "preset gravado (.timbrex)"_u);
        check (a.getPresetName() == "Crunch britânico"_u, "nome do preset = nome do arquivo"_u);

        const auto text = file.loadFileAsString();
        check (juce::JSON::parse (text)["version"] == juce::var (preset::currentVersion) && juce::JSON::parse (text)["format"] == juce::var ("timbrex"), "arquivo traz format e version"_u);
        check (text.contains ("\"global\"") && text.contains ("\"inputGain\"") && text.contains ("\"outputGain\""), "arquivo traz global (inputGain, outputGain)"_u);
        check (jsonBlock (text, "amp1")["file"]["absolute"].toString() == nam.getFullPathName().replace ("\\", "/"), "amp: caminho absoluto de reserva"_u);
        check (! jsonBlock (text, "amp1")["file"].hasProperty ("library"), "amp fora da biblioteca: sem caminho relativo"_u);
        check (jsonBlock (text, "delay2")["bypass"] == juce::var (true), "bypass gravado"_u);

        TimbrexProcessor b;
        useTempSettings (b, tmp);
        const auto result = b.loadPreset (file);
        check (result.ok && result.warnings.isEmpty(), "preset carregado sem avisos"_u);
        juce::String diff;
        check (b.getChain() == a.getChain(), "cadeia volta igual: "_u + b.getChain().joinIntoString (", "));
        check (sameParameters (a, b, diff), "todos os parâmetros voltam iguais (valor exato) "_u + diff);
        check (b.getBlockFile ("amp1") == nam && b.getBlockFile ("cab1") == ir, "arquivos voltam"_u);
        check (b.getPresetName() == "Crunch britânico"_u, "nome volta"_u);
        check (b.getPresetJson() == a.getPresetJson(), "o JSON de b é idêntico ao de a"_u);
        check (param (b, ParamIDs::inputGain) == param (a, ParamIDs::inputGain) && param (b, ParamIDs::outputGain) == param (a, ParamIDs::outputGain), "global (ganho e volume) volta"_u);

        a.prepareToPlay (sr, block);
        b.prepareToPlay (sr, block);
        const auto input = makeRichSignal (96000, sr, 0.3, 1.0);
        const auto ya = renderProcessor (a, input, block);
        const auto yb = renderProcessor (b, input, block);
        check (allFinite (ya[0]) && rms (ya[0]) > 1.0e-4f, "saída finita e com sinal (RMS "_u + juce::String (rms (ya[0]), 6) + ")");
        check (ya[0] == yb[0] && ya[1] == yb[1], "saída idêntica (bit a bit) depois de salvar e carregar, L e R"_u);

        // Estado do host: o mesmo JSON.
        juce::MemoryBlock state;
        a.getStateInformation (state);
        check (state.getSize() > 0 && static_cast<const char*> (state.getData())[0] == '{', "estado do host é o JSON do preset"_u);
        TimbrexProcessor c;
        useTempSettings (c, tmp);
        c.setStateInformation (state.getData(), (int) state.getSize());
        check (c.getPresetJson() == a.getPresetJson(), "estado do host: ida e volta idêntica"_u);

        // Preset sem global: ganho e volume no padrão; instâncias fora da cadeia no padrão.
        setParam (c, "room2.mix", 0.9f);
        setParam (c, ParamIDs::inputGain, 7.0f);
        c.loadPresetJson (oneBlockPreset ("delay1", "delay", {}, {}));
        check (near (param (c, ParamIDs::inputGain), 0.0f) && near (param (c, ParamIDs::outputGain), -6.0f), "sem global: ganho e volume no padrão"_u);
        check (near (param (c, "room2.mix"), 0.0f) && c.getChain() == juce::StringArray { "delay1" }, "instância fora da cadeia volta ao padrão"_u);

        {   // TBX-412: preset antigo (sem division; com sync e pingpong, que saíram) mantém o tempo do eco = Time e carrega sem os parâmetros removidos
            preset::Preset old;
            preset::Block d;
            d.id = "delay1";
            d.type = "delay";
            d.params = { { "time", 400.0 }, { "feedback", 0.0 }, { "mix", 1.0 }, { "sync", 1.0 }, { "pingpong", 1.0 }, { "tremolo_sync", 1.0 } };
            old.chain.push_back (d);
            TimbrexProcessor q;
            q.prepareToPlay (48000.0, 128);
            const auto r = q.loadPresetJson (preset::toJson (old).replace ("\"version\": " + juce::String (preset::currentVersion), "\"version\": 1"));   // de antes da TBX-412
            std::vector<float> in (48000, 0.0f);
            in[9600] = 0.5f;
            const auto y = renderProcessor (q, in, 128)[0];
            int best = 9600 + 100;
            for (int i = best; i < (int) y.size(); ++i)
                if (std::abs (y[(size_t) i]) > std::abs (y[(size_t) best])) best = i;
            check (r.ok && std::lround (param (q, "delay1.division")) == 2 && std::abs ((best - 9600) - 19200) <= 1,
                   "preset antigo do delay (sem division, com sync/pingpong): figura 1/4 e eco em 400 ms ("_u + juce::String (best - 9600) + " amostras)");
        }
        ir.deleteFile();
    }

    void testPresetFiles (const juce::File& nam)
    {
        std::cout << "Preset .timbrex: arquivos (biblioteca, absoluto, pasta do preset, ausente)" << std::endl;
        TempDir tmp;
        const auto lib = tmp.dir.getChildFile ("Biblioteca");
        const auto inLib = lib.getChildFile ("Capturas").getChildFile ("amp.nam");
        inLib.getParentDirectory().createDirectory();
        check (nam.copyFileTo (inLib), "captura copiada para a biblioteca"_u);

        TimbrexProcessor p;
        useTempSettings (p, tmp);
        check (p.getLibraryFolder() == PresetManager::defaultLibraryFolder(), "pasta de biblioteca padrão: ~/Documents/Timbrex/Biblioteca"_u);
        p.setLibraryFolder (lib);
        check (p.getLibraryFolder() == lib, "pasta de biblioteca configurada"_u);
        {
            TimbrexProcessor other;   // a preferência fica no arquivo de preferências
            check (other.getLibraryFolder() == lib, "preferência 'libraryFolder' persistida"_u);
        }

        check (p.loadBlockFile ("amp1", inLib).isEmpty(), "captura da biblioteca carregada"_u);
        auto text = p.getPresetJson();
        check (jsonBlock (text, "amp1")["file"]["library"].toString() == "Capturas/amp.nam", "dentro da biblioteca: caminho relativo gravado"_u);
        check (jsonBlock (text, "amp1")["file"]["absolute"].toString() == inLib.getFullPathName().replace ("\\", "/"), "e o absoluto de reserva também"_u);

        const auto gone = tmp.dir.getChildFile ("nada").getChildFile ("amp.nam").getFullPathName().replace ("\\", "/");
        const auto near2 = tmp.dir.getChildFile ("junto");
        near2.createDirectory();
        nam.copyFileTo (near2.getChildFile ("amp.nam"));

        auto loadFrom = [&] (const juce::String& library, const juce::String& absolute, const juce::File& folder)
        {
            TimbrexProcessor q;
            useTempSettings (q, tmp);
            const auto r = q.loadPresetJson (oneBlockPreset ("amp1", "amp", library, absolute), folder);
            return std::tuple { q.getBlockFile ("amp1"), q.getMissingFile ("amp1"), r };
        };
        check (std::get<0> (loadFrom ("Capturas/amp.nam", gone, {})) == inLib, "1o: a biblioteca"_u);
        check (std::get<0> (loadFrom ("Capturas/nao.nam", nam.getFullPathName(), {})) == nam, "2o: o absoluto"_u);
        check (std::get<0> (loadFrom ("Capturas/nao.nam", gone, near2)) == near2.getChildFile ("amp.nam"), "3o: a pasta do preset (mesmo nome)"_u);
        {
            const auto [loaded, missing, r] = loadFrom ("Capturas/nao.nam", gone, {});
            check (r.ok && loaded == juce::File() && missing.getFileName() == "amp.nam" && r.warnings.size() == 1, "nada achado: bloco marcado 'arquivo não encontrado' (com aviso)"_u);
        }

        // Arquivo ausente: o preset carrega, a referência original é mantida, localizar resolve.
        TimbrexProcessor q;
        useTempSettings (q, tmp);
        preset::Preset original;
        preset::Block amp, delay;
        amp.id = "amp1"; amp.type = "amp"; amp.file = { "Capturas/sumiu.nam", gone };
        delay.id = "delay1"; delay.type = "delay"; delay.params = { { "time", 321.0 }, { "mix", 0.4 } };
        original.chain = { amp, delay };
        const auto presetFile = tmp.dir.getChildFile ("ausente.timbrex");
        presetFile.replaceWithText (preset::toJson (original));
        const auto r = q.loadPreset (presetFile);
        check (r.ok, "preset com arquivo ausente carrega"_u);
        check (near (param (q, "delay1.time"), 321.0f) && near (param (q, "delay1.mix"), 0.4f) && q.getChain() == juce::StringArray { "amp1", "delay1" }, "o resto do preset vale"_u);
        check (q.getMissingFile ("amp1") == juce::File (gone) && q.getBlockFile ("amp1") == juce::File(), "getMissingFile aponta o arquivo; nada carregado"_u);
        check (q.getMissingFile ("delay1") == juce::File(), "bloco sem arquivo não fica marcado"_u);
        check (jsonBlock (q.getPresetJson(), "amp1")["file"]["library"].toString() == "Capturas/sumiu.nam"
                   && jsonBlock (q.getPresetJson(), "amp1")["file"]["absolute"].toString() == gone,
               "salvar de novo mantém a referência original"_u);
        check (q.locateMissingFile ("delay1", nam).isNotEmpty(), "localizar num bloco sem arquivo ausente é recusado"_u);
        check (q.locateMissingFile ("amp1", nam).isEmpty() && q.getBlockFile ("amp1") == nam && q.getMissingFile ("amp1") == juce::File(), "Localizar…: carrega e tira a marca"_u);
        check (jsonBlock (q.getPresetJson(), "amp1")["file"]["absolute"].toString() == nam.getFullPathName().replace ("\\", "/"), "depois de localizar, a referência nova é a salva"_u);
        q.undo();
        check (q.getBlockFile ("amp1") == juce::File() && q.getMissingFile ("amp1") == juce::File (gone), "desfazer o localizar volta ao 'não encontrado'"_u);

        // Captura que existe mas não carrega: mesmo caminho do ausente.
        const auto bad = tmp.dir.getChildFile ("ruim.nam");
        bad.replaceWithText ("isto não é uma captura");
        TimbrexProcessor w;
        useTempSettings (w, tmp);
        const auto rw = w.loadPresetJson (oneBlockPreset ("amp1", "amp", {}, bad.getFullPathName()));
        check (rw.ok && rw.warnings.size() == 1 && w.getMissingFile ("amp1") == bad && w.getBlockFile ("amp1") == juce::File(), "captura inválida: bloco marcado e com aviso"_u);
    }

    void testPresetMigration (const juce::File& nam)
    {
        std::cout << "Preset .timbrex: migração (v0 do M0/M1 e XML provisório do M2), leitura tolerante e JSON inválido" << std::endl;
        TempDir tmp;
        const auto ir = makeTestIr();

        // v0: o estado do M0/M1 vira JSON versão 1.
        {
            TimbrexProcessor p;
            useTempSettings (p, tmp);
            const auto legacy = makeLegacyState (nam, ir);
            p.setStateInformation (legacy.getData(), (int) legacy.getSize());
            const auto text = p.getPresetJson();
            check (juce::JSON::parse (text)["version"] == juce::var (preset::currentVersion) && p.getChain() == juce::StringArray { "gate1", "amp1", "cab1", "delay1", "room1" },
                   "v0: vira a versão 1 com a cadeia fixa"_u);
            check (near (param (p, ParamIDs::inputGain), 3.0f) && near (param (p, "delay1.time"), 250.0f) && near (param (p, "gate1.threshold"), -60.0f), "v0: parâmetros convertidos"_u);
            check (jsonBlock (text, "amp1")["file"]["absolute"].toString() == nam.getFullPathName().replace ("\\", "/")
                       && jsonBlock (text, "cab1")["file"]["absolute"].toString() == ir.getFullPathName().replace ("\\", "/"),
                   "v0: namPath e irPath viram o arquivo de amp1 e cab1"_u);
            juce::MemoryBlock saved;
            p.getStateInformation (saved);
            check (static_cast<const char*> (saved.getData())[0] == '{', "v0: ao salvar, grava JSON"_u);
        }

        // Provisório do M2: ids novos, `chain` e `file_<id>`.
        {
            juce::XmlElement xml ("Timbrex");
            xml.setAttribute ("chain", "amp1,delay2,gate1");
            xml.setAttribute ("file_amp1", nam.getFullPathName());
            for (const auto& [id, value] : std::initializer_list<std::pair<const char*, float>> {
                     { "delay2.time", 321.0f }, { "delay2.bypass", 1.0f }, { "gate1.threshold", -50.0f }, { "room1.mix", 0.7f },
                     { "inputGain", 2.0f }, { "outputGain", -9.0f } })
            {
                auto* e = xml.createNewChildElement ("PARAM");
                e->setAttribute ("id", id);
                e->setAttribute ("value", value);
            }
            juce::MemoryBlock data;
            juce::AudioProcessor::copyXmlToBinary (xml, data);

            TimbrexProcessor p;
            useTempSettings (p, tmp);
            setParam (p, "delay2.mix", 0.6f);
            p.setStateInformation (data.getData(), (int) data.getSize());
            check (p.getChain() == juce::StringArray { "amp1", "delay2", "gate1" }, "provisório: ordem da cadeia"_u);
            check (near (param (p, "delay2.time"), 321.0f) && param (p, "delay2.bypass") == 1.0f && near (param (p, "gate1.threshold"), -50.0f)
                       && near (param (p, ParamIDs::inputGain), 2.0f) && near (param (p, ParamIDs::outputGain), -9.0f),
                   "provisório: parâmetros, bypass e global"_u);
            check (p.getBlockFile ("amp1") == nam, "provisório: arquivo do amp1"_u);
            check (near (param (p, "room1.mix"), 0.0f) && near (param (p, "delay2.mix"), 0.0f), "provisório: o que não está na cadeia ou no estado volta ao padrão"_u);
        }

        // Leitura tolerante (ADR-005 §Leitura).
        {
            TimbrexProcessor p;
            useTempSettings (p, tmp);
            setParam (p, "room1.mix", 0.9f);
            const auto& delayTime = p.apvts.getParameter ("delay1.time")->getNormalisableRange();
            const auto& delayFb = p.apvts.getParameter ("delay1.feedback")->getNormalisableRange();
            const auto result = p.loadPresetJson (
                R"({ "format": "timbrex", "version": 7, "futuro": true, "chain": [
                     { "id": "delay1", "type": "delay", "params": { "time": 99999, "feedback": -5, "inexistente": 3 } },
                     { "id": "flanger9000", "type": "flanger9000" },
                     { "id": "delay1", "type": "delay", "params": { "mix": 0.5 } },
                     { "id": "delay3", "type": "delay" }, { "id": "delay4", "type": "delay" },
                     { "id": "delay1", "type": "delay" },
                     { "id": "room7", "type": "room", "params": { "mix": 0.3 } } ] })");
            check (result.ok, "preset de versão mais nova com blocos estranhos carrega"_u);
            check (p.getChain() == juce::StringArray { "delay1", "delay2", "delay3", "delay4", "room1" }, "tipo desconhecido pulado; id repetido/inválido usa a instância livre, sem vaga é pulado: "_u + p.getChain().joinIntoString (","));
            check (param (p, "delay1.time") == delayTime.end && param (p, "delay1.feedback") == delayFb.start, "valor fora da faixa é limitado"_u);
            check (near (param (p, "delay2.mix"), 0.5f) && near (param (p, "room1.mix"), 0.3f), "os outros blocos valem"_u);
            check (result.warnings.size() >= 3, "avisos: versão nova, tipo desconhecido e sem instância livre ("_u + juce::String (result.warnings.size()) + ")");
        }

        // TBX-415: preset da versão 1 com o bloco Reverb (seletor de tipo) abre no bloco do tipo, com os parâmetros e o bypass;
        // o que o tipo novo não tem (pré-delay na mola) é ignorado, e sem "type" é Room
        {
            TimbrexProcessor p;
            useTempSettings (p, tmp);
            const auto result = p.loadPresetJson (
                R"({ "format": "timbrex", "version": 1, "chain": [
                     { "id": "reverb1", "type": "reverb", "bypass": true, "params": { "type": 1, "size": 0.7, "mix": 0.3, "predelay": 40, "mod": 1 } },
                     { "id": "reverb2", "type": "reverb", "params": { "type": 3, "mix": 0.2, "damping": 0.6, "predelay": 50 } },
                     { "id": "reverb1", "type": "reverb", "params": { "mix": 0.1, "lowdamp": 0.9 } } ] })");
            check (result.ok && p.getChain() == juce::StringArray { "hall1", "spring2", "room1" },
                   "preset v1: Reverb Hall, Spring e sem tipo viram hall1, spring2 e room1: "_u + p.getChain().joinIntoString (","));
            check (near (param (p, "hall1.size"), 0.7f) && near (param (p, "hall1.mix"), 0.3f) && near (param (p, "hall1.predelay"), 40.0f)
                   && param (p, "hall1.mod") == 1.0f && param (p, "hall1.bypass") == 1.0f, "preset v1: parâmetros e bypass passam para o Hall"_u);
            check (near (param (p, "spring2.mix"), 0.2f) && near (param (p, "spring2.damping"), 0.6f)
                   && near (param (p, "room1.mix"), 0.1f) && near (param (p, "room1.lowdamp"), 0.9f), "preset v1: Spring e Room com os parâmetros que têm"_u);
        }

        // JSON inválido: nada muda e a mensagem diz por quê.
        {
            TimbrexProcessor p;
            useTempSettings (p, tmp);
            p.removeBlock ("gate1");
            setParam (p, "delay1.mix", 0.77f);
            const auto before = p.getPresetJson();
            for (const auto& bad : { juce::String ("{ isto não é json"_u), juce::String ("[1,2,3]"), juce::String ("{}"),
                                     juce::String (R"({ "format": "outro", "version": 1, "chain": [] })"),
                                     juce::String (R"({ "format": "timbrex", "chain": [] })"),
                                     juce::String (R"({ "format": "timbrex", "version": 1 })") })
            {
                const auto r = p.loadPresetJson (bad);
                check (! r.ok && r.error.isNotEmpty() && p.getPresetJson() == before, "inválido não muda nada: "_u + r.error);
            }
            const char junk[] = "lixo";
            p.setStateInformation (junk, 4);
            p.setStateInformation (junk, 0);
            check (p.getPresetJson() == before, "estado do host inválido ou vazio não muda nada"_u);
            check (! p.loadPreset (tmp.dir.getChildFile ("naoexiste.timbrex")).ok, "arquivo de preset inexistente: erro"_u);
        }
        ir.deleteFile();
    }

    // TBX-715: o Drive genérico saiu; presets v2 e estados de sessão com o bloco `drive` abrem como Green Drive (+ Boost quando
    // o Level dele não chega), na mesma posição e com o nível próximo do que era.
    void testDriveMigration()
    {
        std::cout << "Migração v2 -> v3: Drive genérico -> Green Drive (TBX-715)" << std::endl;
        constexpr double sr = 48000.0;
        constexpr int block = 128;
        TempDir tmp;

        auto input = makeRichSignal ((int) sr, sr, 1.0, 2.0);
        const float peak = juce::findMaximum (input.data(), (int) input.size());
        for (auto& v : input) v *= 0.25f / peak;   // -12 dBFS, o nível em que o mapeamento foi medido

        const auto drive = [] (const char* id, const char* params, bool bypass)
        {
            return juce::String ("{ \"id\": \"") + id + "\", \"type\": \"drive\", \"bypass\": " + (bypass ? "true" : "false") + ", \"params\": " + params + " }";
        };
        const auto v2 = [] (const juce::String& blocks)
        {
            return R"({ "format": "timbrex", "version": 2, "global": { "outputGain": 0 }, "chain": [ )" + blocks + " ] }";
        };
        const auto levelDb = [&] (TimbrexProcessor& p)
        {
            p.prepareToPlay (sr, block);
            renderProcessor (p, std::vector<float> ((size_t) sr / 2, 0.0f), block);
            return 20.0 * std::log10 ((double) rms (renderProcessor (p, input, block)[0]));
        };

        // RMS de saída (dB) medido no Drive antigo, antes de ser removido, com o mesmo sinal
        struct Case { const char* name; const char* params; double oldDb; };
        for (const auto& c : { Case { "boost",     R"({ "mode": 0, "gain": 14, "tone": 5000, "level": 0 })",  -10.65 },
                               Case { "overdrive", R"({ "mode": 1, "gain": 18, "tone": 4500, "level": -3 })", -10.36 },
                               Case { "fuzz",      R"({ "mode": 2, "gain": 30, "tone": 3000, "level": -6 })",  -6.64 } })
            for (const bool bypass : { false, true })
            {
                TimbrexProcessor p;
                useTempSettings (p, tmp);
                const auto r = p.loadPresetJson (v2 (R"({ "id": "gate1", "type": "gate", "params": { "threshold": -100 } }, )" + drive ("drive1", c.params, bypass)
                                                     + R"(, { "id": "delay1", "type": "delay" })"));
                const auto chain = p.getChain();
                const juce::String what = juce::String (c.name) + (bypass ? " desligado" : "");
                check (r.ok && r.warnings.isEmpty() && ! r.newerVersion && chain[1] == "greendrive1" && chain[chain.size() - 1] == "delay1"
                           && chain.size() == (chain.contains ("boost1") ? 4 : 3) && (! chain.contains ("boost1") || chain[2] == "boost1"),
                       what + ": Green Drive na posição do Drive (" + chain.joinIntoString (",") + ")");
                check ((param (p, "greendrive1.bypass") > 0.5f) == bypass && (! chain.contains ("boost1") || (param (p, "boost1.bypass") > 0.5f) == bypass),
                       what + ": bypass preservado");
                if (! bypass)
                {
                    const double got = levelDb (p);
                    check (std::abs (got - c.oldDb) < 2.0, what + ": nível "_u + juce::String (got, 1) + " dB, era " + juce::String (c.oldDb, 1) + " dB");
                }
            }

        const juce::String two = drive ("drive1", R"({ "mode": 0, "gain": 14, "tone": 5000, "level": 0 })", false) + ", "
                               + drive ("drive2", R"({ "mode": 1, "gain": 32, "tone": 3800, "level": -6 })", false);
        {
            TimbrexProcessor p;
            useTempSettings (p, tmp);
            const auto r = p.loadPresetJson (v2 (two));
            check (r.ok && r.warnings.isEmpty() && p.getChain() == juce::StringArray { "greendrive1", "boost1", "greendrive2" },
                   "dois drives (ao segundo falta menos de 1 dB, sem Boost): " + p.getChain().joinIntoString (","));
            const double got = levelDb (p);
            check (std::abs (got - (-6.35)) < 2.0, "dois drives: nível "_u + juce::String (got, 1) + " dB, era -6.4 dB");
            const auto saved = p.getPresetJson();
            check (! saved.contains ("\"drive\",") && juce::JSON::parse (saved)["version"] == juce::var (preset::currentVersion), "salvar grava a versão atual, sem o bloco drive"_u);
        }
        {   // id ocupado: o Green Drive que já existia fica com o dele
            TimbrexProcessor p;
            useTempSettings (p, tmp);
            const auto r = p.loadPresetJson (v2 (R"({ "id": "greendrive1", "type": "greendrive", "params": { "drive": 0.9 } }, )"
                                                 + drive ("drive1", R"({ "mode": 1, "gain": 22 })", false)));
            check (r.ok && r.warnings.isEmpty() && p.getChain()[0] == "greendrive1" && p.getChain()[1] == "greendrive2"
                       && near (param (p, "greendrive1.drive"), 0.9f) && std::abs (param (p, "greendrive2.drive") - 0.13f) < 0.006f,
                   "id ocupado: instância livre, sem mexer no dono ("_u + p.getChain().joinIntoString (",") + ")");
        }
        {   // sem instância livre: pula com aviso (ADR-005, regra 5) e sem deixar o Boost de compensação órfão
            TimbrexProcessor p;
            useTempSettings (p, tmp);
            const auto r = p.loadPresetJson (v2 (R"({ "id": "greendrive1", "type": "greendrive" }, { "id": "greendrive2", "type": "greendrive" }, { "id": "greendrive3", "type": "greendrive" }, { "id": "greendrive4", "type": "greendrive" }, )"
                                                 + drive ("drive1", R"({ "mode": 1, "gain": 22 })", false)));
            check (r.ok && r.warnings.size() == 1 && p.getChain() == juce::StringArray { "greendrive1", "greendrive2", "greendrive3", "greendrive4" },
                   "sem vaga: pulado com um aviso, sem Boost ("_u + p.getChain().joinIntoString (",") + ")");
        }
        {   // uma vaga para dois drives: fica o primeiro do sinal, com o Boost dele
            TimbrexProcessor p;
            useTempSettings (p, tmp);
            const auto r = p.loadPresetJson (v2 (R"({ "id": "greendrive1", "type": "greendrive" }, { "id": "greendrive2", "type": "greendrive" }, { "id": "greendrive3", "type": "greendrive" }, )" + drive ("drive1", R"({ "mode": 1, "gain": 22 })", false)
                                                 + ", " + drive ("drive2", R"({ "mode": 1, "gain": 36 })", false)));
            check (r.ok && r.warnings.size() == 1 && p.getChain() == juce::StringArray { "greendrive1", "greendrive2", "greendrive3", "greendrive4", "boost1" }
                       && std::abs (param (p, "greendrive4.drive") - 0.13f) < 0.006f,
                   "uma vaga para dois drives: fica o primeiro ("_u + p.getChain().joinIntoString (",") + ")");
        }
        {   // v1 -> v2 -> v3, com parâmetros ausentes (padrões do Drive) e fora da faixa (limitados)
            TimbrexProcessor p;
            useTempSettings (p, tmp);
            const auto r = p.loadPresetJson (R"({ "format": "timbrex", "version": 1, "chain": [ { "id": "drive1", "type": "drive" },
                                                  { "id": "drive2", "type": "drive", "params": { "mode": 99, "gain": 1e9, "tone": -5, "level": -1e9 } },
                                                  { "id": "reverb1", "type": "reverb", "params": { "type": 1 } } ] })");
            check (r.ok && r.warnings.isEmpty() && p.getChain()[0] == "greendrive1" && p.getChain().contains ("greendrive2") && p.getChain().contains ("hall1")
                       && near (param (p, "greendrive1.drive"), 0.0f) && near (param (p, "greendrive2.drive"), 1.0f) && near (param (p, "greendrive2.tone"), 0.0f),
                   "v1 com drive: passa pelas duas migrações ("_u + p.getChain().joinIntoString (",") + ")");
        }
        {   // Boost de compensação sem instância livre: o Green Drive entra, o Boost é pulado com aviso
            TimbrexProcessor p;
            useTempSettings (p, tmp);
            const auto r = p.loadPresetJson (v2 (R"({ "id": "boost1", "type": "boost" }, { "id": "boost2", "type": "boost" }, { "id": "boost3", "type": "boost" }, { "id": "boost4", "type": "boost" }, )"
                                                 + drive ("drive1", R"({ "mode": 1, "gain": 22 })", false)));
            check (r.ok && r.warnings.size() == 1 && r.warnings[0].contains ("boost")
                       && p.getChain() == juce::StringArray { "boost1", "boost2", "boost3", "boost4", "greendrive1" }, "sem Boost livre: pulado com um aviso"_u);
        }
        {   // estado de sessão do host: o JSON v2 e o XML antigo
            TimbrexProcessor a, b;
            useTempSettings (a, tmp);
            const auto json = v2 (two);
            a.setStateInformation (json.toRawUTF8(), (int) json.getNumBytesAsUTF8());
            check (a.getChain() == juce::StringArray { "greendrive1", "boost1", "greendrive2" }, "estado do host v2: migrado"_u);

            juce::XmlElement xml ("Timbrex");
            xml.setAttribute ("chain", "gate1,drive1");
            for (const auto& [id, value] : std::initializer_list<std::pair<const char*, double>> {
                     { "drive1.mode", 2.0 }, { "drive1.gain", 30.0 }, { "drive1.tone", 3000.0 }, { "drive1.level", -6.0 }, { "drive1.bypass", 1.0 } })
            {
                auto* e = xml.createNewChildElement ("PARAM");
                e->setAttribute ("id", id);
                e->setAttribute ("value", value);
            }
            juce::MemoryBlock data;
            juce::AudioProcessor::copyXmlToBinary (xml, data);
            useTempSettings (b, tmp);
            b.setStateInformation (data.getData(), (int) data.getSize());
            check (b.getChain()[1] == "greendrive1" && param (b, "greendrive1.bypass") > 0.5f && near (param (b, "greendrive1.drive"), 1.0f),
                   "estado XML antigo com drive: migrado ("_u + b.getChain().joinIntoString (",") + ")");

            // valor não finito no XML (estado corrompido): vale o padrão, como no JSON
            xml.setAttribute ("chain", "drive1,delay1");
            for (auto* e : xml.getChildIterator())
                e->setAttribute ("value", "nan");
            auto* mix = xml.createNewChildElement ("PARAM");
            mix->setAttribute ("id", "delay1.mix");
            mix->setAttribute ("value", "inf");
            juce::AudioProcessor::copyXmlToBinary (xml, data);
            TimbrexProcessor c, defaults;
            useTempSettings (c, tmp);
            useTempSettings (defaults, tmp);
            c.setStateInformation (data.getData(), (int) data.getSize());
            defaults.loadPresetJson (v2 (drive ("drive1", "{}", false) + R"(, { "id": "delay1", "type": "delay" })"));
            bool same = c.getChain() == defaults.getChain();
            for (const auto* id : { "greendrive1.drive", "greendrive1.tone", "greendrive1.level", "boost1.gain", "delay1.mix" })
                same = same && near (param (c, id), param (defaults, id));
            check (same, "estado XML com nan/inf: valores padrão ("_u + c.getChain().joinIntoString (",") + ")");
        }
        // presets de fábrica: já na versão atual e sem aviso
        int factory = 0;
        for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
        {
            const juce::String resource (BinaryData::namedResourceList[i]);
            if (! resource.endsWith ("_timbrex"))
                continue;
            ++factory;
            int size = 0;
            const char* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size);
            const auto text = juce::String::fromUTF8 (data, size);
            TimbrexProcessor p;
            useTempSettings (p, tmp);
            const auto r = p.loadPresetJson (text);
            check (r.ok && r.warnings.isEmpty() && juce::JSON::parse (text)["version"] == juce::var (preset::currentVersion),
                   resource + ": versão atual, sem aviso"_u);
        }
        check (factory == 5, "os 5 presets de fábrica foram conferidos"_u);
    }

    // Item de revisão: remover e readicionar o mesmo id em menos de 20 ms, e arquivo do estado que não carrega.
    void testRaceFixes (const juce::File& nam)
    {
        std::cout << "Remover e readicionar o amp com o audio rodando; estado com arquivo ausente num bloco que ja tinha arquivo" << std::endl;
        constexpr double sr = 48000.0;
        constexpr int block = 128, blocks = 400, at = 120;
        const float dryStep = (float) (0.5 * 2.0 * juce::MathConstants<double>::pi * 110.0 / sr);

        {
            TimbrexProcessor proc;
            proc.prepareToPlay (sr, block);
            for (const auto* id : { "gate1", "cab1", "delay1", "room1" })
                proc.removeBlock (id);
            setParam (proc, ParamIDs::outputGain, 0.0f);
            check (proc.loadBlockFile ("amp1", nam).isEmpty(), "amp1: captura carregada"_u);

            const auto x = makeSine (blocks * block, sr, 110.0);
            std::vector<float> y (x.size());
            juce::AudioBuffer<float> buffer (2, block);
            juce::MidiBuffer midi;
            for (int b = 0; b < blocks; ++b)
            {
                if (b == at)
                {
                    check (proc.removeBlock ("amp1"), "amp1 removido"_u);
                    check (proc.addBlock ("amp") == "amp1", "amp1 readicionado antes da troca ser adotada"_u);
                }
                buffer.copyFrom (0, 0, x.data() + b * block, block);
                buffer.copyFrom (1, 0, x.data() + b * block, block);
                proc.processBlock (buffer, midi);
                std::copy (buffer.getReadPointer (0), buffer.getReadPointer (0) + block, y.begin() + b * block);
                TimbrexProcessorTestAccess::tick (proc);   // o timer de 10 Hz (a cada bloco: o pior caso)
            }
            const float regime = maxStep (y, (at - 30) * block, at * block);
            const float event = maxStep (y, at * block - 4, (at + 60) * block);
            check (event <= juce::jmax (regime, dryStep) * 1.2f,
                   "remover e readicionar não gera estalo (maior salto "_u + juce::String (event, 4) + ", regime " + juce::String (regime, 4)
                       + ", seno seco " + juce::String (dryStep, 4) + ")");
            float maxDiff = 0.0f;
            for (size_t i = x.size() - 4800; i < x.size(); ++i)
                maxDiff = juce::jmax (maxDiff, std::abs (y[i] - x[i]));
            check (proc.getChain() == juce::StringArray { "amp1" } && proc.getBlockFile ("amp1") == juce::File() && maxDiff < 1.0e-5f,
                   "amp1 volta à cadeia sem captura (passagem direta, diferença "_u + juce::String (maxDiff, 7) + ")");
        }

        // Estado com arquivo ausente num bloco que JÁ tinha arquivo: o bloco fica sem captura e marcado.
        {
            const auto json = oneBlockPreset ("amp1", "amp", "Capturas/sumiu.nam", "/nao/existe/sumiu.nam");
            auto make = [&] (bool withFileBefore)
            {
                auto proc = std::make_unique<TimbrexProcessor>();
                proc->prepareToPlay (sr, block);
                if (withFileBefore)
                    proc->loadBlockFile ("amp1", nam);
                const auto data = json.toRawUTF8();
                proc->setStateInformation (data, (int) json.getNumBytesAsUTF8());   // como o host: sem passar pela API de preset
                TimbrexProcessorTestAccess::tick (*proc);
                return proc;
            };
            auto had = make (true), never = make (false);
            check (had->getBlockFile ("amp1") == juce::File() && had->getMissingFile ("amp1").getFileName() == "sumiu.nam", "estado: amp1 sem arquivo e marcado como ausente"_u);
            const auto input = makeRichSignal (48000, sr, 0.3, 1.0);
            const std::vector<float> first (input.begin(), input.begin() + 24000), second (input.begin() + 24000, input.end());
            renderProcessor (*had, first, block);     // a troca de cadeia é adotada; o timer limpa a captura antiga depois dela
            renderProcessor (*never, first, block);
            TimbrexProcessorTestAccess::tick (*had);
            TimbrexProcessorTestAccess::tick (*never);
            const auto a = renderProcessor (*had, second, block);
            const auto b = renderProcessor (*never, second, block);
            check (a[0] == b[0] && a[1] == b[1], "o som é o do bloco sem captura (a antiga não continua tocando)"_u);
            check (jsonBlock (had->getPresetJson(), "amp1")["file"]["absolute"].toString() == "/nao/existe/sumiu.nam", "a referência do estado é mantida ao salvar"_u);
        }
    }

    struct CountListener final : juce::ChangeListener
    {
        int count = 0;
        void changeListenerCallback (juce::ChangeBroadcaster*) override { ++count; }
    };

    // TBX-725: preset novo = cadeia vazia, num passo só de desfazer. O que é do app e a calibração não mudam.
    void testNewPreset (const juce::File& nam)
    {
        std::cout << "Preset novo (TBX-725)" << std::endl;
        constexpr double sr = 48000.0;
        TimbrexProcessor p;
        p.prepareToPlay (sr, 128);
        check (p.loadPresetJson (R"({ "format": "timbrex", "version": 99, "name": "Meu", "global": { "inputGain": 6, "outputGain": -12 }, "chain": [ { "id": "amp1", "type": "amp" }, { "id": "delay2", "type": "delay", "params": { "mix": 0.7 } } ] })").ok
                   && p.loadBlockFile ("amp1", nam).isEmpty(), "(preset com captura, delay e ganhos próprios)"_u);
        setParam (p, ParamIDs::tunerMute, 0.0f);
        setParam (p, ParamIDs::limiter, 0.0f);
        p.setBlockEnabled ("delay2", false);
        const auto before = p.getPresetJson();
        juce::String calls;

        p.newPreset ([&] (bool isNew) { calls << (isNew ? "novo " : "volta "); });
        check (p.getChain().isEmpty() && p.getPresetName().isEmpty() && p.getBlockFile ("amp1") == juce::File() && ! p.isPresetFromNewerVersion(), "cadeia vazia, sem nome e sem captura"_u);
        check (near (param (p, ParamIDs::inputGain), 6.0f) && near (param (p, ParamIDs::outputGain), -12.0f) && param (p, ParamIDs::limiter) < 0.5f && param (p, ParamIDs::tunerMute) < 0.5f,
               "ganho de entrada, volume, limitador e afinador não mudam"_u);

        const auto in = makeRichSignal ((int) sr / 2, sr, 0.3, 0.0);
        renderProcessor (p, in, 128);   // troca de cadeia e rampas
        const auto y = renderProcessor (p, in, 128)[0];
        const float gain = juce::Decibels::decibelsToGain (6.0f - 12.0f);
        float err = 0.0f;
        for (size_t i = 0; i < y.size(); ++i) err = juce::jmax (err, std::abs (y[i] - gain * in[i]));
        check (err < 1.0e-4f, "cadeia vazia: o som passa limpo, só com os ganhos (erro "_u + juce::String (err, 7) + ")");

        check (p.undo() && p.getPresetJson() == before && p.getBlockFile ("amp1") == nam && p.isPresetFromNewerVersion(), "um desfazer traz tudo de volta: blocos, valores, nome e captura"_u);
        check (p.redo() && p.getChain().isEmpty() && p.getPresetName().isEmpty() && near (param (p, ParamIDs::inputGain), 6.0f), "refazer volta ao preset novo"_u);
        check (calls == "novo volta novo ", "quem pediu é avisado em cada sentido ("_u + calls.trim() + ")");
        p.undo();
        check (p.canUndo() && p.undo() && param (p, "delay2.bypass") < 0.5f, "o histórico de antes do preset novo continua valendo"_u);

        // com o áudio rodando: o maior salto entre amostras ao começar o preset novo (e ao desfazer) não passa do regime. Sem Delay: ele repete, depois do fade, o transitório com que
        // a captura entra na cadeia, também ao carregar um preset (não é da troca)
        check (p.loadPresetJson (R"({ "format": "timbrex", "version": 3, "chain": [ { "id": "amp1", "type": "amp" }, { "id": "eq1", "type": "eq" } ] })").ok
                   && p.loadBlockFile ("amp1", nam.getSiblingFile ("wavenet_a1_standard.nam")).isEmpty(), "(amp com captura e EQ)");
        juce::MidiBuffer midi;
        int phase = 0;
        float last = 0.0f;
        const auto maxStep = [&] (int blocks)
        {
            float m = 0.0f;
            for (int b = 0; b < blocks; ++b)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int i = 0; i < 128; ++i, ++phase)
                    for (int ch = 0; ch < 2; ++ch)
                        buf.setSample (ch, i, 0.1f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * phase / sr));
                p.processBlock (buf, midi);
                for (int i = 0; i < 128; ++i) { m = juce::jmax (m, std::abs (buf.getSample (0, i) - last)); last = buf.getSample (0, i); }
            }
            return m;
        };
        maxStep (400);
        const float full = maxStep (200);
        p.newPreset();
        const float toNew = maxStep (200), clean = maxStep (200);
        p.undo();
        const float back = maxStep (400);
        check (toNew <= 1.2f * juce::jmax (full, clean) && back <= 1.2f * juce::jmax (full, clean), "sem estalo: maior salto "_u + juce::String (toNew, 4) + " ao começar e " + juce::String (back, 4) + " ao desfazer (regime "
                   + juce::String (full, 4) + " com a cadeia, " + juce::String (clean, 4) + " sem)");
    }

    // TBX-726: excluir presets (do usuário: Lixeira; de fábrica: escondidos por chave nas preferências).
    // A ida à Lixeira é sempre a falsa: o teste não deixa nada na Lixeira do usuário.
    void testDeletePresets()
    {
        std::cout << "Excluir presets (TBX-726)" << std::endl;
        TempDir tmp;
        const auto library = tmp.dir.getChildFile ("Biblioteca"), trash = tmp.dir.getChildFile ("Lixeira");
        trash.createDirectory();
        TimbrexProcessor p;
        useTempSettings (p, tmp);
        p.setLibraryFolder (library);
        p.prepareToPlay (48000.0, 128);

        int trashed = 0;
        bool trashWorks = true;
        const auto fakeTrash = [&] (const juce::File& f)
        {
            if (! trashWorks || ! f.isAChildOf (library))   // nada de fora da biblioteca de teste é tocado
                return false;
            ++trashed;
            return f.moveFileTo (trash.getNonexistentChildFile (f.getFileNameWithoutExtension(), ".timbrex", false));
        };
        ui::PresetSession s (p);
        s.moveToTrash = fakeTrash;

        const auto names = [] (ui::PresetSession& session)
        {
            juce::StringArray out;
            for (const auto& e : session.scan())
                out.add (e.name);
            return out.joinIntoString (" | ");
        };
        const auto entry = [] (ui::PresetSession& session, const juce::String& name)
        {
            for (const auto& e : session.scan())
                if (e.name == name)
                    return e;
            check (false, "preset não encontrado na lista: "_u + name);
            return ui::PresetSession::Entry();
        };
        const auto tweak = [&] (float v) { setParam (p, "room1.mix", v); };
        const auto soundOf = [&]   // tudo menos o nome
        {
            auto v = juce::JSON::parse (p.getPresetJson());
            v.getDynamicObject()->removeProperty ("name");
            return juce::JSON::toString (v);
        };

        // --- de fábrica: escondidos ---
        const juce::String all = "Bright Clean | British Crunch | Modern High Gain | Ambient | Lyrical Solo";
        check (names (s) == all, "os 5 de fábrica na lista: "_u + names (s));
        check (s.remove (entry (s, "British Crunch")).isEmpty() && names (s) == "Bright Clean | Modern High Gain | Ambient | Lyrical Solo", "de fábrica excluído sai da lista: "_u + names (s));
        check (trashed == 0 && ui::Preferences::get ("hiddenFactoryPresets") == "crunch", "guardado nas preferências pela chave do recurso ('"_u + ui::Preferences::get ("hiddenFactoryPresets") + "'), sem Lixeira");
        check (ui::PresetSession::factoryNames().joinIntoString (" | ") == names (s) && ui::PresetSession::visibleFactory()[1].factory == 2,
               "factoryNames e visibleFactory só têm os visíveis, cada um com o índice do próprio recurso"_u);
        {
            ui::PresetSession reopened (p);
            check (names (reopened) == names (s), "continua excluído numa sessão nova (reabrir o app)"_u);
        }
        check (s.load (entry (s, "Bright Clean")).ok && s.neighbour (1) && s.neighbour (1)->name == "Modern High Gain" && s.neighbour (-1)->name == "Lyrical Solo", "← → pulam o excluído"_u);

        ui::Preferences::set ("hiddenFactoryPresets", "do-futuro crunch");
        check (names (s) == "Bright Clean | Modern High Gain | Ambient | Lyrical Solo", "chave desconhecida nas preferências não muda nada"_u);
        check (s.remove (entry (s, "Ambient")).isEmpty() && ui::Preferences::get ("hiddenFactoryPresets") == "do-futuro crunch ambiente",
               "e é preservada ao excluir outro ('"_u + ui::Preferences::get ("hiddenFactoryPresets") + "')");
        ui::PresetSession::restoreFactory();
        check (names (s) == all && ui::Preferences::get ("hiddenFactoryPresets").isEmpty(), "Restore factory presets devolve todos"_u);

        // --- excluir o preset aberto: o som fica, vira Untitled ---
        check (s.load (entry (s, "Bright Clean")).ok, "(Bright Clean aberto)");
        auto sound = soundOf();
        juce::MemoryBlock dawState;
        p.getStateInformation (dawState);
        const bool couldUndo = p.canUndo();
        check (s.remove (entry (s, "Bright Clean")).isEmpty(), "excluir o de fábrica aberto"_u);
        check (s.getName() == "Untitled" && p.getPresetName().isEmpty() && ! s.getCurrent() && ! s.canSaveInPlace() && ! s.isModified(),
               "vira 'Untitled', sem preset atual e sem o ponto de modificado"_u);
        check (soundOf() == sound && p.canUndo() == couldUndo, "cadeia, valores, ganhos e histórico não mudam"_u);
        ui::PresetSession::restoreFactory();

        check (s.saveAs ("Base", {}).isEmpty() && s.saveAs ("Outro", "Live").isEmpty() && s.load (entry (s, "Base")).ok, "(Base e Live/Outro salvos, Base aberto)");
        p.getStateInformation (dawState);
        sound = soundOf();
        const auto base = library.getChildFile ("Presets/Base.timbrex"), outro = library.getChildFile ("Presets/Live/Outro.timbrex");

        // a Lixeira falhou: nada some
        trashWorks = false;
        check (s.remove (entry (s, "Base")).contains ("Trash") && base.existsAsFile() && names (s).contains ("Base") && s.getName() == "Base" && s.canSaveInPlace(),
               "falha ao mover para a Lixeira: mensagem, arquivo e preset atual ficam"_u);
        trashWorks = true;

        check (s.remove (entry (s, "Outro")).isEmpty() && trashed == 1 && ! outro.existsAsFile() && s.getName() == "Base" && s.canSaveInPlace(),
               "excluir outro preset não mexe no aberto"_u);
        check (s.remove (entry (s, "Base")).isEmpty() && trashed == 2 && ! base.existsAsFile() && ! names (s).contains ("Base"), "o aberto vai para a Lixeira e sai da lista"_u);
        check (s.getName() == "Untitled" && ! s.canSaveInPlace() && ! s.isModified() && soundOf() == sound, "vira 'Untitled', som igual"_u);
        check (s.save().isNotEmpty() && ! base.existsAsFile(), "Save não recria o arquivo excluído (pede nome)"_u);
        {
            TimbrexProcessor daw;
            useTempSettings (daw, tmp);
            daw.setLibraryFolder (library);
            daw.setStateInformation (dawState.getData(), (int) dawState.getSize());
            check (daw.getChain() == p.getChain() && daw.getPresetName() == "Base", "a sessão da DAW salva com o preset excluído continua abrindo"_u);
        }

        // mudanças não salvas continuam protegidas
        check (s.saveAs ("Base", {}).isEmpty(), "(Base de novo)");
        const float saved = param (p, "room1.mix");
        tweak (0.9f);
        check (s.isModified() && s.remove (entry (s, "Base")).isEmpty() && s.getName() == "Untitled" && s.isModified() && near (param (p, "room1.mix"), 0.9f),
               "excluir o aberto com mudanças não salvas: o ponto de modificado fica"_u);
        tweak (saved);
        check (! s.isModified(), "voltar ao valor salvo apaga o ponto"_u);

        // arquivo que já sumiu do disco
        check (s.saveAs ("Sumido", {}).isEmpty(), "(salvo)");
        const auto gone = entry (s, "Sumido");
        const int before = trashed;
        gone.file.deleteFile();
        check (s.remove (gone).isEmpty() && trashed == before && s.getName() == "Untitled" && ! names (s).contains ("Sumido"), "arquivo que já sumiu: sai da lista sem erro"_u);

        // painel do plugin reaberto: a sessão não sabe o preset atual, só o nome
        check (s.saveAs ("Reaberto", {}).isEmpty(), "(salvo)");
        {
            ui::PresetSession reopened (p);
            reopened.moveToTrash = fakeTrash;
            check (reopened.isOpen (entry (reopened, "Reaberto")) && reopened.remove (entry (reopened, "Reaberto")).isEmpty() && reopened.getName() == "Untitled" && ! reopened.isModified(),
                   "sessão nova: excluir o preset de mesmo nome que está na barra também vira 'Untitled'"_u);
        }

        // --- desfazer um New não ressuscita o excluído ---
        for (const bool factory : { false, true })
        {
            const juce::String name = factory ? "Ambient" : "Velho";
            check (factory ? s.load (entry (s, name)).ok : s.saveAs (name, {}).isEmpty(), "(aberto: "_u + name + ")");
            const auto e = entry (s, name);
            sound = soundOf();
            s.newPreset();
            check (s.remove (e).isEmpty(), "(excluído depois do New)"_u);
            check (p.undo() && soundOf() == sound && ! p.getChain().isEmpty(), "desfazer o New devolve o som"_u);
            check (! s.getCurrent() && s.getName() == "Untitled" && ! s.canSaveInPlace() && ! s.isModified() && (factory || ! e.file.existsAsFile()),
                   "sem referência ao preset excluído: "_u + name);
            check (p.redo() && p.getChain().isEmpty() && p.undo() && s.getName() == "Untitled", "refazer e desfazer de novo"_u);
        }

        // --- tudo excluído ---
        for (const auto& e : ui::PresetSession::visibleFactory())
            check (s.remove (e).isEmpty(), "excluído: "_u + e.name);
        check (ui::PresetSession::factoryNames().isEmpty(), "todos os de fábrica excluídos"_u);
        check (s.saveAs ("Um", {}).isEmpty() && s.saveAs ("Dois", {}).isEmpty(), "(dois do usuário)"_u);
        {
            ui::PresetSession reopened (p);
            reopened.scan();
            p.setPresetName ({});
            check (reopened.neighbour (1).has_value() && ! reopened.neighbour (1)->isFactory(), "sem preset aberto e sem os de fábrica, ← → andam nos do usuário"_u);
        }
        for (const auto& e : std::vector<ui::PresetSession::Entry> (s.scan()))
            check (s.remove (e).isEmpty(), "excluído: "_u + e.name);
        check (s.scan().empty() && ! s.neighbour (1) && ! s.neighbour (-1), "lista vazia: ← → não fazem nada"_u);
        ui::PresetSession::restoreFactory();
    }

    void testUndo (const juce::File& nam)
    {
        std::cout << "Desfazer e refazer (TBX-207)" << std::endl;
        const auto ir = makeTestIr();
        TimbrexProcessor p;
        const auto initial = p.getPresetJson();
        CountListener listener;
        p.getUndoManager().addChangeListener (&listener);
        check (! p.canUndo() && ! p.canRedo(), "histórico vazio no começo"_u);

        auto gesture = [&] (const juce::String& id, std::initializer_list<float> steps)
        {
            auto* prm = p.apvts.getParameter (id);
            prm->beginChangeGesture();
            for (auto v : steps)
                prm->setValueNotifyingHost (prm->convertTo0to1 (v));
            prm->endChangeGesture();
        };

        // Parâmetro: um arraste = um desfazer; sem gesto (automação) não entra.
        {
            const float start = param (p, "delay1.mix");
            gesture ("delay1.mix", { 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f });
            check (p.canUndo() && near (param (p, "delay1.mix"), 0.7f), "arraste do knob: pode desfazer"_u);
            p.undo();
            check (near (param (p, "delay1.mix"), start) && ! p.canUndo() && p.canRedo(), "um desfazer volta o arraste inteiro ("_u + juce::String (start) + ")");
            p.redo();
            check (near (param (p, "delay1.mix"), 0.7f) && ! p.canRedo(), "refazer volta ao valor final"_u);
            p.undo();
            gesture ("delay1.mix", {});   // clicou e soltou sem mexer
            automate (p, "delay1.mix", 0.9f);   // automação do host
            p.getUndoManager().clearUndoHistory();
            check (! p.canUndo(), "clique sem mexer e automação não entram no histórico"_u);
            automate (p, "delay1.mix", start);

            gesture ("delay1.time", { 100.0f, 200.0f });
            gesture ("delay1.feedback", { 0.5f });
            p.undo();
            check (near (param (p, "delay1.feedback"), 0.35f) && near (param (p, "delay1.time"), 200.0f), "dois arrastes: o primeiro desfazer só desfaz o último"_u);
            p.undo();
            check (near (param (p, "delay1.time"), 380.0f) && ! p.canUndo(), "e o segundo desfaz o outro"_u);
        }

        // Ligar e desligar.
        {
            p.setBlockEnabled ("delay1", false);
            check (param (p, "delay1.bypass") == 1.0f && p.canUndo(), "desligar entra no histórico"_u);
            p.undo();
            check (param (p, "delay1.bypass") == 0.0f, "desfazer religa"_u);
            p.redo();
            check (param (p, "delay1.bypass") == 1.0f, "refazer desliga"_u);
            p.undo();
        }

        // Adicionar: os parâmetros da instância voltam ao padrão e desfazer devolve os de antes.
        {
            gesture ("delay2.time", { 700.0f });
            p.removeBlock ("delay2");   // (delay2 ainda não estava na cadeia: nada a remover)
            check (p.getChain().size() == 5, "(delay2 fora da cadeia: remover não faz nada)"_u);
            p.getUndoManager().clearUndoHistory();
            const auto id = p.addBlock ("delay", 1);
            check (id == "delay2" && p.getChain() == juce::StringArray { "gate1", "delay2", "amp1", "cab1", "delay1", "room1" }, "adicionar: delay2 na posição 1"_u);
            check (near (param (p, "delay2.time"), 380.0f), "instância adicionada no padrão"_u);
            p.undo();
            check (p.getChain() == juce::StringArray { "gate1", "amp1", "cab1", "delay1", "room1" } && near (param (p, "delay2.time"), 700.0f), "desfazer: sai da cadeia e devolve os parâmetros de antes"_u);
            p.redo();
            check (p.getChain().contains ("delay2") && near (param (p, "delay2.time"), 380.0f), "refazer: volta no padrão"_u);
            p.undo();
        }

        // Mover.
        {
            p.getUndoManager().clearUndoHistory();
            const auto before = p.getChain();
            check (p.moveBlock ("room1", 0), "mover"_u);
            check (p.getChain()[0] == "room1", "room1 foi para o começo"_u);
            p.undo();
            check (p.getChain() == before, "desfazer: ordem de antes"_u);
            p.redo();
            check (p.getChain()[0] == "room1", "refazer: de novo no começo"_u);
            p.undo();
            const bool had = p.canUndo();
            p.moveBlock ("gate1", 0);   // mesmo lugar
            check (! had && ! p.canUndo(), "mover para o mesmo lugar não cria ação"_u);
        }

        // Remover (com arquivo) e adicionar.
        {
            p.getUndoManager().clearUndoHistory();
            check (p.loadBlockFile ("cab1", ir).isEmpty() && p.loadBlockFile ("amp1", nam).isEmpty(), "arquivos carregados"_u);
            p.getUndoManager().clearUndoHistory();
            const auto before = p.getChain();
            check (p.removeBlock ("cab1") && ! p.getChain().contains ("cab1") && p.getBlockFile ("cab1") == juce::File(), "remover tira o bloco e o arquivo"_u);
            p.undo();
            check (p.getChain() == before && p.getBlockFile ("cab1") == ir, "desfazer: mesmo lugar, com o arquivo de volta"_u);
            p.redo();
            check (! p.getChain().contains ("cab1") && p.getBlockFile ("cab1") == juce::File(), "refazer: removido de novo, sem arquivo"_u);
            p.undo();
        }

        // Trocar arquivo.
        {
            p.getUndoManager().clearUndoHistory();
            const auto other = nam.getSiblingFile ("lstm.nam");
            check (p.loadBlockFile ("amp1", other).isEmpty() && p.getBlockFile ("amp1") == other, "troca de arquivo"_u);
            check (p.loadBlockFile ("amp1", nam.getSiblingFile ("naoexiste.nam")).isNotEmpty() && ! p.canRedo() && p.getBlockFile ("amp1") == other, "troca que falha não entra no histórico e o arquivo fica"_u);
            p.undo();
            check (p.getBlockFile ("amp1") == nam, "desfazer: arquivo anterior"_u);
            p.redo();
            check (p.getBlockFile ("amp1") == other, "refazer: arquivo novo"_u);
            p.undo();
            p.clearBlockFile ("amp1");
            check (p.getBlockFile ("amp1") == juce::File(), "remover o arquivo"_u);
            p.undo();
            check (p.getBlockFile ("amp1") == nam, "desfazer: o arquivo volta"_u);
            p.redo();
            check (p.getBlockFile ("amp1") == juce::File(), "refazer: sem arquivo"_u);
        }

        // Sequência inteira: desfazer tudo volta ao começo; refazer tudo volta ao fim; uma ação por gesto.
        {
            TimbrexProcessor q;
            q.getUndoManager().clearUndoHistory();
            const auto j0 = q.getPresetJson();
            q.addBlock ("greendrive", 1);
            q.addBlock ("delay");
            q.moveBlock ("room1", 0);
            auto* t = q.apvts.getParameter ("delay2.time");
            t->beginChangeGesture();
            for (float v : { 120.0f, 130.0f, 140.0f, 150.0f })
                t->setValueNotifyingHost (t->convertTo0to1 (v));
            t->endChangeGesture();
            q.setBlockEnabled ("cab1", false);
            q.loadBlockFile ("amp1", nam);
            q.loadBlockFile ("cab1", ir);
            q.removeBlock ("amp1");
            q.clearBlockFile ("cab1");
            const auto j1 = q.getPresetJson();
            int undos = 0;
            while (q.canUndo() && undos < 50) { q.undo(); ++undos; }
            check (undos == 9, "nove gestos = nove desfazeres ("_u + juce::String (undos) + ")");
            check (q.getPresetJson() == j0, "desfazer tudo volta ao começo"_u);
            int redos = 0;
            while (q.canRedo() && redos < 50) { q.redo(); ++redos; }
            check (redos == 9 && q.getPresetJson() == j1, "refazer tudo volta ao fim"_u);

            // Carregar preset limpa o histórico.
            check (q.canUndo(), "(há histórico antes de carregar)"_u);
            q.loadPresetJson (j0);
            check (! q.canUndo() && ! q.canRedo(), "carregar preset limpa o histórico"_u);
        }

        juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
        check (listener.count > 0, "o UndoManager avisa os ouvintes (botões da barra superior)"_u);
        p.getUndoManager().removeChangeListener (&listener);
        check (initial.isNotEmpty(), "(estado inicial lido)"_u);
        ir.deleteFile();
    }

    // Defeitos da revisão do TBX-206/207.
    void testReviewFixes (const juce::File& nam)
    {
        std::cout << "Revisao TBX-206/207: JSON hostil, limites, versao, floats, desfazer com estado do host" << std::endl;
        TempDir tmp;
        useTempSettings (*std::make_unique<TimbrexProcessor>(), tmp);
        const juce::String head = R"({ "format": "timbrex", "version": 1, "chain": )";

        // 1) JSON profundo e arquivo enorme: recusados sem mudar nada (o parser do JUCE estouraria a pilha).
        {
            TimbrexProcessor p;
            setParam (p, "delay1.mix", 0.77f);
            const auto before = p.getPresetJson();
            const auto inChain  = head + juce::String::repeatedString ("[", 100000) + " }";
            const auto inParams = R"({ "format": "timbrex", "version": 1, "chain": [ { "type": "delay", "params": )" + juce::String::repeatedString ("[", 100000);
            const auto inObjects = head + "[ " + juce::String::repeatedString (R"({ "a": )", 100000);
            for (const auto& bad : { inChain, inParams, inObjects })
            {
                const auto r = p.loadPresetJson (bad);
                check (! r.ok && r.error.isNotEmpty() && p.getPresetJson() == before, "100 mil niveis: recusado com erro, nada muda ("_u + r.error + ")");
                p.setStateInformation (bad.toRawUTF8(), (int) bad.getNumBytesAsUTF8());
                check (p.getPresetJson() == before, "o mesmo pelo estado do host"_u);
            }

            // colchetes dentro de string (com aspas escapadas) não contam
            preset::Preset named;
            named.name = juce::String::repeatedString ("[", 40) + "\\\"" + juce::String::repeatedString ("{", 40);
            preset::Block b; b.id = "delay1"; b.type = "delay";
            named.chain.push_back (b);
            const auto r = p.loadPresetJson (preset::toJson (named));
            check (r.ok && p.getPresetName() == named.name.substring (0, preset::maxNameLength), "colchetes e aspas escapadas dentro de string não contam na profundidade"_u);

            const auto before2 = p.getPresetJson();
            const auto big = tmp.dir.getChildFile ("enorme.timbrex");
            big.replaceWithText (juce::String::repeatedString (" ", 10 * 1024 * 1024) + head + "[] }");
            const auto rb = p.loadPreset (big);
            check (! rb.ok && rb.error.isNotEmpty() && p.getPresetJson() == before2, "arquivo de 10 MB: recusado sem ler, nada muda"_u);
            const auto text = juce::String::repeatedString (" ", 10 * 1024 * 1024) + head + "[] }";
            check (! p.loadPresetJson (text).ok, "texto de 10 MB: recusado"_u);
            p.setStateInformation (text.toRawUTF8(), (int) text.getNumBytesAsUTF8());
            check (p.getPresetJson() == before2, "estado do host de 10 MB: nada muda"_u);
        }

        // 4) Preset enorme: lê só os primeiros blocos, um aviso, nome limitado.
        {
            TimbrexProcessor p;
            const auto t0 = juce::Time::getMillisecondCounter();
            const auto r = p.loadPresetJson (juce::String (R"({ "format": "timbrex", "version": 1, "name": ")") + juce::String::repeatedString ("n", 1000)
                                             + R"(", "chain": [ )" + juce::String::repeatedString (R"({ "type": "x" }, )", 200000) + R"({ "type": "delay" } ] })");
            const auto ms = (int) (juce::Time::getMillisecondCounter() - t0);
            check (r.ok && r.warnings.size() <= 70 && p.getChain().isEmpty(), "200 mil blocos: só os primeiros 64 lidos, poucos avisos ("_u + juce::String (r.warnings.size()) + ", " + juce::String (ms) + " ms)");
            check (p.getPresetName().length() == preset::maxNameLength, "nome limitado a "_u + juce::String (preset::maxNameLength) + " caracteres");

            juce::XmlElement xml ("Timbrex");
            xml.setAttribute ("chain", juce::String::repeatedString ("delay1,", 10000));
            preset::Preset legacy;
            check (preset::fromLegacyXml (xml, legacy) && (int) legacy.chain.size() == preset::maxBlocks, "estado XML antigo: no máximo 64 blocos"_u);
        }

        // 5) version fora da faixa: recusado sem UB; version mais nova avisa e o processor sabe.
        {
            TimbrexProcessor p;
            for (const auto* v : { "1e300", "4294967297", "1.5", "0", "-3", "1e7", "\"1\"" })
            {
                const auto r = p.loadPresetJson (R"({ "format": "timbrex", "version": )" + juce::String (v) + R"(, "chain": [] })");
                check (! r.ok && r.error.isNotEmpty(), "version "_u + v + " recusada"_u);
            }
            const auto r = p.loadPresetJson (R"({ "format": "timbrex", "version": 7, "chain": [] })");
            check (r.ok && r.newerVersion && p.isPresetFromNewerVersion(), "versão mais nova: LoadResult::newerVersion e isPresetFromNewerVersion()"_u);
            check (p.loadPresetJson (p.getPresetJson()).newerVersion == false && ! p.isPresetFromNewerVersion(), "preset da versão atual: sem a marca"_u);
            p.loadPresetJson (R"({ "format": "timbrex", "version": 7, "chain": [] })");
            const auto f = tmp.dir.getChildFile ("novo.timbrex");
            check (p.savePreset (f).isEmpty() && ! p.isPresetFromNewerVersion() && juce::JSON::parse (f.loadFileAsString())["version"] == juce::var (preset::currentVersion), "salvar grava a versão atual e tira a marca"_u);
        }

        // 6) Floats sem ruído no arquivo, e a ida e volta continua exata.
        {
            TimbrexProcessor p;
            setParam (p, "delay1.mix", 0.35f);
            const auto text = p.getPresetJson();
            check (text.contains ("\"mix\": 0.35") && ! text.contains ("0.3499") && ! text.contains ("0.3500"), "floats na forma curta (0.35, não 0.349999994...)"_u);
            TimbrexProcessor q;
            q.loadPresetJson (text);
            juce::String diff;
            check (sameParameters (p, q, diff) && q.getPresetJson() == text, "ida e volta exata "_u + diff);
        }

        // 2) Desfazer a remoção de amp/cab sem arquivo com o áudio parado: o bloco volta à cadeia PUBLICADA.
        for (const auto* id : { "amp1", "cab1" })
        {
            TimbrexProcessor p;
            p.prepareToPlay (48000.0, 128);
            p.removeBlock (id);
            p.undo();
            check (p.getChain().contains (id) && TimbrexProcessorTestAccess::publishedSize (p) == p.getChain().size(),
                   juce::String (id) + ": desfazer a remoção publica o bloco de volta (publicados "_u + juce::String (TimbrexProcessorTestAccess::publishedSize (p)) + " de " + juce::String (p.getChain().size()) + ")");
        }

        // 3) Estado do host numa thread de fora + histórico antigo: desfazer não duplica o bloco.
        {
            TimbrexProcessor src;
            juce::MemoryBlock state;
            src.getStateInformation (state);
            TimbrexProcessor p;
            p.removeBlock ("delay1");
            std::thread host ([&] { p.setStateInformation (state.getData(), (int) state.getSize()); });   // a cadeia muda aqui; o histórico só é limpo na thread de mensagens
            host.join();
            check (p.getChain().contains ("delay1"), "(o estado trouxe delay1 de volta)"_u);
            p.undo();
            p.redo();
            p.undo();
            const auto chain = p.getChain();
            juce::StringArray unique;
            unique.addArray (chain);
            unique.removeDuplicates (false);
            check (chain.size() == unique.size(), "desfazer/refazer com histórico de antes do estado não duplica blocos: "_u + chain.joinIntoString (","));
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            check (! p.canUndo(), "depois da thread de mensagens o histórico foi limpo"_u);
        }
        (void) nam;
    }

    // ---------------------------------------------------------------------------------------------
    // TBX-701: orçamento de processamento (só com --bench; não roda no ctest). Resultados e análise no ADR-008.
    // Mede o processBlock inteiro (ganho, cadeia, volume, limitador), com a cadeia montada pela API do processor,
    // como a interface faz. Saída em linhas "seção;campos" (separador ;) para tabular; "#" é cabeçalho. Tempos em µs.
    // ---------------------------------------------------------------------------------------------
    double allocatedMB()   // bytes vivos no malloc (conta também o que foi alocado e ainda não tocado); -1 fora do macOS
    {
       #if JUCE_MAC
        malloc_statistics_t stats {};
        malloc_zone_statistics (nullptr, &stats);
        return (double) stats.size_in_use / (1024.0 * 1024.0);
       #else
        return -1.0;
       #endif
    }

    struct BenchStats { double mean = 0, sd = 0, p99 = 0, worst = 0; int late = 0; };

    BenchStats benchSummary (std::vector<double>& us, double deadlineUs)
    {
        BenchStats s;
        double sum = 0.0, sq = 0.0;
        for (auto t : us)
        {
            sum += t;
            sq += t * t;
            s.late += t > deadlineUs ? 1 : 0;
        }
        s.mean = sum / (double) us.size();
        s.sd = std::sqrt (juce::jmax (0.0, sq / (double) us.size() - s.mean * s.mean));
        std::sort (us.begin(), us.end());
        s.p99 = us[(size_t) ((double) us.size() * 0.99)];
        s.worst = us.back();
        return s;
    }

    juce::String benchLine (const juce::String& head, const BenchStats& s, double deadlineUs)
    {
        const auto f = [] (double v) { return ";" + juce::String (v, 1); };
        return head + f (s.mean) + f (s.sd) + f (s.p99) + f (s.worst) + f (deadlineUs) + ";" + juce::String (s.late);
    }

    // Uma configuração de áudio (taxa, buffer) com um processor preparado uma vez; a cadeia muda pela API.
    struct BenchRig
    {
        double sr;
        int block;
        std::map<juce::String, juce::File> files;   // arquivo por "tipo" ou "tipo:variante" (amp, cab)
        TimbrexProcessor proc;
        std::vector<float> input;                   // 1 s de sinal, tocado em laço
        size_t pos = 0;
        juce::AudioBuffer<float> buffer { 2, block };
        juce::MidiBuffer midi;

        BenchRig (double rate, int size, std::map<juce::String, juce::File> f)
            : sr (rate), block (size), files (std::move (f)), input (makeRichSignal ((int) rate, rate, 0.3, 0.0))
        {
            proc.prepareToPlay (sr, block);
        }

        double deadlineUs() const { return 1.0e6 * block / sr; }
        int blocksFor (double seconds, int minBlocks) const { return juce::jmax (minBlocks, (int) (seconds * sr / block)); }

        double step()   // um callback; devolve o tempo do processBlock em µs
        {
            for (int i = 0; i < block; ++i, pos = (pos + 1) % input.size())
                buffer.setSample (0, i, input[pos]);
            buffer.clear (1, 0, block);
            const auto t0 = std::chrono::steady_clock::now();
            proc.processBlock (buffer, midi);
            return std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - t0).count();
        }

        bool channelsDiffer() const
        {
            for (int i = 0; i < block; ++i)
                if (std::abs (buffer.getSample (0, i) - buffer.getSample (1, i)) > 1.0e-6f)
                    return true;
            return false;
        }

        double worstOf (double seconds)
        {
            double w = 0.0;
            for (int i = 0, n = blocksFor (seconds, 50); i < n; ++i)
                w = juce::jmax (w, step());
            return w;
        }

        void settle()   // até a última cadeia publicada ser adotada; o tick limpa arquivos pendentes e pode publicar de novo
        {
            for (int round = 0; round < 3; ++round)
            {
                for (int i = 0; i < 20000 && ! TimbrexProcessorTestAccess::lastChainAdopted (proc); ++i)
                    step();
                TimbrexProcessorTestAccess::tick (proc);
            }
        }

        // "tipo" ou "tipo:variante" (o arquivo vem de `files`). false se faltou vaga, arquivo ou a cadeia não foi adotada.
        // Acrescenta no fim, com os knobs a 60 % (no padrão alguns blocos não processam: o Mix dos reverbs é 0; chaves e modos
        // ficam no padrão) e o arquivo de `files`. Devolve o id, ou vazio se faltou vaga ou o arquivo não carregou.
        juce::String add (const juce::String& spec)
        {
            const auto id = proc.addBlock (spec.upToFirstOccurrenceOf (":", false, false));
            if (id.isEmpty())
                return {};
            for (auto* p : proc.getParameters())
                if (auto* f = dynamic_cast<juce::AudioParameterFloat*> (p); f != nullptr && f->paramID.startsWith (id + "."))
                    f->setValueNotifyingHost (0.6f);
            if (files.count (spec) > 0 && proc.loadBlockFile (id, files[spec]).isNotEmpty())
                return {};
            return id;
        }

        bool setChain (const juce::StringArray& specs)
        {
            for (const auto& id : proc.getChain())
                proc.removeBlock (id);
            settle();
            bool ok = true, loaded = false;
            for (const auto& spec : specs)
            {
                ok = add (spec).isNotEmpty() && ok;
                loaded = loaded || files.count (spec) > 0;
            }
            proc.getUndoManager().clearUndoHistory();
            settle();
            if (loaded)
                juce::Thread::sleep (300);   // a convolução prepara a IR numa thread de fundo
            worstOf (0.5);                   // rampas, troca de captura e de IR, limpeza em partes do reverb
            TimbrexProcessorTestAccess::tick (proc);
            return ok && TimbrexProcessorTestAccess::publishedSize (proc) == specs.size();
        }

        BenchStats measure (double seconds)   // laço contínuo, sem pausa entre os callbacks
        {
            std::vector<double> us;
            const int n = blocksFor (seconds, 500);
            us.reserve ((size_t) n);
            for (int i = 0; i < n; ++i)
                us.push_back (step());
            return benchSummary (us, deadlineUs());
        }

        // Como o callback de áudio: thread de tempo real (no macOS, a política de tempo do CoreAudio), um callback por período.
        BenchStats measurePaced (double seconds)
        {
            std::vector<double> us;
            const int n = blocksFor (seconds, 500);
            us.reserve ((size_t) n);
            struct Runner : juce::Thread
            {
                explicit Runner (std::function<void()> f) : juce::Thread ("bench"), fn (std::move (f)) {}
                void run() override { fn(); }
                std::function<void()> fn;
            } runner ([&]
            {
                const auto start = std::chrono::steady_clock::now();
                for (int i = 0; i < n; ++i)
                {
                    us.push_back (step());
                    std::this_thread::sleep_until (start + std::chrono::duration_cast<std::chrono::steady_clock::duration> (
                                                               std::chrono::duration<double> ((i + 1) * block / sr)));
                }
            });
            if (! runner.startRealtimeThread (juce::Thread::RealtimeOptions{}.withApproximateAudioProcessingTime (block, sr)))
            {
                std::cout << "# aviso: sem thread de tempo real; prioridade normal" << std::endl;
                runner.startThread();
            }
            runner.waitForThreadToExit (-1);
            return benchSummary (us, deadlineUs());
        }

        // No callback de verdade do dispositivo de saída padrão (thread de E/S do CoreAudio), com a saída zerada (silêncio).
        // Devolve mean = -1 se o dispositivo não abriu na taxa e no buffer pedidos.
        BenchStats measureDevice (double seconds)
        {
            std::vector<double> us;
            const int n = blocksFor (seconds, 500);
            us.reserve ((size_t) n);
            struct Callback : juce::AudioIODeviceCallback
            {
                BenchRig& rig;
                std::vector<double>& us;
                size_t wanted;
                std::atomic<bool> done { false };
                Callback (BenchRig& r, std::vector<double>& u, size_t w) : rig (r), us (u), wanted (w) {}
                void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outs, int numOut, int numSamples,
                                                       const juce::AudioIODeviceCallbackContext&) override
                {
                    if (numSamples == rig.block && us.size() < wanted)
                        us.push_back (rig.step());
                    else
                        done.store (us.size() >= wanted);
                    for (int ch = 0; ch < numOut; ++ch)
                        if (outs[ch] != nullptr)
                            std::fill (outs[ch], outs[ch] + numSamples, 0.0f);
                }
                void audioDeviceAboutToStart (juce::AudioIODevice*) override {}
                void audioDeviceStopped() override {}
            } callback (*this, us, (size_t) n);

            juce::AudioDeviceManager dm;
            dm.initialiseWithDefaultDevices (0, 2);
            auto setup = dm.getAudioDeviceSetup();
            setup.sampleRate = sr;
            setup.bufferSize = block;
            dm.setAudioDeviceSetup (setup, true);
            auto* device = dm.getCurrentAudioDevice();
            if (device == nullptr || device->getCurrentSampleRate() != sr || device->getCurrentBufferSizeSamples() != block)
            {
                std::cout << "# aviso: dispositivo não abriu em " << sr << " Hz / " << block << std::endl;
                return { -1.0 };
            }
            std::cout << "# dispositivo;" << device->getName() << ";" << device->getTypeName() << std::endl;
            dm.addAudioCallback (&callback);
            for (int waited = 0; ! callback.done.load() && waited < (int) (seconds * 4000.0) + 10000; waited += 10)
                juce::Thread::sleep (10);
            dm.removeAudioCallback (&callback);
            dm.closeAudioDevice();
            if (us.size() < 100)
                return { -1.0 };
            return benchSummary (us, deadlineUs());
        }
    };

    // sections: "12345" = todas (1 custo por bloco e cadeia, 2 ritmo e CoreAudio, 3 troca de cadeia, 4 memória, 5 transição local)
    bool benchBudget (const juce::File& nam, const juce::File& namA2, const juce::String& sections)
    {
       #if JUCE_MAC
        pthread_set_qos_class_self_np (QOS_CLASS_USER_INTERACTIVE, 0);   // núcleos de desempenho, como a thread de áudio
       #endif
        using juce::SystemStats;
        std::cout << "# maquina;" << SystemStats::getCpuModel() << ";" << SystemStats::getNumPhysicalCpus() << " nucleos;"
                  << SystemStats::getMemorySizeInMegabytes() << " MB;" << SystemStats::getOperatingSystemName() << ";amp = "
                  << nam.getFileName() << std::endl;

        const auto ir = makeTestIr(), longIr = makeTestIr (24000);   // 43 ms e 500 ms a 48 kHz
        const std::map<juce::String, juce::File> files { { "amp", nam }, { "amp:a2", namA2 }, { "cab", ir }, { "cab:long", longIr } };

        juce::StringArray rows;
        for (const auto& t : blockTypes())
            rows.add (t.id);
        rows.addArray ({ "amp:a2", "cab:long" });

        juce::StringArray full;   // duas instâncias de cada tipo (o pool inteiro antes do TBX-702): comparável com o ADR-008
        for (const auto& t : blockTypes())
            for (int i = 0; i < 2; ++i)
                full.add (t.id);
        const std::vector<std::pair<juce::String, juce::StringArray>> chains {
            { "padrao",    { "gate", "amp", "cab", "delay", "room" } },
            { "dois-amps", { "gate", "greendrive", "amp", "cab", "amp", "cab", "delay", "hall" } },
            { "pesada",    { "gate", "compressor", "octaver", "rato", "amp", "cab", "eq", "chorus", "delay", "cloud", "rotary" } },
            { "pool-cheio", full },
        };
        bool ok = true;

        // 0) Custo da medição por bloco (TBX-702): blocos que não fazem nada, então o que sobra é o ChainRunner com os dois relógios.
        if (sections.contains ("1"))
        {
            struct Nothing final : Block
            {
                using Block::Block;
                void prepare (const juce::dsp::ProcessSpec&) override {}
                void process (juce::dsp::ProcessContextReplacing<float>&, const BlockContext&) noexcept override {}
                void reset() noexcept override {}
            };
            std::atomic<float> on { 0.0f };
            std::vector<std::unique_ptr<Nothing>> blocks;
            auto chain = std::make_unique<Chain>();
            for (int i = 0; i < 56; ++i)
                chain->blocks[(size_t) chain->size++] = blocks.emplace_back (std::make_unique<Nothing> ("x" + juce::String (i), &on)).get();
            ChainRunner runner;
            runner.publish (std::move (chain));
            runner.prepare ({ 48000.0, 128, 2 });
            juce::AudioBuffer<float> buffer (2, 128), scratch (2, 128);
            buffer.clear();
            constexpr int callbacks = 20000;
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < callbacks; ++i)
                runner.process (buffer, scratch, {});
            const double us = std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - t0).count() / callbacks;
            std::cout << "telemetria;56 blocos vazios;" << juce::String (us, 3) << " us por callback;" << juce::String (1000.0 * us / 56.0, 1) << " ns por bloco" << std::endl;
        }

        // 1) Custo por bloco e por cadeia em cada taxa e buffer (laço contínuo). Linhas "bloco": "-" é a cadeia vazia (o custo
        //    fixo do processBlock); "st" é só o Rotary, que deixa L != R; "st:<tipo>" é o tipo depois dele (os pedais calculam
        //    um canal só quando L = R, então custam até o dobro depois de um efeito estéreo).
        std::cout << "# bloco;linha;taxa;buffer;media;dp;p99;pior;prazo;acima_do_prazo;saida_estereo" << std::endl;
        std::cout << "# cadeia;nome;taxa;buffer;media;dp;p99;pior;prazo;acima_do_prazo;soma_simples;soma_com_estereo" << std::endl;
        for (const double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
            for (const int n : { 32, 64, 128, 256, 512, 1024 })
            {
                if (! sections.contains ("1"))
                    break;
                BenchRig rig (sr, n, files);
                const auto where = ";" + juce::String (sr, 0) + ";" + juce::String (n);
                std::map<juce::String, double> mean;
                std::map<juce::String, bool> stereoOut;   // a saída sai com L != R
                const auto run = [&] (const juce::String& row, const juce::StringArray& specs)
                {
                    ok = rig.setChain (specs) && ok;
                    const auto s = rig.measure (1.0);
                    mean[row] = s.mean;
                    stereoOut[row] = rig.channelsDiffer();
                    std::cout << benchLine ("bloco;" + row + where, s, rig.deadlineUs()) << ";" << (stereoOut[row] ? 1 : 0) << std::endl;
                };
                run ("-", {});
                for (const auto& row : rows)
                    run (row, { row });
                run ("st", { "rotary" });
                for (const auto& t : blockTypes())
                    run ("st:" + juce::String (t.id), { "rotary", t.id });

                for (const auto& [name, specs] : chains)
                {
                    ok = rig.setChain (specs) && ok;
                    const auto s = rig.measure (1.0);
                    double simple = mean["-"], withStereo = mean["-"];
                    bool stereo = false;   // L != R neste ponto da cadeia
                    for (const auto& spec : specs)
                    {
                        const auto type = spec.upToFirstOccurrenceOf (":", false, false);
                        const bool mono = ! stereoOut["st:" + type];   // bloco mono: soma L e R e sai com L = R
                        simple += mean[spec] - mean["-"];
                        withStereo += stereo && ! mono ? mean["st:" + type] - mean["st"] : mean[spec] - mean["-"];
                        stereo = ! mono && (stereo || stereoOut[spec]);
                    }
                    std::cout << benchLine ("cadeia;" + name + where, s, rig.deadlineUs()) << ";" << juce::String (simple, 1) << ";" << juce::String (withStereo, 1) << std::endl;
                }
            }

        // 2) Laço contínuo x callback no ritmo do áudio: thread de tempo real com folga entre os callbacks, e o callback do CoreAudio.
        std::cout << "# ritmo;nome;modo;taxa;buffer;media;dp;p99;pior;prazo;acima_do_prazo" << std::endl;
        std::cout << "# estimativa;nome;taxa;buffer;media_real_%;p99_real_%;pico_estimado_medido_%;pico_estimado_pela_tabela_%" << std::endl;
        for (const auto& [sr, n] : { std::pair { 48000.0, 32 }, std::pair { 48000.0, 128 } })
        {
            if (! sections.contains ("2"))
                break;
            BenchRig rig (sr, n, files);
            const auto where = ";" + juce::String (sr, 0) + ";" + juce::String (n);
            for (const auto& [name, specs] : chains)
            {
                ok = rig.setChain (specs) && ok;
                std::cout << benchLine ("ritmo;" + name + ";continuo" + where, rig.measure (3.0), rig.deadlineUs()) << std::endl;
                std::cout << benchLine ("ritmo;" + name + ";ritmado" + where, rig.measurePaced (3.0), rig.deadlineUs()) << std::endl;
                const auto device = rig.measureDevice (3.0);
                std::cout << benchLine ("ritmo;" + name + ";coreaudio" + where, device, rig.deadlineUs()) << std::endl;
                // TBX-702: o pico estimado com os blocos medidos no callback, e logo depois de zerar as medidas (tabela x fator)
                const auto pct = [] (double v) { return ";" + juce::String (100.0 * v, 1); };
                const float measured = rig.proc.getEstimatedPeak();
                rig.proc.prepareToPlay (sr, n);
                std::cout << "estimativa;" << name << where << pct (device.mean / rig.deadlineUs()) << pct (device.p99 / rig.deadlineUs())
                          << pct (measured) << pct (rig.proc.getEstimatedPeak()) << std::endl;
            }
        }

        // 3) Troca de cadeia: o callback mais caro em 0,1 s em regime, depois de inserir o bloco (fade de 10 ms, adoção e reset() na
        //    thread de áudio) e depois de remover. Mediana de 15 trocas, para uma preempção do sistema não contar; `estouros` = trocas
        //    com algum callback acima do prazo, menos as que estouram também em regime.
        if (sections.contains ("3"))
        {
            constexpr int rounds = 15;
            const auto median = [] (std::vector<double> v) { std::nth_element (v.begin(), v.begin() + (long) v.size() / 2, v.end()); return v[v.size() / 2]; };
            const auto f = [] (double v) { return ";" + juce::String (v, 1); };
            const std::pair<double, int> setups[] { { 48000.0, 32 }, { 48000.0, 128 }, { 96000.0, 64 }, { 192000.0, 32 } };

            std::cout << "# troca;tipo;taxa;buffer;regime;insercao;remocao;prazo;estouros_insercao;estouros_regime;trocas" << std::endl;
            for (const auto& [sr, n] : setups)
            {
                BenchRig rig (sr, n, files);
                for (const auto& t : blockTypes())
                {
                    ok = rig.setChain ({ "gate", "amp", "cab", "delay", "room" }) && ok;
                    std::vector<double> steady, inserted, removed;
                    int overIn = 0, overSteady = 0;
                    for (int r = 0; r < rounds; ++r)
                    {
                        const auto id = rig.add (t.id);
                        inserted.push_back (rig.worstOf (0.1));
                        rig.worstOf (0.1);
                        steady.push_back (rig.worstOf (0.1));
                        rig.proc.removeBlock (id);
                        removed.push_back (rig.worstOf (0.1));
                        TimbrexProcessorTestAccess::tick (rig.proc);
                        rig.worstOf (0.05);
                        overIn += inserted.back() > rig.deadlineUs() ? 1 : 0;
                        overSteady += steady.back() > rig.deadlineUs() ? 1 : 0;
                    }
                    std::cout << "troca;" << t.id << ";" << juce::String (sr, 0) << ";" << n << f (median (steady)) << f (median (inserted))
                              << f (median (removed)) << f (rig.deadlineUs()) << ";" << overIn << ";" << overSteady << ";" << rounds << std::endl;
                }
            }

            // Preset inteiro: todos os blocos entram na mesma adoção
            std::cout << "# preset;taxa;buffer;regime;troca;prazo;estouros_troca;estouros_regime;trocas" << std::endl;
            for (const auto& [sr, n] : setups)
            {
                BenchRig rig (sr, n, files);
                ok = rig.setChain ({ "gate", "amp", "cab", "delay", "room" }) && ok;
                const auto light = rig.proc.getPresetJson();
                ok = rig.setChain ({ "gate", "compressor", "greendrive", "amp", "cab", "eq", "chorus", "phaser", "delay", "spring", "plate", "hall", "cloud" }) && ok;
                const auto heavy = rig.proc.getPresetJson();
                std::vector<double> steady, swapped;
                int overSwap = 0, overSteady = 0;
                for (int r = 0; r < rounds; ++r)
                {
                    ok = rig.proc.loadPresetJson (light).ok && ok;
                    rig.worstOf (0.3);
                    TimbrexProcessorTestAccess::tick (rig.proc);
                    ok = rig.proc.loadPresetJson (heavy).ok && ok;
                    swapped.push_back (rig.worstOf (0.1));
                    rig.worstOf (0.3);
                    steady.push_back (rig.worstOf (0.1));
                    overSwap += swapped.back() > rig.deadlineUs() ? 1 : 0;
                    overSteady += steady.back() > rig.deadlineUs() ? 1 : 0;
                }
                std::cout << "preset;" << juce::String (sr, 0) << ";" << n << f (median (steady)) << f (median (swapped)) << f (rig.deadlineUs())
                          << ";" << overSwap << ";" << overSteady << ";" << rounds << std::endl;
            }

            // O vazio que se ouve: tempo com o som abaixo de -1, -6 e -40 dB numa troca (seno de 2 kHz, pico em janelas de um ciclo, 0,5 ms)
            std::cout << "# vazio;taxa;buffer;ms_abaixo_-1dB;ms_abaixo_-6dB;ms_abaixo_-40dB" << std::endl;
            for (const int n : { 32, 64, 128, 256, 512, 1024 })
            {
                constexpr double sr = 48000.0;
                BenchRig rig (sr, n, files);
                for (const auto& id : rig.proc.getChain())
                    rig.proc.removeBlock (id);
                rig.proc.addBlock ("eq");
                rig.input = makeSine ((int) sr, sr, 2000.0);
                rig.worstOf (0.5);
                std::vector<float> out;
                const auto record = [&] (double seconds)
                {
                    for (int b = 0, blocks = rig.blocksFor (seconds, 1); b < blocks; ++b)
                    {
                        rig.step();
                        out.insert (out.end(), rig.buffer.getReadPointer (0), rig.buffer.getReadPointer (0) + n);
                    }
                };
                record (0.1);
                const float full = juce::FloatVectorOperations::findMaximum (out.data(), out.size());
                out.clear();
                rig.proc.addBlock ("eq");
                record (0.2);
                int below[3] {};
                constexpr size_t cycle = 24;
                for (size_t k = 0; k + cycle <= out.size(); k += cycle)
                    for (int d = 0; d < 3; ++d)
                        below[d] += juce::FloatVectorOperations::findMaximum (out.data() + k, cycle) < full * (d == 0 ? 0.891f : d == 1 ? 0.501f : 0.01f) ? 1 : 0;
                std::cout << "vazio;48000;" << n << f (0.5 * below[0]) << f (0.5 * below[1]) << f (0.5 * below[2]) << std::endl;
            }
        }

        // 4) Memória e tempo de prepare: por instância (cada bloco fica vivo até o fim, para a memória liberada não ser reaproveitada) e do processor inteiro.
        std::cout << "# memoria;tipo;taxa;buffer;MB;prepare_ms" << std::endl;
        for (const auto& [sr, n] : { std::pair { 48000.0, 128 }, std::pair { 192000.0, 1024 } })
        {
            if (! sections.contains ("4"))
                break;
            const auto where = ";" + juce::String (sr, 0) + ";" + juce::String (n);
            {
                const double m0 = allocatedMB();
                TimbrexProcessor proc;
                const double m1 = allocatedMB();
                const auto t0 = std::chrono::steady_clock::now();
                proc.prepareToPlay (sr, n);
                const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
                std::cout << "memoria;processor-construido" << where << ";" << juce::String (m1 - m0, 1) << ";-" << std::endl;
                std::cout << "memoria;processor-preparado" << where << ";" << juce::String (allocatedMB() - m0, 1) << ";" << juce::String (ms, 1) << std::endl;
                for (const auto* type : { "greendrive", "bbdrive", "eq", "chorus", "wah", "phaser", "hall" })
                    proc.addBlock (type);
                const auto t1 = std::chrono::steady_clock::now();
                for (int i = 0; i < 20; ++i)
                    proc.getPresetJson();   // o editor compara o preset a 10 Hz
                std::cout << "estado;12 blocos;" << proc.getParameters().size() << " parametros;"
                          << juce::String (std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t1).count() / 20.0, 2) << " ms" << std::endl;
            }
            TimbrexProcessor proc;
            std::vector<std::unique_ptr<Block>> alive;
            for (const auto& t : blockTypes())
            {
                const double m0 = allocatedMB();
                const auto t0 = std::chrono::steady_clock::now();
                auto b = t.create (proc.apvts, t.id + juce::String (1));
                b->prepare ({ sr, (juce::uint32) n, 2 });
                if (files.count (t.id) > 0)
                    b->loadFile (files.at (t.id));
                const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
                std::cout << "memoria;" << t.id << where << ";" << juce::String (allocatedMB() - m0, 2) << ";" << juce::String (ms, 2) << std::endl;
                alive.push_back (std::move (b));
            }
        }

        // 5) Transição local (TBX-727, ADR-009): o callback mais caro nos 25 ms depois da troca, com o fade da cadeia inteira e com os
        //    dois blocos juntos, alternados na mesma rodada, contra 25 ms de regime logo antes. Vai direto no ChainRunner, para medir
        //    também o par que o processor mandaria para o fade por não caber (`estimado` >= 85 %). `base`: 0 = gate, X, cab, delay,
        //    room; 1 = com o Rotary antes (pedais em estéreo); 2 = com mais um amp e um hall.
        if (sections.contains ("5"))
        {
            constexpr int rounds = 24;   // de cada modo; metade em cada sentido
            const auto median = [] (std::vector<double> v) { std::nth_element (v.begin(), v.begin() + (long) v.size() / 2, v.end()); return v[v.size() / 2]; };
            const auto top = [] (const std::vector<double>& v) { return *std::max_element (v.begin(), v.end()); };
            const auto f = [] (double v) { return ";" + juce::String (v, 1); };
            struct Pair { const char *a, *b; int base; };
            const Pair pairs[] { { "amp1", "amp2", 0 }, { "amp1", "yellowdist1", 0 }, { "cloud1", "hall1", 0 }, { "cloud1", "cloud2", 0 },
                                 { "yellowdist1", "odc1", 1 }, { "octaver1", "pitch1", 0 }, { "amp1", "amp2", 2 } };
            std::cout << "# sobreposicao;par;base;taxa;buffer;prazo;regime_mediana;fade_mediana;local_mediana;regime_pior;fade_pior;local_pior;estouros_regime;estouros_fade;estouros_local;trocas;estimado_%" << std::endl;
            for (const auto& [sr, n] : { std::pair { 48000.0, 32 }, std::pair { 48000.0, 128 }, std::pair { 96000.0, 64 }, std::pair { 192000.0, 32 } })
                for (const auto& [a, b, base] : pairs)
                {
                    TimbrexProcessor params;   // só pelos parâmetros
                    std::map<juce::String, std::unique_ptr<Block>> blocks;
                    const juce::dsp::ProcessSpec spec { sr, (juce::uint32) n, 2 };
                    juce::StringArray ids { "gate1", a, "cab1", "delay1", "room1" };
                    if (base == 1) ids.insert (0, "rotary1");
                    if (base == 2) ids.addArray ({ "amp3", "hall1" });
                    auto needed = ids;
                    needed.add (b);
                    for (const auto& id : needed)
                    {
                        for (auto* p : params.getParameters())
                            if (auto* k = dynamic_cast<juce::AudioParameterFloat*> (p); k != nullptr && k->paramID.startsWith (id + "."))
                                k->setValueNotifyingHost (0.6f);
                        auto& block = blocks[id] = findBlockType (preset::typeOf (id))->create (params.apvts, id);
                        block->prepare (spec);
                        if (files.count (preset::typeOf (id)) > 0)
                            block->loadFile (files.at (preset::typeOf (id)));
                    }
                    juce::Thread::sleep (300);   // a IR é montada numa thread do JUCE
                    ChainRunner runner;
                    const auto publish = [&] (const char* x, Transition t)
                    {
                        auto chain = std::make_unique<Chain>();
                        for (const auto& id : ids)
                            chain->blocks[(size_t) chain->size++] = blocks[id == a ? juce::String (x) : id].get();
                        chain->transition = t;
                        runner.collectGarbage();
                        runner.publish (std::move (chain));
                    };
                    publish (a, Transition::whole);
                    runner.prepare (spec);
                    const auto input = makeRichSignal ((int) sr, sr, 0.3, 0.0);
                    size_t pos = 0;
                    juce::AudioBuffer<float> buffer (2, n), scratch (2, n);
                    const auto worst = [&] (double seconds)
                    {
                        const juce::ScopedNoDenormals noDenormals;
                        double w = 0.0;
                        for (int c = 0, count = juce::jmax (1, (int) std::ceil (seconds * sr / n)); c < count; ++c)
                        {
                            for (int i = 0; i < n; ++i, pos = (pos + 1) % input.size())
                                for (int ch = 0; ch < 2; ++ch)
                                    buffer.setSample (ch, i, input[pos]);
                            const auto t0 = std::chrono::steady_clock::now();
                            runner.process (buffer, scratch, {});
                            w = juce::jmax (w, std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - t0).count());
                        }
                        return w;
                    };
                    worst (1.2);   // duas janelas de medição por bloco
                    std::vector<budget::Item> running;
                    for (const auto& id : ids)
                        running.push_back ({ preset::typeOf (id), true, blocks[id]->getMeanLoad(), blocks[id]->getExcessLoad(), blocks[id]->getFileLoad() });
                    budget::setMeasuredStereo (running, sr);
                    auto together = running;   // o que entra ainda não foi medido, como no processor
                    together.insert (together.begin() + ids.indexOf (a) + 1, { preset::typeOf (b), true, -1.0f, 0.0f, blocks[b]->getFileLoad() });
                    const float estimate = budget::peak (together, sr, n, budget::scale (running, sr, budget::defaultScale));

                    const double deadline = 1.0e6 * n / sr;
                    std::vector<double> steady, times[2];   // fade, local
                    bool onA = true;
                    for (int r = 0; r < 4 * (rounds / 2); ++r)   // A->B e B->A em cada modo: fade, fade, local, local
                    {
                        const int mode = (r / 2) % 2;
                        worst (0.15);
                        steady.push_back (worst (0.025));
                        publish (onA ? b : a, mode == 0 ? Transition::whole : Transition::overlap);
                        times[mode].push_back (worst (0.025));
                        onA = ! onA;
                    }
                    const auto late = [deadline] (const std::vector<double>& v) { return std::count_if (v.begin(), v.end(), [deadline] (double t) { return t > deadline; }); };
                    std::cout << "sobreposicao;" << a << "<->" << b << ";" << base << ";" << juce::String (sr, 0) << ";" << n << f (deadline)
                              << f (median (steady)) << f (median (times[0])) << f (median (times[1])) << f (top (steady)) << f (top (times[0])) << f (top (times[1]))
                              << ";" << late (steady) << "/" << steady.size() << ";" << late (times[0]) << ";" << late (times[1]) << ";" << rounds << f (100.0 * estimate) << std::endl;
                }

            // Deixar a cauda terminar: quanto tempo o bloco que saiu ainda teria de rodar até -60 dB depois da última nota, e a que custo
            std::cout << "# cauda;bloco;ajuste;segundos_ate_-60dB;media_%_do_prazo_48k/128" << std::endl;
            const std::tuple<const char*, const char*, float> tails[] {
                { "delay", "feedback", 0.35f }, { "delay", "feedback", 0.9f }, { "spring", "size", 0.5f }, { "spring", "size", 1.0f }, { "plate", "size", 0.5f }, { "plate", "size", 1.0f },
                { "room", "size", 0.5f }, { "room", "size", 1.0f }, { "hall", "size", 0.5f }, { "hall", "size", 1.0f }, { "cloud", "size", 0.5f }, { "cloud", "size", 1.0f } };
            for (const auto& [type, param, value] : tails)
            {
                constexpr double sr = 48000.0, limit = 120.0;
                constexpr int n = 128;
                TimbrexProcessor params;
                const auto id = juce::String (type) + "1";
                setParam (params, id + ".mix", 1.0f);   // só o efeito
                setParam (params, id + "." + param, value);
                auto block = findBlockType (type)->create (params.apvts, id);
                block->prepare ({ sr, (juce::uint32) n, 2 });
                const auto input = makeRichSignal ((int) sr, sr, 0.3, 0.0);
                juce::AudioBuffer<float> buffer (2, n);
                float full = 0.0f;
                double busy = 0.0, last = 0.0;
                int callbacks = 0;
                const juce::ScopedNoDenormals noDenormals;
                for (int c = 0; c * n < (int) ((4.0 + limit) * sr); ++c)
                {
                    const double t = c * n / sr - 4.0;   // 4 s de som, depois silêncio
                    buffer.clear();
                    if (t < 0.0)
                        for (int ch = 0; ch < 2; ++ch)
                            buffer.copyFrom (ch, 0, input.data() + (c % 375) * n, n);
                    juce::dsp::AudioBlock<float> audio (buffer);
                    juce::dsp::ProcessContextReplacing<float> ctx (audio);
                    const auto t0 = std::chrono::steady_clock::now();
                    block->process (ctx, {});
                    if (t >= 0.0) { busy += std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count(); ++callbacks; }
                    const float level = buffer.getMagnitude (0, n);
                    if (t < 0.0) full = juce::jmax (full, level);
                    else if (level > 0.001f * full) last = t;
                    else if (t - last > 3.0) break;
                }
                std::cout << "cauda;" << type << ";" << param << " " << juce::String (value, 2) << ";" << juce::String (last, 1) << (last > limit - 1.0 ? "+" : "")
                          << ";" << juce::String (100.0 * busy * sr / (n * callbacks), 2) << std::endl;
            }
        }

        ir.deleteFile();
        longIr.deleteFile();
        return ok;
    }

    // TBX-107: só com --bench (não roda no ctest). Mede o tempo por bloco de 128 amostras a 48 kHz.
    bool benchNamModel (const juce::File& file)
    {
        constexpr double sr = 48000.0;
        constexpr int block = 128, warmupBlocks = 200, measuredBlocks = 3000;
        const double blockSeconds = block / sr;

        NamAmp amp;
        amp.prepare (sr, block);
        const auto error = amp.loadModel (file);
        if (error.isNotEmpty())
        {
            std::cout << file.getFileName() << ": ERRO " << error << std::endl;
            return false;
        }

        auto signal = makeRichSignal ((warmupBlocks + measuredBlocks) * block, sr, 0.3, 0.0);
        std::vector<double> times;
        times.reserve (measuredBlocks);

        for (int b = 0; b < warmupBlocks + measuredBlocks; ++b)
        {
            const auto t0 = std::chrono::steady_clock::now();
            amp.process (signal.data() + (size_t) b * block, block);
            const auto t1 = std::chrono::steady_clock::now();
            if (b >= warmupBlocks)
                times.push_back (std::chrono::duration<double> (t1 - t0).count());
        }

        double sum = 0.0;
        for (auto t : times) sum += t;
        const double mean = sum / (double) times.size();
        std::sort (times.begin(), times.end());
        const double p99 = times[(size_t) ((double) times.size() * 0.99)], worst = times.back();

        std::cout << juce::String (file.getFileName()).paddedRight (' ', 28).toRawUTF8()
                  << " captura " << (amp.getModelSampleRate() > 0.0 ? juce::String (amp.getModelSampleRate() / 1000.0, 1) + " kHz" : juce::String ("sem taxa")) << " | media "
                  << juce::String (mean * 1000.0, 3) << " ms/bloco = " << juce::String (100.0 * mean / blockSeconds, 1)
                  << "% do tempo real | p99 " << juce::String (100.0 * p99 / blockSeconds, 1)
                  << "% | pior " << juce::String (100.0 * worst / blockSeconds, 1) << "%" << std::endl;
        return true;
    }

    // Limitador de saída no processor: padrão, latência informada, teto, fora do preset e lembrado nas preferências.
    void testOutputLimiter()
    {
        std::cout << "Limitador de saída no processor" << std::endl;
        TempDir tmp;
        ui::Preferences::useFile (tmp.dir.getChildFile ("limiter.ui.xml"));   // vazio: o padrão
        constexpr double sr = 48000.0;
        constexpr int block = 128;
        const float ceiling = juce::Decibels::decibelsToGain (OutputLimiter::ceilingDb);
        auto peakOf = [] (const Stereo& y) { float m = 0.0f; for (const auto& ch : y) for (float x : ch) m = juce::jmax (m, std::abs (x)); return m; };
        std::vector<float> loud ((size_t) sr);
        for (size_t i = 0; i < loud.size(); ++i)
            loud[i] = 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * (double) i / sr);

        {
            TimbrexProcessor proc;
            proc.prepareToPlay (sr, block);
            for (const auto& old : proc.getChain())
                proc.removeBlock (old);
            check (param (proc, ParamIDs::limiter) > 0.5f && param (proc, ParamIDs::limiterMode) < 0.5f,
                   "padrão: ligado, com antecipação"_u);
            TimbrexProcessorTestAccess::tick (proc);
            check (proc.getLatencySamples() == 47, "com antecipação a 48 kHz: latência informada 47 amostras ("_u + juce::String (proc.getLatencySamples()) + ")");

            setParam (proc, ParamIDs::outputGain, 12.0f);   // 0,5 x +12 dB = ~2,0: passaria de 0 dBFS
            renderProcessor (proc, std::vector<float> ((size_t) (0.1 * sr), 0.0f), block);
            float p = peakOf (renderProcessor (proc, loud, block));
            check (p <= ceiling * 1.0001f, "volume +12 dB num seno de -6 dBFS: pico "_u + juce::String (juce::Decibels::gainToDecibels (p), 2) + " dBFS (teto -1)");

            setParam (proc, ParamIDs::limiterMode, 1.0f);
            TimbrexProcessorTestAccess::tick (proc);
            renderProcessor (proc, std::vector<float> ((size_t) (0.1 * sr), 0.0f), block);
            p = peakOf (renderProcessor (proc, loud, block));
            check (proc.getLatencySamples() == 0 && p <= ceiling * 1.0001f,
                   "sem latência: latência 0 ("_u + juce::String (proc.getLatencySamples()) + "), pico " + juce::String (juce::Decibels::gainToDecibels (p), 2) + " dBFS");

            proc.loadPresetJson (oneBlockPreset ("delay1", "delay", {}, {}));
            check (param (proc, ParamIDs::limiter) > 0.5f && param (proc, ParamIDs::limiterMode) > 0.5f, "carregar um preset não mexe no limitador"_u);

            setParam (proc, ParamIDs::limiter, 0.0f);
            for (const auto& old : proc.getChain())
                proc.removeBlock (old);
            setParam (proc, ParamIDs::outputGain, 12.0f);
            TimbrexProcessorTestAccess::tick (proc);
            renderProcessor (proc, std::vector<float> ((size_t) (0.1 * sr), 0.0f), block);
            p = peakOf (renderProcessor (proc, loud, block));
            check (p > 1.5f, "desligado: o volume passa de 0 dBFS como antes (pico "_u + juce::String (p, 2) + ")");
            check (ui::Preferences::get ("outputLimiter") == "01", "o ajuste fica nas preferências (\"01\": desligado, sem latência)"_u);
        }
        TimbrexProcessor again;
        check (param (again, ParamIDs::limiter) < 0.5f && param (again, ParamIDs::limiterMode) > 0.5f, "abrir de novo: o limitador volta como foi deixado"_u);
    }

    // --- Diagnóstico de nível com a guitarra real (não roda no ctest) --------------------------------------------------
    double toDb (double v) { return v > 0.0 ? 20.0 * std::log10 (v) : -200.0; }

    // --record <segundos> <saida.wav> [dispositivo]: grava o canal 1 da interface (o mesmo que o app usa), cru.
    int recordInput (double seconds, const juce::File& out, const juce::String& deviceName)
    {
        struct Recorder final : juce::AudioIODeviceCallback
        {
            std::vector<float> data;
            std::atomic<int> pos { 0 };
            void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* outs, int numOut, int n,
                                                   const juce::AudioIODeviceCallbackContext&) override
            {
                for (int ch = 0; ch < numOut; ++ch)
                    if (outs[ch] != nullptr) std::fill (outs[ch], outs[ch] + n, 0.0f);
                if (numIn < 1 || in[0] == nullptr) return;
                const int p = pos.load(), k = std::min (n, (int) data.size() - p);
                if (k > 0) { std::copy (in[0], in[0] + k, data.begin() + p); pos.store (p + k); }
            }
            void audioDeviceAboutToStart (juce::AudioIODevice*) override {}
            void audioDeviceStopped() override {}
        } rec;

        juce::AudioDeviceManager dm;
        if (auto e = dm.initialise (2, 0, nullptr, false); e.isNotEmpty()) { std::cout << "ERRO " << e << std::endl; return 1; }
        auto setup = dm.getAudioDeviceSetup();
        setup.inputDeviceName = deviceName;
        setup.outputDeviceName = {};
        setup.sampleRate = 48000.0;
        setup.useDefaultInputChannels = true;
        if (auto e = dm.setAudioDeviceSetup (setup, true); e.isNotEmpty()) { std::cout << "ERRO " << e << std::endl; return 1; }
        auto* device = dm.getCurrentAudioDevice();
        if (device == nullptr) { std::cout << "ERRO sem dispositivo" << std::endl; return 1; }
        const double sr = device->getCurrentSampleRate();
        rec.data.assign ((size_t) (seconds * sr), 0.0f);

        std::cout << "Dispositivo: " << device->getName() << " a " << sr << " Hz. TOQUE AGORA por " << seconds << " s (forte e fraco, limpo e acordes)..." << std::endl;
        dm.addAudioCallback (&rec);
        while (rec.pos.load() < (int) rec.data.size())
            juce::Thread::sleep (100);
        dm.removeAudioCallback (&rec);
        dm.closeAudioDevice();

        double peak = 0.0, sum = 0.0;
        int nearMax = 0, run = 0, longestRun = 0;
        for (float x : rec.data)
        {
            const double a = std::abs (x);
            peak = std::max (peak, a);
            sum += a * a;
            run = a >= 0.98 ? run + 1 : 0;
            nearMax += a >= 0.98 ? 1 : 0;
            longestRun = std::max (longestRun, run);
        }
        std::cout << "Entrada crua: pico " << juce::String (toDb (peak), 1) << " dBFS, RMS " << juce::String (toDb (std::sqrt (sum / (double) rec.data.size())), 1)
                  << " dBFS, " << nearMax << " amostras >= -0,2 dBFS (maior sequência " << longestRun << ")" << std::endl;
        if (peak < 1.0e-4) std::cout << "AVISO: silêncio. Permissão de microfone do terminal? Canal certo?" << std::endl;

        out.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (out.createOutputStream());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (24));
        const float* ch[] { rec.data.data() };
        writer->writeFromFloatArrays (ch, 1, (int) rec.data.size());
        std::cout << "Gravado em " << out.getFullPathName() << std::endl;
        return 0;
    }

    // --probe <di.wav> <preset.timbrex> [saida.wav]: passa a gravação crua pela cadeia do preset e mede o nível depois de
    // cada bloco (os blocos seguintes desligados), com o volume de saída em 0 dB; no fim, a cadeia inteira com o volume do preset.
    int probeChain (const juce::File& diFile, const juce::File& presetFile, const juce::File& outFile)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (diFile));
        if (reader == nullptr) { std::cout << "ERRO não li " << diFile.getFullPathName() << std::endl; return 1; }
        const double sr = reader->sampleRate;
        juce::AudioBuffer<float> di (1, (int) reader->lengthInSamples);
        reader->read (&di, 0, di.getNumSamples(), 0, true, false);
        const std::vector<float> input (di.getReadPointer (0), di.getReadPointer (0) + di.getNumSamples());
        constexpr int block = 512;   // o buffer do app do usuário

        auto make = [&]
        {
            auto p = std::make_unique<TimbrexProcessor>();
            p->prepareToPlay (sr, block);
            const auto r = p->loadPreset (presetFile);
            if (! r.ok) std::cout << "ERRO preset: " << r.error << std::endl;
            for (const auto& w : r.warnings) std::cout << "  aviso: " << w << std::endl;
            for (int i = 0; i < 5; ++i) { juce::MessageManager::getInstance()->runDispatchLoopUntil (100); TimbrexProcessorTestAccess::tick (*p); }
            return p;
        };

        auto report = [&] (const juce::String& label, const Stereo& y)
        {
            double peak = 0.0, sum = 0.0;
            int over = 0;
            for (const auto& ch : y)
                for (float x : ch) { const double a = std::abs (x); peak = std::max (peak, a); sum += a * a; over += a > 1.0 ? 1 : 0; }
            const double rmsDb = toDb (std::sqrt (sum / (double) (2 * y[0].size())));
            std::cout << label.paddedRight (' ', 34) << " pico " << juce::String (toDb (peak), 1).paddedLeft (' ', 6) << " dBFS | RMS "
                      << juce::String (rmsDb, 1).paddedLeft (' ', 6) << " dBFS | pico-RMS " << juce::String (toDb (peak) - rmsDb, 1).paddedLeft (' ', 5)
                      << " dB | amostras > 0 dBFS: " << over << std::endl;
        };

        auto proc = make();
        const auto chain = proc->getChain();
        const float outDb = proc->apvts.getRawParameterValue (ParamIDs::outputGain)->load();
        const float inDb = proc->apvts.getRawParameterValue (ParamIDs::inputGain)->load();
        std::vector<bool> enabled;
        std::cout << "Preset " << presetFile.getFileName() << ": ganho de entrada " << inDb << " dB, volume de saída " << outDb << " dB, " << sr << " Hz" << std::endl;
        for (const auto& id : chain)
        {
            enabled.push_back (proc->apvts.getRawParameterValue (id + ".bypass")->load() < 0.5f);
            std::cout << "  " << id << (enabled.back() ? "" : " (desligado no preset)") << " " << proc->getBlockFile (id).getFileName() << std::endl;
        }

        Stereo dry { input, input };
        report ("DI cru (entrada da interface)", dry);
        const std::vector<float> silence ((size_t) sr, 0.0f);
        for (int k = 0; k <= chain.size(); ++k)
        {
            auto p = k == 0 ? std::move (proc) : make();
            setParam (*p, ParamIDs::outputGain, 0.0f);
            for (int i = 0; i < chain.size(); ++i)
                p->setBlockEnabled (chain[i], enabled[(size_t) i] && i < k);
            renderProcessor (*p, silence, block);   // rampas
            report (k == 0 ? juce::String ("+ ganho de entrada") : "+ " + chain[k - 1] + (enabled[(size_t) k - 1] ? "" : " (desligado)"),
                    renderProcessor (*p, input, block));
        }
        auto full = make();
        renderProcessor (*full, silence, block);
        const auto y = renderProcessor (*full, input, block);
        report ("saída final (volume "_u + juce::String (outDb, 1) + " dB)", y);

        outFile.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (outFile.createOutputStream());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (32));
        const float* ch[] { y[0].data(), y[1].data() };
        writer->writeFromFloatArrays (ch, 2, (int) y[0].size());
        std::cout << "Saída gravada em " << outFile.getFullPathName() << " (float, sem cortar acima de 0 dBFS)" << std::endl;
        return 0;
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;   // MessageManager para o processor (APVTS, timers)
    const juce::File modelsDir (TIMBREX_EXAMPLE_MODELS);

    // Preferências num arquivo temporário desde o início: o processor lê e grava o limitador nelas (o bench não mexe nas do usuário).
    const auto testPrefs = testPreferences();
    testPrefs.deleteFile();
    ui::Preferences::useFile (testPrefs);

    if (argc > 1 && juce::String (argv[1]) == "--parallel")
    {
        ui::Preferences::set ("outputLimiter", "00");
        if (argc > 2 && juce::String (argv[2]) == "move") return testPointMoves (modelsDir.getChildFile ("wavenet.nam"), argc > 3 ? juce::String (argv[3]).getIntValue() : 3), failures == 0 ? 0 : 1;
        testPathsData (modelsDir.getChildFile ("wavenet.nam"));
        if (argc > 2) return failures == 0 ? 0 : 1;   // --parallel data
        testParallelSound (modelsDir.getChildFile ("wavenet.nam"));
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "--latency")
        return testLatencyThreads (modelsDir.getChildFile ("wavenet.nam")), failures == 0 ? 0 : 1;
    if (argc > 1 && juce::String (argv[1]) == "--dreamer")   // só os blocos do amp e do gabinete modelados
    {
        ui::Preferences::set ("outputLimiter", "00");   // como na suíte: o limitador atrasa 47 amostras ao ligar, e a comparação é amostra a amostra
        testModeledAmp ("dreamer", "Dreamer", { "Volume", "Treble", "Bass" });
        testModeledAmp ("vocare", "Vocare", { "Volume", "Treble", "Bass", "Cut" }, { "Mode" });
        testModeledAmp ("albus", "Albus", { "Volume", "Treble", "Middle", "Bass", "Overdrive", "Ratio", "Master", "Presence" }, { "Voice", "Deep", "Bright", "Overdrive On" }, R"("odon": 1)");
        testAlbusSwitches();
        testVocareMode();
        testDreamerCab();
        testVocareCab();
        testAlbusCab();
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "--updates")
        return testUpdateCheck(), failures == 0 ? 0 : 1;
    if (argc > 1 && (juce::String (argv[1]) == "--tempo" || (juce::String (argv[1]) == "--record-tempo" && argc > 2)))
    {
        ui::Preferences::set ("outputLimiter", "00");
        if (argc > 2) return recordTempo (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]));
        testTempoCompatibility();
        testTempo();
        testBeatAlignment();
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "--scenes")   // só a troca de cena
    {
        ui::Preferences::set ("outputLimiter", "00");
        testScenesData();
        testSceneSwitch();
        testSceneThreads();
        return failures == 0 ? 0 : 1;
    }

    if (argc > 1 && juce::String (argv[1]) == "--bench-scenes")
        return benchScenes (argc > 2 ? juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]) : modelsDir.getChildFile ("wavenet_a1_standard.nam")), 0;

    // --bench [seções] [captura.nam]: seções do TBX-701 ("12345" = todas, ver benchBudget); a captura (padrão: wavenet_a1_standard,
    // a arquitetura WaveNet padrão) é a do amp.
    if (argc > 1 && juce::String (argv[1]) == "--bench")
    {
        juce::String sections = "12345";
        auto nam = modelsDir.getChildFile ("wavenet_a1_standard.nam");
        for (int i = 2; i < argc; ++i)
        {
            if (const juce::String arg (argv[i]); arg.endsWithIgnoreCase (".nam"))
                nam = juce::File::getCurrentWorkingDirectory().getChildFile (arg);
            else
                sections = arg;
        }
        std::cout << "Bench NAM: blocos de 128 amostras a 48 kHz (um bloco = 2,667 ms de tempo real)" << std::endl;
        bool ok = true;
        for (const auto& name : { "wavenet.nam", "lstm.nam", "A2.nam", "wavenet_a1_standard.nam" })
            ok = benchNamModel (modelsDir.getChildFile (name)) && ok;
        ok = benchBudget (nam, modelsDir.getChildFile ("A2.nam"), sections) && ok;
        return ok ? 0 : 1;
    }
    if (argc > 3 && juce::String (argv[1]) == "--record")
        return recordInput (juce::String (argv[2]).getDoubleValue(), juce::File (argv[3]), argc > 4 ? juce::String (argv[4]) : juce::String ("USB Audio CODEC"));
    if (argc > 3 && juce::String (argv[1]) == "--probe")
        return probeChain (juce::File (argv[2]), juce::File (argv[3]), juce::File (argc > 4 ? argv[4] : "/tmp/timbrex-probe-out.wav"));

    // Os testes da cadeia comparam amostra a amostra: limitador desligado (testOutputLimiter o liga).
    ui::Preferences::set ("outputLimiter", "00");

    for (const auto& name : { "wavenet.nam", "lstm.nam", "A2.nam", "wavenet_a1_standard.nam" })
        testNamModel (modelsDir.getChildFile (name));
    testSlimmableContainer (modelsDir);

    testResampler();
    testNamResampling (modelsDir.getChildFile ("wavenet.nam"));
    testNamResampling (modelsDir.getChildFile ("A2.nam"));
    testNoResamplingWhenRatesMatch (modelsDir.getChildFile ("wavenet.nam"));
    testNoResamplingWhenRatesMatch (modelsDir.getChildFile ("lstm.nam"));
    testLoudness (modelsDir);

    testDelay();
    testYin();
    testTunerThread();
    const auto wavenet = modelsDir.getChildFile ("wavenet.nam");
    testNamAmpSwap (modelsDir);
    testChainMatchesFixedChain (wavenet, false);
    testChainMatchesFixedChain (wavenet, true);
    testChainStress (wavenet);
    testParameters();
    testOutputGain (wavenet);
    testAmpCabTone (wavenet);
    testRotaryBlockSpeed();
    testDualDelayBlock();
    testGreenDriveModeParameter();
    testRatoModeParameter();
    testYellowModeParameter();
    testCruncherHeadroomParameter();
    testCruncherRevisedPresets();
    testBigFuzzVersionParameter();
    testModeledAmp ("dreamer", "Dreamer", { "Volume", "Treble", "Bass" });
    testModeledAmp ("vocare", "Vocare", { "Volume", "Treble", "Bass", "Cut" }, { "Mode" });
    testModeledAmp ("albus", "Albus", { "Volume", "Treble", "Middle", "Bass", "Overdrive", "Ratio", "Master", "Presence" }, { "Voice", "Deep", "Bright", "Overdrive On" }, R"("odon": 1)");
    testAlbusSwitches();
    testVocareMode();
    testDreamerCab();
    testVocareCab();
    testAlbusCab();
    testSignalFlow (wavenet);
    testSignalFlowInChain();
    testReplaceBlock (wavenet);
    testLocalTransitionLevel();
    testLocalTransitionClicks (wavenet);
    testLocalTransitionRisks (wavenet);
    testTails();
    testPresetEchoClick (modelsDir);
    testPresetTails();
    testSceneSwitch();
    testSceneThreads();
    testTempoCompatibility();
    testTempo();
    testBeatAlignment();
    testLatencyThreads (modelsDir.getChildFile ("wavenet.nam"));
    testParallelSound (modelsDir.getChildFile ("wavenet.nam"));
    testPathsData (modelsDir.getChildFile ("wavenet.nam"));
    testPointMoves (modelsDir.getChildFile ("wavenet.nam"), 1);
    testScenesData();
    testUpdateCheck();
    testCaptureSwapClick (modelsDir);
    testChainApi (wavenet);
    testBypassLatency (wavenet);
    testRemoveWithFile (wavenet);
    testAdoptWhileBypassed (wavenet);
    testProcessorStress (wavenet);
    testPoolOnDemand (wavenet);
    testLoadTelemetry();
    testCaptureCost (modelsDir.getChildFile ("wavenet_a1_standard.nam"));   // a rede padrão; não declara taxa
    testBudgetRules (wavenet);
    testEffectBlocks();
    testBoostInChain();
    testState (wavenet);
    testPresetRoundTrip (wavenet);
    testPresetFiles (wavenet);
    testPresetMigration (wavenet);
    testDriveMigration();
    testRaceFixes (wavenet);
    testUndo (wavenet);
    testNewPreset (wavenet);
    testDeletePresets();
    testReviewFixes (wavenet);
    testOutputLimiter();

    testPrefs.deleteFile();
    std::cout << (failures == 0 ? "\nTodos os testes passaram." : "\nHá testes falhando.") << std::endl;
    return failures == 0 ? 0 : 1;
}
