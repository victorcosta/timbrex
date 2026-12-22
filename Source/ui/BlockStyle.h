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
};

inline juce::String typeIdOf (const juce::String& instanceId) { return instanceId.trimCharactersAtEnd ("0123456789"); }

inline BlockStyle blockStyle (const juce::String& instanceOrTypeId)
{
    using C = Theme::Category;
    const auto t = typeIdOf (instanceOrTypeId).toLowerCase();

    if (t == "amp")                                         return { C::amp, "NAM capture", "*.nam", "capture" };
    if (t == "cab")                                         return { C::cabinet, "Impulse response", "*.wav;*.aif;*.aiff", "IR" };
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
    if (t.contains ("delay"))                               return { C::delay, "Digital delay" };
    if (t == "room")                                        return { C::reverb, "Room reverb" };
    if (t == "hall")                                        return { C::reverb, "Hall reverb" };
    if (t == "plate")                                       return { C::reverb, "Plate reverb" };
    if (t == "spring")                                      return { C::reverb, "Spring reverb" };
    if (t == "cloud")                                       return { C::reverb, "Ambient reverb" };
    if (t == "pitch")                                       return { C::pitch, "Pitch shift" };
    if (t == "harmonizer")                                  return { C::pitch, "Harmonizer" };
    if (t == "octaver")                                     return { C::pitch, "Octaver" };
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
    const auto t = typeIdOf (instanceId);
    const auto* info = findBlockType (t);
    const auto name = info != nullptr ? juce::String::fromUTF8 (info->displayName) : t;
    const auto n = instanceId.substring (t.length());
    return n.isEmpty() || n == "1" ? name : name + " " + n;
}

/** Parâmetros da instância (o grupo "<id>" do processor), sem "<id>.bypass", que é o footswitch. */
inline juce::Array<juce::RangedAudioParameter*> blockParameters (const juce::AudioProcessor& p, const juce::String& instanceId)
{
    juce::Array<juce::RangedAudioParameter*> out;
    for (auto* group : p.getParameterTree().getSubgroups (false))
        if (group->getID() == instanceId)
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

/** O que dizer de uma edição acima do orçamento (ADR-008 §2); vazio se couber. `what`: "Yellow Distortion", "this capture". */
inline juce::String budgetText (const budget::Check& check, const juce::String& what, int bufferSize)
{
    switch (check.level)
    {
        case budget::Level::ok:      return {};
        case budget::Level::warn:    return "Close to the CPU limit (estimated peak " + percent (check.peak) + ").";
        case budget::Level::confirm: return capitalised (what) + " may cause dropouts (estimated peak " + percent (check.peak) + "). A larger audio buffer helps.";
        case budget::Level::refuse:  return "Not enough CPU for " + what + " at " + juce::String (bufferSize) + " samples (estimated peak "
                                            + percent (check.peak) + "). Try a larger buffer.";
    }
    return {};
}

/** Pede confirmação antes de uma edição que pode estalar: pergunta, nome da ação e o que fazer se a resposta for sim. */
using AskConfirm = std::function<void (const juce::String& question, const juce::String& action, std::function<void()> onYes)>;

/** Carrega o arquivo no bloco (botão Carregar e arrastar e soltar), pela regra do orçamento. Devolve a mensagem do status (vazia se
    ficou esperando a confirmação); `isError` diz se falhou. */
inline juce::String loadFileIntoBlock (TimbrexProcessor& processor, const juce::String& instanceId, const juce::File& file, bool& isError,
                                       const AskConfirm& askConfirm)
{
    budget::Check check;
    const auto error = processor.loadBlockFile (instanceId, file, &check);
    isError = error.isNotEmpty();
    if (isError && check.level >= budget::Level::confirm)
    {
        const auto text = budgetText (check, "this " + blockStyle (instanceId).fileNoun, processor.getBlockSize());
        if (check.level == budget::Level::refuse || ! askConfirm)
            return text;
        isError = false;
        askConfirm (text, "Load Anyway", [&processor, instanceId, file] { processor.loadBlockFile (instanceId, file); });
        return {};
    }
    return isError ? error : capitalised (blockStyle (instanceId).fileNoun) + " loaded: " + file.getFileNameWithoutExtension();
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
