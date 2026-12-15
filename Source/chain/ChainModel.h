#pragma once

#include <juce_core/juce_core.h>

/**
    O que o usuário montou: ids das instâncias na ordem do sinal (ADR-004 §3). Só a thread da
    interface (ou o host no setStateInformation) mexe, sob a trava do processor. É a fonte do estado
    salvo; a cadeia que toca é montada a partir daqui.
*/
struct ChainModel
{
    juce::StringArray order;

    /** Instância livre de menor número do tipo, ou vazio sem vaga. */
    juce::String freeId (const juce::String& typeId, int maxInstances) const
    {
        for (int n = 1; n <= maxInstances; ++n)
            if (const auto id = typeId + juce::String (n); ! order.contains (id))
                return id;
        return {};
    }

    /** Põe `id` em `index` (-1 ou além do fim = no fim). */
    void insert (const juce::String& id, int index)
    {
        order.insert (index < 0 || index > order.size() ? order.size() : index, id);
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
        order.remove (i);
        return i >= 0;
    }

    bool move (const juce::String& id, int newIndex)
    {
        const int i = order.indexOf (id);
        if (i < 0 || newIndex < 0 || newIndex >= order.size())
            return false;
        order.move (i, newIndex);
        return true;
    }
};
