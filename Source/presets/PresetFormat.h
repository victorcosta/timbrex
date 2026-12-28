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
    inline constexpr int currentVersion = 6;   // 2: um bloco por tipo de reverb (TBX-415); 3: sem o Drive genérico (TBX-715); 4: cenas (TBX-503); 5: caminhos paralelos (TBX-708); 6: tempo global, e a figura do Delay nunca é cortada (TBX-506). As antigas migram na leitura

    /** Arquivo de um bloco. `library`: relativo à pasta de biblioteca, sempre com '/'; `absolute`: reserva. Um dos dois basta. */
    struct FileRef
    {
        juce::String library, absolute;
        bool isEmpty() const { return library.isEmpty() && absolute.isEmpty(); }
        bool operator== (const FileRef&) const = default;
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
        int segment = 0;                                        // ChainModel::Segment; sempre 0 sem caminhos
    };

    struct Preset
    {
        juce::String name;
        std::optional<double> inputGain, outputGain;            // dB; ausente = padrão do parâmetro
        std::optional<double> bpm;                              // o andamento salvo no preset (ADR-012 §1); ausente = o preset não tem um
        std::vector<Block> chain;                               // ordem do sinal, com os ajustes da cena atual
        int scene = 0;                                          // a cena atual: 0 = A
        std::array<std::optional<std::vector<Settings>>, 4> scenes;   // os ajustes de cada bloco de `chain`, na mesma ordem; vazia = segue a A. A própria A vazia = os de `chain`
        bool paths = false, joined = true;                      // caminhos paralelos (ADR-011 §7), e se há Mix. `chain` vem com antes, A, B e depois, nesta ordem
        std::vector<std::pair<juce::String, double>> mix;       // Level, Pan e Invert da cena atual
        std::array<std::vector<std::pair<juce::String, double>>, 4> mixScenes;   // idem, nas cenas de `scenes` que têm ajustes próprios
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

    /** O que é da sessão (o estado do host ou do app) e não do preset: quem manda no andamento, e o BPM de agora (ADR-012 §7). */
    struct Session { bool globalTempo = false, followHost = true; double bpm = 120.0; };

    /** Os BPM que o Timbrex aceita guardar: a DAW pode informar fora da faixa que se digita. */
    inline constexpr double minBpm = 20.0, maxBpm = 999.0;
    inline bool isBpm (double v) { return v >= minBpm && v <= maxBpm; }   // NaN não passa

    /** JSON do preset (ordem de chaves fixa, UTF-8). Com `session`, o estado do host. */
    juce::String toJson (const Preset&, const Session* session = nullptr);
    /** A parte `session` de um estado do host; vazio num preset, ou num estado de antes dela. */
    std::optional<Session> sessionFrom (const juce::String& text);

    /** Lê o JSON. Falha só com JSON inválido ou `format` diferente (mensagem em português); o resto vira aviso em `warnings`.
        Versões antigas migram depois da leitura, em sequência (migrateV1toV2, migrateV2toV3, migrateV5toV6), sobre o Preset lido. */
    juce::Result fromJson (const juce::String& text, Preset& out, juce::StringArray& warnings);

    /** Estado XML do APVTS: "versão 0" (M0/M1, ids antigos, cadeia fixa, ADR-004 §5) ou provisório do M2 (atributos `chain` e `file_<id>`).
        Sai já na versão atual (reverb no bloco do tipo, Drive no Green Drive). */
    bool fromLegacyXml (const juce::XmlElement&, Preset& out);
}
