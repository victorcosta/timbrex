#include "PathEdit.h"

#include "BlockTypes.h"

namespace path
{

juce::String nameOf (const juce::String& id);

namespace
{
    using Lists = std::array<juce::StringArray, 4>;   // por ChainModel::Segment

    bool isAny (const juce::String& type, std::initializer_list<const char*> types)
    {
        return std::any_of (types.begin(), types.end(), [&] (const char* t) { return type == t; });
    }

    Lists listsOf (const ChainModel& m)
    {
        Lists lists;
        for (int s = 0; s < 4; ++s)
            lists[(size_t) s] = m.segment (s);
        return lists;
    }

    float normalised (const State& state, const juce::String& suffix, float real)
    {
        return state.getParameter (juce::String (mixId) + "." + suffix)->convertTo0to1 (real);
    }

    /** Em todas as cenas que têm ajustes próprios. */
    template <typename Fn> void eachScene (Scenes& scenes, Fn&& fn) { for (auto& s : scenes.own) if (s) fn (*s); }
    template <typename Fn> bool inEveryScene (const Scenes& scenes, Fn&& fn)
    {
        return std::all_of (scenes.own.begin(), scenes.own.end(), [&] (const auto& s) { return ! s || fn (*s); });
    }

    float valueOf (const SceneValues& values, const juce::String& id, float missing = 0.0f)
    {
        const auto it = values.find (id);
        return it != values.end() ? it->second : missing;
    }

    void setPans (Scenes& scenes, const State& state, float a, float b)
    {
        eachScene (scenes, [&] (SceneValues& s)
        {
            s[juce::String (mixId) + ".pana"] = normalised (state, "pana", a);
            s[juce::String (mixId) + ".panb"] = normalised (state, "panb", b);
        });
    }

    bool pansAre (const Scenes& scenes, const State& state, float a, float b)
    {
        return inEveryScene (scenes, [&] (const SceneValues& s)
        {
            return juce::approximatelyEqual (valueOf (s, juce::String (mixId) + ".pana"), normalised (state, "pana", a))
                   && juce::approximatelyEqual (valueOf (s, juce::String (mixId) + ".panb"), normalised (state, "panb", b));
        });
    }

    /** A união entra nas cenas com os valores de fábrica. */
    void addMixValues (Scenes& scenes, const State& state)
    {
        eachScene (scenes, [&] (SceneValues& s)
        {
            for (const auto* suffix : { "levela", "pana", "levelb", "panb", "invertb", "delaya", "delayb" })
                s[juce::String (mixId) + "." + suffix] = state.getParameter (juce::String (mixId) + "." + suffix)->getDefaultValue();
        });
    }

    bool isAutomated (const ChainLayout& layout, const State& state, int currentScene, const juce::String& id)
    {
        for (const auto& [key, value] : layout.scenes.values (currentScene))
            if (key.startsWith (id + ".") && std::abs (state.getParameter (key)->getValue() - value) > 1.0e-5f)
                return true;
        return false;
    }

    bool mixIsNeutral (const ChainLayout& layout, const State& state)
    {
        for (const auto* suffix : { "levela", "levelb", "invertb", "delaya", "delayb" })
        {
            const auto id = juce::String (mixId) + "." + suffix;
            const auto defaultValue = state.getParameter (id)->getDefaultValue();
            if (! juce::approximatelyEqual (state.getParameter (id)->getValue(), defaultValue)
                || ! inEveryScene (layout.scenes, [&] (const SceneValues& s) { return juce::approximatelyEqual (valueOf (s, id, defaultValue), defaultValue); }))
                return false;
        }
        if (! layout.model.split || ! layout.model.split->joined)
            return true;   // sem Mix, A em L e B em R são a própria topologia, não ajustes que se perdem
        for (const auto* suffix : { "pana", "panb" })
        {
            const auto id = juce::String (mixId) + "." + suffix;
            const auto defaultValue = state.getParameter (id)->getDefaultValue();
            if (! juce::approximatelyEqual (state.getParameter (id)->getValue(), defaultValue)
                || ! inEveryScene (layout.scenes, [&] (const SceneValues& s) { return juce::approximatelyEqual (valueOf (s, id, defaultValue), defaultValue); }))
                return false;
        }
        return true;
    }

    void warnMixRemoval (PathEdit& e, const State& state)
    {
        if (e.before.model.split && ! mixIsNeutral (e.before, state))
        {
            e.title = "Remove the paths and their Mix settings?";
            e.question.addIfNotAlreadyThere ("Mix settings in one or more scenes, or live host automation, will be removed.");
            e.action = "Remove Paths";
        }
    }

    /** Uma segunda instância com os ajustes de cada cena e o mesmo arquivo. Vazio = sem vaga do tipo. */
    juce::String copyBlock (PathEdit& e, const State& state, int currentScene, const juce::String& id)
    {
        if (const auto file = e.after.files.find (id); file != e.after.files.end() && file->second.file != juce::File() && ! file->second.file.existsAsFile())
        {
            e.blocked = nameOf (id) + " uses a file that isn't on disk.";
            return {};
        }
        const auto* type = findBlockType (preset::typeOf (id));
        const auto copy = type != nullptr ? e.after.model.freeId (type->id, type->maxInstances) : juce::String();
        if (copy.isEmpty())
            return {};
        eachScene (e.after.scenes, [&] (SceneValues& s)
        {
            SceneValues copied;
            for (const auto& [key, value] : s)
                if (key.startsWith (id + "."))
                    copied[copy + key.substring (id.length())] = value;
            s.merge (copied);
        });
        if (const auto file = e.after.files.find (id); file != e.after.files.end())
            e.after.files[copy] = file->second;
        e.after.model.order.add (copy);   // ocupa a vaga; assign() refaz a ordem
        e.copies[copy] = id;
        if (isAutomated (e.before, state, currentScene, id))
        {
            if (e.title.isEmpty()) e.title = "Copy " + nameOf (id) + " to both paths?";
            e.question.addIfNotAlreadyThere ("Your host is automating " + nameOf (id) + ". The copy uses the saved Scene " + juce::String::charToString ((juce::juce_wchar) ('A' + currentScene)) + " settings.");
            if (e.action.isEmpty()) e.action = "Copy to Both Paths";
        }
        return copy;
    }

    void deleteBlock (PathEdit& e, const juce::String& id)
    {
        e.after.scenes.removeBlock (id);
        e.after.files.erase (id);
        e.copies.erase (id);
    }

    /** Refaz a ordem. Os dois caminhos vazios: a divisão some. */
    void assign (PathEdit& e, const Lists& lists, bool joined, const State& state)
    {
        const bool paths = ! lists[ChainModel::pathA].isEmpty() || ! lists[ChainModel::pathB].isEmpty();
        if (! paths)
            warnMixRemoval (e, state);
        e.after.model.assign (lists[0], lists[1], lists[2], lists[3], paths, joined);
        if (! paths)
            e.after.scenes.removeBlock (mixId);
    }

    PathEdit start (const ChainLayout& now) { PathEdit e; e.before = e.after = now; return e; }

    juce::String allInUse (const juce::String& id)
    {
        const auto* type = findBlockType (preset::typeOf (id));
        return "All " + juce::String (type->maxInstances) + " " + juce::String::fromUTF8 (type->displayName) + " blocks are in use. Delete one, or drag this card into a path.";
    }

    // --- As condições para mover um ponto (ADR-011 §4b). Fora destas listas, o app pergunta. ---

    /** Linear e igual em cada lado: tanto faz antes ou depois da união, com qualquer Level, Pan e polaridade. */
    bool isLinearPerSide (const Scenes& scenes, const juce::String& id)
    {
        const auto type = preset::typeOf (id);
        return isAny (type, { "eq", "delay", "tremolo" })
               || (type == "wah" && inEveryScene (scenes, [&] (const SceneValues& s) { return valueOf (s, id + ".mode") < 0.25f; }));   // o Wah automático segue o volume da entrada
    }
    /** Linear, mas soma ou mistura L e R: só com os dois Pans no centro. */
    bool isLinearAcrossSides (const juce::String& type) { return isAny (type, { "cab", "dreamercab", "vocarecab", "albuscab", "dualdelay", "room", "hall", "plate", "spring", "cloud", "chorus", "phaser", "rotary" }); }
    bool tracksPitch (const juce::String& type)         { return isAny (type, { "pitch", "octaver" }); }

    /** Sem oscilação nem sorteio próprios: o estado antigo se perde, e dois blocos iguais acabam iguais. */
    bool settles (const Scenes& scenes, const juce::String& id)
    {
        const auto type = preset::typeOf (id);
        if (type == "delay")   // a modulação tem fase própria
            return inEveryScene (scenes, [&] (const SceneValues& s) { return valueOf (s, id + ".moddepth") <= 0.0f; });
        return isAny (type, { "gate", "amp", "cab", "compressor", "eq", "wah", "greendrive", "bbdrive", "centauro", "odc", "rato", "yellowdist", "cruncher", "bigfuzz", "boost", "dreamer", "dreamercab", "vocare", "vocarecab", "albus", "albuscab",
                              "dualdelay", "spring" });
    }
    /** A cópia continua de onde o original está, ou os dois recomeçam juntos. Room e Cloud têm sorteio próprio; Pitch e Octaver não se copiam no áudio. */
    bool copiesExactly (const Scenes& scenes, const juce::String& id)
    {
        return settles (scenes, id) || isAny (preset::typeOf (id), { "delay", "hall", "plate", "chorus", "phaser", "tremolo", "rotary" });
    }

    /** Um Haas só pode ficar no mesmo ponto relativo aos blocos, ou mover o Mix muda o som. */
    bool hasPathDelay (const ChainLayout& l, const State& state)
    {
        for (const auto* suffix : { "delaya", "delayb" })
        {
            const auto id = juce::String (mixId) + "." + suffix;
            if (state.getParameter (id)->convertFrom0to1 (state.getParameter (id)->getValue()) > 0.0001f
                || ! inEveryScene (l.scenes, [&] (const SceneValues& s) { return state.getParameter (id)->convertFrom0to1 (valueOf (s, id, state.getParameter (id)->getDefaultValue())) <= 0.0001f; }))
                return true;
        }
        return false;
    }

    /** O que muda ao trocar um bloco depois da união por um em cada caminho (ou o contrário). Vazio = nada. */
    juce::String changeAcrossMix (const ChainLayout& l, const State& state, const juce::String& id)
    {
        if (hasPathDelay (l, state))
            return "Path delays change the signal before the Mix, so moving it changes the sound.";
        const auto type = preset::typeOf (id), name = nameOf (id);
        if (isLinearPerSide (l.scenes, id))
            return {};
        if (isAny (type, { "room", "cloud" }))
            return "Each " + name + " moves in its own random way: two of them sound different than one.";
        const auto livePan = [&] (const char* suffix) { return state.getParameter (juce::String (mixId) + suffix)->getValue(); };
        if (isLinearAcrossSides (type))
            return pansAre (l.scenes, state, 0.0f, 0.0f) && juce::approximatelyEqual (livePan (".pana"), normalised (state, "pana", 0.0f)) && juce::approximatelyEqual (livePan (".panb"), normalised (state, "panb", 0.0f))
                       ? juce::String()
                       : name + " mixes left and right, and the paths are panned: it sounds different in each path than after the Mix.";
        if (tracksPitch (type))
            return name + " follows the pitch of what it hears: in each path it sounds different than after the Mix.";
        return name + " reacts to the level it gets: in each path it sounds different than after the Mix.";
    }

    /** Se os dois podem virar um: vazio = iguais em tudo o que se guarda. */
    juce::String difference (const ChainLayout& l, const State& state, int currentScene, const juce::String& a, const juce::String& b)
    {
        const auto fileOf = [&] (const juce::String& id) { const auto f = l.files.find (id); return f != l.files.end() ? f->second : BlockFile(); };
        const auto both = nameOf (a) + " and " + nameOf (b);
        if (! (fileOf (a) == fileOf (b)))
            return both + " use different files.";
        for (int scene = 0; scene < Scenes::count; ++scene)
            for (const auto& [key, value] : l.scenes.values (scene))
                if (key.startsWith (a + ".") && ! juce::approximatelyEqual (value, valueOf (l.scenes.values (scene), b + key.substring (a.length()), -1.0f)))
                    return both + " have different settings in Scene " + juce::String::charToString ((juce::juce_wchar) ('A' + scene)) + ".";
        for (const auto& [key, value] : l.scenes.values (currentScene))   // a automação está mexendo num deles agora
            if (key.startsWith (a + ".") || key.startsWith (b + "."))
                if (std::abs (state.getParameter (key)->getValue() - value) > 1.0e-5f)
                    return "Your host is automating " + both + ".";
        return {};
    }

    /** O eco que já soa fica no lugar em que estava e, nestes movimentos, passa também pelo bloco novo. */
    juce::String ringing (const juce::String& id)
    {
        return isAny (preset::typeOf (id), { "delay", "dualdelay", "room", "hall", "plate", "spring", "cloud" }) ? " What was already ringing may repeat a little more." : "";
    }

    /** Um passo de um ponto. Devolve falso e o motivo se não dá. */
    bool step (PathEdit& e, const State& state, int currentScene, Point point, int direction)
    {
        const bool isSplit = point == Point::split, outward = isSplit ? direction < 0 : direction > 0;
        auto lists = listsOf (e.after.model);
        const bool joined = e.after.model.split->joined;
        auto& common = lists[isSplit ? ChainModel::before : ChainModel::after];
        auto &a = lists[ChainModel::pathA], &b = lists[ChainModel::pathB];
        const auto ask = [&] (const juce::String& title, const juce::String& text, const juce::String& action)
        {
            e.title = e.title.isEmpty() || e.title == title ? title : juce::String (isSplit ? "Move the Split over these blocks?" : "Move the Mix over these blocks?");
            e.question.addIfNotAlreadyThere (text);
            e.action = e.action.isEmpty() || e.action == action ? action : juce::String ("Continue");
        };

        if (outward)
        {
            if (common.isEmpty())
                return e.blocked = "There are no more blocks on that side.", false;
            const auto id = isSplit ? common[common.size() - 1] : common[0];
            const auto change = isSplit ? (copiesExactly (e.after.scenes, id) ? juce::String() : "The copy of " + nameOf (id) + " can't start exactly where the original is: the sound may change for a moment.")
                                        : changeAcrossMix (e.after, state, id);
            const auto copy = copyBlock (e, state, currentScene, id);
            if (copy.isEmpty())
                return e.blocked = e.blocked.isNotEmpty() ? e.blocked : allInUse (id), false;
            if (change.isNotEmpty())
                ask ("Copy " + nameOf (id) + " to both paths?", change, "Copy to Both Paths");
            common.removeString (id);
            if (isSplit) { a.insert (0, id); b.insert (0, copy); }
            else         { a.add (id); b.add (copy); }
            assign (e, lists, joined, state);
            e.done << (e.done.isEmpty() ? "" : " ") << nameOf (copy) << " is a copy of " << nameOf (id) << " in path B. Host automation of " << nameOf (id) << " now only affects path A." << (isSplit ? ringing (id) : juce::String());
            return true;
        }

        const auto x = isSplit ? a[0] : a[a.size() - 1], y = isSplit ? b[0] : b[b.size() - 1];
        if (x.isEmpty() && y.isEmpty())
            return e.blocked = "There are no more blocks in the paths.", false;
        if (x.isEmpty() || y.isEmpty() || preset::typeOf (x) != preset::typeOf (y))
            return e.blocked = "The paths have different blocks here. Drag the card out instead.", false;

        auto change = difference (e.after, state, currentScene, x, y);
        if (change.isEmpty() && ! settles (e.after.scenes, x))
            change = nameOf (x) + " and " + nameOf (y) + " move on their own, each at its own point: a single one sounds different.";
        if (change.isEmpty() && ! isSplit)
            change = changeAcrossMix (e.after, state, x);
        if (change.isNotEmpty())
            ask ("Join " + nameOf (x) + " and " + nameOf (y) + "?", change + " " + nameOf (x) + " stays and " + nameOf (y) + " is deleted.", "Keep " + nameOf (x));
        a.removeString (x);
        b.removeString (y);
        deleteBlock (e, y);
        if (isSplit) common.add (x);
        else         common.insert (0, x);
        assign (e, lists, joined, state);
        e.done << (e.done.isEmpty() ? "" : " ") << nameOf (x) << " now serves both paths. Host automation of " << nameOf (y) << " no longer has an effect." << (isSplit ? juce::String() : ringing (x));
        return true;
    }
}

juce::String nameOf (const juce::String& id)
{
    const auto* type = findBlockType (preset::typeOf (id));
    const auto name = type != nullptr ? juce::String::fromUTF8 (type->displayName) : preset::typeOf (id);
    const auto number = id.substring (preset::typeOf (id).length());
    return number == "1" ? name : name + " " + number;
}

PathEdit addPath (const ChainLayout& now, const State& state, const juce::String& id, int currentScene)
{
    auto e = start (now);
    const int index = now.model.order.indexOf (id);
    if (now.model.split || index < 0)
        return e.blocked = "The chain is already split.", e;
    const auto copy = copyBlock (e, state, currentScene, id);
    if (copy.isEmpty())
        return e.blocked = e.blocked.isNotEmpty() ? e.blocked : allInUse (id), e;
    addMixValues (e.after.scenes, state);
    Lists lists;
    for (int i = 0; i < now.model.order.size(); ++i)
        lists[i < index ? ChainModel::before : i == index ? ChainModel::pathA : ChainModel::after].add (now.model.order[i]);
    lists[ChainModel::pathB].add (copy);
    assign (e, lists, true, state);
    e.seamless = true;
    if (! copiesExactly (now.scenes, id))
        e.question.add ("The copy of " + nameOf (id) + " can't start exactly where the original is: the sound may change for a moment."), e.title = "Add a parallel path with a copy of " + nameOf (id) + "?", e.action = "Add Path";
    e.done = "Path B starts with a copy of " + nameOf (id) + ". Host automation of " + nameOf (id) + " only affects path A.";
    return e;
}

PathEdit splitToOutputs (const ChainLayout& now, const State& state, const juce::String& id, int currentScene)
{
    auto e = start (now);
    const int index = now.model.order.indexOf (id);
    if (now.model.split || index < 0)
        return e.blocked = "The chain is already split.", e;
    const auto flows = signalFlow (state, now.model, false);
    if (index > 0 && flows[(size_t) (index - 1)].stereoOut)
    {
        e.title = "Split this stereo signal to L and R?";
        e.question.add ("Path A and path B each sum the stereo signal to mono, so the sound will change.");
        e.action = "Split to L and R";
    }
    Lists lists;
    juce::StringArray missing;
    for (int i = 0; i < now.model.order.size(); ++i)
    {
        const auto& block = now.model.order[i];
        lists[i < index ? ChainModel::before : ChainModel::pathA].add (block);
        if (i < index)
            continue;
        if (const auto copy = copyBlock (e, state, currentScene, block); copy.isNotEmpty())
            lists[ChainModel::pathB].add (copy);
        else
            missing.addIfNotAlreadyThere (juce::String::fromUTF8 (findBlockType (preset::typeOf (block))->displayName));
    }
    if (e.blocked.isNotEmpty())
    {
        e.after = now;
        e.copies.clear();
        return e;
    }
    if (! missing.isEmpty())
    {
        e = start (now);
        lists[ChainModel::pathB].clear();
        e.question.add ("There aren't enough free " + missing.joinIntoString (" and ") + " blocks to copy this path. Path B can start empty, with the dry signal.");
        e.title = "Start path B empty?";
        e.action = "Start Path B Empty";
    }
    addMixValues (e.after.scenes, state);
    setPans (e.after.scenes, state, -1.0f, 1.0f);
    assign (e, lists, false, state);
    e.done = "Path A goes to the left output and path B to the right. A stereo path is summed to mono on its side.";
    return e;
}

PathEdit runInParallel (const ChainLayout& now, const State& state, const juce::String& id)
{
    auto e = start (now);
    const int index = now.model.order.indexOf (id);
    if (now.model.split || index < 1)
        return e.blocked = now.model.split ? "The chain is already split." : "There is no block before this one.", e;
    addMixValues (e.after.scenes, state);
    Lists lists;
    for (int i = 0; i < now.model.order.size(); ++i)
        lists[i < index - 1 ? ChainModel::before : i == index - 1 ? ChainModel::pathA : i == index ? ChainModel::pathB : ChainModel::after].add (now.model.order[i]);
    assign (e, lists, true, state);
    e.done = nameOf (id) + " now runs in parallel with " + nameOf (now.model.order[index - 1]) + ".";
    return e;
}

PathEdit moveBlock (const ChainLayout& now, const State& state, const juce::String& id, int segment, int index)
{
    auto e = start (now);
    const int from = now.model.order.indexOf (id);
    if (from < 0)
        return e;
    if (! now.model.split)
    {
        e.after.model.move (id, juce::jlimit (0, now.model.order.size() - 1, index));
        return e;
    }
    if (segment == ChainModel::after && ! now.model.split->joined)
        return e.blocked = "There is no Mix. Add it to put blocks after the paths.", e;
    auto lists = listsOf (now.model);
    const int was = now.model.segmentOf (from);
    lists[(size_t) was].removeString (id);
    lists[(size_t) segment].insert (juce::jlimit (0, lists[(size_t) segment].size(), index), id);
    assign (e, lists, now.model.split->joined, state);
    e.points = was != segment;
    const char* places[] { "before the split", "to path A", "to path B", "after the Mix" };
    if (e.points)
        e.done = nameOf (id) + " moved " + places[segment];
    if (! e.after.model.split)
        e.done << ". Both paths are empty, so the split was removed";
    return e;
}

PathEdit removeBlock (const ChainLayout& now, const State& state, const juce::String& id)
{
    auto e = start (now);
    const int index = now.model.order.indexOf (id);
    if (index < 0)
        return e;
    auto lists = listsOf (now.model);
    lists[(size_t) now.model.segmentOf (index)].removeString (id);
    deleteBlock (e, id);
    assign (e, lists, now.model.split ? now.model.split->joined : true, state);
    e.done = "Block deleted: " + nameOf (id);
    return e;
}

PathEdit removePath (const ChainLayout& now, const State& state, int which)
{
    auto e = start (now);
    if (! now.model.split)
        return e;
    auto lists = listsOf (now.model);
    auto& gone = lists[(size_t) (ChainModel::pathA + which)];
    for (const auto& id : gone)
        deleteBlock (e, id);
    gone.clear();
    lists[ChainModel::before].addArray (lists[ChainModel::pathA]);
    lists[ChainModel::before].addArray (lists[ChainModel::pathB]);
    lists[ChainModel::pathA].clear();
    lists[ChainModel::pathB].clear();
    lists[ChainModel::before].addArray (lists[ChainModel::after]);
    lists[ChainModel::after].clear();
    assign (e, lists, true, state);
    e.done = juce::String ("Path ") + (which == 0 ? "A" : "B") + " removed";
    return e;
}

PathEdit addMix (const ChainLayout& now, const State& state)
{
    auto e = start (now);
    if (! now.model.split || now.model.split->joined)
        return e;
    e.after.model.split->joined = true;
    setPans (e.after.scenes, state, -1.0f, 1.0f);
    e.done = "Mix added with path A on the left and path B on the right";
    return e;
}

PathEdit removeMix (const ChainLayout& now, const State& state)
{
    auto e = start (now);
    if (! now.model.split || ! now.model.split->joined)
        return e;
    if (now.model.split->to < now.model.order.size())
        return e.blocked = "Remove the blocks after the Mix first, or drag them into a path.", e;
    e.after.model.split->joined = false;
    const auto livePan = [&] (const char* suffix) { return state.getParameter (juce::String (mixId) + suffix)->getValue(); };
    if (! pansAre (now.scenes, state, -1.0f, 1.0f)
        || ! juce::approximatelyEqual (livePan (".pana"), normalised (state, "pana", -1.0f))
        || ! juce::approximatelyEqual (livePan (".panb"), normalised (state, "panb", 1.0f)))
        e.question.add ("Without the Mix, path A goes to the left output and path B to the right: the sound will change."), e.title = "Remove the Mix?", e.action = "Remove Mix";
    e.done = "Path A goes to the left output and path B to the right. A stereo path is summed to mono on its side.";
    return e;
}

PathEdit movePoint (const ChainLayout& now, const State& state, int currentScene, Point point, int steps)
{
    auto e = start (now);
    e.points = true;
    if (! now.model.split)
        return e;
    if (point == Point::mix && ! now.model.split->joined)
        return e.blocked = "There is no Mix to move.", e;
    for (int i = 0; i < std::abs (steps) && e.after.model.split; ++i)
        if (! step (e, state, currentScene, point, steps < 0 ? -1 : 1))
            break;
    if (! e.after.model.split)
        e.done << " Both paths are empty, so the split was removed.";
    return e;
}

} // namespace path
