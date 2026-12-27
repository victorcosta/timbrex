#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <optional>
#include <utility>
#include <vector>

/**
    Formato `.timbrex` (ADR-005): JSON com `format`, `version`, `name`, `global` e `chain`.
    Esta parte só lê e escreve texto; quem sabe aplicar o preset ao processor é o TimbrexProcessor.
    O mesmo leitor/escritor serve ao arquivo de preset e ao estado do host.
*/
namespace preset
{
    inline constexpr int currentVersion = 4;   // 2: um bloco por tipo de reverb (TBX-415); 3: sem o Drive genérico (TBX-715); 4: cenas (TBX-503). As antigas migram na leitura

    /** Arquivo de um bloco. `library`: relativo à pasta de biblioteca, sempre com '/'; `absolute`: reserva. Um dos dois basta. */
    struct FileRef
    {
        juce::String library, absolute;
        bool isEmpty() const { return library.isEmpty() && absolute.isEmpty(); }
    };

    struct Settings
    {
        bool bypass = false;
        std::vector<std::pair<juce::String, double>> params;    // unidades reais, na ordem em que são escritos
    };

    struct Block : Settings
    {
        juce::String id, type;                                  // "delay1", "delay"
        FileRef file;
    };

    struct Preset
    {
        juce::String name;
        std::optional<double> inputGain, outputGain;            // dB; ausente = padrão do parâmetro
        std::vector<Block> chain;                               // ordem do sinal, com os ajustes da cena atual
        int scene = 0;                                          // a cena atual: 0 = A
        std::array<std::optional<std::vector<Settings>>, 4> scenes;   // os ajustes de cada bloco de `chain`, na mesma ordem; vazia = segue a A. A própria A vazia = os de `chain`
        int version = currentVersion;                           // lido do arquivo; maior que currentVersion = preset de versão mais nova
    };

    /** Resultado de carregar um preset: `ok` falso só quando nada foi alterado (JSON inválido, não é preset do Timbrex). */
    struct LoadResult
    {
        bool ok = false;
        juce::String error;
        juce::StringArray warnings;   // o que foi ignorado ou ajustado (tipo desconhecido, arquivo não encontrado, ...)
        bool newerVersion = false;    // preset de uma versão mais nova do formato: salvar por cima perde o que não foi entendido
    };

    // Limites contra arquivo malicioso ou corrompido (o parser do JUCE é recursivo e o preset real tem 4 níveis).
    inline constexpr int maxTextBytes = 4 * 1024 * 1024, maxDepth = 16, maxBlocks = 64, maxParamsPerBlock = 64, maxNameLength = 128;

    /** O float na forma decimal mais curta que volta ao mesmo float (0.35f -> 0.35, não 0.349999994039536). */
    double shortestFloat (float);

    /** "delay2" -> "delay". */
    juce::String typeOf (const juce::String& instanceId);

    /** JSON do preset (ordem de chaves fixa, UTF-8). */
    juce::String toJson (const Preset&);

    /** Lê o JSON. Falha só com JSON inválido ou `format` diferente (mensagem em português); o resto vira aviso em `warnings`.
        Versões antigas migram depois da leitura, em sequência (migrateV1toV2, migrateV2toV3), sobre o Preset lido. */
    juce::Result fromJson (const juce::String& text, Preset& out, juce::StringArray& warnings);

    /** Estado XML do APVTS: "versão 0" (M0/M1, ids antigos, cadeia fixa, ADR-004 §5) ou provisório do M2 (atributos `chain` e `file_<id>`).
        Sai já na versão atual (reverb no bloco do tipo, Drive no Green Drive). */
    bool fromLegacyXml (const juce::XmlElement&, Preset& out);
}
