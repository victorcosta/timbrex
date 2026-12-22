#include "PresetSession.h"

#include <BinaryData.h>

#include "Text.h"

namespace ui
{

namespace
{
    struct Resource { const char* data; int size; };

    // Resources/presets/*.timbrex, na ordem em que aparecem
    const Resource factoryResources[] = {
        { BinaryData::limpo_timbrex,    BinaryData::limpo_timbrexSize },
        { BinaryData::crunch_timbrex,   BinaryData::crunch_timbrexSize },
        { BinaryData::highgain_timbrex, BinaryData::highgain_timbrexSize },
        { BinaryData::ambiente_timbrex, BinaryData::ambiente_timbrexSize },
        { BinaryData::solo_timbrex,     BinaryData::solo_timbrexSize },
    };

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

juce::StringArray PresetSession::factoryNames()
{
    juce::StringArray names;
    for (int i = 0; i < numFactory(); ++i)
        names.add (factoryEntry (i).name);
    return names;
}

juce::File PresetSession::getFolder() const { return processor.getLibraryFolder().getChildFile ("Presets"); }

const std::vector<PresetSession::Entry>& PresetSession::scan()
{
    entries.clear();
    for (int i = 0; i < numFactory(); ++i)
        entries.push_back (factoryEntry (i));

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
    baseline = processor.getPresetJson();
    if (resetSlots)
    {
        slots = { baseline, baseline };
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
    });
}

std::optional<PresetSession::Entry> PresetSession::neighbour (int direction) const
{
    const auto inGroup = [this] (const Entry& e)
    {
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
    const auto result = processor.loadPresetJson (slots[(size_t) newSlot], current && ! current->isFactory() ? current->file.getParentDirectory() : juce::File());
    processor.setPresetName (name);
    if (result.ok)
        slot = newSlot;
    return result;
}

} // namespace ui
