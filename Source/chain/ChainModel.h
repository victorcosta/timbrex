#pragma once

#include <juce_core/juce_core.h>

#include <optional>

/**
    O que o usuário montou: ids das instâncias na ordem do sinal (ADR-004 §3). Só a thread da
    interface (ou o host no setStateInformation) mexe, sob a trava do processor. É a fonte do estado
    salvo; a cadeia que toca é montada a partir daqui.
*/
struct ChainModel
{
    juce::StringArray order;

    /** Caminhos paralelos (ADR-011): em `order`, [from, middle) é o caminho A e [middle, to) o B. */
    struct Split
    {
        int from = 0, middle = 0, to = 0;
        bool joined = true;   // com Mix. Sem ele, A sai em L e B em R, e `to` é o fim da ordem
        bool operator== (const Split&) const = default;
    };
    std::optional<Split> split;

    enum Segment { before = 0, pathA, pathB, after };
    /** O trecho de um bloco da ordem. */
    int segmentOf (int index) const
    {
        return ! split || index < split->from ? before : index < split->middle ? pathA : index < split->to ? pathB : after;
    }

    bool operator== (const ChainModel&) const = default;

    /** Instância livre de menor número do tipo, ou vazio sem vaga. */
    juce::String freeId (const juce::String& typeId, int maxInstances) const
    {
        for (int n = 1; n <= maxInstances; ++n)
            if (const auto id = typeId + juce::String (n); ! order.contains (id))
                return id;
        return {};
    }

    /** Põe `id` em `index` (-1 ou além do fim = no fim). `segment`: no limite entre dois trechos, em qual deles; -1 = o do bloco que está ali. */
    void insert (const juce::String& id, int index, int segment = -1)
    {
        index = index < 0 || index > order.size() ? order.size() : index;
        if (split)
        {
            if (segment < 0)
                segment = index == order.size() ? (int) after : segmentOf (index);
            if (segment == after && ! split->joined)   // sem Mix não há nada depois dos caminhos
                segment = pathB;
            const int bounds[] { 0, split->from, split->middle, split->to, order.size() };
            index = juce::jlimit (bounds[segment], bounds[segment + 1], index);
            split->from += segment < pathA ? 1 : 0;
            split->middle += segment < pathB ? 1 : 0;
            split->to += segment < after ? 1 : 0;
        }
        order.insert (index, id);
    }

    /** Põe a instância livre de menor número do tipo em `index` (-1 = no fim). Devolve o id, ou vazio sem vaga. */
    juce::String add (const juce::String& typeId, int maxInstances, int index = -1)
    {
        const auto id = freeId (typeId, maxInstances);
        if (id.isNotEmpty())
            insert (id, index);
        return id;
    }

    bool remove (const juce::String& id)
    {
        const int i = order.indexOf (id);
        if (i >= 0 && split)
        {
            const int segment = segmentOf (i);
            split->from -= segment < pathA ? 1 : 0;
            split->middle -= segment < pathB ? 1 : 0;
            split->to -= segment < after ? 1 : 0;
        }
        order.remove (i);
        return i >= 0;
    }

    /** Dentro do mesmo trecho: com caminhos, a posição é limitada a ele. */
    bool move (const juce::String& id, int newIndex)
    {
        const int i = order.indexOf (id);
        if (i < 0 || newIndex < 0 || newIndex >= order.size())
            return false;
        if (! split)
        {
            order.move (i, newIndex);
            return true;
        }
        const int segment = segmentOf (i);
        remove (id);
        const int bounds[] { 0, split->from, split->middle, split->to, order.size() };
        insert (id, juce::jlimit (bounds[segment], bounds[segment + 1], newIndex), segment);
        return true;
    }

    /** Os ids de um trecho, na ordem. */
    juce::StringArray segment (int s) const
    {
        juce::StringArray out;
        for (int i = 0; i < order.size(); ++i)
            if (segmentOf (i) == s)
                out.add (order[i]);
        return out;
    }

    /** Monta a ordem a partir dos quatro trechos. Sem `paths`, uma fila só. */
    void assign (const juce::StringArray& before, const juce::StringArray& a, const juce::StringArray& b, const juce::StringArray& after, bool paths, bool joined)
    {
        order = before;
        if (! paths)
        {
            order.addArray (a);
            order.addArray (b);
            order.addArray (after);
            split.reset();
            return;
        }
        order.addArray (a);
        order.addArray (b);
        order.addArray (after);
        split = Split { before.size(), before.size() + a.size(), before.size() + a.size() + b.size(), joined };
    }
};
