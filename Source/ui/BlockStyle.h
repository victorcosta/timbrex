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
    juce::String fileNoun {};     // "captura", "IR"
};

inline juce::String typeIdOf (const juce::String& instanceId) { return instanceId.trimCharactersAtEnd ("0123456789"); }

inline BlockStyle blockStyle (const juce::String& instanceOrTypeId)
{
    using C = Theme::Category;
    const auto t = typeIdOf (instanceOrTypeId).toLowerCase();

    if (t == "amp")                                         return { C::amp, "Captura NAM", "*.nam", "captura" };
    if (t == "cab")                                         return { C::cabinet, "Resposta de impulso", "*.wav;*.aif;*.aiff", "IR" };
    if (t == "gate")                                        return { C::dynamics, "Noise gate" };
    if (t.contains ("comp"))                                return { C::dynamics, "Compressor" };
    if (t == "greendrive")                                  return { C::drive, "Overdrive de médios"_u };
    if (t.contains ("drive") || t.contains ("fuzz") || t.contains ("boost")) return { C::drive, "Drive" };
    if (t == "wah")                                         return { C::eq, "Filtro wah" };
    if (t.contains ("eq") || t.contains ("filter"))         return { C::eq, "EQ paramétrico"_u };
    if (t == "chorus")                                      return { C::modulation, "Chorus e flanger" };
    if (t == "phaser")                                      return { C::modulation, "Modulação de fase"_u };
    if (t == "tremolo")                                     return { C::modulation, "Modulação de volume"_u };
    if (t == "flanger" || t == "vibrato")                   return { C::modulation, "Modulação"_u };
    if (t.contains ("delay"))                               return { C::delay, "Delay digital" };
    if (t == "room")                                        return { C::reverb, "Reverb de sala" };
    if (t == "hall")                                        return { C::reverb, "Reverb de salão"_u };
    if (t == "plate")                                       return { C::reverb, "Reverb de placa" };
    if (t == "spring")                                      return { C::reverb, "Reverb de mola" };
    if (t == "cloud")                                       return { C::reverb, "Reverb ambiente" };
    if (t == "pitch")                                       return { C::pitch, "Transposição"_u };
    if (t == "harmonizer")                                  return { C::pitch, "Harmonizador" };
    if (t == "octaver")                                     return { C::pitch, "Oitavador" };
    return { C::dynamics, {} };
}

inline juce::String categoryName (Theme::Category c)
{
    using C = Theme::Category;
    switch (c)
    {
        case C::dynamics:   return "Dinâmica"_u;
        case C::drive:      return "Drive";
        case C::amp:        return "Amp";
        case C::cabinet:    return "Gabinete";
        case C::eq:         return "EQ e filtros";
        case C::modulation: return "Modulação"_u;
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

/** "captura" -> "Captura". */
inline juce::String capitalised (const juce::String& s) { return s.substring (0, 1).toUpperCase() + s.substring (1); }

/** O arquivo bate com o filtro do bloco ("*.wav;*.aif;*.aiff")? */
inline bool acceptsFile (const BlockStyle& style, const juce::File& file)
{
    for (const auto& pattern : juce::StringArray::fromTokens (style.fileFilter, ";", {}))
        if (file.getFileName().matchesWildcard (pattern, true))
            return true;
    return false;
}

/** Carrega o arquivo no bloco (botão Carregar e arrastar e soltar). Devolve a mensagem do status; `isError` diz se falhou. */
inline juce::String loadFileIntoBlock (TimbrexProcessor& processor, const juce::String& instanceId, const juce::File& file, bool& isError)
{
    const auto error = processor.loadBlockFile (instanceId, file);
    isError = error.isNotEmpty();
    return isError ? error : capitalised (blockStyle (instanceId).fileNoun) + " carregada: " + file.getFileNameWithoutExtension();
}

/** Os textos dos parâmetros vêm do processor com ponto decimal ("-80.0 dB"); a interface mostra vírgula ("-80,0 dB"). */
inline juce::String decimalComma (juce::String s)
{
    for (int i = 1; i + 1 < s.length(); ++i)
        if (s[i] == '.' && juce::CharacterFunctions::isDigit (s[i - 1]) && juce::CharacterFunctions::isDigit (s[i + 1]))
            s = s.replaceSection (i, 1, ",");
    return s;
}

/** "Delay 1: Time" -> "Time". */
inline juce::String shortParameterName (const juce::RangedAudioParameter& p)
{
    const auto full = p.getName (128);
    return full.contains (": ") ? full.fromLastOccurrenceOf (": ", false, false) : full;
}

} // namespace ui
