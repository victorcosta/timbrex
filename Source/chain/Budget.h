#pragma once

#include <juce_core/juce_core.h>

#include <vector>

/**
    Orçamento de processamento (ADR-008): estima o pico de carga da cadeia, em fração do prazo do callback
    (amostras ÷ taxa; 1 = 100 %), antes de uma edição, e diz o que fazer com ela. Funções puras, sem áudio nem estado.

    Um bloco que roda usa o custo que o ChainRunner mediu no callback real. Um que ainda não rodou, está desligado ou
    não processa (Mix em 0) conta pela tabela do bench × `scale` (medido ÷ tabela, nesta máquina): um toque, a automação
    ou uma cena pode ligá-lo sem passar por aqui.
*/
namespace budget
{
    /** Um bloco da cadeia, na ordem do sinal. */
    struct Item
    {
        juce::String type;           // "delay"
        bool on = true;
        float mean = -1.0f;          // carga média medida no callback; < 0 = ainda não medida
        float excess = 0.0f;         // quanto o pico medido passa da média
        float fileLoad = 0.0f;       // amp e cab: carga estimada do arquivo carregado; 0 = sem arquivo (o sinal só passa)
        bool measuredStereo = false; // havia L != R na entrada quando foi medido (setMeasuredStereo)
        int segment = 0;             // ChainModel::Segment: com caminhos paralelos, o B parte do mesmo ponto que o A (ADR-011 §6)
        bool panned = false;         // a união está abrindo os caminhos no estéreo agora
    };

    /** A estimativa só avisa: em `confirm` e `over` a interface pergunta, e quem decide é o usuário (ADR-008, Revisão §1). */
    enum class Level { ok, warn, confirm, over };

    struct Check
    {
        Level level = Level::ok;
        float peak = 0.0f;           // pico estimado depois da edição
        int betterBuffer = 0;        // suggestBuffer(); 0 = nenhum buffer até 1024 basta
        float betterPeak = 0.0f;     // pico estimado com ele
    };

    /** A cadeia que está tocando: anota em cada bloco se ele roda em estéreo agora (os pedais custam até 1,9x com L != R). */
    void setMeasuredStereo (std::vector<Item>& running, double sampleRate);

    /** Fator da máquina e do callback real: medido ÷ tabela, puxado para `prior` enquanto há pouco medido. */
    float scale (const std::vector<Item>& running, double sampleRate, float prior);

    /** Média + excessos de todos os blocos, como se todos estivessem ligados. */
    float peak (const std::vector<Item>& chain, double sampleRate, int blockSize, float scale);

    Level levelFor (float peak);

    /** A regra para uma edição que leva o pico de `before` a `after`. A que não aumenta a carga nunca é barrada. */
    Check check (float before, float after);

    /** Preenche o menor buffer maior que o atual em que o pico estimado desta cadeia fica abaixo do aviso. O excesso é fixo em µs,
        então um prazo maior o dilui; a média quase não muda. */
    void suggestBuffer (Check&, std::vector<Item> chain, double sampleRate, int blockSize, float scale);

    /** Depois de um "sim" no pico `accepted`: pergunta de novo se a carga subir mais de 5 pontos (somando as edições pequenas) ou
        passar de 100 %. `accepted` 0 = nada aceito. */
    bool needsConfirm (const Check&, float accepted);

    inline constexpr float defaultScale = 1.5f;   // callback do CoreAudio ÷ laço contínuo do bench (ADR-008 §5)
}
