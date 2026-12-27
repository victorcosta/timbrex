#include "UpdateCheck.h"

#include "Text.h"

namespace update
{

namespace
{
    constexpr int maxBytes = 1024 * 1024, maxNotes = 6000, maxBrackets = 1000;

    juce::String& addressOverride()
    {
        static juce::String address;
        return address;
    }

    /** O Markdown das notas em texto simples: sem marcas de título, ênfase e código, com o texto dos links e "•" nas listas. */
    juce::String plainNotes (const juce::String& markdown)
    {
        juce::StringArray lines;
        lines.addLines (markdown.substring (0, maxNotes));
        for (auto& line : lines)
        {
            line = line.trimEnd();
            const auto text = line.trimStart();
            if (text.startsWithChar ('#'))
                line = text.trimCharactersAtStart ("#").trimStart();
            else if (text.startsWith ("- ") || text.startsWith ("* "))
                line = "•"_u + text.substring (1);
            for (int open = line.indexOf ("["); open >= 0; open = line.indexOf (open + 1, "["))   // [texto](endereço)
            {
                const int middle = line.indexOf (open, "]"), close = middle < 0 || line[middle + 1] != '(' ? -1 : line.indexOf (middle, ")");
                if (close > 0)
                    line = line.substring (0, open) + line.substring (open + 1, middle) + line.substring (close + 1);
            }
            line = line.replace ("**", "").removeCharacters ("`");
        }
        return lines.joinIntoString ("\n").trim();
    }

    /** O parser do JUCE é recursivo: milhares de níveis estourariam a pilha da thread. */
    juce::var parseJson (const juce::String& text)
    {
        int brackets = 0;
        for (auto c = text.getCharPointer(); ! c.isEmpty(); ++c)
            if ((*c == '[' || *c == '{') && ++brackets > maxBrackets)
                return {};
        return juce::JSON::parse (text);
    }
}

std::optional<Version> Version::parse (const juce::String& text)
{
    const auto parts = juce::StringArray::fromTokens (text.startsWithChar ('v') ? text.substring (1) : text, ".", {});
    if (parts.size() != 3)
        return {};
    for (const auto& part : parts)
        if (part.isEmpty() || part.length() > 6 || ! part.containsOnly ("0123456789"))
            return {};
    return Version { parts[0].getIntValue(), parts[1].getIntValue(), parts[2].getIntValue() };
}

void useAddress (const juce::String& address) { addressOverride() = address; }

Version installed() { return Version::parse (JucePlugin_VersionString).value_or (Version()); }

juce::String Result::message() const
{
    switch (state)
    {
        case State::upToDate:  return "You're up to date";
        case State::available: return "Version " + latest.toString() + " is available";
        case State::noRelease: return "No released version yet";
        case State::offline:   return "Couldn't check for updates. Check your internet connection.";
        case State::limited:   return "GitHub is limiting requests. Try again later.";
        case State::failed:    break;
    }
    return "Couldn't check for updates. Try again later.";
}

juce::String Result::page() const
{
    return state == State::available ? juce::String (releasesPage) + "/tag/v" + latest.toString() : juce::String (releasesPage);
}

Result read (int status, const juce::String& body, const Version& mine)
{
    using State = Result::State;
    if (status == 0)
        return { State::offline, {}, {} };
    if (status == 404)
        return { State::noRelease, {}, {} };
    if (status == 403 || status == 429)
        return { State::limited, {}, {} };

    const auto json = status == 200 ? parseJson (body) : juce::var();
    const auto latest = Version::parse (json["tag_name"].toString());
    if (! latest)
        return { State::failed, {}, {} };
    if (*latest <= mine)
        return { State::upToDate, *latest, {} };
    return { State::available, *latest, plainNotes (json["body"].toString()) };
}

bool isDue (juce::int64 now, juce::int64 last)
{
    constexpr juce::int64 day = 24 * 60 * 60 * 1000;
    return last > now || now - last >= day;
}

// ---------------------------------------------------------------------------
Checker::Checker (int timeoutMs) : juce::Thread ("Timbrex update check"), timeout (timeoutMs) {}

Checker::~Checker()
{
    stopTimer();
    signalThreadShouldExit();
    if (stream != nullptr)
        do   // solta a conexão em andamento; de novo, porque no macOS o cancel() se perde se chega antes de ela começar
            stream->cancel();
        while (! waitForThreadToExit (10));
    cancelPendingUpdate();
}

void Checker::start()
{
    if (busy)
        return;
    busy = true;
    stopThread (-1);   // a anterior já entregou o resultado
    stream = std::make_unique<juce::WebInputStream> (juce::URL (addressOverride().isEmpty() ? juce::String (latestRelease) : addressOverride()), false);
    // Accept-Language fixo: sem ele o macOS mandaria o idioma do sistema.
    stream->withExtraHeaders ("User-Agent: Timbrex\r\nAccept: application/vnd.github+json\r\nAccept-Language: en")
           .withConnectionTimeout (timeout);
    startThread();
    startTimer (timeout);
}

void Checker::timerCallback()
{
    stream->cancel();   // o tempo limite da conexão só conta silêncio: uma resposta em conta-gotas não acabaria
    startTimer (100);   // de novo, até ela acabar
}

void Checker::run()
{
    int status = 0;
    juce::MemoryOutputStream body;
    if (stream->connect (nullptr))
    {
        status = stream->getStatusCode();
        char part[8192];
        while (! threadShouldExit() && ! stream->isExhausted())
        {
            const int n = stream->read (part, (int) sizeof (part));
            if (n <= 0)
                break;
            body.write (part, (size_t) n);
            if (body.getDataSize() > (size_t) maxBytes)
            {
                body.reset();   // grande demais: não é a resposta esperada
                break;
            }
        }
    }
    if (threadShouldExit())
        return;
    result = read (status, body.toUTF8(), installed());
    triggerAsyncUpdate();
}

void Checker::handleAsyncUpdate()
{
    stopTimer();
    busy = false;
    if (onResult)
        onResult (result);
}

} // namespace update
