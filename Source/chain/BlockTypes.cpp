#include "BlockTypes.h"
#include "PathMix.h"

#include "dsp/AmpEq.h"
#include "dsp/BBDrive.h"
#include "dsp/BigFuzz.h"
#include "dsp/Boost.h"
#include "dsp/Centauro.h"
#include "dsp/Chorus.h"
#include "dsp/Compressor.h"
#include "dsp/Cruncher.h"
#include "dsp/CutFilter.h"
#include "dsp/Delay.h"
#include "dsp/Dreamer.h"
#include "dsp/DreamerCab.h"
#include "dsp/Albus.h"
#include "dsp/AlbusCab.h"
#include "dsp/Vocare.h"
#include "dsp/VocareCab.h"
#include "dsp/DualDelay.h"
#include "dsp/GreenDrive.h"
#include "dsp/MixLaw.h"
#include "dsp/NamAmp.h"
#include "dsp/ODC.h"
#include "dsp/Rato.h"
#include "dsp/Rhythm.h"
#include "dsp/Rotary.h"
#include "dsp/YellowDist.h"
#include "dsp/ParametricEq.h"
#include "dsp/Phaser.h"
#include "dsp/PitchShifter.h"
#include "dsp/Reverb.h"
#include "dsp/Tremolo.h"
#include "dsp/Wah.h"
#include "Text.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <array>
#include <utility>

namespace
{
    using namespace juce;
    using Float = AudioParameterFloat;
    using Attr  = AudioParameterFloatAttributes;

    String formatDb (float v, int)  { return String (v, 1) + " dB"; }
    String formatMs (float v, int)  { return (v < 10.0f ? String (v, 1) : String (roundToInt (v))) + " ms"; }
    String formatHz (float v, int)  { return (v < 10.0f ? String (v, 2) : v < 100.0f ? String (v, 1) : String (roundToInt (v))) + " Hz"; }
    String formatRatio (float v, int) { return String (v, 1) + ":1"; }
    String formatPct (float v, int) { return String (roundToInt (v * 100.0f)) + "%"; }
    float parsePct (const String& text)
    {
        const auto value = text.trim().trimCharactersAtEnd ("%").getFloatValue();
        return text.containsChar ('%') || std::abs (value) > 1.0f ? value * 0.01f : value;
    }
    Attr pctAttributes() { return Attr().withStringFromValueFunction (formatPct).withValueFromStringFunction (parsePct); }

    // versionHint: 2 nos parâmetros que já existiam; os que entram depois sobem (TBX-417: 3; as instâncias 3 e 4 inteiras, TBX-702: 3; Dual Delay, TBX-703: 4; os amps e gabinetes modelados, TBX-713, TBX-751, TBX-753 e TBX-754: 7).
    // Os antigos nunca mudam.
    ParameterID pid (const String& prefix, const char* param, int version = 2)
    {
        return { prefix + "." + param, prefix.getTrailingIntValue() > 2 ? jmax (3, version) : version };
    }
    String pname (const String& prefix, const String& param)  { return prefix + ": " + param; }
    int choiceIndex (const BlockParam& p, int last) noexcept { return jlimit (0, last, roundToInt (p.load())); }
    template <typename... P> void freezeAll (P&... params) noexcept { (params.freeze(), ...); }
    std::atomic<float>* raw (AudioProcessorValueTreeState& s, const String& prefix, const char* param)
    {
        auto* p = s.getRawParameterValue (prefix + "." + param);
        jassert (p != nullptr);
        return p;
    }
    ParamSource param (Block& owner, AudioProcessorValueTreeState& s, const String& prefix, const char* name)   // sem nome: o tipo não tem
    {
        return { owner, name != nullptr ? raw (s, prefix, name) : nullptr };
    }

    // Ganho de saída em dB (knob manual de Amp e Gabinete, sem compensação automática), suavizado em 30 ms.
    // Com 0 dB (padrão) e sem rampa não toca no sinal: presets e sessões antigos saem bit a bit iguais.
    // `active` = false leva o ganho a 0 dB (Amp sem captura e Gabinete sem IR passam o sinal intacto). Ao ficar ativo o ganho sobe
    // pela rampa de 30 ms; ao ficar inativo vai direto a 0 dB, porque o sinal já é o seco e uma rampa o amplificaria.
    class OutputGain
    {
    public:
        explicit OutputGain (const ParamSource& dbParam) : db (dbParam) {}

        // O id segue `gain` (presets e automação antigos); o nome exibido é o do bloco: "Output" no Amp, "Volume" no Gabinete (TBX-417).
        static std::unique_ptr<Float> makeParameter (const String& prefix, const String& name, const char* label, int version = 2)
        {
            return std::make_unique<Float> (pid (prefix, "gain", version), pname (name, label),
                                            NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f, Attr().withStringFromValueFunction (formatDb));
        }

        void prepare (double sampleRate, bool active = true) noexcept
        {
            smoothed.reset (sampleRate, 0.03);
            smoothed.setCurrentAndTargetValue (active ? Decibels::decibelsToGain (db.load()) : 1.0f);
            wasActive = active;
        }

        void process (float* x, int numSamples, bool active = true) noexcept
        {
            if (wasActive && ! active)
                smoothed.setCurrentAndTargetValue (1.0f);
            else
                smoothed.setTargetValue (active ? Decibels::decibelsToGain (db.load()) : 1.0f);
            wasActive = active;
            if (! smoothed.isSmoothing() && smoothed.getTargetValue() == 1.0f)
                return;
            for (int i = 0; i < numSamples; ++i)
                x[i] *= smoothed.getNextValue();
        }

    private:
        BlockParam db;
        SmoothedValue<float> smoothed;
        bool wasActive = true;
    };

    // Corte do Gabinete (TBX-417): knob em escala logarítmica, passo de 1 Hz, "Off" no extremo; texto em Hz ou kHz.
    std::unique_ptr<Float> makeCutParameter (const String& prefix, const String& name, const char* id, const char* label, CutFilter::Type type, int version = 3)
    {
        const bool low = type == CutFilter::Type::lowCut;
        const float lo = low ? CutFilter::lowCutOffHz : CutFilter::highCutMinHz, hi = low ? CutFilter::lowCutMaxHz : CutFilter::highCutOffHz;
        const float off = low ? lo : hi;
        NormalisableRange<float> range (lo, hi,
                                        [] (float s, float e, float v) { return s * std::pow (e / s, v); },
                                        [] (float s, float e, float v) { return std::log (v / s) / std::log (e / s); },
                                        [] (float s, float e, float v) { return jlimit (s, e, (float) roundToInt (v)); });
        auto toText = [low, off] (float v, int)
        {
            if (low ? v <= off : v >= off) return String ("Off");
            // kHz arredondado para baixo: 19.999 Hz mostra "19.9 kHz", e "20 kHz" fica só para o Off
            return v < 1000.0f ? String (roundToInt (v)) + " Hz" : String (std::floor (v / 100.0f) / 10.0f, 1) + " kHz";
        };
        auto fromText = [off] (const String& t)
        {
            if (t.trim().equalsIgnoreCase ("off")) return off;
            const float v = t.retainCharacters ("0123456789.").getFloatValue();
            return t.containsIgnoreCase ("k") ? v * 1000.0f : v;
        };
        return std::make_unique<Float> (pid (prefix, id, version), pname (name, label), range, off,
                                         Attr().withStringFromValueFunction (toText).withValueFromStringFunction (fromText));
    }

    // --- Gate ---------------------------------------------------------------------------------
    class GateBlock final : public Block
    {
    public:
        GateBlock (AudioProcessorValueTreeState& s, const String& instanceId)
            : Block (instanceId, raw (s, instanceId, "bypass")), threshold (param (*this, s, instanceId, "threshold")) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            g.addChild (std::make_unique<Float> (pid (prefix, "threshold"), pname (name, "Threshold"),
                                                 NormalisableRange<float> (-100.0f, 0.0f, 0.1f), -80.0f,
                                                 Attr().withStringFromValueFunction (formatDb)));
        }

        void prepare (const dsp::ProcessSpec& spec) override
        {
            gate.prepare ({ spec.sampleRate, spec.maximumBlockSize, 1 });
            gate.setRatio (10.0f);
            gate.setAttack (1.0f);
            gate.setRelease (80.0f);
            before = gate;
            change.reset (spec.sampleRate, 0.01);
            change.setCurrentAndTargetValue (1.0f);
            fresh = true;
        }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext&) noexcept override
        {
            // O ganho segue o Threshold na hora: ao mudar, o de antes e o novo se cruzam em 10 ms (TBX-503). Os dois partem do mesmo envelope.
            if (std::exchange (fresh, false))
                gate.setThreshold (current = threshold.load());
            if (const float wanted = threshold.load(); wanted != current && ! change.isSmoothing())
            {
                before = gate;   // mesmos tamanhos: não aloca
                gate.setThreshold (current = wanted);
                change.setCurrentAndTargetValue (0.0f);
                change.setTargetValue (1.0f);
            }
            auto& block = ctx.getOutputBlock();
            float* x = block.getChannelPointer (0);
            size_t i = 0;
            for (; i < block.getNumSamples() && change.isSmoothing(); ++i)
            {
                const float was = before.processSample (0, x[i]), now = gate.processSample (0, x[i]);
                x[i] = was + change.getNextValue() * (now - was);
            }
            for (; i < block.getNumSamples(); ++i)
                x[i] = gate.processSample (0, x[i]);
        }

        void reset() noexcept override
        {
            gate.reset();
            change.setCurrentAndTargetValue (1.0f);
            fresh = true;
        }
        bool isMono() const noexcept override { return true; }

    private:
        BlockParam threshold;
        dsp::NoiseGate<float> gate, before;
        SmoothedValue<float> change;   // 0 = só o `before`, 1 = só o `gate`
        float current = 0.0f;
        bool fresh = true;             // nada soou desde o prepare ou o reset: o Threshold vale direto
    };

    // --- Amp (NAM) ----------------------------------------------------------------------------
    class AmpBlock final : public Block
    {
    public:
        AmpBlock (AudioProcessorValueTreeState& s, const String& instanceId)
            : Block (instanceId, raw (s, instanceId, "bypass")), normalize (param (*this, s, instanceId, "normalize")),
              eqGain { param (*this, s, instanceId, "bass"), param (*this, s, instanceId, "middle"), param (*this, s, instanceId, "treble"), param (*this, s, instanceId, "presence") },
              input (param (*this, s, instanceId, "input")), gain (param (*this, s, instanceId, "gain")) {}

        // Gain (entrada) -> captura -> Normalize -> EQ -> Output (TBX-417). A ordem dos knobs no painel é a dos parâmetros.
        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            const auto db = Attr().withStringFromValueFunction (formatDb);
            g.addChild (std::make_unique<AudioParameterBool> (pid (prefix, "normalize"), pname (name, "Normalize"), true),
                        std::make_unique<Float> (pid (prefix, "input", 3), pname (name, "Gain"), NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f, db));
            for (const auto& [id, label] : { std::pair { "bass", "Bass" }, { "middle", "Middle" }, { "treble", "Treble" }, { "presence", "Presence" } })
                g.addChild (std::make_unique<Float> (pid (prefix, id, 3), pname (name, label), NormalisableRange<float> (-AmpEq::maxDb, AmpEq::maxDb, 0.1f), 0.0f, db));
            g.addChild (OutputGain::makeParameter (prefix, name, "Output"));
        }

        void prepare (const dsp::ProcessSpec& spec) override
        {
            nam.setNormalizeLoudness (normalize.load() > 0.5f);   // antes: o prepare já põe o ganho no valor final
            nam.prepare (spec.sampleRate, (int) spec.maximumBlockSize);
            input.prepare (spec.sampleRate, nam.hasModel());
            setEqGains();
            eq.prepare (spec.sampleRate, nam.hasModel());
            gain.prepare (spec.sampleRate, nam.hasModel());
            dryDelay.setSize (2, ringSize);
            dryDelay.clear();
            writePos = 0;
        }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext&) noexcept override
        {
            auto& block = ctx.getOutputBlock();
            float* x = block.getChannelPointer (0);
            const int n = (int) block.getNumSamples();
            const bool hasModel = nam.hasModel();   // uma leitura por bloco: a interface pode trocá-lo no meio
            input.process (x, n, hasModel);         // antes da captura: muda a saturação; sem captura não atua
            nam.setNormalizeLoudness (normalize.load() > 0.5f);
            nam.process (x, n);
            setEqGains();
            eq.process (x, n, hasModel);            // depois do "Normalize"; em 0 dB não toca no sinal
            gain.process (x, n, hasModel);
        }

        // Com reamostragem a captura atrasa o sinal; desligado, o seco sai com o mesmo atraso
        // (a latência informada ao host não muda ao ligar/desligar).
        void processBypassed (dsp::ProcessContextReplacing<float>& ctx) noexcept override
        {
            nam.adoptPending();   // desligado o process() não roda: sem isto a captura nova só entraria ao ligar
            auto& block = ctx.getOutputBlock();
            const int n = (int) block.getNumSamples();
            const int delay = jmin (nam.getLatencySamples(), ringSize - 1);
            for (int ch = 0; ch < jmin (2, (int) block.getNumChannels()); ++ch)
            {
                float* x = block.getChannelPointer ((size_t) ch);
                float* ring = dryDelay.getWritePointer (ch);
                for (int i = 0, w = writePos; i < n; ++i, w = (w + 1) & (ringSize - 1))
                {
                    ring[w] = x[i];
                    x[i] = ring[(w - delay) & (ringSize - 1)];
                }
            }
            writePos = (writePos + n) & (ringSize - 1);
        }

        void reset() noexcept override { nam.reset(); eq.reset(); }
        bool isMono() const noexcept override { return true; }
        int getLatencySamples() const noexcept override { return nam.getLatencySamples(); }

        bool acceptsFile() const override { return true; }
        String loadFile (const File& f, const AcceptLoad& accept) override { return nam.loadModel (f, accept); }
        float getFileLoad() const override { return nam.getModelLoad(); }
        void clearFile() override { nam.clearModel(); }
        void releaseRetired() override { nam.releaseRetiredModels(); }

    private:
        void setEqGains() noexcept
        {
            for (int b = 0; b < AmpEq::numBands; ++b)
                eq.setGainDb (b, eqGain[(size_t) b].load());
        }

        static constexpr int ringSize = 4096;   // potência de 2, > latência da reamostragem (< 200 amostras)
        BlockParam normalize;
        std::array<BlockParam, AmpEq::numBands> eqGain;   // na ordem de AmpEq::Band
        OutputGain input;   // mesma rampa do Output, antes da captura
        AmpEq eq;
        OutputGain gain;
        NamAmp nam;
        AudioBuffer<float> dryDelay;
        int writePos = 0;
    };

    // --- Gabinete (IR) ------------------------------------------------------------------------
    class CabBlock final : public Block
    {
    public:
        CabBlock (AudioProcessorValueTreeState& s, const String& instanceId)
            : Block (instanceId, raw (s, instanceId, "bypass")), lowCutHz (param (*this, s, instanceId, "lowcut")), highCutHz (param (*this, s, instanceId, "highcut")),
              gain (param (*this, s, instanceId, "gain")) {}

        // IR -> Low Cut -> High Cut -> Volume (TBX-417)
        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            g.addChild (makeCutParameter (prefix, name, "lowcut", "Low Cut", CutFilter::Type::lowCut),
                        makeCutParameter (prefix, name, "highcut", "High Cut", CutFilter::Type::highCut),
                        OutputGain::makeParameter (prefix, name, "Volume"));
        }

        void prepare (const dsp::ProcessSpec& spec) override
        {
            conv.prepare ({ spec.sampleRate, spec.maximumBlockSize, 1 });
            sampleRate.store (spec.sampleRate);
            maxBlock.store ((int) spec.maximumBlockSize);
            lowCut.setCutoffHz (lowCutHz.load());
            highCut.setCutoffHz (highCutHz.load());
            lowCut.prepare (spec.sampleRate, irLoaded.load());
            highCut.prepare (spec.sampleRate, irLoaded.load());
            gain.prepare (spec.sampleRate, irLoaded.load());
        }

        // Cortes e Volume só atuam com IR carregada: sem IR o bloco passa o sinal intacto. Ao carregar a IR, o Volume sobe pela
        // rampa de 30 ms e os cortes entram pela transição de 20 ms; ao remover, saem na hora (o sinal já é o seco).
        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext&) noexcept override
        {
            const bool hasIr = irLoaded.load();
            if (hasIr)
                conv.process (ctx);
            auto& block = ctx.getOutputBlock();
            float* x = block.getChannelPointer (0);
            const int n = (int) block.getNumSamples();
            lowCut.setCutoffHz (lowCutHz.load());
            highCut.setCutoffHz (highCutHz.load());
            lowCut.process (x, n, hasIr);
            highCut.process (x, n, hasIr);
            gain.process (x, n, hasIr);
        }

        void reset() noexcept override { conv.reset(); lowCut.reset(); highCut.reset(); }
        bool isMono() const noexcept override { return true; }

        bool acceptsFile() const override { return true; }

        String loadFile (const File& file, const AcceptLoad& accept) override
        {
            if (! file.existsAsFile())
                return "File not found: " + file.getFullPathName();

            AudioFormatManager fm;
            fm.registerBasicFormats();
            const std::unique_ptr<AudioFormatReader> reader { fm.createReaderFor (file) };
            if (reader == nullptr)
                return "Unrecognized IR format. Use a .wav or .aiff file.";
            const auto seconds = (double) reader->lengthInSamples / jmax (1.0, reader->sampleRate);
            if (accept && ! accept (loadFor (seconds)))
                return "Not loaded.";

            conv.loadImpulseResponse (file, dsp::Convolution::Stereo::no, dsp::Convolution::Trim::yes, 0,
                                      dsp::Convolution::Normalise::yes);
            irSeconds.store (seconds);
            irLoaded.store (true);
            return {};
        }

        void clearFile() override { irLoaded.store (false); }
        float getFileLoad() const override { return irLoaded.load() ? loadFor (irSeconds.load()) : 0.0f; }

    private:
        // Ajuste sobre as medidas do ADR-008 §1 (IR de 43 e de 500 ms, 48k/128 a 192k/32): a convolução tem uma parte por amostra
        // e outra por callback, que cresce com o tamanho da IR.
        float loadFor (double seconds) const
        {
            const double sr = sampleRate.load(), n = maxBlock.load();
            return (float) ((0.08 * n + 0.0006 * seconds * sr) * 1.0e-6 * sr / n);
        }

        std::atomic<double> sampleRate { 48000.0 }, irSeconds { 0.0 };
        std::atomic<int> maxBlock { 512 };
        BlockParam lowCutHz;
        BlockParam highCutHz;
        CutFilter lowCut { CutFilter::Type::lowCut }, highCut { CutFilter::Type::highCut };
        OutputGain gain;
        dsp::Convolution conv;
        std::atomic<bool> irLoaded { false };
    };

    /** O BPM que um bloco com Sync segue. O do Timbrex chega com os outros parâmetros da cadeia; o da DAW, pelo contexto. Congelado, fica o que estava
        soando: a cauda de um preset termina no tempo em que nasceu (ADR-012 §5). */
    class BlockTempo
    {
    public:
        BlockTempo (Block& owner, AudioProcessorValueTreeState& s) : own (ParamSource { owner, s.getRawParameterValue ("tempo") }) {}
        double get (const BlockContext& context) noexcept
        {
            if (! frozen.load())
                held = context.hostBpm > 0.0 ? context.hostBpm : (double) own.load();
            return held;
        }
        /** Onde está um ciclo de `beats` semínimas, de 0 a 1; negativo = não se sabe (TBX-743). */
        double phase (const BlockContext& context, double beats) const noexcept
        {
            return context.hasBeat && ! frozen.load() ? context.beat / beats - std::floor (context.beat / beats) : -1.0;
        }
        void freeze() noexcept { own.freeze(); frozen.store (true); }

    private:
        BlockParam own;
        double held = 120.0;   // só quem processa o bloco
        std::atomic<bool> frozen { false };
    };

    // --- Delay --------------------------------------------------------------------------------
    class DelayBlock final : public Block
    {
    public:
        DelayBlock (AudioProcessorValueTreeState& s, const String& instanceId)
            : Block (instanceId, raw (s, instanceId, "bypass")), time (param (*this, s, instanceId, "time")), feedback (param (*this, s, instanceId, "feedback")), mix (param (*this, s, instanceId, "mix")),
              division (param (*this, s, instanceId, "division")), lowpass (param (*this, s, instanceId, "lowpass")), highpass (param (*this, s, instanceId, "highpass")),
              modRate (param (*this, s, instanceId, "modrate")), modDepth (param (*this, s, instanceId, "moddepth")), sync (param (*this, s, instanceId, "sync")), tempo (*this, s) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            const auto ms = Attr().withStringFromValueFunction (formatMs);
            const auto pct = pctAttributes();
            const auto hz = Attr().withStringFromValueFunction (formatHz);
            g.addChild (std::make_unique<Float> (pid (prefix, "time"), pname (name, "Time"),
                                                 NormalisableRange<float> (Delay::minTimeMs, Delay::maxTimeMs, 1.0f, 0.5f), 380.0f, ms),
                        std::make_unique<Float> (pid (prefix, "feedback"), pname (name, "Feedback"),
                                                 NormalisableRange<float> (0.0f, 0.9f, 0.01f), 0.35f, pct),
                        std::make_unique<Float> (pid (prefix, "mix"), pname (name, "Mix"),
                                                 NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f, pct),
                        // mesma ordem de Tremolo::Division; o Time é a batida (1/4) e a figura vale sempre sobre ela
                        std::make_unique<AudioParameterChoice> (pid (prefix, "division"), pname (name, "Division"),
                                                                StringArray { "1/1", "1/2", "1/4", "1/8 dotted", "1/8", "1/8T", "1/16" }, 2),
                        // filtros no laço das repetições; os extremos (20 kHz e 20 Hz) são neutros
                        std::make_unique<Float> (pid (prefix, "lowpass"), pname (name, "High Cut"),
                                                 NormalisableRange<float> (500.0f, Delay::lowpassOffHz, 1.0f, 0.3f), Delay::lowpassOffHz, hz),
                        std::make_unique<Float> (pid (prefix, "highpass"), pname (name, "Low Cut"),
                                                 NormalisableRange<float> (Delay::highpassOffHz, 1000.0f, 1.0f, 0.4f), Delay::highpassOffHz, hz),
                        std::make_unique<Float> (pid (prefix, "modrate"), pname (name, "Mod Rate"),
                                                 NormalisableRange<float> (0.1f, 10.0f, 0.01f, 0.4f), 0.8f, hz),
                        std::make_unique<Float> (pid (prefix, "moddepth"), pname (name, "Mod Depth"),
                                                 NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f, pct));
        }

        void prepare (const dsp::ProcessSpec& spec) override { delay.prepare (spec); }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext& context) noexcept override
        {
            const double bpm = sync.load() > 0.5f ? tempo.get (context) : 0.0;
            delay.setTempo (bpm);
            delay.setParameters (time.load(), feedback.load(), mix.load());
            delay.setDivision ((Delay::Division) choiceIndex (division, 6));
            delay.setFilter (lowpass.load(), highpass.load());
            delay.setModulation (modRate.load(), modDepth.load());
            tailGap.store (juce::jmax (2.1, 0.001 * Delay::echoTimeMs (bpm > 0.0 ? (float) (60000.0 / bpm) : time.load(), (Delay::Division) choiceIndex (division, 6)) + 0.1));
            delay.process (ctx.getOutputBlock());
        }

        void reset() noexcept override { delay.reset(); }
        bool keepsSound() const noexcept override { return true; }
        double getFillSeconds() const noexcept override { return 2.5; }   // leve, e o primeiro eco pode demorar
        float getDryGain() const noexcept override { return isOn() ? MixLaw::dry (mix.load()) : 1.0f; }
        double getTailGap() const noexcept override { return mix.load() > 0.0f ? tailGap.load() : 0.0; }
        void freeze() noexcept override { Block::freeze(); freezeAll (time, feedback, mix, division, lowpass, highpass, modRate, modDepth, sync); tempo.freeze(); }

    private:
        BlockParam time, feedback, mix, division, lowpass, highpass, modRate, modDepth, sync;
        BlockTempo tempo;
        std::atomic<double> tailGap { 2.1 };   // o maior silêncio entre dois ecos no tempo de agora: só depois dele a cauda acabou
        Delay delay;
    };

    // --- Dual Delay (TBX-703) ---------------------------------------------------------------------
    class DualDelayBlock final : public Block
    {
    public:
        DualDelayBlock (AudioProcessorValueTreeState& s, const String& instanceId)
            : Block (instanceId, raw (s, instanceId, "bypass")), mode (param (*this, s, instanceId, "mode")), sync (param (*this, s, instanceId, "sync")), ownTempo (param (*this, s, instanceId, "tempo")), tempo (*this, s),
              divisionL (param (*this, s, instanceId, "divl")), divisionR (param (*this, s, instanceId, "divr")), feedback (param (*this, s, instanceId, "feedback")), mix (param (*this, s, instanceId, "mix")),
              lowpass (param (*this, s, instanceId, "lowpass")), highpass (param (*this, s, instanceId, "highpass")) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            const auto pct = pctAttributes();
            const auto hz = Attr().withStringFromValueFunction (formatHz);
            const auto bpm = Attr().withStringFromValueFunction ([] (float v, int) { return String (v, 1).replace (".0", "") + " BPM"; });
            const auto divisions = DualDelay::divisionNames();
            g.addChild (std::make_unique<AudioParameterChoice> (pid (prefix, "mode", 4), pname (name, "Mode"), StringArray { "Dual", "Ping-Pong" }, 0),   // ordem de DualDelay::Mode
                        std::make_unique<AudioParameterBool> (pid (prefix, "sync", 4), pname (name, "Sync"), true),
                        std::make_unique<Float> (pid (prefix, "tempo", 4), pname (name, "Tempo"),
                                                 NormalisableRange<float> (DualDelay::minBpm, DualDelay::maxBpm, 0.1f), 120.0f, bpm),
                        std::make_unique<AudioParameterChoice> (pid (prefix, "divl", 4), pname (name, "Division L"), divisions, divisions.indexOf ("1/8 dotted")),
                        std::make_unique<AudioParameterChoice> (pid (prefix, "divr", 4), pname (name, "Division R"), divisions, divisions.indexOf ("1/4")),
                        std::make_unique<Float> (pid (prefix, "feedback", 4), pname (name, "Feedback"),
                                                 NormalisableRange<float> (0.0f, DualDelay::maxFeedback, 0.01f), 0.35f, pct),
                        std::make_unique<Float> (pid (prefix, "mix", 4), pname (name, "Mix"),
                                                 NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f, pct),
                        std::make_unique<Float> (pid (prefix, "lowpass", 4), pname (name, "High Cut"),
                                                 NormalisableRange<float> (500.0f, DualDelay::lowpassOffHz, 1.0f, 0.3f), DualDelay::lowpassOffHz, hz),
                        std::make_unique<Float> (pid (prefix, "highpass", 4), pname (name, "Low Cut"),
                                                 NormalisableRange<float> (DualDelay::highpassOffHz, 1000.0f, 1.0f, 0.4f), DualDelay::highpassOffHz, hz));
        }

        void prepare (const dsp::ProcessSpec& spec) override { delay.prepare (spec); }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext& context) noexcept override
        {
            const double bpm = sync.load() > 0.5f ? tempo.get (context) : (double) ownTempo.load();   // a mesma regra do painel (BlockPanel::refreshTempo)
            const int left = choiceIndex (divisionL, DualDelay::numDivisions - 1), right = choiceIndex (divisionR, DualDelay::numDivisions - 1);
            delay.setTimes (bpm, left, right);
            tailGap.store (juce::jmax (2.1, DualDelay::echoSeconds (bpm, left) + DualDelay::echoSeconds (bpm, right) + 0.1));   // no Ping-Pong os dois se somam
            delay.setMode ((DualDelay::Mode) choiceIndex (mode, 1));
            delay.setFeedback (feedback.load());
            delay.setMix (mix.load());
            delay.setFilter (lowpass.load(), highpass.load());
            delay.process (ctx.getOutputBlock(), context.monoOutput);
        }

        void reset() noexcept override { delay.reset(); }
        bool keepsSound() const noexcept override { return true; }
        double getFillSeconds() const noexcept override { return 2.5; }
        float getDryGain() const noexcept override { return isOn() ? MixLaw::dry (mix.load()) : 1.0f; }
        double getTailGap() const noexcept override { return mix.load() > 0.0f ? tailGap.load() : 0.0; }
        void freeze() noexcept override { Block::freeze(); freezeAll (mode, sync, ownTempo, divisionL, divisionR, feedback, mix, lowpass, highpass); tempo.freeze(); }

    private:
        BlockParam mode, sync, ownTempo;
        BlockTempo tempo;
        BlockParam divisionL, divisionR, feedback, mix, lowpass, highpass;
        std::atomic<double> tailGap { 2.0 * DualDelay::maxEchoSeconds + 0.1 };   // como no Delay
        DualDelay delay;
    };

    // --- Reverbs (TBX-415, ADR-007): um bloco por tipo ---------------------------------------------
    // Room, Hall, Plate, Spring e Cloud, cada um com só os controles que usa. Os ids de parâmetro são os do bloco Reverb
    // antigo (size = Decay, damping = High Damp), para a migração v1 -> v2 do preset só trocar o tipo (PresetFormat.cpp).
    template <::Reverb::Type T>
    class ReverbBlock final : public Block
    {
        static constexpr bool spring = T == ::Reverb::Type::spring;   // a mola não tem pré-delay, Low Damp nem Mod; tem Spin
        static constexpr bool cloud = T == ::Reverb::Type::cloud;     // o Cloud tem Diffusion

    public:
        ReverbBlock (AudioProcessorValueTreeState& s, const String& instanceId)
            : Block (instanceId, raw (s, instanceId, "bypass")), reverb (T), size (param (*this, s, instanceId, "size")),
              damping (param (*this, s, instanceId, "damping")), mix (param (*this, s, instanceId, "mix")),
              lowDamp (param (*this, s, instanceId, spring ? nullptr : "lowdamp")), mod (param (*this, s, instanceId, spring ? nullptr : "mod")),
              preDelay (param (*this, s, instanceId, spring ? nullptr : "predelay")), spin (param (*this, s, instanceId, spring ? "spin" : nullptr)),
              diffusion (param (*this, s, instanceId, cloud ? "diffusion" : nullptr)) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            const auto pct = pctAttributes();
            auto knob = [&] (const char* id, const char* label, float def)
            {
                g.addChild (std::make_unique<Float> (pid (prefix, id), pname (name, label), NormalisableRange<float> (0.0f, 1.0f, 0.01f), def, pct));
            };
            knob ("size", "Decay", 0.5f);
            if (! spring)
                g.addChild (std::make_unique<Float> (pid (prefix, "predelay"), pname (name, "Pre-Delay"),
                                                     NormalisableRange<float> (0.0f, ::Reverb::maxPreDelayMs, 1.0f), 0.0f,
                                                     Attr().withStringFromValueFunction (formatMs)));
            knob ("mix", "Mix", 0.0f);
            if (! spring)
                knob ("lowdamp", "Low Damp", ::Reverb::defaultLowDamp);
            knob ("damping", "High Damp", ::Reverb::defaultDamping);
            if (spring)
                knob ("spin", "Spin", ::Reverb::defaultSpin);
            if (cloud)
                knob ("diffusion", "Diffusion", ::Reverb::defaultDiffusion);
            if (! spring)
                g.addChild (std::make_unique<AudioParameterChoice> (pid (prefix, "mod"), pname (name, "Mod"), StringArray { "Normal", "Mod" }, 0));
        }

        void prepare (const dsp::ProcessSpec& spec) override { reverb.prepare (spec); }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext&) noexcept override
        {
            reverb.setSize (size.load());
            reverb.setDamping (damping.load());
            reverb.setMix (mix.load());
            if constexpr (spring)
                reverb.setSpin (spin.load());
            else
            {
                reverb.setLowDamp (lowDamp.load());
                reverb.setMod (choiceIndex (mod, 1) == 1);
                reverb.setPreDelay (preDelay.load());
            }
            if constexpr (cloud)
                reverb.setDiffusion (diffusion.load());
            reverb.process (ctx);   // com mix 0 a saída é a entrada (e a cauda é limpa)
        }

        void reset() noexcept override { reverb.reset(); }
        bool keepsSound() const noexcept override { return true; }
        double getFillSeconds() const noexcept override { return 0.75; }
        float getDryGain() const noexcept override { return isOn() ? MixLaw::dry (mix.load()) : 1.0f; }
        double getTailGap() const noexcept override { return mix.load() > 0.0f ? 1.0 : 0.0; }
        void freeze() noexcept override { Block::freeze(); freezeAll (size, damping, mix, lowDamp, mod, preDelay, spin, diffusion); }

    private:
        ::Reverb reverb;   // :: — o juce::Reverb também está no escopo (using namespace juce)
        BlockParam size, damping, mix, lowDamp, mod, preDelay, spin, diffusion;
    };

    // --- Efeitos do M4 -------------------------------------------------------------------------
    // Todos estéreo (isMono() = false) e sem arquivo. process() só lê os atomics e chama os setters do DSP,
    // que já suavizam. Modos/escolhas chegam como índice em float (AudioParameterChoice/Bool): choiceIndex().

    // Desligado, um bloco com oversampling atrasa o seco igual (como o amp): a latência da cadeia não muda com o bypass.
    struct DryDelay
    {
        static constexpr int ringSize = 4096;   // potência de 2, > latência (6 amostras)
        AudioBuffer<float> ring;
        int writePos = 0;

        void prepare() { ring.setSize (2, ringSize); ring.clear(); writePos = 0; }
        void process (dsp::ProcessContextReplacing<float>& ctx, int latency) noexcept
        {
            auto& block = ctx.getOutputBlock();
            const int n = (int) block.getNumSamples();
            const int delay = jmin (latency, ringSize - 1);
            for (int ch = 0; ch < jmin (2, (int) block.getNumChannels()); ++ch)
            {
                float* x = block.getChannelPointer ((size_t) ch);
                float* r = ring.getWritePointer (ch);
                for (int i = 0, w = writePos; i < n; ++i, w = (w + 1) & (ringSize - 1))
                {
                    r[w] = x[i];
                    x[i] = r[(w - delay) & (ringSize - 1)];
                }
            }
            writePos = (writePos + n) & (ringSize - 1);
        }
    };

    // --- Green Drive (TBX-712): o overdrive verde clássico, modelado do circuito ----------------
    // Knobs de 0 a 1, como no pedal (Drive é o pot A de 500k, Tone o de 20k, Level o B de 100k). A chave TS9/TS808 (TBX-714) entra depois
    // dos knobs, com versionHint 3 e padrão TS9: presets e sessões antigos carregam como TS9 (o som de antes).
    class GreenDriveBlock final : public Block
    {
    public:
        GreenDriveBlock (AudioProcessorValueTreeState& s, const String& instanceId)
            : Block (instanceId, raw (s, instanceId, "bypass")), drive (param (*this, s, instanceId, "drive")), tone (param (*this, s, instanceId, "tone")),
              level (param (*this, s, instanceId, "level")), mode (param (*this, s, instanceId, "mode")) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            const auto pct = pctAttributes();
            for (const auto& [id, label] : { std::pair { "drive", "Drive" }, { "tone", "Tone" }, { "level", "Level" } })
                g.addChild (std::make_unique<Float> (pid (prefix, id), pname (name, label), NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.5f, pct));
            g.addChild (std::make_unique<AudioParameterChoice> (pid (prefix, "mode", 3), pname (name, "Mode"), StringArray { "TS9", "TS808" }, 0));
        }

        void prepare (const dsp::ProcessSpec& spec) override
        {
            pedal.prepare (spec);
            dry.prepare();
        }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext&) noexcept override
        {
            pedal.setDrive (drive.load());
            pedal.setTone (tone.load());
            pedal.setLevel (level.load());
            pedal.setMode (choiceIndex (mode, 1) == 1 ? GreenDrive::Mode::ts808 : GreenDrive::Mode::ts9);
            pedal.process (ctx);
        }

        void processBypassed (dsp::ProcessContextReplacing<float>& ctx) noexcept override { dry.process (ctx, pedal.getLatencySamples()); }
        void reset() noexcept override { pedal.reset(); }
        int getLatencySamples() const noexcept override { return pedal.getLatencySamples(); }

    private:
        BlockParam drive, tone, level, mode;
        GreenDrive pedal;
        DryDelay dry;
    };

    // --- Pedais modelados do circuito: BB Drive, Centauro e ODC (TBX-712), Rato, Yellow Distortion, Cruncher, Big Fuzz, Boost etc. ----------------
    // Knobs de 0 a 1, como no pedal (o Boost, em dB). Todos têm o mesmo molde do Green Drive: até 3 knobs + bypass, latência do oversampling compensada.
    // Parâmetros novos: versionHint 3.
    template <class Pedal>
    class PedalBlock : public Block
    {
    public:
        PedalBlock (AudioProcessorValueTreeState& s, const String& instanceId, const char* k1) : PedalBlock (s, instanceId, k1, k1, k1) {}   // pedal de um knob só (a = b = c)
        PedalBlock (AudioProcessorValueTreeState& s, const String& instanceId, const char* k1, const char* k2, const char* k3)
            : Block (instanceId, raw (s, instanceId, "bypass")), a (param (*this, s, instanceId, k1)), b (param (*this, s, instanceId, k2)), c (param (*this, s, instanceId, k3)) {}

        static void addKnobs (AudioProcessorParameterGroup& g, const String& prefix, const String& name,
                              std::initializer_list<std::pair<const char*, const char*>> knobs, int version = 3)
        {
            const auto pct = pctAttributes();
            for (const auto& [id, label] : knobs)
                g.addChild (std::make_unique<Float> (pid (prefix, id, version), pname (name, label), NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.5f, pct));
        }

        void prepare (const dsp::ProcessSpec& spec) override
        {
            pedal.prepare (spec);
            dry.prepare();
        }

        void processBypassed (dsp::ProcessContextReplacing<float>& ctx) noexcept override { dry.process (ctx, pedal.getLatencySamples()); }
        void reset() noexcept override { pedal.reset(); }
        int getLatencySamples() const noexcept override { return pedal.getLatencySamples(); }

    protected:
        BlockParam a, b, c;
        Pedal pedal;
        DryDelay dry;
    };

    class BBDriveBlock final : public PedalBlock<BBDrive>
    {
    public:
        BBDriveBlock (AudioProcessorValueTreeState& s, const String& id) : PedalBlock (s, id, "gain", "tone", "volume") {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            addKnobs (g, prefix, name, { { "gain", "Gain" }, { "tone", "Tone" }, { "volume", "Volume" } });
        }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext&) noexcept override
        {
            pedal.setGain (a.load());
            pedal.setTone (b.load());
            pedal.setVolume (c.load());
            pedal.process (ctx);
        }
    };

    class CentauroBlock final : public PedalBlock<Centauro>
    {
    public:
        CentauroBlock (AudioProcessorValueTreeState& s, const String& id) : PedalBlock (s, id, "gain", "treble", "output") {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            addKnobs (g, prefix, name, { { "gain", "Gain" }, { "treble", "Treble" }, { "output", "Output" } });
        }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext&) noexcept override
        {
            pedal.setGain (a.load());
            pedal.setTreble (b.load());
            pedal.setOutput (c.load());
            pedal.process (ctx);
        }
    };

    // A chave HP/LP é física no pedal, então entra como opção do bloco (regra de exceção do roadmap).
    class ODCBlock final : public PedalBlock<ODC>
    {
    public:
        ODCBlock (AudioProcessorValueTreeState& s, const String& id) : PedalBlock (s, id, "drive", "tone", "volume"), peak (param (*this, s, id, "mode")) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            addKnobs (g, prefix, name, { { "drive", "Drive" }, { "tone", "Tone" }, { "volume", "Volume" } });
            g.addChild (std::make_unique<AudioParameterChoice> (pid (prefix, "mode", 3), pname (name, "HP/LP"), StringArray { "HP", "LP" }, 0));
        }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext&) noexcept override
        {
            pedal.setDrive (a.load());
            pedal.setTone (b.load());
            pedal.setVolume (c.load());
            pedal.setHighPeak (choiceIndex (peak, 1) == 0);
            pedal.process (ctx);
        }

    private:
        BlockParam peak;
    };

    // O Rato (TBX-717): a chave Vintage/Modern troca o op-amp (LM308 ou OP07), então entra como opção do bloco.
    class RatoBlock final : public PedalBlock<Rato>
    {
    public:
        RatoBlock (AudioProcessorValueTreeState& s, const String& id) : PedalBlock (s, id, "distortion", "filter", "volume"), mode (param (*this, s, id, "mode")) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            addKnobs (g, prefix, name, { { "distortion", "Distortion" }, { "filter", "Filter" }, { "volume", "Volume" } });
            g.addChild (std::make_unique<AudioParameterChoice> (pid (prefix, "mode", 3), pname (name, "Mode"), StringArray { "Vintage", "Modern" }, 0));
        }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext&) noexcept override
        {
            pedal.setDistortion (a.load());
            pedal.setFilter (b.load());
            pedal.setVolume (c.load());
            pedal.setMode (choiceIndex (mode, 1) == 1 ? Rato::Mode::modern : Rato::Mode::vintage);
            pedal.process (ctx);
        }

    private:
        BlockParam mode;
    };

    // O Yellow Distortion (TBX-716): a chave Standard/Custom (DS-1 / DS-1W) muda diodos, tone, Level e a realimentação do op-amp, então entra como opção do bloco.
    class YellowDistBlock final : public PedalBlock<YellowDist>
    {
    public:
        YellowDistBlock (AudioProcessorValueTreeState& s, const String& id) : PedalBlock (s, id, "distortion", "tone", "level"), mode (param (*this, s, id, "mode")) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            addKnobs (g, prefix, name, { { "distortion", "Distortion" }, { "tone", "Tone" }, { "level", "Level" } });
            g.addChild (std::make_unique<AudioParameterChoice> (pid (prefix, "mode", 3), pname (name, "Mode"), StringArray { "Standard", "Custom" }, 0));
        }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext&) noexcept override
        {
            pedal.setDistortion (a.load());
            pedal.setTone (b.load());
            pedal.setLevel (c.load());
            pedal.setMode (choiceIndex (mode, 1) == 1 ? YellowDist::Mode::custom : YellowDist::Mode::standard);
            pedal.process (ctx);
        }

    private:
        BlockParam mode;
    };

    // O Cruncher (TBX-718): quatro knobs (Volume, Drive, EQ, Air) e a chave Headroom (25W / 50W / 100W: BAT41, LED ou sem diodos no clipe).
    class CruncherBlock final : public PedalBlock<Cruncher>
    {
    public:
        CruncherBlock (AudioProcessorValueTreeState& s, const String& id)
            : PedalBlock (s, id, "volume", "drive", "eq"), air (param (*this, s, id, "air")), headroom (param (*this, s, id, "headroom")) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            addKnobs (g, prefix, name, { { "volume", "Volume" }, { "drive", "Drive" }, { "eq", "EQ" }, { "air", "Air" } });
            g.addChild (std::make_unique<AudioParameterChoice> (pid (prefix, "headroom", 3), pname (name, "Headroom"), StringArray { "25W", "50W", "100W" }, 1));
        }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext&) noexcept override
        {
            pedal.setVolume (a.load());
            pedal.setDrive (b.load());
            pedal.setEq (c.load());
            pedal.setAir (air.load());
            pedal.setHeadroom ((Cruncher::Headroom) choiceIndex (headroom, 2));
            pedal.process (ctx);
        }

    private:
        BlockParam air, headroom;
    };

    // O Big Fuzz (TBX-719): Sustain, Tone e Volume e a chave de versão (Triangle / Ram's Head / Russian: a mesma topologia com os componentes de cada revisão).
    class BigFuzzBlock final : public PedalBlock<BigFuzz>
    {
    public:
        BigFuzzBlock (AudioProcessorValueTreeState& s, const String& id) : PedalBlock (s, id, "sustain", "tone", "volume"), version (param (*this, s, id, "version")) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            addKnobs (g, prefix, name, { { "sustain", "Sustain" }, { "tone", "Tone" }, { "volume", "Volume" } });
            g.addChild (std::make_unique<AudioParameterChoice> (pid (prefix, "version", 3), pname (name, "Version"), StringArray { "Triangle", "Ram's Head", "Russian" }, 2));
        }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext&) noexcept override
        {
            pedal.setSustain (a.load());
            pedal.setTone (b.load());
            pedal.setVolume (c.load());
            pedal.setVersion ((BigFuzz::Version) choiceIndex (version, 2));
            pedal.process (ctx);
        }

    private:
        BlockParam version;
    };

    // O Boost (TBX-720): um knob só, o ganho em dB (0 a +26), padrão +6 dB.
    class BoostBlock final : public PedalBlock<Boost>
    {
    public:
        BoostBlock (AudioProcessorValueTreeState& s, const String& id) : PedalBlock (s, id, "gain") {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            g.addChild (std::make_unique<Float> (pid (prefix, "gain", 3), pname (name, "Gain"), NormalisableRange<float> (0.0f, Boost::maxGainDb, 0.1f), 6.0f,
                                                 Attr().withStringFromValueFunction (formatDb)));
        }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext&) noexcept override
        {
            pedal.setGainDb (a.load());
            pedal.process (ctx);
        }
    };

    // --- Compressor ---------------------------------------------------------------------------
    class CompressorBlock final : public Block
    {
    public:
        CompressorBlock (AudioProcessorValueTreeState& s, const String& instanceId)
            : Block (instanceId, raw (s, instanceId, "bypass")), threshold (param (*this, s, instanceId, "threshold")), ratio (param (*this, s, instanceId, "ratio")),
              attack (param (*this, s, instanceId, "attack")), release (param (*this, s, instanceId, "release")), makeup (param (*this, s, instanceId, "makeup")), mix (param (*this, s, instanceId, "mix")) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            g.addChild (std::make_unique<Float> (pid (prefix, "threshold"), pname (name, "Threshold"),
                                                 NormalisableRange<float> (-60.0f, 0.0f, 0.1f), -20.0f, Attr().withStringFromValueFunction (formatDb)),
                        std::make_unique<Float> (pid (prefix, "ratio"), pname (name, "Ratio"),
                                                 NormalisableRange<float> (1.0f, 20.0f, 0.1f, 0.5f), 4.0f, Attr().withStringFromValueFunction (formatRatio)),
                        std::make_unique<Float> (pid (prefix, "attack"), pname (name, "Attack"),
                                                 NormalisableRange<float> (0.1f, 100.0f, 0.1f, 0.4f), 10.0f, Attr().withStringFromValueFunction (formatMs)),
                        std::make_unique<Float> (pid (prefix, "release"), pname (name, "Release"),
                                                 NormalisableRange<float> (10.0f, 1000.0f, 1.0f, 0.4f), 100.0f, Attr().withStringFromValueFunction (formatMs)),
                        std::make_unique<Float> (pid (prefix, "makeup"), pname (name, "Makeup"),
                                                 NormalisableRange<float> (0.0f, 24.0f, 0.1f), 0.0f, Attr().withStringFromValueFunction (formatDb)),
                        std::make_unique<Float> (pid (prefix, "mix"), pname (name, "Mix"),
                                                 NormalisableRange<float> (0.0f, 1.0f, 0.01f), 1.0f, pctAttributes()));
        }

        void prepare (const dsp::ProcessSpec& spec) override { comp.prepare (spec); }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext&) noexcept override
        {
            comp.setThresholdDb (threshold.load());
            comp.setRatio (ratio.load());
            comp.setAttackMs (attack.load());
            comp.setReleaseMs (release.load());
            comp.setMakeupDb (makeup.load());
            comp.setMix (mix.load());
            comp.process (ctx);
        }

        void reset() noexcept override { comp.reset(); }

    private:
        BlockParam threshold, ratio, attack, release, makeup, mix;
        Compressor comp;
    };

    // --- EQ paramétrico (5 bandas + cortes) ---------------------------------------------------
    class EqBlock final : public Block
    {
    public:
        static constexpr int numBands = ParametricEq::numBands;

        EqBlock (AudioProcessorValueTreeState& s, const String& instanceId)
            : Block (instanceId, raw (s, instanceId, "bypass")), lowCut (param (*this, s, instanceId, "lowcut")), highCut (param (*this, s, instanceId, "highcut"))
        {
            for (int b = 0; b < numBands; ++b)
            {
                freq[(size_t) b].attach (param (*this, s, instanceId, bandKey (b, "freq").toRawUTF8()));
                gain[(size_t) b].attach (param (*this, s, instanceId, bandKey (b, "gain").toRawUTF8()));
                q[(size_t) b].attach (param (*this, s, instanceId, bandKey (b, "q").toRawUTF8()));
            }
        }

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            const auto hz = Attr().withStringFromValueFunction (formatHz);
            g.addChild (std::make_unique<Float> (pid (prefix, "lowcut"), pname (name, "Low Cut"),
                                                 NormalisableRange<float> (20.0f, 500.0f, 1.0f, 0.4f), 20.0f, hz),
                        std::make_unique<Float> (pid (prefix, "highcut"), pname (name, "High Cut"),
                                                 NormalisableRange<float> (2000.0f, 20000.0f, 1.0f, 0.4f), 20000.0f, hz));

            // Banda 1 = low shelf, 2 a 4 = peaking, 5 = high shelf (ParametricEq.h)
            static constexpr float defaultFreq[numBands] = { 100.0f, 400.0f, 1000.0f, 2500.0f, 6000.0f };
            for (int b = 0; b < numBands; ++b)
            {
                const auto label = "Band " + String (b + 1) + " ";
                const bool shelf = b == 0 || b == numBands - 1;
                g.addChild (std::make_unique<Float> (pid (prefix, bandKey (b, "freq").toRawUTF8()), pname (name, label + "Freq"),
                                                     NormalisableRange<float> (20.0f, 20000.0f, 1.0f, 0.3f), defaultFreq[b], hz),
                            std::make_unique<Float> (pid (prefix, bandKey (b, "gain").toRawUTF8()), pname (name, label + "Gain"),
                                                     NormalisableRange<float> (-18.0f, 18.0f, 0.1f), 0.0f, Attr().withStringFromValueFunction (formatDb)),
                            std::make_unique<Float> (pid (prefix, bandKey (b, "q").toRawUTF8()), pname (name, label + "Q"),
                                                     NormalisableRange<float> (0.1f, 10.0f, 0.01f, 0.4f), shelf ? 0.71f : 1.0f,
                                                     Attr().withStringFromValueFunction ([] (float v, int) { return String (v, 2); })));
            }
        }

        void prepare (const dsp::ProcessSpec& spec) override { eq.prepare (spec); }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext&) noexcept override
        {
            for (int b = 0; b < numBands; ++b)
                eq.setBand (b, freq[(size_t) b].load(), gain[(size_t) b].load(), q[(size_t) b].load());
            eq.setLowCutHz (lowCut.load());
            eq.setHighCutHz (highCut.load());
            eq.process (ctx);
        }

        void reset() noexcept override { eq.reset(); }

    private:
        static String bandKey (int band, const char* what) { return "b" + String (band + 1) + what; }

        BlockParam lowCut;
        BlockParam highCut;
        std::array<BlockParam, numBands> freq, gain, q;
        ParametricEq eq;
    };

    // --- Chorus / Flanger ---------------------------------------------------------------------
    class ChorusBlock final : public Block
    {
    public:
        ChorusBlock (AudioProcessorValueTreeState& s, const String& instanceId)
            : Block (instanceId, raw (s, instanceId, "bypass")), mode (param (*this, s, instanceId, "mode")), rate (param (*this, s, instanceId, "rate")), depth (param (*this, s, instanceId, "depth")),
              delay (param (*this, s, instanceId, "delay")), feedback (param (*this, s, instanceId, "feedback")), mix (param (*this, s, instanceId, "mix")),
              sync (param (*this, s, instanceId, "sync")), division (param (*this, s, instanceId, "division")), tempo (*this, s) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            g.addChild (std::make_unique<AudioParameterChoice> (pid (prefix, "mode"), pname (name, "Mode"),
                                                                StringArray { "Chorus", "Flanger" }, 0),
                        std::make_unique<Float> (pid (prefix, "rate"), pname (name, "Rate"),
                                                 NormalisableRange<float> (0.05f, 10.0f, 0.01f, 0.4f), 0.8f, Attr().withStringFromValueFunction (formatHz)),
                        std::make_unique<Float> (pid (prefix, "depth"), pname (name, "Depth"),
                                                 NormalisableRange<float> (0.0f, 10.0f, 0.1f), 2.0f, Attr().withStringFromValueFunction (formatMs)),
                        // faixa do chorus (5 a 30 ms) e do flanger (0,2 a 10 ms); o DSP limita pelo modo
                        std::make_unique<Float> (pid (prefix, "delay"), pname (name, "Delay"),
                                                 NormalisableRange<float> (0.2f, 30.0f, 0.1f, 0.4f), 12.0f, Attr().withStringFromValueFunction (formatMs)),
                        std::make_unique<Float> (pid (prefix, "feedback"), pname (name, "Feedback"),
                                                 NormalisableRange<float> (-0.9f, 0.9f, 0.01f), 0.0f, pctAttributes()),
                        std::make_unique<Float> (pid (prefix, "mix"), pname (name, "Mix"),
                                                 NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.5f, pctAttributes()));
        }

        void prepare (const dsp::ProcessSpec& spec) override { fx.prepare (spec); }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext& context) noexcept override
        {
            fx.setMode ((Chorus::Mode) choiceIndex (mode, 1));
            const bool synced = sync.load() > 0.5f;
            const int figure = choiceIndex (division, (int) rhythm::figures.size() - 1);
            fx.setSyncedRate (synced ? (float) rhythm::cycleHz (rhythm::figures, tempo.get (context), figure) : 0.0f);
            fx.setBeatPhase (synced ? tempo.phase (context, rhythm::figures[(size_t) figure].beats) : -1.0);
            fx.setRate (rate.load());
            fx.setDepth (depth.load());
            fx.setDelay (delay.load());
            fx.setFeedback (feedback.load());
            fx.setMix (mix.load());
            fx.process (ctx);
        }

        void reset() noexcept override { fx.reset(); }
        bool copyStateFrom (const Block& other) noexcept override { fx = static_cast<const ChorusBlock&> (other).fx; return true; }

    private:
        BlockParam mode, rate, depth, delay, feedback, mix, sync, division;
        BlockTempo tempo;
        Chorus fx;
    };

    // --- Phaser -------------------------------------------------------------------------------
    class PhaserBlock final : public Block
    {
    public:
        PhaserBlock (AudioProcessorValueTreeState& s, const String& instanceId)
            : Block (instanceId, raw (s, instanceId, "bypass")), rate (param (*this, s, instanceId, "rate")), depth (param (*this, s, instanceId, "depth")), centre (param (*this, s, instanceId, "centre")),
              feedback (param (*this, s, instanceId, "feedback")), mix (param (*this, s, instanceId, "mix")), stages (param (*this, s, instanceId, "stages")),
              sync (param (*this, s, instanceId, "sync")), division (param (*this, s, instanceId, "division")), tempo (*this, s) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            g.addChild (std::make_unique<Float> (pid (prefix, "rate"), pname (name, "Rate"),
                                                 NormalisableRange<float> (0.05f, 10.0f, 0.01f, 0.4f), 0.5f, Attr().withStringFromValueFunction (formatHz)),
                        std::make_unique<Float> (pid (prefix, "depth"), pname (name, "Depth"),
                                                 NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.6f, pctAttributes()),
                        std::make_unique<Float> (pid (prefix, "centre"), pname (name, "Center"),
                                                 NormalisableRange<float> (100.0f, 4000.0f, 1.0f, 0.4f), 800.0f, Attr().withStringFromValueFunction (formatHz)),
                        std::make_unique<Float> (pid (prefix, "feedback"), pname (name, "Feedback"),
                                                 NormalisableRange<float> (-0.9f, 0.9f, 0.01f), 0.3f, pctAttributes()),
                        std::make_unique<Float> (pid (prefix, "mix"), pname (name, "Mix"),
                                                 NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.5f, pctAttributes()),
                        std::make_unique<AudioParameterChoice> (pid (prefix, "stages"), pname (name, "Stages"),
                                                                StringArray { "2", "4", "6", "8", "10", "12" }, 1));
        }

        void prepare (const dsp::ProcessSpec& spec) override { fx.prepare (spec); }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext& context) noexcept override
        {
            const bool synced = sync.load() > 0.5f;
            const int figure = choiceIndex (division, (int) rhythm::figures.size() - 1);
            fx.setSyncedRate (synced ? (float) rhythm::cycleHz (rhythm::figures, tempo.get (context), figure) : 0.0f);
            fx.setBeatPhase (synced ? tempo.phase (context, rhythm::figures[(size_t) figure].beats) : -1.0);
            fx.setRate (rate.load());
            fx.setDepth (depth.load());
            fx.setCentre (centre.load());
            fx.setFeedback (feedback.load());
            fx.setMix (mix.load());
            fx.setStages (2 + 2 * choiceIndex (stages, 5));
            fx.process (ctx);
        }

        void reset() noexcept override { fx.reset(); }
        bool copyStateFrom (const Block& other) noexcept override { fx = static_cast<const PhaserBlock&> (other).fx; return true; }

    private:
        BlockParam rate, depth, centre, feedback, mix, stages, sync, division;
        BlockTempo tempo;
        Phaser fx;
    };

    // --- Tremolo ------------------------------------------------------------------------------
    class TremoloBlock final : public Block
    {
    public:
        TremoloBlock (AudioProcessorValueTreeState& s, const String& instanceId)
            : Block (instanceId, raw (s, instanceId, "bypass")), rate (param (*this, s, instanceId, "rate")), depth (param (*this, s, instanceId, "depth")), wave (param (*this, s, instanceId, "wave")),
              sync (param (*this, s, instanceId, "sync")), division (param (*this, s, instanceId, "division")), tempo (*this, s) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            g.addChild (std::make_unique<Float> (pid (prefix, "rate"), pname (name, "Rate"),
                                                 NormalisableRange<float> (0.1f, 20.0f, 0.01f, 0.4f), 4.0f, Attr().withStringFromValueFunction (formatHz)),
                        std::make_unique<Float> (pid (prefix, "depth"), pname (name, "Depth"),
                                                 NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.5f, pctAttributes()),
                        std::make_unique<AudioParameterChoice> (pid (prefix, "wave"), pname (name, "Wave"),
                                                                StringArray { "Sine", "Triangle" }, 0));   // Sync e Division voltam com o tempo global (TBX-506)
        }

        void prepare (const dsp::ProcessSpec& spec) override { fx.prepare (spec); }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext& context) noexcept override
        {
            const bool synced = sync.load() > 0.5f;
            const int figure = choiceIndex (division, (int) rhythm::figures.size() - 1);
            fx.setSyncedRate (synced ? (float) rhythm::cycleHz (rhythm::figures, tempo.get (context), figure) : 0.0f);
            fx.setBeatPhase (synced ? tempo.phase (context, rhythm::figures[(size_t) figure].beats) : -1.0);
            fx.setRate (rate.load());
            fx.setDepth (depth.load());
            fx.setWave ((Tremolo::Wave) choiceIndex (wave, 1));
            fx.process (ctx);
        }

        void reset() noexcept override { fx.reset(); }
        bool copyStateFrom (const Block& other) noexcept override { fx = static_cast<const TremoloBlock&> (other).fx; return true; }

    private:
        BlockParam rate, depth, wave, sync, division;
        BlockTempo tempo;
        Tremolo fx;
    };

    // --- Rotary (caixa Leslie) ----------------------------------------------------------------
    // Estéreo: entra a média de L e R, saem os dois microfones (isMono() = false). Sem latência.
    // Ordem recomendada na cadeia: os blocos mono (Gate, Amp, Cab...) antes do Rotary; depois dele um bloco mono junta L e R
    // e o efeito estéreo dos dois microfones se perde.
    class RotaryBlock final : public Block
    {
    public:
        RotaryBlock (AudioProcessorValueTreeState& s, const String& instanceId)
            : Block (instanceId, raw (s, instanceId, "bypass")), speed (param (*this, s, instanceId, "speed")), balance (param (*this, s, instanceId, "balance")), mix (param (*this, s, instanceId, "mix")),
              sync (param (*this, s, instanceId, "sync")), slowDivision (param (*this, s, instanceId, "slowdiv")), fastDivision (param (*this, s, instanceId, "fastdiv")), tempo (*this, s) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            g.addChild (std::make_unique<AudioParameterChoice> (pid (prefix, "speed", 3), pname (name, "Speed"), StringArray { "Slow", "Fast" }, 0),
                        std::make_unique<Float> (pid (prefix, "balance", 3), pname (name, "Balance"),
                                                 NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.5f,
                                                 Attr().withStringFromValueFunction ([] (float v, int)
                                                                                     {
                                                                                         const int pct = roundToInt (std::abs (v - 0.5f) * 200.0f);
                                                                                         return pct == 0 ? String ("Even") : String (v < 0.5f ? "Bass " : "Treble ") + String (pct) + "%";
                                                                                     })
                                                       .withValueFromStringFunction ([] (const String& text)
                                                                                     {
                                                                                         if (text.trim().equalsIgnoreCase ("Even")) return 0.5f;
                                                                                         const float amount = parsePct (text.fromFirstOccurrenceOf (" ", false, false));
                                                                                         return text.trimStart().startsWithIgnoreCase ("Bass") ? 0.5f - 0.5f * amount : 0.5f + 0.5f * amount;
                                                                                     })),
                        std::make_unique<Float> (pid (prefix, "mix", 3), pname (name, "Mix"),
                                                 NormalisableRange<float> (0.0f, 1.0f, 0.01f), 1.0f, pctAttributes()));
        }

        // O reset do DSP põe os rotores na velocidade do alvo: o Speed do parâmetro tem de chegar antes dele, no prepare
        // (preset aberto em Fast) e no reset (Speed mudado com o bloco desligado). No process só vale a transição suave.
        void prepare (const dsp::ProcessSpec& spec) override { applySpeed(); fx.prepare (spec); }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext& context) noexcept override
        {
            if (sync.load() > 0.5f)
            {
                const double bpm = tempo.get (context);
                fx.setHornRates ((float) rhythm::cycleHz (rhythm::slowRotary, bpm, choiceIndex (slowDivision, 2)), (float) rhythm::cycleHz (rhythm::fastRotary, bpm, choiceIndex (fastDivision, 2)));
            }
            else
                fx.setHornRates();
            applySpeed();
            fx.setBalance (balance.load());
            fx.setMix (mix.load());
            fx.process (ctx);
        }

        void reset() noexcept override { applySpeed(); fx.reset(); }
        bool copyStateFrom (const Block& other) noexcept override { fx = static_cast<const RotaryBlock&> (other).fx; return true; }

    private:
        void applySpeed() noexcept { fx.setSpeed ((Rotary::Speed) choiceIndex (speed, 1)); }

        BlockParam speed, balance, mix, sync, slowDivision, fastDivision;
        BlockTempo tempo;
        Rotary fx;
    };

    // --- Wah (pedal e automático) -------------------------------------------------------------
    class WahBlock final : public Block
    {
    public:
        WahBlock (AudioProcessorValueTreeState& s, const String& instanceId)
            : Block (instanceId, raw (s, instanceId, "bypass")), mode (param (*this, s, instanceId, "mode")), pedal (param (*this, s, instanceId, "pedal")), sensitivity (param (*this, s, instanceId, "sensitivity")),
              decay (param (*this, s, instanceId, "decay")), resonance (param (*this, s, instanceId, "resonance")) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            const auto pct = pctAttributes();
            g.addChild (std::make_unique<AudioParameterChoice> (pid (prefix, "mode"), pname (name, "Mode"),
                                                                StringArray { "Pedal", "Auto" }, 0),
                        std::make_unique<Float> (pid (prefix, "pedal"), pname (name, "Pedal"),
                                                 NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.5f, pct),
                        std::make_unique<Float> (pid (prefix, "sensitivity"), pname (name, "Sensitivity"),
                                                 NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.5f, pct),
                        std::make_unique<Float> (pid (prefix, "decay"), pname (name, "Decay"),
                                                 NormalisableRange<float> (20.0f, 1000.0f, 1.0f, 0.4f), 150.0f, Attr().withStringFromValueFunction (formatMs)),
                        std::make_unique<Float> (pid (prefix, "resonance"), pname (name, "Resonance"),
                                                 NormalisableRange<float> (1.0f, 12.0f, 0.1f), 5.0f,
                                                 Attr().withStringFromValueFunction ([] (float v, int) { return String (v, 1); })));
        }

        void prepare (const dsp::ProcessSpec& spec) override { fx.prepare (spec); }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext&) noexcept override
        {
            fx.setMode ((Wah::Mode) choiceIndex (mode, 1));
            fx.setPedalPosition (pedal.load());
            fx.setSensitivity (sensitivity.load());
            fx.setDecay (decay.load());
            fx.setResonance (resonance.load());
            fx.process (ctx);
        }

        void reset() noexcept override { fx.reset(); }

    private:
        BlockParam mode, pedal, sensitivity, decay, resonance;
        Wah fx;
    };

    // --- Pitch e Octaver (TBX-409, ADR-006) ------------------------------------------------------
    // Estéreo: a voz transposta sai da média de L e R e entra igual nos dois; o seco segue sem atraso e intacto.
    // A voz chega atrasada (43 ms) e a latência informada ao host é 0.
    String formatSemitones (float v, int) { const int s = roundToInt (v); return (s > 0 ? "+" : "") + String (s); }
    String formatCents (float v, int)     { const int c = roundToInt (v); return (c > 0 ? "+" : "") + String (c) + " cents"; }

    std::unique_ptr<Float> semitonesParameter (const String& prefix, const char* id, const String& name, float def)
    {
        return std::make_unique<Float> (pid (prefix, id), name, NormalisableRange<float> (-24.0f, 24.0f, 1.0f), def,
                                        Attr().withStringFromValueFunction (formatSemitones));
    }

    std::unique_ptr<Float> levelParameter (const String& prefix, const char* id, const String& name, float def)
    {
        return std::make_unique<Float> (pid (prefix, id), name, NormalisableRange<float> (0.0f, 1.0f, 0.01f), def,
                                        pctAttributes());
    }

    class PitchBlock final : public Block
    {
    public:
        PitchBlock (AudioProcessorValueTreeState& s, const String& instanceId)
            : Block (instanceId, raw (s, instanceId, "bypass")), shift (param (*this, s, instanceId, "shift")), detune (param (*this, s, instanceId, "detune")),
              mix (param (*this, s, instanceId, "mix")) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            g.addChild (semitonesParameter (prefix, "shift", pname (name, "Shift"), 12.0f),
                        std::make_unique<Float> (pid (prefix, "detune"), pname (name, "Detune"),
                                                 NormalisableRange<float> (-50.0f, 50.0f, 1.0f), 0.0f, Attr().withStringFromValueFunction (formatCents)),
                        levelParameter (prefix, "mix", pname (name, "Mix"), 0.5f));
        }

        void prepare (const dsp::ProcessSpec& spec) override { fx.prepare (spec.sampleRate, (int) spec.maximumBlockSize, 1); }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext&) noexcept override
        {
            const float m = mix.load();
            fx.setVoice (0, shift.load() + detune.load() / 100.0f, MixLaw::wet (m));
            fx.setDryGain (MixLaw::dry (m));
            fx.process (ctx.getOutputBlock());
        }

        void reset() noexcept override { fx.reset(); }
        bool keepsSound() const noexcept override { return true; }

    private:
        BlockParam shift, detune, mix;
        PitchShifter fx;
    };

    class OctaverBlock final : public Block
    {
    public:
        OctaverBlock (AudioProcessorValueTreeState& s, const String& instanceId)
            : Block (instanceId, raw (s, instanceId, "bypass")), down (param (*this, s, instanceId, "down")), up (param (*this, s, instanceId, "up")),
              dry (param (*this, s, instanceId, "dry")) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            g.addChild (levelParameter (prefix, "down", pname (name, "Down"), 0.5f),
                        levelParameter (prefix, "up", pname (name, "Up"), 0.0f),
                        levelParameter (prefix, "dry", pname (name, "Dry"), 1.0f));
        }

        void prepare (const dsp::ProcessSpec& spec) override { fx.prepare (spec.sampleRate, (int) spec.maximumBlockSize, 2); }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext&) noexcept override
        {
            fx.setVoice (0, -12.0f, down.load());
            fx.setVoice (1, 12.0f, up.load());
            fx.setDryGain (dry.load());
            fx.process (ctx.getOutputBlock());
        }

        void reset() noexcept override { fx.reset(); }
        bool keepsSound() const noexcept override { return true; }

    private:
        BlockParam down, up, dry;
        PitchShifter fx;
    };

    // --- Amps modelados do circuito (TBX-713) ---------------------------------------------------
    // Volume, Treble e Bass, como no canal modelado do original, e o Output, que é do Timbrex: só ajusta o nível do bloco, sem mudar a saturação.
    // Mono, como o Amp de captura.
    template <class Amp>
    class ModeledAmpBlock : public PedalBlock<Amp>
    {
    public:
        ModeledAmpBlock (AudioProcessorValueTreeState& s, const String& id) : PedalBlock<Amp> (s, id, "volume", "treble", "bass"), output (param (*this, s, id, "gain")) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            PedalBlock<Amp>::addKnobs (g, prefix, name, { { "volume", "Volume" }, { "treble", "Treble" }, { "bass", "Bass" } }, 7);
            g.addChild (OutputGain::makeParameter (prefix, name, "Output", 7));
        }

        void prepare (const dsp::ProcessSpec& spec) override
        {
            PedalBlock<Amp>::prepare ({ spec.sampleRate, spec.maximumBlockSize, 1 });
            output.prepare (spec.sampleRate);
        }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext&) noexcept override
        {
            this->pedal.setVolume (this->a.load());
            this->pedal.setTreble (this->b.load());
            this->pedal.setBass (this->c.load());
            auto mono = ctx.getOutputBlock().getSubsetChannelBlock (0, 1);
            this->pedal.process (dsp::ProcessContextReplacing<float> (mono));
            output.process (mono.getChannelPointer (0), (int) mono.getNumSamples());
        }

        bool isMono() const noexcept override { return true; }

    private:
        OutputGain output;
    };
    using DreamerBlock = ModeledAmpBlock<Dreamer>;

    // O Vocare tem mais um knob do original, o Cut, entre o Bass e o Output, e a chave Mode, que é do Timbrex: onde vai um capacitor em que as folhas de fábrica discordam.
    class VocareBlock final : public ModeledAmpBlock<Vocare>
    {
    public:
        VocareBlock (AudioProcessorValueTreeState& s, const String& id) : ModeledAmpBlock (s, id), cut (param (*this, s, id, "cut")), mode (param (*this, s, id, "mode")) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            addKnobs (g, prefix, name, { { "volume", "Volume" }, { "treble", "Treble" }, { "bass", "Bass" } }, 7);
            g.addChild (std::make_unique<Float> (pid (prefix, "cut", 7), pname (name, "Cut"), NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.3f, pctAttributes()));   // no meio já corta uns 8 dB em 3 kHz
            g.addChild (OutputGain::makeParameter (prefix, name, "Output", 7));
            g.addChild (std::make_unique<AudioParameterChoice> (pid (prefix, "mode", 7), pname (name, "Mode"), StringArray { "Bright", "Dark" }, 0));
        }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext& context) noexcept override
        {
            pedal.setCut (cut.load());
            pedal.setMode (choiceIndex (mode, 1) == 1 ? Vocare::Mode::dark : Vocare::Mode::bright);
            ModeledAmpBlock::process (ctx, context);
        }

    private:
        BlockParam cut, mode;
    };

    // O Albus: os oito knobs do original, o Output do Timbrex e as quatro chaves do original (Voice, Deep, Bright e o canal overdrive). "Overdrive" é o ganho entre os dois
    // triodos do canal (o "Level" da folha); "Overdrive On" liga o canal. O padrão não é tudo no meio: com o Volume e o Master em 50 %, o limpo sai uns 15 dB abaixo do Dreamer,
    // e o overdrive, uns 20 acima do limpo. Assim os amps entram em nível parecido, e os dois canais também (medido com guitarra gravada).
    class AlbusBlock final : public ModeledAmpBlock<Albus>
    {
    public:
        AlbusBlock (AudioProcessorValueTreeState& s, const String& id)
            : ModeledAmpBlock (s, id), middle (param (*this, s, id, "middle")), overdrive (param (*this, s, id, "overdrive")), ratio (param (*this, s, id, "ratio")),
              master (param (*this, s, id, "master")), presence (param (*this, s, id, "presence")), voice (param (*this, s, id, "voice")), deep (param (*this, s, id, "deep")),
              bright (param (*this, s, id, "bright")), channel (param (*this, s, id, "odon")) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            struct KnobInfo { const char* id; const char* label; float start; };
            const auto pct = pctAttributes();
            for (const auto& k : { KnobInfo { "volume", "Volume", 0.6f }, { "treble", "Treble", 0.5f }, { "middle", "Middle", 0.6f }, { "bass", "Bass", 0.45f }, { "overdrive", "Overdrive", 0.6f },
                                   { "ratio", "Ratio", 0.12f }, { "master", "Master", 0.7f }, { "presence", "Presence", 0.4f } })
                g.addChild (std::make_unique<Float> (pid (prefix, k.id, 7), pname (name, k.label), NormalisableRange<float> (0.0f, 1.0f, 0.01f), k.start, pct));
            g.addChild (OutputGain::makeParameter (prefix, name, "Output", 7),
                        std::make_unique<AudioParameterChoice> (pid (prefix, "voice", 7), pname (name, "Voice"), StringArray { "Rock", "Jazz", "PAB" }, 0),
                        std::make_unique<AudioParameterBool> (pid (prefix, "deep", 7), pname (name, "Deep"), false),
                        std::make_unique<AudioParameterBool> (pid (prefix, "bright", 7), pname (name, "Bright"), false),
                        std::make_unique<AudioParameterBool> (pid (prefix, "odon", 7), pname (name, "Overdrive On"), false));
        }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext& context) noexcept override
        {
            pedal.setMiddle (middle.load());
            pedal.setOverdrive (overdrive.load());
            pedal.setRatio (ratio.load());
            pedal.setMaster (master.load());
            pedal.setPresence (presence.load());
            pedal.setVoice ((Albus::Voice) choiceIndex (voice, 2));
            pedal.setDeep (deep.load() > 0.5f);
            pedal.setBright (bright.load() > 0.5f);
            pedal.setOverdriveOn (channel.load() > 0.5f);
            ModeledAmpBlock::process (ctx, context);
        }

    private:
        BlockParam middle, overdrive, ratio, master, presence, voice, deep, bright, channel;
    };

    // --- Dreamer Cab (TBX-751): o gabinete de referência do Dreamer, com microfone e posição ----------
    // Medida -> Low Cut -> High Cut -> Volume, como no Cab. Microfone e posição são um parâmetro só: a DAW não consegue pedir uma combinação que não foi medida.
    // "setup" é para sempre estas 28, nesta ordem: a DAW guarda a automação como fração da lista, e crescer ou reordenar mudaria a já gravada. Medidas novas do mesmo
    // gabinete entram num parâmetro novo, com "Off" de padrão, que ligado substitui este.
    // O Albus Cab (TBX-754) é o mesmo bloco com as quatro opções dele: falante e microfone num parâmetro só.
    StringArray setupNames (const DreamerCab*)
    {
        StringArray names;
        for (const auto& m : DreamerCab::setups()) names.add (String (m.mic) + " - " + m.position);
        return names;
    }
    StringArray setupNames (const AlbusCab*)
    {
        StringArray names;
        for (const auto& m : AlbusCab::setups) names.add (String (m.speaker) + " - " + m.mic);
        return names;
    }

    template <class Cab>
    class SetupCabBlock final : public Block
    {
    public:
        SetupCabBlock (AudioProcessorValueTreeState& s, const String& instanceId)
            : Block (instanceId, raw (s, instanceId, "bypass")), setup (param (*this, s, instanceId, "setup")), lowCutHz (param (*this, s, instanceId, "lowcut")),
              highCutHz (param (*this, s, instanceId, "highcut")), gain (param (*this, s, instanceId, "gain")) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            g.addChild (std::make_unique<AudioParameterChoice> (pid (prefix, "setup", 7), pname (name, "Mic Setup"), setupNames ((const Cab*) nullptr), Cab::defaultSetup),
                        makeCutParameter (prefix, name, "lowcut", "Low Cut", CutFilter::Type::lowCut, 7),
                        makeCutParameter (prefix, name, "highcut", "High Cut", CutFilter::Type::highCut, 7),
                        OutputGain::makeParameter (prefix, name, "Volume", 7));
        }

        void prepare (const dsp::ProcessSpec& spec) override
        {
            cab.prepare (spec.sampleRate);
            lowCut.setCutoffHz (lowCutHz.load());
            highCut.setCutoffHz (highCutHz.load());
            lowCut.prepare (spec.sampleRate);
            highCut.prepare (spec.sampleRate);
            gain.prepare (spec.sampleRate);
        }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext&) noexcept override
        {
            auto& block = ctx.getOutputBlock();
            float* x = block.getChannelPointer (0);
            const int n = (int) block.getNumSamples();
            cab.setSetup (choiceIndex (setup, Cab::numIrs - 1));
            cab.process (x, n);
            lowCut.setCutoffHz (lowCutHz.load());
            highCut.setCutoffHz (highCutHz.load());
            lowCut.process (x, n);
            highCut.process (x, n);
            gain.process (x, n);
        }

        void reset() noexcept override { cab.reset(); lowCut.reset(); highCut.reset(); }
        bool isMono() const noexcept override { return true; }

    private:
        BlockParam setup, lowCutHz, highCutHz;
        Cab cab;
        CutFilter lowCut { CutFilter::Type::lowCut }, highCut { CutFilter::Type::highCut };
        OutputGain gain;
    };
    using DreamerCabBlock = SetupCabBlock<DreamerCab>;
    using AlbusCabBlock = SetupCabBlock<AlbusCab>;

    // --- Vocare Cab (TBX-753): 11 captações, cada uma em Regular e EQ ------------------------------
    class VocareCabBlock final : public Block
    {
    public:
        VocareCabBlock (AudioProcessorValueTreeState& s, const String& instanceId)
            : Block (instanceId, raw (s, instanceId, "bypass")), setup (param (*this, s, instanceId, "setup")), voicing (param (*this, s, instanceId, "voicing")),
              lowCutHz (param (*this, s, instanceId, "lowcut")), highCutHz (param (*this, s, instanceId, "highcut")), gain (param (*this, s, instanceId, "gain")) {}

        static void addParameters (AudioProcessorParameterGroup& g, const String& prefix, const String& name)
        {
            g.addChild (std::make_unique<AudioParameterChoice> (pid (prefix, "setup", 7), pname (name, "Mic Setup"),
                                                                StringArray { "SM57", "121", "160", "SR25", "TF51", "121 + 57", "121 + SR25", "121 + TF51", "160 + 57", "160 + SR25", "160 + TF51" }, 0),
                        std::make_unique<AudioParameterChoice> (pid (prefix, "voicing", 7), pname (name, "Voicing"), StringArray { "Regular", "EQ" }, 0),
                        makeCutParameter (prefix, name, "lowcut", "Low Cut", CutFilter::Type::lowCut, 7),
                        makeCutParameter (prefix, name, "highcut", "High Cut", CutFilter::Type::highCut, 7),
                        OutputGain::makeParameter (prefix, name, "Volume", 7));
        }

        void prepare (const dsp::ProcessSpec& spec) override
        {
            cab.prepare (spec.sampleRate);
            lowCut.setCutoffHz (lowCutHz.load());
            highCut.setCutoffHz (highCutHz.load());
            lowCut.prepare (spec.sampleRate);
            highCut.prepare (spec.sampleRate);
            gain.prepare (spec.sampleRate);
        }

        void process (dsp::ProcessContextReplacing<float>& ctx, const BlockContext&) noexcept override
        {
            auto& block = ctx.getOutputBlock();
            float* x = block.getChannelPointer (0);
            const int n = (int) block.getNumSamples();
            cab.setSetup (VocareCab::flattened (choiceIndex (setup, VocareCab::numSetups - 1), choiceIndex (voicing, VocareCab::numVoicings - 1)));
            cab.process (x, n);
            lowCut.setCutoffHz (lowCutHz.load());
            highCut.setCutoffHz (highCutHz.load());
            lowCut.process (x, n);
            highCut.process (x, n);
            gain.process (x, n);
        }

        void reset() noexcept override { cab.reset(); lowCut.reset(); highCut.reset(); }
        bool isMono() const noexcept override { return true; }

    private:
        BlockParam setup, voicing, lowCutHz, highCutHz;
        VocareCab cab;
        CutFilter lowCut { CutFilter::Type::lowCut }, highCut { CutFilter::Type::highCut };
        OutputGain gain;
    };

    template <typename T>
    std::unique_ptr<Block> make (AudioProcessorValueTreeState& s, const String& id) { return std::make_unique<T> (s, id); }

    const std::array<BlockTypeInfo, 34> types {{
        { BlockType::gate,   "gate",   "Gate",     4, GateBlock::addParameters,   make<GateBlock>, StereoRole::sum },
        { BlockType::amp,    "amp",    "Amp",      4, AmpBlock::addParameters,    make<AmpBlock>, StereoRole::sum },
        { BlockType::cab,    "cab",    "Cab", 4, CabBlock::addParameters,    make<CabBlock>, StereoRole::sum },
        { BlockType::delay,  "delay",  "Delay",    4, DelayBlock::addParameters,  make<DelayBlock>, StereoRole::keep },
        { BlockType::room,   "room",   "Room",     4, ReverbBlock<::Reverb::Type::room>::addParameters,   make<ReverbBlock<::Reverb::Type::room>>, StereoRole::blend },
        { BlockType::hall,   "hall",   "Hall",     4, ReverbBlock<::Reverb::Type::hall>::addParameters,   make<ReverbBlock<::Reverb::Type::hall>>, StereoRole::blend },
        { BlockType::plate,  "plate",  "Plate",    4, ReverbBlock<::Reverb::Type::plate>::addParameters,  make<ReverbBlock<::Reverb::Type::plate>>, StereoRole::sumWiden },
        { BlockType::spring, "spring", "Spring",   4, ReverbBlock<::Reverb::Type::spring>::addParameters, make<ReverbBlock<::Reverb::Type::spring>>, StereoRole::sumEffect },
        { BlockType::cloud,  "cloud",  "Cloud",    4, ReverbBlock<::Reverb::Type::cloud>::addParameters,  make<ReverbBlock<::Reverb::Type::cloud>>, StereoRole::widen },
        { BlockType::compressor, "compressor", "Compressor",    4, CompressorBlock::addParameters, make<CompressorBlock>, StereoRole::keep },
        { BlockType::eq,         "eq",         "EQ",            4, EqBlock::addParameters,         make<EqBlock>, StereoRole::keep },
        { BlockType::chorus,     "chorus",     "Chorus",         4, ChorusBlock::addParameters,    make<ChorusBlock>, StereoRole::widen },
        { BlockType::phaser,     "phaser",     "Phaser",        4, PhaserBlock::addParameters,     make<PhaserBlock>, StereoRole::widen },
        { BlockType::tremolo,    "tremolo",    "Tremolo",       4, TremoloBlock::addParameters,    make<TremoloBlock>, StereoRole::keep },
        { BlockType::wah,        "wah",        "Wah",           4, WahBlock::addParameters,        make<WahBlock>, StereoRole::keep },
        { BlockType::pitch,      "pitch",      "Pitch",         4, PitchBlock::addParameters,      make<PitchBlock>, StereoRole::sumEffect },
        { BlockType::octaver,    "octaver",    "Octaver",       4, OctaverBlock::addParameters,    make<OctaverBlock>, StereoRole::sumEffect },
        { BlockType::greenDrive, "greendrive", "Green Drive",   4, GreenDriveBlock::addParameters, make<GreenDriveBlock>, StereoRole::keep },   // no fim: não muda a ordem dos parâmetros
        { BlockType::bbDrive,    "bbdrive",    "BB Drive",      4, BBDriveBlock::addParameters,    make<BBDriveBlock>, StereoRole::keep },
        { BlockType::centauro,   "centauro",   "Centauro",      4, CentauroBlock::addParameters,   make<CentauroBlock>, StereoRole::keep },
        { BlockType::odc,        "odc",        "ODC",           4, ODCBlock::addParameters,        make<ODCBlock>, StereoRole::keep },
        { BlockType::rato,       "rato",       "Rato",          4, RatoBlock::addParameters,       make<RatoBlock>, StereoRole::keep },
        { BlockType::yellowDist, "yellowdist", "Yellow Distortion", 4, YellowDistBlock::addParameters, make<YellowDistBlock>, StereoRole::keep },
        { BlockType::cruncher,   "cruncher",   "Cruncher",      4, CruncherBlock::addParameters,   make<CruncherBlock>, StereoRole::keep },
        { BlockType::rotary,     "rotary",     "Rotary",        4, RotaryBlock::addParameters,     make<RotaryBlock>, StereoRole::sumWiden },
        { BlockType::bigFuzz,    "bigfuzz",    "Big Fuzz",      4, BigFuzzBlock::addParameters,    make<BigFuzzBlock>, StereoRole::keep },
        { BlockType::boost,      "boost",      "Boost",         4, BoostBlock::addParameters,      make<BoostBlock>, StereoRole::keep },
        { BlockType::dualDelay,  "dualdelay",  "Dual Delay",    4, DualDelayBlock::addParameters,  make<DualDelayBlock>, StereoRole::widen },
        { BlockType::dreamer,    "dreamer",    "Dreamer",       4, DreamerBlock::addParameters,    make<DreamerBlock>, StereoRole::sum },
        { BlockType::dreamerCab, "dreamercab", "Dreamer Cab",   4, DreamerCabBlock::addParameters, make<DreamerCabBlock>, StereoRole::sum },
        { BlockType::vocare,     "vocare",     "Vocare",        4, VocareBlock::addParameters,     make<VocareBlock>, StereoRole::sum },
        { BlockType::vocareCab,  "vocarecab",  "Vocare Cab",    4, VocareCabBlock::addParameters,  make<VocareCabBlock>, StereoRole::sum },
        { BlockType::albus,      "albus",      "Albus",         4, AlbusBlock::addParameters,      make<AlbusBlock>, StereoRole::sum },
        { BlockType::albusCab,   "albuscab",   "Albus Cab",     4, AlbusCabBlock::addParameters,   make<AlbusCabBlock>, StereoRole::sum },
    }};
}

std::span<const BlockTypeInfo> blockTypes() { return types; }

juce::StringArray carriedParameters (const juce::String& fromType, const juce::String& toType)
{
    static const juce::StringArray reverbs { "room", "hall", "plate", "spring", "cloud" }, delays { "delay", "dualdelay" }, cabs { "cab", "dreamercab", "vocarecab", "albuscab" };
    juce::StringArray carried { "bypass" };
    if (reverbs.contains (fromType) && reverbs.contains (toType))
        carried.add ("mix");
    if (delays.contains (fromType) && delays.contains (toType))
        carried.addArray ({ "mix", "feedback", "lowpass", "highpass" });
    if (cabs.contains (fromType) && cabs.contains (toType))
        carried.addArray ({ "lowcut", "highcut", "gain" });
    return carried;
}

StereoRole stereoRoleNow (const juce::AudioProcessorValueTreeState& state, const juce::String& instanceId)
{
    const auto* type = findBlockType (instanceId.trimCharactersAtEnd ("0123456789"));
    if (type == nullptr)
        return StereoRole::keep;
    if (type->type == BlockType::dualDelay)
    {
        const auto value = [&] (const char* param) { return juce::roundToInt (state.getRawParameterValue (instanceId + param)->load()); };
        if (value (".mode") == (int) DualDelay::Mode::pingPong)
            return StereoRole::sumWiden;
        if (value (".divl") == value (".divr"))   // os dois lados repetem juntos
            return StereoRole::keep;
    }
    return type->stereo;
}

std::vector<SignalFlow> signalFlow (const juce::AudioProcessorValueTreeState& state, const ChainModel& chain, bool monoOutput, PathFlow* paths)
{
    std::vector<SignalFlow> out;
    bool stereo = false, beforeSplit = false;
    PathFlow flow;
    int segment = ChainModel::before;
    const auto enter = [&] (int next)   // os dois caminhos partem do mesmo sinal
    {
        for (; segment < next; ++segment)
        {
            if (segment == ChainModel::before)     beforeSplit = stereo;
            else if (segment == ChainModel::pathA) { flow.a = stereo; stereo = beforeSplit; }
            else
            {
                flow.b = stereo;
                stereo = flow.joined = ! monoOutput && (flow.a || flow.b || ! chain.split->joined || PathMix::isPanned (state));
            }
        }
    };
    for (int i = 0; i < chain.order.size(); ++i)
    {
        const auto& id = chain.order[i];
        enter (chain.segmentOf (i));
        const auto value = [&] (const char* param, float missing)
        {
            const auto* p = state.getRawParameterValue (id + param);
            return p != nullptr ? p->load() : missing;
        };
        const float mix = value (".mix", 0.5f);
        SignalFlow f;
        f.stereoIn = f.stereoOut = stereo;
        f.monoOutput = monoOutput;
        f.role = stereoRoleNow (state, id);
        f.dry = mix < 1.0f && value (".dry", 1.0f) > 0.0f;   // o Octaver tem Dry no lugar do Mix
        f.unchanged = value (".bypass", 0.0f) > 0.5f ? SignalFlow::Unchanged::off : mix <= 0.0f ? SignalFlow::Unchanged::noMix : SignalFlow::Unchanged::no;
        if (f.unchanged == SignalFlow::Unchanged::no)
        {
            const bool sums = f.role == StereoRole::sum || f.role == StereoRole::sumWiden || f.role == StereoRole::sumEffect;
            f.mixesInput = stereo && sums;
            if (f.role == StereoRole::widen || f.role == StereoRole::blend || f.role == StereoRole::sumWiden)
                f.stereoOut = ! monoOutput;
            else if (f.role == StereoRole::sum || (f.role == StereoRole::sumEffect && ! f.dry))
                f.stereoOut = false;
        }
        stereo = f.stereoOut;
        out.push_back (f);
    }
    if (chain.split)
        enter (ChainModel::after);
    if (paths != nullptr)
        *paths = flow;
    return out;
}

const BlockTypeInfo* findBlockType (const juce::String& typeId)
{
    for (const auto& t : types)
        if (typeId == t.id)
            return &t;
    return nullptr;
}
