#pragma once

#include <optional>
#include <vector>

#include "PluginProcessor.h"

namespace ui
{

/** O preset de agora na interface (TBX-307): lista de presets (fábrica e pasta do usuário), "modificado", A/B,
    salvar e vizinho anterior/próximo. Só a thread da interface. O estado vive no editor: ao fechar e reabrir a janela
    do plugin o "modificado" e o A/B recomeçam do preset que está carregado. */
class PresetSession
{
public:
    struct Entry
    {
        juce::String name;      // nome mostrado (arquivo sem extensão, ou "name" do preset de fábrica)
        juce::String folder;    // pasta do usuário, relativa a Presets/ e com '/'; vazio = a raiz
        juce::File file;        // presets do usuário
        int factory = -1;       // índice do preset de fábrica; -1 = preset do usuário

        bool isFactory() const { return factory >= 0; }
        bool sameAs (const Entry& o) const { return factory == o.factory && file == o.file; }
    };

    explicit PresetSession (TimbrexProcessor&);

    static constexpr const char* untitled = "Untitled";

    static int numFactory();
    static Entry factoryEntry (int index);   // qualquer um dos embutidos, excluído ou não
    static std::vector<Entry> visibleFactory();   // os de fábrica que o usuário não excluiu
    static juce::StringArray factoryNames();      // os nomes deles

    /** Pasta dos presets do usuário: <biblioteca>/Presets. Só é criada ao salvar. */
    juce::File getFolder() const;
    /** Relê a pasta: primeiro os de fábrica, depois os do usuário por pasta e nome. */
    const std::vector<Entry>& scan();
    const std::vector<Entry>& getEntries() const { return entries; }
    /** Subpastas de Presets/ (relativas, com '/'), vazias inclusive. */
    juce::StringArray getUserFolders() const;

    juce::String getName() const;   // "Sem título" quando o preset não tem nome
    const std::optional<Entry>& getCurrent() const { return current; }
    /** O preset de agora é diferente do último carregado ou salvo. */
    bool isModified() const { return processor.getPresetJsonInSceneA() != baseline; }

    /** Carrega; ok = false deixa tudo como estava. Os de fábrica mantêm o ganho de entrada e o volume de saída de agora. */
    preset::LoadResult load (const Entry&);

    // --- Excluir (TBX-726): o do usuário vai para a Lixeira; o de fábrica, embutido no app, só é escondido (preferências) ---
    /** O preset de agora: o atual ou, sem atual (janela reaberta), o que tem o nome mostrado na barra. */
    bool isOpen (const Entry&) const;
    /** Vazio = ok, senão o erro (e nada muda). Se era o preset de agora, o som fica e ele vira "Untitled". */
    juce::String remove (const Entry&);
    static void restoreFactory();
    /** Trocável nos testes, para não deixar arquivo na Lixeira de verdade. */
    std::function<bool (const juce::File&)> moveToTrash = [] (const juce::File& f) { return f.moveToTrash(); };

    /** Preset novo, com a cadeia vazia. Desfazer devolve também o preset atual, o "modificado" e o A/B. */
    void newPreset();
    /** Anterior (-1) ou próximo (+1) na mesma pasta do atual (fábrica: entre os de fábrica), dando a volta. */
    std::optional<Entry> neighbour (int direction) const;

    bool canSaveInPlace() const { return current && ! current->isFactory(); }
    /** Grava por cima do arquivo do preset atual. Vazio = ok, senão o erro. */
    juce::String save();
    /** Grava Presets/<pasta>/<nome>.timbrex. Vazio = ok, senão o erro. */
    juce::String saveAs (const juce::String& name, const juce::String& folder);
    juce::File targetFile (const juce::String& name, const juce::String& folder) const;

    // --- A/B: duas memórias do preset atual, troca instantânea (carregar um preset zera as duas) ---
    int getSlot() const { return slot; }
    preset::LoadResult selectSlot (int newSlot);

private:
    /** O preset de agora vira o "último carregado ou salvo"; `resetSlots`: as duas memórias do A/B passam a ser ele também. */
    void adopt (const std::optional<Entry>&, bool resetSlots);
    /** O preset de agora perde o arquivo e o nome; o som e o "modificado" ficam como estão. */
    void untitle();

    TimbrexProcessor& processor;
    std::vector<Entry> entries;
    std::optional<Entry> current;
    juce::String baseline;
    std::array<juce::String, 2> slots;
    int slot = 0;

    JUCE_DECLARE_WEAK_REFERENCEABLE (PresetSession)   // o histórico de desfazer vive no processor e pode sobreviver ao editor
};

} // namespace ui
