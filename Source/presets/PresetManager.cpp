#include "PresetManager.h"
#include "ui/Preferences.h"

namespace
{
    constexpr auto libraryKey = "libraryFolder";

    juce::String slashes (juce::String s) { return s.replaceCharacter ('\\', '/'); }

    juce::File absoluteOrEmpty (const juce::String& path)
    {
        return juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();   // File("relativo") é erro no JUCE
    }
}

juce::File PresetManager::defaultLibraryFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Timbrex").getChildFile ("Biblioteca");
}

juce::File PresetManager::getLibraryFolder() const
{
    const auto path = ui::Preferences::get (libraryKey);
    return path.isEmpty() ? defaultLibraryFolder() : absoluteOrEmpty (path);
}

void PresetManager::setLibraryFolder (const juce::File& folder)
{
    ui::Preferences::set (libraryKey, folder.getFullPathName());
}

preset::FileRef PresetManager::makeRef (const juce::File& f) const
{
    return makeRef (f, getLibraryFolder());
}

preset::FileRef PresetManager::makeRef (const juce::File& f, const juce::File& lib) const
{
    preset::FileRef ref;
    ref.absolute = slashes (f.getFullPathName());
    if (lib != juce::File() && f.isAChildOf (lib))
        ref.library = slashes (f.getRelativePathFrom (lib));
    return ref;
}

juce::File PresetManager::resolve (const preset::FileRef& ref, const juce::File& presetFolder) const
{
    if (const auto lib = getLibraryFolder(); ref.library.isNotEmpty() && lib != juce::File())
        if (const auto f = lib.getChildFile (ref.library); f.existsAsFile() && f.isAChildOf (lib))
            return f;

    if (const auto f = absoluteOrEmpty (ref.absolute); f != juce::File() && f.existsAsFile())
        return f;

    if (presetFolder != juce::File())   // preset compartilhado junto com a captura
        if (const auto name = slashes (ref.absolute.isNotEmpty() ? ref.absolute : ref.library).fromLastOccurrenceOf ("/", false, false);
            name.isNotEmpty())
            if (const auto f = presetFolder.getChildFile (name); f.existsAsFile())
                return f;

    return {};
}

juce::File PresetManager::referencedFile (const preset::FileRef& ref) const
{
    if (const auto f = absoluteOrEmpty (ref.absolute); f != juce::File())
        return f;
    const auto lib = getLibraryFolder();
    return ref.library.isEmpty() || lib == juce::File() ? juce::File() : lib.getChildFile (ref.library);
}
