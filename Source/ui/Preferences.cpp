#include "Preferences.h"

namespace ui::Preferences
{

namespace
{
    juce::File& override()
    {
        static juce::File f;
        return f;
    }

    std::unique_ptr<juce::PropertiesFile> open()
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "Timbrex";
        o.filenameSuffix = ".ui.settings";
        o.osxLibrarySubFolder = "Application Support";
        o.storageFormat = juce::PropertiesFile::storeAsXML;
        return override() == juce::File() ? std::make_unique<juce::PropertiesFile> (o)
                                          : std::make_unique<juce::PropertiesFile> (override(), o);
    }
}

void useFile (const juce::File& f) { override() = f; }
juce::File getFile()               { return open()->getFile(); }

juce::String get (const juce::String& key, const juce::String& fallback)
{
    return open()->getValue (key, fallback);
}

void set (const juce::String& key, const juce::String& value)
{
    auto file = open();
    file->setValue (key, value);
    file->saveIfNeeded();
}

float getUiScale()
{
    const auto text = get ("uiScale");
    const float v = text.getFloatValue();
    return text.isNotEmpty() && v >= minScale && v <= maxScale ? v : 1.0f;
}

void setUiScale (float s)               { set ("uiScale", juce::String (juce::jlimit (minScale, maxScale, s))); }
bool isOnboardingDone()                 { return get ("onboardingDone") == "1"; }
void setOnboardingDone (bool done)      { set ("onboardingDone", done ? "1" : "0"); }
bool getReducedMotion()                 { return get ("reducedMotion") == "1"; }
void setReducedMotion (bool on)         { set ("reducedMotion", on ? "1" : "0"); }
bool getBlockOverload()                 { return get ("blockOverload") == "1"; }
void setBlockOverload (bool on)         { set ("blockOverload", on ? "1" : "0"); }

bool getUpdateChecks()                  { return get ("updateChecks") != "0"; }
void setUpdateChecks (bool on)          { set ("updateChecks", on ? "1" : "0"); }
juce::int64 getLastUpdateCheck()        { return get ("lastUpdateCheck").getLargeIntValue(); }
void setLastUpdateCheck (juce::int64 t) { set ("lastUpdateCheck", juce::String (t)); }
juce::String getUpdateFound()           { return get ("updateFound"); }
void setUpdateFound (const juce::String& version) { set ("updateFound", version); }

} // namespace ui::Preferences
