#pragma once

#include "Block.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>
#include <span>

enum class BlockType { gate, amp, cab, delay, room, hall, plate, spring, cloud, drive, compressor, eq, chorus, phaser, tremolo, wah, pitch, harmonizer, octaver, greenDrive /* acrescentar no fim */ };

/**
    Um tipo de bloco (ADR-004 §1). Cada tipo tem `maxInstances` instâncias fixas no pool e no host:
    instância "<id><n>" (n a partir de 1), parâmetros "<instância>.<parâmetro>", nome "<Tipo> <n>: <Parâmetro>".
    O parâmetro "<instância>.bypass" é criado pelo processor para todos os tipos; addParameters cria só os do tipo.
*/
struct BlockTypeInfo
{
    BlockType type;
    const char* id;            // "delay": prefixo de id e "type" no preset
    const char* displayName;   // "Delay" (UTF-8)
    int maxInstances;          // 2 por padrão; subir é seguro, baixar quebra automação e presets
    // idPrefix = id da instância ("delay1"); namePrefix = nome da instância ("Delay 1").
    void (*addParameters) (juce::AudioProcessorParameterGroup&, const juce::String& idPrefix, const juce::String& namePrefix);
    std::unique_ptr<Block> (*create) (juce::AudioProcessorValueTreeState&, const juce::String& idPrefix);
};

std::span<const BlockTypeInfo> blockTypes();

/** Tipo pelo id ("delay"); nullptr se não existe. */
const BlockTypeInfo* findBlockType (const juce::String& typeId);
