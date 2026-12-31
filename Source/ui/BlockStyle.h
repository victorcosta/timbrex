#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "Icons.h"
#include "Text.h"
#include "PluginProcessor.h"
#include "chain/BlockTypes.h"

/** O que a interface precisa saber de um bloco além dos parâmetros: categoria (cor e ícone), subtítulo do
    painel e arquivo aceito. Tudo deduzido do id da instância ("delay2" -> tipo "delay").

    shortcut: BlockTypeInfo não traz categoria, subtítulo nem tipo de arquivo, então a UI deduz pelo id do tipo
    (inclusive dos efeitos do M4 que ainda vão virar blocos). Mover para BlockTypeInfo quando a cadeia puder mudar. */
namespace ui
{

struct BlockStyle
{
    Theme::Category category;
    juce::String subtitle;
    juce::String fileFilter {};   // vazio: bloco sem arquivo
    juce::String fileNoun {};     // "capture", "IR"
    const char* ownParam = nullptr;   // amps modelados: o knob que é do Timbrex, e não do amp original; o painel o separa dos outros
    juce::String hint {};             // depois do subtítulo, só no painel: no cartão do seletor não cabe
};

inline juce::String typeIdOf (const juce::String& instanceId) { return instanceId.trimCharactersAtEnd ("0123456789"); }

inline BlockStyle blockStyle (const juce::String& instanceOrTypeId)
{
    using C = Theme::Category;
    const auto t = typeIdOf (instanceOrTypeId).toLowerCase();

    if (t == "amp")                                         return { C::amp, "NAM capture", "*.nam", "capture" };
    if (t == "cab")                                         return { C::cabinet, "Impulse response", "*.wav;*.aif;*.aiff", "IR" };
    if (t == "dreamer")                                     return { C::amp, "Modeled American combo", {}, {}, "gain", "Add a Cab after it" };
    if (t == "vocare")                                      return { C::amp, "Modeled British combo", {}, {}, "gain", "Add a Cab after it" };
    if (t == "albus")                                       return { C::amp, "Modeled boutique head", {}, {}, "gain", "Add a Cab after it" };
    if (t == "dreamercab")                                  return { C::cabinet, "1x12 open back, Jensen C12Q" };
    if (t == "albuscab")                                    return { C::cabinet, "Celestion G12-65 or EV EVM12L" };
    if (t == "vocarecab")                                   return { C::cabinet, "2x12 · Celestion Alnico Blue"_u };
    if (t == "gate")                                        return { C::dynamics, "Noise gate" };
    if (t.contains ("comp"))                                return { C::dynamics, "Compressor" };
    if (t == "greendrive")                                  return { C::drive, "Mid-hump overdrive" };
    if (t == "bbdrive")                                     return { C::drive, "Low-gain overdrive" };
    if (t == "centauro")                                    return { C::drive, "Clean-blend overdrive" };
    if (t == "odc")                                         return { C::drive, "MOSFET overdrive" };
    if (t == "rato")                                        return { C::drive, "Op-amp distortion" };
    if (t == "yellowdist")                                  return { C::drive, "Hard-clipping distortion" };
    if (t == "cruncher")                                    return { C::drive, "Amp-in-a-box drive" };
    if (t == "bigfuzz")                                     return { C::drive, "Four-stage fuzz" };
    if (t == "boost")                                       return { C::drive, "Clean boost" };
    if (t == "wah")                                         return { C::eq, "Wah filter" };
    if (t.contains ("eq") || t.contains ("filter"))         return { C::eq, "Parametric EQ" };
    if (t == "chorus")                                      return { C::modulation, "Chorus and flanger" };
    if (t == "phaser")                                      return { C::modulation, "Phaser" };
    if (t == "tremolo")                                     return { C::modulation, "Tremolo" };
    if (t == "rotary")                                      return { C::modulation, "Rotating speaker" };
    if (t == "flanger" || t == "vibrato")                   return { C::modulation, "Modulation" };
    if (t == "dualdelay")                                   return { C::delay, "Stereo rhythmic delay" };
    if (t.contains ("delay"))                               return { C::delay, "Digital delay" };
    if (t == "room")                                        return { C::reverb, "Room reverb" };
    if (t == "hall")                                        return { C::reverb, "Hall reverb" };
    if (t == "plate")                                       return { C::reverb, "Plate reverb" };
    if (t == "spring")                                      return { C::reverb, "Spring reverb" };
    if (t == "cloud")                                       return { C::reverb, "Ambient reverb" };
    if (t == "pitch")                                       return { C::pitch, "Pitch shift" };
    if (t == "octaver")                                     return { C::pitch, "Octaver" };
    if (t == "mix")                                         return { C::dynamics, "Where the two paths join" };
    return { C::dynamics, {} };
}

inline juce::String categoryName (Theme::Category c)
{
    using C = Theme::Category;
    switch (c)
    {
        case C::dynamics:   return "Dynamics";
        case C::drive:      return "Drive";
        case C::amp:        return "Amp";
        case C::cabinet:    return "Cab";
        case C::eq:         return "EQ & Filters";
        case C::modulation: return "Modulation";
        case C::delay:      return "Delay";
        case C::reverb:     return "Reverb";
        case C::pitch:      return "Pitch";
    }
    return {};
}

/** "Delay" na primeira instância, "Delay 2" nas outras. */
inline juce::String blockDisplayName (const juce::String& instanceId)
{
    if (instanceId == path::mixId)
        return "Mix";
    const auto t = typeIdOf (instanceId);
    const auto* info = findBlockType (t);
    const auto name = info != nullptr ? juce::String::fromUTF8 (info->displayName) : t;
    const auto n = instanceId.substring (t.length());
    return n.isEmpty() || n == "1" ? name : name + " " + n;
}

/** "Mono In → Stereo Out" (TBX-735). */
inline juce::String signalFormat (const SignalFlow& f, const juce::String& separator = " → "_u)
{
    return (f.stereoIn ? "Stereo In" : "Mono In") + separator + (f.stereoOut ? "Stereo Out" : "Mono Out");
}

/** O que as linhas do indicador não dizem sozinhas; vazio quando não há nada a explicar. */
inline juce::String signalNote (const SignalFlow& f)
{
    if (f.unchanged == SignalFlow::Unchanged::off)   return "Off: the signal passes through unchanged.";
    if (f.unchanged == SignalFlow::Unchanged::noMix) return "Mix is 0%: the signal passes through unchanged.";
    if (f.monoOutput)                                return "Mono output: only the left channel is heard.";
    if (! f.stereoIn)                                return {};
    if (! f.stereoOut)                               return "Left and right are mixed to mono.";
    if (f.role == StereoRole::sumWiden)              return juce::String ("The effect starts from a mono mix.") + (f.dry ? " The dry signal stays stereo." : "");
    if (f.role == StereoRole::sumEffect)             return "The effect is mono. The dry signal stays stereo.";
    if (f.role == StereoRole::blend)                 return "Left and right go in separately and blend in the reverb.";
    return "Left and right stay separate.";
}

/** Parâmetros da instância (o grupo "<id>" do processor), sem "<id>.bypass", que é o footswitch. */
inline juce::Array<juce::RangedAudioParameter*> blockParameters (const juce::AudioProcessor& p, const juce::String& instanceId)
{
    juce::Array<juce::RangedAudioParameter*> out;
    for (auto* group : p.getParameterTree().getSubgroups (false))
        if (group->getID() == instanceId || group->getID() == instanceId + ".tempo")   // o Sync veio depois, num grupo no fim da lista (ADR-012 §7)
            for (auto* param : group->getParameters (true))
                if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (param); r != nullptr && r->paramID != instanceId + ".bypass")
                    out.add (r);
    return out;
}

/** "capture" -> "Capture". */
inline juce::String capitalised (const juce::String& s) { return s.substring (0, 1).toUpperCase() + s.substring (1); }

/** O arquivo bate com o filtro do bloco ("*.wav;*.aif;*.aiff")? */
inline bool acceptsFile (const BlockStyle& style, const juce::File& file)
{
    for (const auto& pattern : juce::StringArray::fromTokens (style.fileFilter, ";", {}))
        if (file.getFileName().matchesWildcard (pattern, true))
            return true;
    return false;
}

inline juce::String percent (float proportion) { return juce::String (juce::roundToInt (proportion * 100.0f)) + "%"; }
/** "~78%": todo valor estimado aparece com o til. */
inline juce::String estimated (float proportion) { return "~" + percent (proportion); }

/** A pergunta de uma edição que pode estalar (ADR-008, Revisão §1). `what`: "Yellow Distortion", "this capture". */
inline juce::String budgetQuestion (const budget::Check& check, const juce::String& what)
{
    return capitalised (what) + (check.level == budget::Level::over ? " is likely to cause dropouts" : " may cause dropouts")
           + " (estimated peak " + estimated (check.peak) + ").";
}

/** O aviso sobre a cadeia montada; vazio com folga. */
inline juce::String budgetNote (const budget::Check& check)
{
    const auto peak = " (estimated peak " + estimated (check.peak) + ").";
    switch (check.level)
    {
        case budget::Level::ok:      return {};
        case budget::Level::warn:    return "Close to the CPU limit" + peak;
        case budget::Level::confirm: return "Dropouts are possible" + peak;
        case budget::Level::over:    return "Dropouts are likely" + peak;
    }
    return {};
}

/** O que tentar. É estimativa: "may", nunca promessa. */
inline juce::String budgetAdvice (const budget::Check& check, double sampleRate, bool isPlugin)
{
    if (check.betterBuffer > 0)
        return "A " + juce::String (check.betterBuffer) + "-sample buffer" + (isPlugin ? " in your host" : "") + " may help (estimated "
               + estimated (check.betterPeak) + "), with more latency.";
    return sampleRate > 48000.0 ? "Consider removing a block or trying a lower sample rate" + juce::String (isPlugin ? " in your host" : "") + " (usually lighter, but adds latency)."
                                : juce::String ("A larger buffer may not be enough. Consider removing a block.");
}

inline bool isPlugin (const juce::AudioProcessor& p) { return p.wrapperType != juce::AudioProcessor::wrapperType_Standalone && p.wrapperType != juce::AudioProcessor::wrapperType_Undefined; }

/** Uma edição que pode estalar: o editor pergunta (ou não, se já houve um "sim" para essa carga, ou recusa com a trava ligada) e chama
    `yes` se for para fazer. `action`: "Add Anyway". */
using AskConfirm = std::function<void (const budget::Check&, const juce::String& what, const juce::String& action, std::function<void()> yes)>;

/** Carrega o arquivo no bloco (botão Carregar e arrastar e soltar), pela regra do orçamento. Devolve a mensagem do status (vazia se
    ficou esperando a confirmação: aí o resultado sai por `onMessage`); `isError` diz se falhou. */
inline juce::String loadFileIntoBlock (TimbrexProcessor& processor, const juce::String& instanceId, const juce::File& file, bool& isError,
                                       const AskConfirm& askConfirm, const std::function<void (const juce::String&, bool)>& onMessage)
{
    const auto loaded = [&processor, name = capitalised (blockStyle (instanceId).fileNoun) + " loaded: " + file.getFileNameWithoutExtension()]
    {
        const auto note = budgetNote (processor.getEstimate());
        return note.isEmpty() ? name : name + ". " + note;
    };
    budget::Check check;
    const auto error = processor.loadBlockFile (instanceId, file, &check);
    isError = error.isNotEmpty();
    if (isError && check.level >= budget::Level::confirm)
    {
        const auto what = "this " + blockStyle (instanceId).fileNoun;
        if (! askConfirm)
            return budgetQuestion (check, what);
        isError = false;
        askConfirm (check, what, "Load Anyway", [&processor, instanceId, file, onMessage, loaded]
        {
            const auto failure = processor.loadBlockFile (instanceId, file);
            if (onMessage)
                onMessage (failure.isEmpty() ? loaded() : failure, failure.isNotEmpty());
        });
        return {};
    }
    return isError ? error : loaded();
}

/** A interface em inglês mostra ponto decimal. A entrada de vírgula continua aceita nos knobs (TBX-723). */
inline juce::String decimalPoint (juce::String s) { return s; }

/** "Delay 1: Time" -> "Time". */
inline juce::String shortParameterName (const juce::RangedAudioParameter& p)
{
    const auto full = p.getName (128);
    return full.contains (": ") ? full.fromLastOccurrenceOf (": ", false, false) : full;
}

} // namespace ui
