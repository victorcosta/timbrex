#include "PresetSession.h"

#include <BinaryData.h>

#include "Preferences.h"
#include "Text.h"

namespace ui
{

namespace
{
    // `key` identifica o preset excluído nas preferências: não pode mudar depois de publicada, nem ser reaproveitada.
    struct Resource { const char* key; const char* data; int size; };

    // Resources/presets/*.timbrex, na ordem em que aparecem
    const Resource factoryResources[] = {
        { "limpo",    BinaryData::limpo_timbrex,    BinaryData::limpo_timbrexSize },
        { "crunch",   BinaryData::crunch_timbrex,   BinaryData::crunch_timbrexSize },
        { "highgain", BinaryData::highgain_timbrex, BinaryData::highgain_timbrexSize },
        { "ambiente", BinaryData::ambiente_timbrex, BinaryData::ambiente_timbrexSize },
        { "solo",     BinaryData::solo_timbrex,     BinaryData::solo_timbrexSize },
    };

    // chaves excluídas, separadas por espaço; as que este app não conhece são ignoradas e preservadas
    constexpr auto hiddenKey = "hiddenFactoryPresets";

    juce::StringArray hiddenFactory() { return juce::StringArray::fromTokens (Preferences::get (hiddenKey), false); }

    /** O preset sem o nome, para comparar com o de agora depois de ele virar "Untitled". */
    juce::String unnamed (const juce::String& json)
    {
        preset::Preset p;
        juce::StringArray warnings;
        if (preset::fromJson (json, p, warnings).failed())
            return json;
        p.name = {};
        return preset::toJson (p);
    }

    juce::String factoryJson (int index)
    {
        const auto& r = factoryResources[(size_t) index];
        return juce::String::fromUTF8 (r.data, r.size);
    }

    /** O de fábrica não traz `global`: entra o ganho e o volume de agora, para o preset não desfazer a calibração da entrada. */
    juce::String withCurrentGlobal (const juce::String& json, TimbrexProcessor& processor)
    {
        auto parsed = juce::JSON::parse (json);
        auto* root = parsed.getDynamicObject();
        if (root == nullptr)
            return json;

        auto* global = new juce::DynamicObject();
        for (const auto* id : { ParamIDs::inputGain, ParamIDs::outputGain })
            if (auto* p = processor.apvts.getParameter (id))
                global->setProperty (id, (double) p->convertFrom0to1 (p->getValue()));
        root->setProperty ("global", juce::var (global));
        return juce::JSON::toString (parsed);
    }

    juce::String sanitised (const juce::String& name)
    {
        return name.removeCharacters ("\\/:*?\"<>|").trim().trimCharactersAtStart (".");
    }
}

PresetSession::PresetSession (TimbrexProcessor& p) : processor (p)
{
    adopt (std::nullopt, true);
}

int PresetSession::numFactory() { return (int) std::size (factoryResources); }

PresetSession::Entry PresetSession::factoryEntry (int index)
{
    Entry e;
    e.factory = index;
    e.name = juce::JSON::parse (factoryJson (index)).getProperty ("name", {}).toString();
    return e;
}

std::vector<PresetSession::Entry> PresetSession::visibleFactory()
{
    const auto hidden = hiddenFactory();
    std::vector<Entry> out;
    for (int i = 0; i < numFactory(); ++i)
        if (! hidden.contains (factoryResources[i].key))
            out.push_back (factoryEntry (i));
    return out;
}

juce::StringArray PresetSession::factoryNames()
{
    juce::StringArray names;
    for (const auto& e : visibleFactory())
        names.add (e.name);
    return names;
}

void PresetSession::restoreFactory() { Preferences::set (hiddenKey, {}); }

juce::File PresetSession::getFolder() const { return processor.getLibraryFolder().getChildFile ("Presets"); }

const std::vector<PresetSession::Entry>& PresetSession::scan()
{
    entries = visibleFactory();

    const auto root = getFolder();
    auto files = root.findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, true, "*.timbrex");
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
               { return a.getFullPathName().compareNatural (b.getFullPathName()) < 0; });
    for (const auto& f : files)
    {
        Entry e;
        e.file = f;
        e.name = f.getFileNameWithoutExtension();
        if (f.getParentDirectory() != root)
            e.folder = f.getParentDirectory().getRelativePathFrom (root).replaceCharacter ('\\', '/');
        entries.push_back (std::move (e));
    }
    return entries;
}

juce::StringArray PresetSession::getUserFolders() const
{
    juce::StringArray out;
    const auto root = getFolder();
    for (const auto& d : root.findChildFiles (juce::File::findDirectories | juce::File::ignoreHiddenFiles, true))
        out.add (d.getRelativePathFrom (root).replaceCharacter ('\\', '/'));
    out.sortNatural();
    return out;
}

juce::String PresetSession::getName() const
{
    const auto n = processor.getPresetName();
    return n.isEmpty() ? juce::String::fromUTF8 (untitled) : n;
}

void PresetSession::adopt (const std::optional<Entry>& e, bool resetSlots)
{
    current = e;
    baseline = processor.getPresetJsonInSceneA();
    if (resetSlots)
    {
        const auto json = processor.getPresetJson();
        slots = { json, json };
        slot = 0;
    }
}

preset::LoadResult PresetSession::load (const Entry& e)
{
    const auto result = e.isFactory() ? processor.loadPresetJson (withCurrentGlobal (factoryJson (e.factory), processor))
                                      : processor.loadPreset (e.file);
    if (result.ok)
        adopt (e, true);
    return result;
}

void PresetSession::newPreset()
{
    processor.newPreset ([weak = juce::WeakReference<PresetSession> (this), was = current, wasBaseline = baseline, wasSlots = slots, wasSlot = slot] (bool isNew)
    {
        auto* self = weak.get();
        if (self == nullptr)
            return;
        if (isNew)
            return self->adopt (std::nullopt, true);
        self->current = was;
        self->baseline = wasBaseline;
        self->slots = wasSlots;
        self->slot = wasSlot;
        if (was && ! (was->isFactory() ? ! hiddenFactory().contains (factoryResources[was->factory].key) : was->file.existsAsFile()))
            self->untitle();   // foi excluído depois do preset novo
    });
}

// ---------------------------------------------------------------------------
bool PresetSession::isOpen (const Entry& e) const
{
    return current ? current->sameAs (e) : processor.getPresetName() == e.name;
}

void PresetSession::untitle()
{
    const bool modified = isModified();
    current.reset();
    processor.setPresetName ({});
    baseline = modified ? unnamed (baseline) : processor.getPresetJsonInSceneA();
}

juce::String PresetSession::remove (const Entry& e)
{
    const bool open = isOpen (e);
    if (e.isFactory())
    {
        const juce::String key (factoryResources[e.factory].key);
        auto hidden = hiddenFactory();
        hidden.addIfNotAlreadyThere (key);
        Preferences::set (hiddenKey, hidden.joinIntoString (" "));
        if (! hiddenFactory().contains (key))
            return "Couldn't save the preferences. The preset was not deleted.";
    }
    else if (e.file.exists() && ! moveToTrash (e.file))   // sem plano B de apagar de vez
        return "Couldn't move " + e.file.getFileName() + " to the Trash. The preset was not deleted.";

    if (open)
        untitle();
    scan();
    return {};
}

std::optional<PresetSession::Entry> PresetSession::neighbour (int direction) const
{
    const bool anyFactory = std::any_of (entries.begin(), entries.end(), [] (const Entry& e) { return e.isFactory(); });
    const auto inGroup = [this, anyFactory] (const Entry& e)
    {
        if (! current && ! anyFactory)   // todos os de fábrica excluídos: os do usuário
            return true;
        const bool factory = ! current || current->isFactory();
        return factory ? e.isFactory() : (! e.isFactory() && e.folder == current->folder);
    };

    std::vector<const Entry*> group;
    int pos = -1;
    for (const auto& e : entries)
        if (inGroup (e))
        {
            if (current && e.sameAs (*current))
                pos = (int) group.size();
            group.push_back (&e);
        }

    const int n = (int) group.size();
    if (n == 0 || (n == 1 && pos == 0))
        return std::nullopt;
    const int next = pos < 0 ? (direction > 0 ? 0 : n - 1) : (pos + direction + n) % n;
    return *group[(size_t) next];
}

juce::File PresetSession::targetFile (const juce::String& name, const juce::String& folder) const
{
    const auto clean = sanitised (name);
    if (clean.isEmpty())
        return {};
    const auto root = getFolder();
    const auto dir = folder.isEmpty() ? root : root.getChildFile (folder);
    return dir.isAChildOf (root) || dir == root ? dir.getChildFile (clean + ".timbrex") : juce::File();
}

juce::String PresetSession::save()
{
    if (! canSaveInPlace())
        return "Name the preset to save it.";
    if (const auto error = processor.savePreset (current->file); error.isNotEmpty())
        return error;
    adopt (current, false);   // o nome do arquivo virou o nome do preset; a outra memória do A/B fica
    return {};
}

juce::String PresetSession::saveAs (const juce::String& name, const juce::String& folder)
{
    const auto file = targetFile (name, folder);
    if (file == juce::File())
        return "Name the preset to save it.";
    if (const auto error = processor.savePreset (file); error.isNotEmpty())
        return error;

    scan();
    std::optional<Entry> saved;
    for (const auto& e : entries)
        if (e.file == file)
            saved = e;
    adopt (saved, false);
    return {};
}

preset::LoadResult PresetSession::selectSlot (int newSlot)
{
    preset::LoadResult ok;
    ok.ok = true;
    newSlot = juce::jlimit (0, 1, newSlot);
    if (newSlot == slot)
        return ok;

    slots[(size_t) slot] = processor.getPresetJson();
    const auto name = processor.getPresetName();   // o nome é do preset, não da memória
    const auto result = processor.loadPresetJson (slots[(size_t) newSlot], current && ! current->isFactory() ? current->file.getParentDirectory() : juce::File(),
                                                  false);   // sem as caudas do outro lado: atrapalhariam comparar
    processor.setPresetName (name);
    if (result.ok)
        slot = newSlot;
    return result;
}

} // namespace ui
