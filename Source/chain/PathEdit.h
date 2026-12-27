#pragma once

#include "Budget.h"
#include "ChainModel.h"
#include "Scenes.h"
#include "../presets/PresetFormat.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <map>

/** Arquivo de um bloco: carregado (`file`), ou referência que não foi encontrada (`missing`), ou nenhum. */
struct BlockFile
{
    juce::File file;
    preset::FileRef missing;
    bool isEmpty() const { return file == juce::File() && missing.isEmpty(); }
    bool operator== (const BlockFile&) const = default;
};

/** Tudo o que desfazer uma ação dos caminhos devolve: a cadeia, as quatro cenas e os arquivos. */
struct ChainLayout
{
    ChainModel model;
    Scenes scenes;
    std::map<juce::String, BlockFile> files;
    bool operator== (const ChainLayout&) const = default;
};

/**
    Uma ação nos caminhos paralelos, planejada e ainda não feita (ADR-011 §4 e §4b). Só dados: quem a executa é o processor.
    A regra para mover um ponto por cima de um bloco: sem perguntar só nos tipos em que o código garante a condição (linear, estado que
    se copia ou se perde); tipo novo ou desconhecido cai em "pergunta".
*/
struct PathEdit
{
    ChainLayout before, after;
    std::map<juce::String, juce::String> copies;   // bloco novo -> o original
    bool seamless = false;      // o caminho B é uma cópia que entra sem corte
    bool points = false;        // um ponto ou um cartão mudou de trecho: as caudas ficam onde estavam
    juce::String blocked;       // por que não dá, ou por que parou antes do pedido
    juce::String title;         // a pergunta em si ("Copy Rato to both paths?")
    juce::StringArray question; // o que muda no som ou se perde; vazio = pode fazer sem perguntar
    juce::String action;        // o botão do "sim"
    juce::String done;          // o que dizer depois
    budget::Check cpu;          // preenchido pelo processor

    bool changes() const { return ! (before.model == after.model); }
};

namespace path
{
    using State = juce::AudioProcessorValueTreeState;
    inline constexpr auto mixId = "mix1";
    enum class Point { split, mix };

    /** "Amp", "Amp 2": como no cartão. */
    juce::String nameOf (const juce::String& instanceId);

    /** O bloco fica no caminho A, e o B começa com uma cópia dele. */
    PathEdit addPath (const ChainLayout&, const State&, const juce::String& id, int currentScene = 0);
    /** Sem Mix: o bloco e os seguintes no A, que sai em L, e cópias deles no B, que sai em R. Sem vaga para todas, pergunta se o B começa vazio. */
    PathEdit splitToOutputs (const ChainLayout&, const State&, const juce::String& id, int currentScene = 0);
    /** O bloco vai para o B, ao lado do anterior, que fica no A. Não cria nada. */
    PathEdit runInParallel (const ChainLayout&, const State&, const juce::String& id);
    /** Leva o bloco para a posição `index` do trecho `segment` (ChainModel::Segment). */
    PathEdit moveBlock (const ChainLayout&, const State&, const juce::String& id, int segment, int index);
    /** Apaga um bloco, preservando a confirmação quando isso remove uma divisão com Mix ajustado. */
    PathEdit removeBlock (const ChainLayout&, const State&, const juce::String& id);
    /** Apaga os blocos do caminho (0 = A, 1 = B); os do outro voltam à fila. */
    PathEdit removePath (const ChainLayout&, const State&, int which);
    /** Entra com A em L e B em R: o som não muda. */
    PathEdit addMix (const ChainLayout&, const State&);
    PathEdit removeMix (const ChainLayout&, const State&);
    /** Anda `steps` blocos (< 0 = para a esquerda). Para no primeiro que não dá. */
    PathEdit movePoint (const ChainLayout&, const State&, int currentScene, Point, int steps);
}
