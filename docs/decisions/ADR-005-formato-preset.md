# ADR-005: Formato de preset `.timbrex`

- Status: accepted (aprovado pelo usuário em 2026-12-15)
- Data: 2026-12-15
- Aprovação: usuário, em 2026-12-15
- Depende de: ADR-004 (ids de instância e de parâmetro)

## Contexto

O TBX-206 pede presets que preservem cadeia, parâmetros e arquivos, que não quebrem quando um arquivo some e que tenham versão. `docs/ARCHITECTURE.md` §6 já fixa o rumo: JSON, caminho relativo à biblioteca com absoluto de reserva, e o mesmo formato no estado do host. Hoje o estado do host é o XML do APVTS com `namPath`/`irPath` absolutos.

## Opções consideradas

1. **JSON próprio, valores em unidades reais** (`"time": 380`). Legível, fácil de comparar e editar à mão, independe de como os parâmetros chegam ao host. `juce::JSON` já existe; nada de dependência nova.
2. **XML do APVTS** (o que existe hoje). Zero código, mas guarda tudo, inclusive as ~170 instâncias fora da cadeia, em valores que dependem da faixa do parâmetro, e não tem lugar natural para ordem da cadeia nem arquivos.
3. **Binário próprio.** Menor, mas ilegível e mais difícil de migrar. Nenhum ganho real (presets têm poucos KB).

## Decisão

Opção 1.

### Arquivo

- Extensão `.timbrex`, texto UTF-8, JSON. Escrito com `juce::JSON::toString` e lido com `juce::JSON::parse`.
- Caminhos sempre com `/`, em qualquer sistema.

### Estrutura (versão 1)

| Campo | Tipo | Obrigatório | Significado |
|---|---|---|---|
| `format` | string | sim | sempre `"timbrex"`; outra coisa = não é preset do Timbrex |
| `version` | inteiro | sim | versão do formato (este ADR = 1) |
| `name` | string | não | nome do preset carregado (mostrado na barra superior) |
| `global` | objeto | não | `inputGain`, `outputGain` em dB. Gravado tanto no estado do host quanto nos arquivos de preset (decisão do usuário: cada preset traz seu ganho e volume) |
| `chain` | lista | sim | blocos na ordem do sinal |

Cada bloco:

| Campo | Tipo | Obrigatório | Significado |
|---|---|---|---|
| `id` | string | sim | id da instância (`delay1`), ADR-004 |
| `type` | string | sim | id do tipo (`delay`) |
| `bypass` | bool | não (padrão `false`) | bloco desligado |
| `params` | objeto | não | `{ "<parâmetro>": número }` em unidades reais (ms, dB, 0–1) |
| `file` | objeto | só para blocos com arquivo | `library`: caminho relativo à pasta de biblioteca; `absolute`: caminho absoluto de reserva. Um dos dois basta |

### Leitura (regras que mantêm o preset de pé)

1. JSON inválido ou `format` diferente: o preset não carrega e a interface diz por quê. É o único caso de falha inteira; o estado atual fica como está.
2. `version` menor que a atual: passa pelas migrações em sequência (`migrateV1toV2`, `migrateV2toV3`, ...) sobre o `Preset` já lido. Cada migração é uma função pequena com teste.
3. `version` maior que a atual (preset de versão mais nova do Timbrex): carrega o que entende e avisa. Salvar por cima grava a versão atual e perde o que não entendeu; a interface avisa antes.
4. Tipo desconhecido: o bloco é pulado, com aviso.
5. `id` inválido, repetido ou acima do máximo de instâncias: usa a instância livre de menor número do mesmo tipo; sem instância livre, pula com aviso.
6. Parâmetro desconhecido: ignorado. Parâmetro ausente: valor padrão. Valor fora da faixa: limitado à faixa.
7. Instâncias que não aparecem em `chain` voltam ao padrão (para a automação não herdar valor do preset anterior).
8. **Arquivo:** procura nesta ordem, e usa o primeiro que existir:
   1. pasta de biblioteca + `library` (quando há biblioteca configurada, TBX-306);
   2. `absolute`;
   3. pasta do arquivo `.timbrex` + nome do arquivo (cobre preset compartilhado junto com a captura).
9. **Arquivo ausente:** o bloco entra na cadeia com os parâmetros dele, marcado "arquivo não encontrado" com a opção **Localizar…**. Sem arquivo, amp e gabinete deixam o sinal passar (comportamento de hoje). A referência original fica guardada e é salva de novo sem mudança até o usuário localizar ou trocar o arquivo.

### Escrita

- `library` só é escrito quando o arquivo está dentro da pasta de biblioteca; `absolute` é sempre escrito.
- Só blocos da cadeia são escritos. Parâmetros com valor padrão também são escritos (o preset não muda se um padrão mudar numa versão futura).
- Ordem das chaves fixa, para o diff entre presets ficar limpo.

### Estado do host

- `getStateInformation` grava o mesmo JSON (com `global` e `name`) como texto UTF-8 no `MemoryBlock`.
- `setStateInformation`: se os dados começam com o cabeçalho do `copyXmlToBinary`, é o estado antigo em XML (tratado como "versão 0" e convertido pela tabela do ADR-004 §5); senão, lê como JSON por este ADR.
- A fonte do que é salvo é o `ChainModel` (ADR-004), não a cadeia que está tocando.

### Versão

- Qualquer mudança no formato sobe `version` e ganha uma função de migração da versão anterior, com teste que lê um arquivo da versão antiga.
- Versão 2 (TBX-415, ADR-007): o bloco `reverb` com seletor de tipo virou um bloco por tipo (`room`, `hall`, `plate`, `spring`, `cloud`). `migrateV1toV2` troca `reverbN` de tipo t por `<t>N`, com os mesmos parâmetros; vale também para o estado antigo em XML.
- Versão 3 (TBX-715, decisão do usuário de 2026-12-21): o Drive genérico (bloco `drive`: `mode`, `gain`, `tone`, `level`) saiu; o substituto é o Green Drive. Ver abaixo.
- Nome antigo aceito em qualquer versão (TBX-728, 2026-12-22): `cruncherrevN` abre como `cruncherN`, com os mesmos parâmetros (instância livre se o número já estiver em uso; sem vaga, pulado com aviso). Só existiu em compilações de teste; não sobe a versão do formato.
- Versão 4 (TBX-503, ADR-010 §6, aprovada pelo usuário em 2026-12-24): quatro cenas. Entram `scene` (`"A"` a `"D"`, a cena em que o preset foi salvo) e `scenes`, com `bypass` e `params` por id de bloco.
  - `chain` traz os ajustes da cena atual, para uma versão antiga abrir com o mesmo som. Na leitura vale `scenes`.
  - Cena ausente em `scenes` segue a A. Se as três seguem, `scenes` não é gravado: a A é o `chain`.
  - Arquivo 1 a 3 não precisa de migração: a A recebe os ajustes do `chain` e as outras a seguem.
  - Bloco que falta numa cena fica com os ajustes do `chain`. `scenes` ilegível, ou sem a A, abre com o `chain` e avisa.
  - Os valores gravados são os da cena, não os que a automação do host está tocando.

### Versão 3: `drive` vira `greendrive` (TBX-715)

`migrateV2toV3` (depois da v1→v2; vale para arquivo, estado do host em JSON e estado antigo em XML):

- `driveN` vira `greendriveN` (TS9), na mesma posição e com o mesmo `bypass`. Se o preset já tem um `greendriveN`, ele fica com o id e o migrado usa a instância livre (regra 5). As vagas vão para os primeiros drives do sinal; o que fica sem vaga é pulado com aviso, sem deixar Boost e sem contar como drive anterior.
- Knobs: Drive = (`gain` − 20) / 16 no boost e no overdrive, (`gain` − 18) / 12 no fuzz, limitado a 0–1. Tone pela energia de 2,5 a 10 kHz (até 1,5 kHz → 0; 2,5 kHz → 0,25; 3,8 kHz → 0,9; 5,5 kHz → 0,97; 12 kHz → 1). Level pelo RMS de saída do Drive antigo, tabela medida com guitarra sintética de pico −12 dBFS.
- O Green Drive sai bem mais baixo que o Drive antigo em ganho alto. Quando faltar 1 dB ou mais com o Level no máximo, entra um `boost` logo depois, com o mesmo `bypass` e o ganho que falta (até 26 dB). Sem instância de Boost livre (máximo 4), ele é pulado com aviso: o bloco fica mais baixo.
- Um drive depois de outro ligado recebe sinal quente: o ganho de compensação desconta `(gain − 14) / 4` dB, limitado a 0–5 dB.
- O timbre não é igual: o Green Drive tem o corte de graves e o realce de médios do TS9; boost e fuzz mudam mais. A precisão do nível é de cerca de ±2 dB em um drive (mais em entrada muito fraca ou muito forte, ou em drives empilhados). Em `level` positivo e sinal forte o Boost pode encostar no trilho do op-amp (±2,87 V, +9,2 dBFS). Com `level` 0 não encosta: pico de até +6,4 dBFS com acorde sintético de pico −6 dBFS (overdrive e fuzz, ganho e tone nos piores casos da tabela).
- **Automação:** os parâmetros `drive1.*` e `drive2.*` deixam de existir no plugin. Automação e mapeamentos gravados no host para eles se perdem e não passam para `greendrive*`; só o valor salvo no estado é migrado. No AU, tirar parâmetros também muda o índice dos que vêm depois: no Logic e no GarageBand, a automação de outros blocos gravada antes pode cair no parâmetro errado. Risco baixo enquanto não houver release.
- **Valor não finito** (`nan`, `inf`) no estado antigo em XML é ignorado, como já era no JSON: vale o padrão.
- **Versão antiga abrindo um arquivo 3:** regra 3 (avisa e carrega o que entende). Builds com Green Drive e Boost soam igual; builds sem esses tipos os pulam com aviso (regra 4).

### Exemplo completo (versão 1)

```json
{
  "format": "timbrex",
  "version": 1,
  "name": "Crunch britânico",
  "global": { "inputGain": 0.0, "outputGain": -6.0 },
  "chain": [
    {
      "id": "gate1",
      "type": "gate",
      "bypass": false,
      "params": { "threshold": -62.0 }
    },
    {
      "id": "amp1",
      "type": "amp",
      "bypass": false,
      "file": {
        "library": "Capturas/JCM800 crunch.nam",
        "absolute": "/Users/ana/Music/Timbrex/Capturas/JCM800 crunch.nam"
      }
    },
    {
      "id": "cab1",
      "type": "cab",
      "bypass": false,
      "file": {
        "library": "IRs/4x12 V30 SM57.wav",
        "absolute": "/Users/ana/Music/Timbrex/IRs/4x12 V30 SM57.wav"
      }
    },
    {
      "id": "delay1",
      "type": "delay",
      "bypass": false,
      "params": { "time": 380.0, "feedback": 0.35, "mix": 0.18 }
    },
    {
      "id": "reverb1",
      "type": "reverb",
      "bypass": true,
      "params": { "size": 0.5, "damping": 0.4, "mix": 0.12 }
    }
  ]
}
```

(Como arquivo de preset, o conteúdo é o mesmo, incluindo `global`.)

## Consequências

- Presets legíveis e pequenos, comparáveis em diff, independentes do esquema de parâmetros do host.
- Um só leitor/escritor serve para preset e estado do host (`Source/presets/PresetFormat.*`); testes de ida e volta cobrem os dois.
- Projetos salvos com o estado XML atual abrem com o mesmo som (conversão da "versão 0").
- Cada mudança futura de formato custa uma função de migração e um arquivo de teste.
- Ao aprovar, o TBX-206 copia o resumo deste ADR para `docs/ARCHITECTURE.md` §6 (critério de aceite).

## Plano de reversão

- Antes da primeira versão publicada não há presets de usuário: o formato pode mudar livremente.
- Depois, trocar de formato exige ler o JSON v1 para sempre (ou um conversor), como hoje fazemos com o XML antigo. Por isso o campo `version` existe desde a primeira versão.
