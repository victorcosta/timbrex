#pragma once

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#include <atomic>
#include <map>
#include <optional>
#include <set>
#include <vector>

namespace ui
{

/** Um arquivo da biblioteca (TBX-306): captura `.nam` ou IR `.wav`/`.aif`/`.aiff`. */
struct LibraryItem
{
    enum class Kind { capture, ir };

    juce::File file;
    Kind kind = Kind::capture;
    juce::String name;     // "name" dos metadados do .nam, ou o nome do arquivo
    juce::String detail;   // captura: "equipamento · timbre · 48 kHz"; IR: "200 ms · 48 kHz"
    juce::String badge;    // "A1", "A2", outra arquitetura ("LSTM") ou "IR"
};

/** Lê nome e metadados de um arquivo. Captura: o .nam inteiro (JSON, até alguns MB; a ordem das chaves varia, então
    não dá para ler só o começo). IR: só o cabeçalho do áudio. nullopt se a extensão não serve ou o arquivo não se lê.
    Lento: chame fora da thread da interface. */
std::optional<LibraryItem> readLibraryItem (const juce::File&);

/** Cada palavra da busca aparece no nome, no detalhe, no selo ("A2") ou no nome do arquivo (sem diferenciar maiúsculas). */
bool matchesSearch (const LibraryItem&, const juce::String& query);

/** Índice da pasta de biblioteca, montado numa thread própria (a interface não trava com centenas de capturas).
    Varre a pasta e as subpastas; os metadados ficam em cache (do processo, por data e tamanho do arquivo), então varrer
    de novo só relê o que mudou. rescan() não espera: a varredura em andamento recomeça com o pedido novo. Ao terminar,
    avisa os ChangeListeners na thread da interface.
    Favoritos: caminhos na preferência "libraryFavorites" (um por linha), lidos uma vez e gravados a cada troca. */
class LibraryIndex final : public juce::ChangeBroadcaster, private juce::Thread
{
public:
    LibraryIndex();
    ~LibraryIndex() override;

    /** Varre `folder` em segundo plano (cancela a varredura anterior). */
    void rescan (const juce::File& folder);
    bool isScanning() const;
    juce::File getFolder() const;

    /** Itens do tipo, em ordem de nome (cópia; thread da interface). */
    std::vector<LibraryItem> getItems (LibraryItem::Kind) const;

    bool isFavorite (const juce::File&) const;
    void setFavorite (const juce::File&, bool);

private:
    void run() override;

    mutable juce::CriticalSection lock;     // protege folder, items e running
    juce::File folder;
    std::vector<LibraryItem> items;
    bool running = false;
    std::atomic<int> generation { 0 };      // cada rescan soma 1; a varredura antiga vê e recomeça
    std::set<juce::String> favorites;       // só a thread da interface mexe

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LibraryIndex)
};

} // namespace ui
