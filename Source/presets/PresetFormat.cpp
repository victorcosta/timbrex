#include "PresetFormat.h"
#include "Text.h"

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

    juce::String toJson (const Preset& p)
    {
        auto* root = new juce::DynamicObject();
        root->setProperty ("format", "timbrex");
        root->setProperty ("version", currentVersion);
        if (p.name.isNotEmpty())
            root->setProperty ("name", p.name);
        if (p.inputGain || p.outputGain)
        {
            auto* g = new juce::DynamicObject();
            if (p.inputGain)  g->setProperty ("inputGain", *p.inputGain);
            if (p.outputGain) g->setProperty ("outputGain", *p.outputGain);
            root->setProperty ("global", juce::var (g));
        }

        juce::Array<juce::var> chain;
        for (const auto& b : p.chain)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("id", b.id);
            o->setProperty ("type", b.type);
            o->setProperty ("bypass", b.bypass);
            if (! b.params.empty())
            {
                auto* params = new juce::DynamicObject();
                for (const auto& [name, value] : b.params)
                    params->setProperty (juce::Identifier (name), value);
                o->setProperty ("params", juce::var (params));
            }
            if (! b.file.isEmpty())
                o->setProperty ("file", toVar (b.file));
            chain.add (juce::var (o));
        }
        root->setProperty ("chain", chain);
        return juce::JSON::toString (juce::var (root));
    }

    juce::Result fromJson (const juce::String& text, Preset& out, juce::StringArray& warnings)
    {
        if (text.getNumBytesAsUTF8() > (size_t) maxTextBytes)
            return juce::Result::fail ("O preset é grande demais para ser um preset do Timbrex."_u);
        if (tooDeep (text))
            return juce::Result::fail ("O arquivo não é um preset do Timbrex (estrutura aninhada demais)."_u);

        juce::var root;
        if (const auto parsed = juce::JSON::parse (text, root); parsed.failed())
            return juce::Result::fail ("O arquivo não é um JSON válido ("_u + parsed.getErrorMessage() + ").");

        auto* obj = root.getDynamicObject();
        if (obj == nullptr || obj->getProperty ("format").toString() != "timbrex")
            return juce::Result::fail ("Este arquivo não é um preset do Timbrex."_u);

        const auto version = obj->getProperty ("version");
        const double versionNumber = isNumber (version) ? (double) version : 0.0;
        if (versionNumber < 1.0 || versionNumber > 1.0e6 || versionNumber != std::floor (versionNumber))
            return juce::Result::fail ("O preset não informa a versão do formato."_u);

        const auto* chain = obj->getProperty ("chain").getArray();
        if (chain == nullptr)
            return juce::Result::fail ("O preset não tem a lista de blocos (chain)."_u);

        Preset p;
        p.version = (int) versionNumber;
        if (p.version > currentVersion)
        {
            warnings.add ("Preset de uma versão mais nova do Timbrex (formato "_u + juce::String (p.version)
                          + "): só o que esta versão entende foi carregado."_u);
        }

        p.name = obj->getProperty ("name").toString().substring (0, maxNameLength);
        if (auto* g = obj->getProperty ("global").getDynamicObject())
        {
            if (const auto v = g->getProperty ("inputGain"); isNumber (v))  p.inputGain = (double) v;
            if (const auto v = g->getProperty ("outputGain"); isNumber (v)) p.outputGain = (double) v;
        }

        if (chain->size() > maxBlocks)
            warnings.add ("O preset tem blocos demais: só os "_u + juce::String (maxBlocks) + " primeiros foram lidos."_u);
        for (int i = 0; i < juce::jmin (chain->size(), maxBlocks); ++i)
        {
            auto* o = chain->getReference (i).getDynamicObject();
            if (o == nullptr || ! o->getProperty ("type").isString())
            {
                warnings.add ("Bloco "_u + juce::String (i + 1) + " ignorado: sem tipo."_u);
                continue;
            }

            Block b;
            b.type = o->getProperty ("type").toString();
            if (const auto id = o->getProperty ("id"); id.isString()) b.id = id.toString();
            if (const auto bypass = o->getProperty ("bypass"); bypass.isBool()) b.bypass = (bool) bypass;
            if (auto* params = o->getProperty ("params").getDynamicObject())
                for (const auto& nv : params->getProperties())
                    if (isNumber (nv.value) && (int) b.params.size() < maxParamsPerBlock)
                        b.params.emplace_back (nv.name.toString(), (double) nv.value);
            b.file = fileFromVar (o->getProperty ("file"));
            p.chain.push_back (std::move (b));
        }

        if (p.version < 2)
            migrateV1toV2 (p);
        out = std::move (p);
        return juce::Result::ok();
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
            values[id] = param->getDoubleAttribute ("value");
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
        out = std::move (p);
        return true;
    }
}
