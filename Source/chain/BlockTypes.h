#pragma once

#include "Block.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>
#include <span>

enum class BlockType { gate, amp, cab, delay, room, hall, plate, spring, cloud, compressor, eq, chorus, phaser, tremolo, wah, pitch, harmonizer, octaver, greenDrive, bbDrive, centauro, odc, rato, yellowDist, cruncher, rotary, bigFuzz, boost, dualDelay /* acrescentar no fim */ };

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
};

std::span<const BlockTypeInfo> blockTypes();

/** Os tipos que existiam quando as instâncias 3 e 4 entraram (TBX-702). Os seguintes entram com as 4 instâncias no fim da lista de parâmetros. */
inline constexpr size_t numFirstTypes = 28;

/** Tipo pelo id ("delay"); nullptr se não existe. */
const BlockTypeInfo* findBlockType (const juce::String& typeId);

/** Parâmetros (sufixo, ex. "mix") que passam ao trocar o modelo de `fromType` para `toType` (TBX-722). Só os que têm o mesmo
    papel e a mesma unidade nos dois, não só o mesmo nome: o "bypass" sempre; o "mix" entre os reverbs (mesma lei, `MixLaw`); Mix, Feedback e filtros entre os delays.
    O Tone do Green Drive e o Filter do Rato, por exemplo, giram para lados opostos; o Level de um drive não soa como o de outro. */
juce::StringArray carriedParameters (const juce::String& fromType, const juce::String& toType);
