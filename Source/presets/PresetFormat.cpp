#include "PresetFormat.h"
#include "Text.h"
#include "chain/BlockTypes.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>

namespace preset
{
    namespace
    {
        bool isNumber (const juce::var& v) { return (v.isInt() || v.isInt64() || v.isDouble()) && std::isfinite ((double) v); }

        juce::var toVar (const FileRef& f)
        {
            auto* o = new juce::DynamicObject();
            if (f.library.isNotEmpty()) o->setProperty ("library", f.library);
            if (f.absolute.isNotEmpty()) o->setProperty ("absolute", f.absolute);
            return juce::var (o);
        }

        /** Profundidade máxima de [ e { fora de strings, sem parse (o parser do JUCE e o destrutor de var são recursivos). */
        bool tooDeep (const juce::String& text)
        {
            int depth = 0;
            bool inString = false, escaped = false;
            for (auto c = text.getCharPointer(); ! c.isEmpty(); ++c)
            {
                const auto ch = *c;
                if (inString)
                {
                    if (escaped) escaped = false;
                    else if (ch == '\\') escaped = true;
                    else if (ch == '"') inString = false;
                }
                else if (ch == '"') inString = true;
                else if ((ch == '[' || ch == '{') && ++depth > maxDepth) return true;
                else if ((ch == ']' || ch == '}') && depth > 0) --depth;
            }
            return false;
        }

        FileRef fileFromVar (const juce::var& v)
        {
            FileRef f;
            if (auto* o = v.getDynamicObject())
            {
                if (const auto s = o->getProperty ("library"); s.isString()) f.library = s.toString();
                if (const auto s = o->getProperty ("absolute"); s.isString()) f.absolute = s.toString();
            }
            return f;
        }

        juce::String sceneName (int scene) { return juce::String::charToString ((juce::juce_wchar) ('A' + scene)); }

        juce::var toVar (const std::vector<std::pair<juce::String, double>>& params)
        {
            auto* o = new juce::DynamicObject();
            for (const auto& [name, value] : params)
                o->setProperty (juce::Identifier (name), value);
            return juce::var (o);
        }

        std::vector<std::pair<juce::String, double>> numbersFrom (const juce::var& v)
        {
            std::vector<std::pair<juce::String, double>> out;
            if (auto* params = v.getDynamicObject())
                for (const auto& nv : params->getProperties())
                    if ((isNumber (nv.value) || nv.value.isBool()) && (int) out.size() < maxParamsPerBlock)
                        out.emplace_back (nv.name.toString(), nv.value.isBool() ? ((bool) nv.value ? 1.0 : 0.0) : (double) nv.value);
            return out;
        }

        Settings settingsFromVar (const juce::DynamicObject& o)
        {
            Settings s;
            if (const auto bypass = o.getProperty ("bypass"); bypass.isBool()) s.bypass = (bool) bypass;
            s.params = numbersFrom (o.getProperty ("params"));
            return s;
        }

        constexpr auto splitKey = "split1";   // a primeira divisão, dentro de cada cena; as próximas serão split2, ...
        constexpr int beforePaths = 0, pathA = 1, pathB = 2, afterPaths = 3;   // Block::segment

        std::optional<Block> blockFromVar (const juce::var& v, const juce::String& where, juce::StringArray& warnings)
        {
            auto* o = v.getDynamicObject();
            if (o == nullptr || ! o->getProperty ("type").isString())
            {
                warnings.add (where + " skipped: no type.");
                return {};
            }
            Block b;
            b.type = o->getProperty ("type").toString();
            if (const auto id = o->getProperty ("id"); id.isString()) b.id = id.toString();
            static_cast<Settings&> (b) = settingsFromVar (*o);
            b.file = fileFromVar (o->getProperty ("file"));
            return b;
        }

        juce::var blockToVar (const Block& b)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("id", b.id);
            o->setProperty ("type", b.type);
            o->setProperty ("bypass", b.bypass);
            if (! b.params.empty())
                o->setProperty ("params", toVar (b.params));
            if (! b.file.isEmpty())
                o->setProperty ("file", toVar (b.file));
            return juce::var (o);
        }

        /** `splits` (ADR-011 §7). `positions`: em que lugar da lista `chain` do arquivo cada bloco lido estava (os pulados não contam). Estragado = uma fila só, com aviso. */
        void readSplits (const juce::DynamicObject& root, const std::vector<int>& positions, Preset& p, juce::StringArray& warnings)
        {
            const auto splitsValue = root.getProperty ("splits");
            const auto* splits = splitsValue.getArray();
            if (splits == nullptr)
            {
                if (root.hasProperty ("splits"))   // null também: o arquivo diz que há divisão, e ela não dá para ler
                    warnings.add ("The split of this preset couldn't be read: only path A was loaded. It may sound different.");
                return;
            }
            if (splits->isEmpty())
                return;
            const auto* o = splits->getReference (0).getDynamicObject();
            const auto whole = [&] (const char* key) { const auto v = o != nullptr ? o->getProperty (key) : juce::var(); return isNumber (v) && (double) v >= 0.0 && (double) v <= maxBlocks && juce::exactlyEqual ((double) v, std::floor ((double) v)) ? (int) v : -1; };   // 1.0 vale; 1.5 não é uma posição
            const int at = whole ("at"), count = whole ("a");
            const auto* b = o != nullptr ? o->getProperty ("b").getArray() : nullptr;
            if (at < 0 || count < 0 || b == nullptr || (count == 0 && b->isEmpty()))
            {
                warnings.add ("The split of this preset couldn't be read: only path A was loaded. It may sound different.");
                return;
            }
            if (splits->size() > 1)
                warnings.add ("This preset has more than one split: only the first was loaded, and only path A of the others. It may sound different.");

            p.paths = true;
            const auto joined = o->getProperty ("joined");
            p.joined = ! joined.isBool() || (bool) joined;
            p.mix = numbersFrom (o->getProperty ("mix"));
            size_t end = p.chain.size();   // onde o caminho A acaba
            for (size_t i = p.chain.size(); i-- > 0;)
            {
                p.chain[i].segment = positions[i] < at ? beforePaths : positions[i] < at + count ? pathA : afterPaths;
                if (p.chain[i].segment == afterPaths)
                    end = i;
            }
            if (end < p.chain.size())
                p.joined = true;   // há blocos depois da união
            const int limit = juce::jmax (0, maxBlocks - (int) p.chain.size());
            if (b->size() > limit)
                warnings.add ("Path B has too many blocks: the extra blocks were skipped.");
            std::vector<Block> second;
            for (int i = 0; i < juce::jmin (b->size(), limit); ++i)
                if (auto block = blockFromVar (b->getReference (i), "Path B, block " + juce::String (i + 1), warnings))
                {
                    block->segment = pathB;
                    second.push_back (std::move (*block));
                }
            p.chain.insert (p.chain.begin() + (std::ptrdiff_t) end, second.begin(), second.end());
        }

        /** `scene` e `scenes` (ADR-010 §6). `chain` já foi lido; um bloco que falta numa cena fica com os ajustes dele. */
        void readScenes (const juce::DynamicObject& root, Preset& p, juce::StringArray& warnings)
        {
            for (int i = 0; i < (int) p.scenes.size(); ++i)
                if (root.getProperty ("scene").toString() == sceneName (i))
                    p.scene = i;
            if (! root.hasProperty ("scenes"))
                return;
            const auto* scenes = root.getProperty ("scenes").getDynamicObject();
            if (scenes == nullptr)
            {
                p.scene = 0;
                warnings.add ("The scenes of this preset couldn't be read: all four sound the same.");
                return;
            }

            for (int i = 0; i < (int) p.scenes.size(); ++i)
            {
                const auto* scene = scenes->getProperty (juce::Identifier (sceneName (i))).getDynamicObject();
                if (scene == nullptr && i > 0)
                    continue;
                if (scene == nullptr)
                    warnings.add ("Scene A is missing from this preset: it got the settings of the block list.");
                auto& settings = p.scenes[(size_t) i].emplace();
                juce::StringArray seen;   // id repetido (arquivo mexido à mão): os ajustes são do primeiro
                for (const auto& b : p.chain)
                {
                    const auto* block = scene != nullptr && b.id.isNotEmpty() && seen.addIfNotAlreadyThere (b.id) ? scene->getProperty (juce::Identifier (b.id)).getDynamicObject() : nullptr;
                    settings.push_back (block != nullptr ? settingsFromVar (*block) : static_cast<const Settings&> (b));
                }
                const auto* split = scene != nullptr ? scene->getProperty (splitKey).getDynamicObject() : nullptr;
                p.mixScenes[(size_t) i] = split != nullptr ? numbersFrom (scene->getProperty (splitKey)) : p.mix;
            }
            p.mix = p.mixScenes[(size_t) (p.scenes[(size_t) p.scene] ? p.scene : 0)];
            const auto& current = p.scenes[(size_t) p.scene] ? *p.scenes[(size_t) p.scene] : *p.scenes[0];
            for (size_t i = 0; i < p.chain.size(); ++i)
                static_cast<Settings&> (p.chain[i]) = current[i];
        }

        /** v1 -> v2 (TBX-415, ADR-007): o bloco Reverb com seletor de tipo virou um bloco por tipo. "reverbN" com o
            parâmetro `type` t (0 a 3: Room, Hall, Plate, Spring; ausente = Room) vira "<tipo>N", com os outros parâmetros
            e o bypass. Os que o tipo novo não tem (o pré-delay na mola) são ignorados na leitura (regra 6 do ADR-005), e um
            id que não sai certo cai na instância livre (regra 5). Vale também para os estados antigos em XML. */
        void migrateV1toV2 (Preset& p)
        {
            static const char* const types[] { "room", "hall", "plate", "spring" };
            for (auto& b : p.chain)
            {
                if (b.type != "reverb")
                    continue;
                int t = 0;
                for (auto it = b.params.begin(); it != b.params.end(); ++it)
                    if (it->first == "type")
                    {
                        t = juce::jlimit (0, 3, (int) std::lround (it->second));
                        b.params.erase (it);
                        break;
                    }
                b.type = types[t];
                if (b.id.startsWith ("reverb"))
                    b.id = b.type + b.id.substring (6);
            }
        }

        /** O Cruncher Revised (`cruncherrev`) só existiu nas compilações de teste de 2026-12-22 e virou o Cruncher (TBX-728): mesmos parâmetros e mesmo som. Não sobe a versão do formato:
            é um nome antigo do bloco, aceito em qualquer versão. Se o preset já tem o "cruncherN" de mesmo número (a comparação dos dois), o Revised usa a instância livre (regra 5). */
        void renameCruncherRevised (Preset& p)
        {
            juce::StringArray taken;
            for (const auto& b : p.chain)
                if (b.type == "cruncher")
                    taken.add (b.id);
            for (auto& b : p.chain)
                if (b.type == "cruncherrev")
                {
                    b.type = "cruncher";
                    b.id = b.type + b.id.fromFirstOccurrenceOf ("cruncherrev", false, false);
                    if (taken.contains (b.id))
                        b.id = {};
                }
        }

        /** Índice do trecho de `x` (crescente) que contém `v`, e a fração dentro dele (v já limitado à faixa). */
        template <size_t N>
        std::pair<size_t, double> segment (const double (&x)[N], double v)
        {
            size_t i = 0;
            while (i < N - 2 && v > x[i + 1])
                ++i;
            return { i, (v - x[i]) / (x[i + 1] - x[i]) };
        }

        /** v2 -> v3 (TBX-715, ADR-005): o Drive genérico saiu; "driveN" vira "greendriveN" (TS9), na mesma posição e com o mesmo
            bypass. O mapeamento foi medido contra o Drive antigo com guitarra sintética de pico 0,25 (-12 dBFS):
            Drive: boost e overdrive, (gain - 20) / 16; fuzz, (gain - 18) / 12 (mesma compressão; o Green Drive no mínimo já
            comprime como o antigo perto de 20 dB). Tone: pela energia de 2,5 a 10 kHz. Level: o RMS de antes; quando nem o Level
            no máximo chega (falta 1 dB ou mais), um Boost logo depois completa o que falta. Sem instância de Boost livre, ele é
            pulado com aviso (regra 5). As vagas de Green Drive vão para os primeiros drives do sinal; o que fica sem vaga segue
            sem Boost e sem contar como drive anterior, e a leitura o pula com aviso. Um drive depois de outro ligado recebe sinal
            quente, em que o antigo já saturava e crescia menos: desconta até 5 dB, conforme o gain dele. */
        void migrateV2toV3 (Preset& p)
        {
            static constexpr double gains[] { 0, 10, 18, 22, 26, 30, 36, 40 };                       // gain do Drive, dB
            static constexpr double tones[] { 500, 1500, 2500, 3800, 5500, 12000 };                  // tone do Drive, Hz
            static constexpr double toneKnobs[] { 0.0, 0.0, 0.25, 0.9, 0.97, 1.0 };                  // Tone do Green Drive em cada um
            // dB que o Green Drive em Level 1 fica abaixo do Drive em Level 0 dB (negativo = sobra), por modo, gain e tone
            static constexpr double deficit[3][8][6] {
                {   // boost
                    { -6.7, -5.8, -7.1, -9.0, -9.8, -10.5 }, { 2.9, 3.7, 2.5, 0.5, -0.3, -0.9 }, { 9.3, 10.2, 8.9, 6.9, 6.1, 5.5 },
                    { 11.6, 12.4, 11.1, 9.1, 8.3, 7.7 }, { 12.6, 13.4, 12.2, 10.2, 9.3, 8.7 }, { 12.9, 13.7, 12.4, 10.4, 9.6, 8.9 },
                    { 13.1, 13.9, 12.6, 10.7, 9.9, 9.2 }, { 13.7, 14.5, 13.2, 11.3, 10.5, 9.8 },
                },
                {   // overdrive
                    { -6.7, -5.8, -7.1, -9.0, -9.8, -10.5 }, { 3.0, 3.9, 2.6, 0.7, -0.1, -0.8 }, { 9.7, 10.6, 9.3, 7.3, 6.5, 5.9 },
                    { 12.1, 12.9, 11.6, 9.6, 8.8, 8.2 }, { 13.2, 14.0, 12.7, 10.7, 9.9, 9.2 }, { 13.4, 14.2, 12.9, 10.9, 10.1, 9.4 },
                    { 13.5, 14.3, 13.1, 11.1, 10.3, 9.6 }, { 14.0, 14.8, 13.6, 11.6, 10.8, 10.1 },
                },
                {   // fuzz
                    { -4.2, -3.3, -4.5, -6.4, -7.2, -7.9 }, { 7.7, 8.7, 7.5, 5.5, 4.8, 4.1 }, { 13.8, 14.8, 13.6, 11.6, 10.9, 10.2 },
                    { 14.6, 15.6, 14.3, 12.4, 11.6, 10.9 }, { 14.2, 15.1, 13.8, 11.9, 11.1, 10.4 }, { 13.8, 14.7, 13.4, 11.5, 10.7, 10.0 },
                    { 14.3, 15.2, 13.9, 12.0, 11.2, 10.5 }, { 14.4, 15.3, 14.0, 12.1, 11.3, 10.6 },
                },
            };

            juce::StringArray taken;   // ids de Green Drive que o preset já usa: ficam com o dono
            for (const auto& b : p.chain)
                if (b.type == "greendrive")
                    taken.add (b.id);
            int freeSlots = findBlockType ("greendrive")->maxInstances - taken.size();

            std::vector<Block> chain;
            bool hot = false;   // já passou um drive ligado
            for (auto& b : p.chain)
            {
                if (b.type != "drive")
                {
                    chain.push_back (std::move (b));
                    continue;
                }
                auto value = [&b] (const char* name, double fallback, double lo, double hi)
                {
                    for (const auto& [n, v] : b.params)
                        if (n == name)
                            return juce::jlimit (lo, hi, v);
                    return fallback;
                };
                const int mode = (int) std::lround (value ("mode", 1.0, 0.0, 2.0));   // padrões do Drive: overdrive, 12 dB, 6 kHz, 0 dB
                const double gain = value ("gain", 12.0, 0.0, 40.0), hz = value ("tone", 6000.0, 500.0, 12000.0),
                             levelDb = value ("level", 0.0, -24.0, 12.0);

                const auto [i, fg] = segment (gains, gain);
                const auto j = segment (tones, hz).first;
                const double ft = std::log (hz / tones[j]) / std::log (tones[j + 1] / tones[j]);
                auto atGain = [&] (size_t g) { return deficit[mode][g][j] + ft * (deficit[mode][g][j + 1] - deficit[mode][g][j]); };
                const double missing = atGain (i) + fg * (atGain (i + 1) - atGain (i)) + levelDb
                                     - (hot ? juce::jlimit (0.0, 5.0, (gain - 14.0) / 4.0) : 0.0);
                const bool fits = freeSlots-- > 0;
                hot = hot || (fits && ! b.bypass);
                auto hundredths = [] (double v) { return std::round (v * 100.0) / 100.0; };

                const double drive = mode == 2 ? (gain - 18.0) / 12.0 : (gain - 20.0) / 16.0;
                b.type = "greendrive";
                if (b.id.startsWith ("drive"))
                    b.id = b.type + b.id.substring (5);
                if (! fits || taken.contains (b.id))
                    b.id = {};   // instância livre (regra 5)
                b.params = { { "drive", hundredths (juce::jlimit (0.0, 1.0, drive)) },
                             { "tone", hundredths (toneKnobs[j] + ft * (toneKnobs[j + 1] - toneKnobs[j])) },
                             { "level", hundredths (juce::jmin (1.0, std::pow (10.0, missing / 20.0))) },
                             { "mode", 0.0 } };

                const bool bypass = b.bypass;
                chain.push_back (std::move (b));
                if (fits && missing >= 1.0)
                {
                    Block boost;
                    boost.type = "boost";
                    boost.bypass = bypass;
                    boost.params = { { "gain", std::round (juce::jmin (26.0, missing) * 10.0) / 10.0 } };
                    chain.push_back (std::move (boost));
                }
            }
            p.chain = std::move (chain);
        }

        /** v5 -> v6 (TBX-506, ADR-012 §7). O Delay cortava pela metade o eco que passava de 1999 ms: a figura passa a ser a que soava (1/1 -> 1/2 -> 1/4),
            em cada cena. `sync` do Delay e `sync` e `division` do Tremolo sobraram de antes da TBX-412, quando já não valiam: não podem voltar a valer. */
        void migrateV5toV6 (Preset& p)
        {
            const auto fix = [] (const juce::String& type, Settings& s)
            {
                if (type == "tremolo" || type == "delay")
                    std::erase_if (s.params, [&] (const auto& v) { return v.first == "sync" || (type == "tremolo" && v.first == "division"); });
                if (type != "delay")
                    return;
                const auto value = [&s] (const char* name, double missing)
                {
                    const auto it = std::find_if (s.params.begin(), s.params.end(), [&] (const auto& v) { return v.first == name; });
                    return it != s.params.end() ? it->second : missing;
                };
                const double time = juce::jlimit (10.0, 1500.0, value ("time", 380.0));
                int figure = juce::roundToInt (value ("division", 2.0));   // 0 = 1/1 (4 batidas), 1 = 1/2, 2 = 1/4
                for (; figure >= 0 && figure < 2 && time * (figure == 0 ? 4.0 : 2.0) > 1999.0; ++figure) {}
                for (auto& [name, v] : s.params)
                    if (name == "division")
                        v = figure;
            };
            for (size_t i = 0; i < p.chain.size(); ++i)
            {
                fix (p.chain[i].type, p.chain[i]);
                for (auto& scene : p.scenes)
                    if (scene && i < scene->size())
                        fix (p.chain[i].type, (*scene)[i]);
            }
        }
    }

    double shortestFloat (float f)
    {
        char buf[32];
        for (int digits = 1; digits <= 9; ++digits)
        {
            std::snprintf (buf, sizeof buf, "%.*g", digits, (double) f);
            if (std::strtof (buf, nullptr) == f)
                break;
        }
        return std::strtod (buf, nullptr);
    }

    juce::String typeOf (const juce::String& instanceId) { return instanceId.trimCharactersAtEnd ("0123456789"); }

    /** O que uma versão que lê só até o formato 5 perde deste preset. */
    static juce::String lostBefore6 (const Preset& p)
    {
        bool synced = false, longDelay = false;
        const auto look = [&] (const juce::String& type, const Settings& s)
        {
            const auto value = [&s] (const char* name, double missing) { for (const auto& v : s.params) if (v.first == name) return v.second; return missing; };
            synced = synced || value ("sync", 0.0) > 0.5;
            longDelay = longDelay || (type == "delay" && value ("time", 0.0) * (value ("division", 2.0) < 0.5 ? 4.0 : value ("division", 2.0) < 1.5 ? 2.0 : 0.0) > 1999.0);
        };
        for (size_t i = 0; i < p.chain.size(); ++i)
        {
            look (p.chain[i].type, p.chain[i]);
            for (const auto& scene : p.scenes)
                if (scene && i < scene->size())
                    look (p.chain[i].type, (*scene)[i]);
        }
        return synced ? "Synced effects use their own tempo." : longDelay ? "Delays longer than 2 seconds are shortened." : "It should sound the same.";
    }

    juce::String toJson (const Preset& p, const Session* session)
    {
        auto* root = new juce::DynamicObject();
        root->setProperty ("format", "timbrex");
        root->setProperty ("version", currentVersion);
        if (p.name.isNotEmpty())
            root->setProperty ("name", p.name);
        if (p.inputGain || p.outputGain || p.bpm)
        {
            auto* g = new juce::DynamicObject();
            if (p.inputGain)  g->setProperty ("inputGain", *p.inputGain);
            if (p.outputGain) g->setProperty ("outputGain", *p.outputGain);
            if (p.bpm)        g->setProperty ("bpm", *p.bpm);
            root->setProperty ("global", juce::var (g));
        }

        root->setProperty ("downgrade", lostBefore6 (p));   // para quem abrir com uma versão que não conhece este formato

        juce::Array<juce::var> chain, second;
        int at = 0, count = 0;
        for (const auto& b : p.chain)
        {
            (p.paths && b.segment == pathB ? second : chain).add (blockToVar (b));
            at += b.segment == beforePaths ? 1 : 0;
            count += b.segment == pathA ? 1 : 0;
        }
        root->setProperty ("scene", sceneName (p.scene));
        root->setProperty ("chain", chain);
        if (p.paths)
        {
            auto* split = new juce::DynamicObject();
            split->setProperty ("at", at);
            split->setProperty ("a", count);
            split->setProperty ("joined", p.joined);
            split->setProperty ("b", second);
            split->setProperty ("mix", toVar (p.mix));
            root->setProperty ("splits", juce::Array<juce::var> { juce::var (split) });
        }

        // Se todas seguem a A, `chain` já diz tudo.
        if (std::any_of (p.scenes.begin() + 1, p.scenes.end(), [] (const auto& s) { return s.has_value(); }))
        {
            auto* scenes = new juce::DynamicObject();
            for (int i = 0; i < (int) p.scenes.size(); ++i)
                if (const auto& settings = p.scenes[(size_t) i])
                {
                    auto* scene = new juce::DynamicObject();
                    for (size_t k = 0; k < p.chain.size(); ++k)
                    {
                        auto* o = new juce::DynamicObject();
                        o->setProperty ("bypass", (*settings)[k].bypass);
                        if (! (*settings)[k].params.empty())
                            o->setProperty ("params", toVar ((*settings)[k].params));
                        scene->setProperty (juce::Identifier (p.chain[k].id), juce::var (o));
                    }
                    if (p.paths)
                        scene->setProperty (splitKey, toVar (p.mixScenes[(size_t) i]));
                    scenes->setProperty (juce::Identifier (sceneName (i)), juce::var (scene));
                }
            root->setProperty ("scenes", juce::var (scenes));
        }
        if (session != nullptr)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("tempo", session->globalTempo ? "global" : "preset");
            o->setProperty ("followHost", session->followHost);
            o->setProperty ("bpm", session->bpm);
            root->setProperty ("session", juce::var (o));
        }
        return juce::JSON::toString (juce::var (root));
    }

    juce::Result fromJson (const juce::String& text, Preset& out, juce::StringArray& warnings)
    {
        if (text.getNumBytesAsUTF8() > (size_t) maxTextBytes)
            return juce::Result::fail ("File too large to be a Timbrex preset.");
        if (tooDeep (text))
            return juce::Result::fail ("Not a Timbrex preset: the structure is nested too deeply.");

        juce::var root;
        if (const auto parsed = juce::JSON::parse (text, root); parsed.failed())
            return juce::Result::fail ("Not valid JSON (" + parsed.getErrorMessage() + ").");

        auto* obj = root.getDynamicObject();
        if (obj == nullptr || obj->getProperty ("format").toString() != "timbrex")
            return juce::Result::fail ("Not a Timbrex preset.");

        const auto version = obj->getProperty ("version");
        const double versionNumber = isNumber (version) ? (double) version : 0.0;
        if (versionNumber < 1.0 || versionNumber > 1.0e6 || versionNumber != std::floor (versionNumber))
            return juce::Result::fail ("The preset has no format version.");

        const auto* chain = obj->getProperty ("chain").getArray();
        if (chain == nullptr)
            return juce::Result::fail ("The preset has no block list (chain).");

        Preset p;
        p.version = (int) versionNumber;
        if (p.version > currentVersion)
        {
            // O próprio arquivo diz o que se perde, se souber (ADR-011 §7b).
            const auto lost = obj->getProperty ("downgrade").toString().removeCharacters ("\r\n").substring (0, 200);
            warnings.add ("Made in a newer Timbrex (format " + juce::String (p.version) + "). "
                          + (lost.isNotEmpty() ? lost : juce::String ("Only what this version understands was loaded. It may sound different.")));
        }

        p.name = obj->getProperty ("name").toString().substring (0, maxNameLength);
        if (auto* g = obj->getProperty ("global").getDynamicObject())
        {
            if (const auto v = g->getProperty ("inputGain"); isNumber (v))  p.inputGain = (double) v;
            if (const auto v = g->getProperty ("outputGain"); isNumber (v)) p.outputGain = (double) v;
            if (const auto v = g->getProperty ("bpm"); isNumber (v) && isBpm ((double) v)) p.bpm = (double) v;
        }

        if (chain->size() > maxBlocks)
            warnings.add ("The preset has too many blocks: only the first " + juce::String (maxBlocks) + " were read.");
        std::vector<int> positions;
        for (int i = 0; i < juce::jmin (chain->size(), maxBlocks); ++i)
            if (auto b = blockFromVar (chain->getReference (i), "Block " + juce::String (i + 1), warnings))
            {
                p.chain.push_back (std::move (*b));
                positions.push_back (i);
            }

        if (p.version < 2)
            migrateV1toV2 (p);
        if (p.version < 3)
            migrateV2toV3 (p);
        if (p.version >= 5)
            readSplits (*obj, positions, p, warnings);
        if (p.version >= 4)   // antes disso não havia cenas: a A fica com os ajustes do arquivo e as outras a seguem
            readScenes (*obj, p, warnings);
        if (p.version < 6)
            migrateV5toV6 (p);
        renameCruncherRevised (p);
        out = std::move (p);
        return juce::Result::ok();
    }

    std::optional<Session> sessionFrom (const juce::String& text)
    {
        if (text.getNumBytesAsUTF8() > (size_t) maxTextBytes || tooDeep (text))
            return {};
        const auto o = juce::JSON::parse (text)["session"];
        if (o.getDynamicObject() == nullptr)
            return {};
        Session s;
        s.globalTempo = o["tempo"].toString() == "global";
        s.followHost = ! o["followHost"].isBool() || (bool) o["followHost"];
        if (const auto v = o["bpm"]; isNumber (v) && isBpm ((double) v)) s.bpm = (double) v;
        return s;
    }

    bool fromLegacyXml (const juce::XmlElement& xml, Preset& out)
    {
        const bool provisional = xml.hasAttribute ("chain");   // M2: ids novos, `chain` e `file_<id>`

        std::map<juce::String, double> values;   // id do parâmetro (já com o id novo) -> valor real
        static const std::pair<const char*, const char*> renames[] = {
            { "gateThreshold", "gate1.threshold" }, { "ampBypass", "amp1.bypass" }, { "normalizeLoudness", "amp1.normalize" },
            { "cabBypass", "cab1.bypass" }, { "delayTime", "delay1.time" }, { "delayFeedback", "delay1.feedback" },
            { "delayMix", "delay1.mix" }, { "reverbSize", "reverb1.size" }, { "reverbDamping", "reverb1.damping" },
            { "reverbMix", "reverb1.mix" },
        };
        for (auto* param : xml.getChildWithTagNameIterator ("PARAM"))
        {
            auto id = param->getStringAttribute ("id");
            if (! provisional)
                for (const auto& [from, to] : renames)
                    if (id == from)
                        id = to;
            if (const auto value = param->getDoubleAttribute ("value"); std::isfinite (value))   // como no JSON: sem valor, vale o padrão
                values[id] = value;
        }

        juce::StringArray order;
        if (provisional)
            order = juce::StringArray::fromTokens (xml.getStringAttribute ("chain"), ",", {});
        else
            order = { "gate1", "amp1", "cab1", "delay1", "reverb1" };   // cadeia fixa do M0/M1
        order.trim();
        order.removeEmptyStrings();
        if (order.size() > maxBlocks)
            order.removeRange (maxBlocks, order.size() - maxBlocks);

        Preset p;
        if (const auto it = values.find ("inputGain"); it != values.end())  p.inputGain = it->second;
        if (const auto it = values.find ("outputGain"); it != values.end()) p.outputGain = it->second;

        for (const auto& id : order)
        {
            Block b;
            b.id = id;
            b.type = typeOf (id);
            for (const auto& [paramId, value] : values)
                if (paramId.startsWith (id + "."))
                {
                    if (const auto name = paramId.substring (id.length() + 1); name == "bypass")
                        b.bypass = value > 0.5;
                    else
                        b.params.emplace_back (name, value);
                }

            if (provisional)
                b.file.absolute = xml.getStringAttribute ("file_" + id);
            else if (id == "amp1")
                b.file.absolute = xml.getStringAttribute ("namPath");
            else if (id == "cab1")
                b.file.absolute = xml.getStringAttribute ("irPath");
            p.chain.push_back (std::move (b));
        }

        migrateV1toV2 (p);
        migrateV2toV3 (p);
        migrateV5toV6 (p);
        out = std::move (p);
        return true;
    }
}
