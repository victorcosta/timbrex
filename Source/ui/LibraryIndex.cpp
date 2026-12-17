#include "LibraryIndex.h"

#include "Preferences.h"
#include "Text.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace ui
{

namespace
{
    constexpr auto favoritesKey = "libraryFavorites";
    constexpr int maxFiles = 20000;  // todos os arquivos vistos contam: pasta errada (a pasta pessoal) não varre o disco inteiro

    bool isCaptureFile (const juce::File& f) { return f.hasFileExtension ("nam"); }
    bool isIrFile (const juce::File& f)      { return f.hasFileExtension ("wav;aif;aiff"); }

    juce::String sampleRateText (double sr)
    {
        if (sr <= 0.0)
            return {};
        const auto khz = sr / 1000.0;
        return (std::abs (khz - std::round (khz)) < 0.05 ? juce::String (juce::roundToInt (khz)) : juce::String (khz, 1).replaceCharacter ('.', ',')) + " kHz";
    }

    // "Marshall" + "Marshall JCM800" -> "Marshall JCM800"; "Fender" + "Deluxe" -> "Fender Deluxe"
    juce::String gearText (const juce::var& meta)
    {
        const auto make = meta.getProperty ("gear_make", {}).toString().trim(), model = meta.getProperty ("gear_model", {}).toString().trim();
        if (model.isEmpty()) return make;
        if (make.isEmpty() || model.containsIgnoreCase (make)) return model;
        return make + " " + model;
    }

    juce::String toneText (const juce::String& tone)
    {
        if (tone == "hi_gain") return "high gain";
        if (tone == "clean")   return "limpo";
        return tone.replaceCharacter ('_', ' ');
    }

    std::optional<LibraryItem> readCapture (const juce::File& file)
    {
        const auto json = juce::JSON::parse (file);
        if (! json.isObject() || ! json.hasProperty ("architecture"))
            return std::nullopt;

        LibraryItem item;
        item.file = file;
        item.kind = LibraryItem::Kind::capture;
        const auto meta = json.getProperty ("metadata", {});
        const auto name = meta.getProperty ("name", {}).toString().trim();
        item.name = name.isNotEmpty() ? name : file.getFileNameWithoutExtension();

        // shortcut: A2 = SlimmableContainer (o formato das capturas A2 do TONE3000) e A1 = WaveNet; o NAM Core tem um
        // detector exato (a2_fast::is_a2_shape), mas só com NAM_ENABLE_A2_FAST. Trocar por ele se surgir A2 em outro formato.
        const auto arch = json.getProperty ("architecture", {}).toString();
        item.badge = arch == "SlimmableContainer" ? "A2" : arch == "WaveNet" ? "A1" : arch;

        juce::StringArray parts;
        parts.add (gearText (meta));
        parts.add (toneText (meta.getProperty ("tone_type", {}).toString().trim()));
        parts.add (sampleRateText ((double) json.getProperty ("sample_rate", 0.0)));
        parts.removeEmptyStrings();
        item.detail = parts.joinIntoString (" · "_u);
        return item;
    }

    std::optional<LibraryItem> readIr (const juce::File& file)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr || reader->sampleRate <= 0.0)
            return std::nullopt;

        LibraryItem item;
        item.file = file;
        item.kind = LibraryItem::Kind::ir;
        item.name = file.getFileNameWithoutExtension();
        item.badge = "IR";
        item.detail = juce::String (juce::roundToInt (1000.0 * (double) reader->lengthInSamples / reader->sampleRate)) + " ms · "_u
                    + sampleRateText (reader->sampleRate);
        return item;
    }
}

std::optional<LibraryItem> readLibraryItem (const juce::File& file)
{
    if (! file.existsAsFile())
        return std::nullopt;
    if (isCaptureFile (file)) return readCapture (file);
    if (isIrFile (file))      return readIr (file);
    return std::nullopt;
}

bool matchesSearch (const LibraryItem& item, const juce::String& query)
{
    const auto haystack = item.name + " " + item.detail + " " + item.badge + " " + item.file.getFileNameWithoutExtension();
    for (const auto& word : juce::StringArray::fromTokens (query, true))
        if (word.isNotEmpty() && ! haystack.containsIgnoreCase (word))
            return false;
    return true;
}

// ---------------------------------------------------------------------------
namespace
{
    // Cache de metadados do processo inteiro: reabrir a janela do plugin (ou abrir outra instância) não relê os .nam.
    struct Cached { juce::Time modified; juce::int64 size = 0; std::optional<LibraryItem> item; };
    juce::CriticalSection& cacheLock()                { static juce::CriticalSection c; return c; }
    std::map<juce::String, Cached>& sharedCache()     { static std::map<juce::String, Cached> m; return m; }

    std::set<juce::String> readFavorites()
    {
        std::set<juce::String> set;
        for (const auto& path : juce::StringArray::fromLines (Preferences::get (favoritesKey)))
            if (path.isNotEmpty())
                set.insert (path);
        return set;
    }
}

LibraryIndex::LibraryIndex() : juce::Thread ("Timbrex library"), favorites (readFavorites()) {}

LibraryIndex::~LibraryIndex()
{
    stopThread (4000);   // só aqui se espera: a varredura confere o pedido de saída entre arquivos
}

void LibraryIndex::rescan (const juce::File& newFolder)
{
    bool start = false;
    {
        const juce::ScopedLock sl (lock);
        folder = newFolder;
        ++generation;            // a varredura em andamento vê, abandona e recomeça sozinha (sem travar a interface)
        start = ! running;
        running = true;
    }
    if (start)
    {
        stopThread (500);        // no máximo a thread que acabou de terminar ainda saindo
        startThread (juce::Thread::Priority::background);
    }
}

bool LibraryIndex::isScanning() const
{
    const juce::ScopedLock sl (lock);
    return running;
}

juce::File LibraryIndex::getFolder() const
{
    const juce::ScopedLock sl (lock);
    return folder;
}

std::vector<LibraryItem> LibraryIndex::getItems (LibraryItem::Kind kind) const
{
    const juce::ScopedLock sl (lock);
    std::vector<LibraryItem> out;
    for (const auto& item : items)
        if (item.kind == kind)
            out.push_back (item);
    return out;
}

bool LibraryIndex::isFavorite (const juce::File& file) const
{
    return favorites.count (file.getFullPathName()) > 0;
}

void LibraryIndex::setFavorite (const juce::File& file, bool favorite)
{
    favorites = readFavorites();   // outra janela do Timbrex pode ter marcado desde a última leitura
    if (favorite) favorites.insert (file.getFullPathName());
    else          favorites.erase (file.getFullPathName());

    juce::StringArray lines;
    for (const auto& path : favorites)
        lines.add (path);
    Preferences::set (favoritesKey, lines.joinIntoString ("\n"));
}

void LibraryIndex::run()
{
    for (;;)
    {
        int gen = 0;
        juce::File root;
        {
            const juce::ScopedLock sl (lock);
            gen = generation;
            root = folder;
        }

        std::vector<LibraryItem> found;
        int seen = 0;
        if (root.isDirectory())
            for (const auto& entry : juce::RangedDirectoryIterator (root, true, "*", juce::File::findFiles, juce::File::FollowSymlinks::noCycles))
            {
                if (threadShouldExit() || generation != gen || ++seen > maxFiles)
                    break;

                const auto file = entry.getFile();
                if (! isCaptureFile (file) && ! isIrFile (file))
                    continue;

                const auto key = file.getFullPathName();
                std::optional<LibraryItem> item;
                bool fresh = false;
                {
                    const juce::ScopedLock sl (cacheLock());
                    const auto it = sharedCache().find (key);
                    fresh = it != sharedCache().end() && it->second.modified == entry.getModificationTime() && it->second.size == entry.getFileSize();
                    if (fresh)
                        item = it->second.item;
                }
                if (! fresh)
                {
                    item = readLibraryItem (file);   // fora da trava: pode levar dezenas de ms
                    const juce::ScopedLock sl (cacheLock());
                    sharedCache()[key] = { entry.getModificationTime(), entry.getFileSize(), item };
                }
                if (item)
                    found.push_back (*item);
            }

        std::sort (found.begin(), found.end(), [] (const LibraryItem& a, const LibraryItem& b)
        {
            const int c = a.name.compareNatural (b.name);
            return c != 0 ? c < 0 : a.file.getFullPathName() < b.file.getFullPathName();
        });

        {
            const juce::ScopedLock sl (lock);
            if (threadShouldExit())
            {
                running = false;
                return;
            }
            if (generation != gen)
                continue;   // pediram outra pasta (ou de novo) no meio: recomeça com o pedido mais novo
            items = std::move (found);
            running = false;
        }
        sendChangeMessage();   // assíncrono: os ouvintes recebem na thread da interface
        return;
    }
}

} // namespace ui
