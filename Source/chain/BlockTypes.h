#pragma once

#include "Block.h"
#include "ChainModel.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>
#include <span>
#include <vector>

enum class BlockType { gate, amp, cab, delay, room, hall, plate, spring, cloud, compressor, eq, chorus, phaser, tremolo, wah, pitch, octaver, greenDrive, bbDrive, centauro, odc, rato, yellowDist, cruncher, rotary, bigFuzz, boost, dualDelay, dreamer, dreamerCab, vocare, vocareCab, albus, albusCab /* acrescentar no fim */ };

/** O que o bloco faz com L e R, como sai do DSP (TBX-735). testSignalFlow mede cada tipo e confere. */
enum class StereoRole
{
    keep,        // cada lado passa pelo mesmo efeito: mono sai mono, estéreo sai estéreo
    widen,       // L e R separados, cada um com o seu efeito: sai estéreo mesmo de entrada mono
    blend,       // como widen, mas os lados se misturam dentro do efeito
    sum,         // soma L e R: sai mono
    sumWiden,    // o efeito parte da soma e sai estéreo; o seco mantém os lados
    sumEffect    // o efeito parte da soma e sai mono; só o seco mantém os lados
};

/**
    Um tipo de bloco (ADR-004 §1). Cada tipo tem até `maxInstances` instâncias, todas com os parâmetros
    declarados no host desde o começo; o bloco em si só é criado quando entra na cadeia (ADR-008 §4). Instância "<id><n>" (n a partir de 1), parâmetros "<instância>.<parâmetro>", nome "<Tipo> <n>: <Parâmetro>".
    O parâmetro "<instância>.bypass" é criado pelo processor para todos os tipos; addParameters cria só os do tipo.
*/
struct BlockTypeInfo
{
    BlockType type;
    const char* id;            // "delay": prefixo de id e "type" no preset
    const char* displayName;   // "Delay" (UTF-8)
    int maxInstances;          // 4; subir é seguro, baixar quebra automação e presets
    // idPrefix = id da instância ("delay1"); namePrefix = nome da instância ("Delay 1").
    void (*addParameters) (juce::AudioProcessorParameterGroup&, const juce::String& idPrefix, const juce::String& namePrefix);
    std::unique_ptr<Block> (*create) (juce::AudioProcessorValueTreeState&, const juce::String& idPrefix);
    StereoRole stereo;         // com os parâmetros padrão; stereoRoleNow() considera os atuais
};

std::span<const BlockTypeInfo> blockTypes();

/** Os tipos que existiam quando as instâncias 3 e 4 entraram (TBX-702). Os seguintes entram com as 4 instâncias no fim da lista de parâmetros. */
inline constexpr size_t numFirstTypes = 27;
/** Os que existiam quando o tempo global entrou (ADR-012). Os seguintes entram depois dele, com versionHint 7 ou mais (o AU ordena por ele). */
inline constexpr size_t numTypesBeforeTempo = 28;

/** O papel da instância com os parâmetros de agora: o do Dual Delay muda com o Mode e as divisões. */
StereoRole stereoRoleNow (const juce::AudioProcessorValueTreeState&, const juce::String& instanceId);

/** O sinal na entrada e na saída de um bloco, naquele ponto da cadeia (TBX-735). */
struct SignalFlow
{
    enum class Unchanged { no, off, noMix };   // o sinal passa como chegou: bloco desligado ou Mix em 0%

    bool stereoIn = false, stereoOut = false;
    bool mixesInput = false;                   // chegou estéreo e o efeito parte da soma de L e R
    bool dry = true;                           // o som original também sai
    bool monoOutput = false;                   // a saída do plugin é mono: só o lado esquerdo é ouvido
    Unchanged unchanged = Unchanged::no;
    StereoRole role = StereoRole::keep;

    bool operator== (const SignalFlow&) const = default;
};

/** Um SignalFlow por bloco, na ordem. A cadeia começa mono: a guitarra entra pelo canal 1. Thread da interface.
    shortcut: dos knobs, só olha Mix, Dry e as divisões do Dual Delay; um Chorus com Depth 0 aparece como estéreo. */
/** Se sai estéreo de cada caminho e da união (ADR-011 §2b). Sem Mix, `joined` é a saída: L e R diferentes. */
struct PathFlow
{
    bool a = false, b = false, joined = false;
    bool operator== (const PathFlow&) const = default;
};
std::vector<SignalFlow> signalFlow (const juce::AudioProcessorValueTreeState&, const ChainModel& chain, bool monoOutput, PathFlow* paths = nullptr);

/** Tipo pelo id ("delay"); nullptr se não existe. */
const BlockTypeInfo* findBlockType (const juce::String& typeId);

/** Parâmetros (sufixo, ex. "mix") que passam ao trocar o modelo de `fromType` para `toType` (TBX-722). Só os que têm o mesmo
    papel e a mesma unidade nos dois, não só o mesmo nome: o "bypass" sempre; o "mix" entre os reverbs (mesma lei, `MixLaw`); Mix, Feedback e filtros entre os delays.
    O Tone do Green Drive e o Filter do Rato, por exemplo, giram para lados opostos; o Level de um drive não soa como o de outro. */
juce::StringArray carriedParameters (const juce::String& fromType, const juce::String& toType);
