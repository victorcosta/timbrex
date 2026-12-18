# ADR-007: Reverb sobre algoritmos de referência

- Status: accepted (aprovado pelo usuário em 2026-12-18; um bloco por tipo, pedido do usuário no mesmo dia)
- Data: 2026-12-18
- Aprovação: usuário, em 2026-12-18
- Altera: ADR-005 (formato do preset passa à versão 2)

## Contexto

O reverb do TBX-408 e do TBX-413 (`FdnReverb`) é um algoritmo próprio. Os testes passam, mas medem coerência interna. No ouvido (usuário, 2026-12-16) os tipos soam "como se todos fossem o mesmo algoritmo", sombrios e graves: Room, Hall e Plate só diferem nos primeiros ~100 ms, e a cauda é a mesma FDN de 8 linhas.

O TBX-415 troca o algoritmo próprio por algoritmos conhecidos, um por tipo. Na rodada de audição de 2026-12-17, o usuário ouviu o reverb atual e 7 candidatos numa guitarra sintetizada, com nível igual e RT60 igual dentro de cada tipo, e escolheu as bases abaixo. Decisões do usuário no mesmo dia: código GPL-3 serve (é compatível com a AGPL-3); os controles podem mudar conforme o tipo; o Cloud (TBX-704) vira um tipo do reverb.

Problemas medidos nas bases, como vêm dos repositórios:

- Freeverb3: `setPreDelay` e `setRSFactor` (tamanho da sala) realocam; `throw(std::bad_alloc)` não compila em C++20.
- Dragonfly: as reflexões iniciais não passam pelo pré-delay.
- Dattorro do Plateau: o tanque, os filtros e os LFOs ficam presos a 44,1 kHz; não se protege de denormais.
- CloudSeedCore: 64 MB fixos por instância (buffers estáticos); `RandomBuffer` aloca ao mudar o Decay; o pré-delay salta sem crossfade; `ClearBuffers` leva 1 a 2 ms de uma vez.
- Nenhuma base entrega o RT60 pedido: o CloudSeed sai ~1,7× mais longo, e o Dragonfly Room precisou de "decay" 0,37 para 0,8 s.

## Opções consideradas

1. **Afinar o `FdnReverb`.** Sem dependência, mas o problema é de caráter, não de ajuste, e já foram duas rodadas (TBX-408 e TBX-413).
2. **Escrever cada algoritmo a partir dos artigos** (Dattorro, Griesinger, Välimäki). Sem código de terceiros, mas refaz o que já existe testado e reabre a calibração de ouvido do zero.
3. **Uma base só para todos os tipos** (ex.: CloudSeed com presets). Menos código, mas repete o problema atual: tipos que soam como o mesmo algoritmo.
4. **Uma base conhecida por tipo (escolhida),** ouvida e aprovada pelo usuário.

## Decisão

### Bases

| Tipo | Base | Licença | Origem | Como entra |
|---|---|---|---|---|
| Room | Freeverb3 `progenitor2` + `earlyref`, na cadeia do Dragonfly Room | GPL-2 ou posterior (Freeverb3); GPL-3 (Dragonfly) | michaelwillis/dragonfly-reverb `faf0322` | copiado |
| Hall | Freeverb3 `zrev2` + `earlyref`, na cadeia do Dragonfly Hall | o mesmo | o mesmo | copiado |
| Plate | Dattorro do Plateau | GPL-3 ou posterior | ValleyAudio/ValleyRackFree `86f02e4` | copiado |
| Spring | Spring Reverb do BYOD | GPL-3 | Chowdhury-DSP/BYOD `1cf22b6` | copiado (4 arquivos) |
| Spring (base) | `chowdsp_utils`, só os módulos que a mola usa | GPL-3 e BSD-3, por módulo | Chowdhury-DSP/chowdsp_utils `34db5bd` | `FetchContent` com commit fixo |
| Cloud | CloudSeedCore | MIT (pede crédito) | GhostNoteAudio/CloudSeedCore `deb21de` | copiado |

- **Copiado** quando precisamos corrigir o código para tempo real ou para C++20. Fica em `ThirdParty/<nome>/`, com a licença original ao lado, o commit de origem e um `PATCHES.md` que lista cada mudança. As mudanças são as mínimas; o resto fica igual ao original, para comparar com o repositório de origem.
- **`FetchContent`** quando usamos sem mudar (`chowdsp_utils`), como o JUCE e o Signalsmith. Cabeçalhos como `SYSTEM`.
- Créditos no README, com autor, licença e link de cada base.

### Correções no código copiado

- **Freeverb3:** o subconjunto mínimo que compila `earlyref`, `progenitor2` e `zrev2`; `throw(std::bad_alloc)` removido. O tamanho da sala (`setRSFactor`) e o wander do Hall são fixados no `prepare`, porque realocam.
- **Dattorro (Plateau):** as 3 correções de taxa de amostragem da audição (tanque dimensionado pela taxa real; filtros e LFOs na taxa real). A escala de tempo do tanque é fixada no `prepare`.
- **CloudSeed:** buffers no heap, alocados no `prepare` pelo tamanho da taxa real, em vez de 64 MB fixos; `RandomBuffer` sem alocar ao mudar o Decay; `ClearBuffers` em fatias (abaixo).

### Um bloco por tipo (decisão do usuário, 2026-12-18)

Cada tipo é um pedal próprio, com nome e parâmetros próprios, em vez de um bloco Reverb com seletor de tipo. O bloco `reverb` sai.

| Bloco (id, nome) | Parâmetros (ids) |
|---|---|
| `room`, "Room" | Decay (`size`), Pre-Delay (`predelay`), Mix (`mix`), Low Damp (`lowdamp`), High Damp (`damping`), Mod (`mod`) |
| `hall`, "Hall" | os mesmos do Room |
| `plate`, "Plate" | os mesmos do Room |
| `spring`, "Spring" | Decay (`size`), Mix (`mix`), High Damp (`damping`), Spin (`spin`) |
| `cloud`, "Cloud" | os do Room e Diffusion (`diffusion`) |

- Os 5 ficam na categoria Reverberação, com 2 instâncias cada (ADR-004). Os ids de parâmetro dentro do bloco são os do reverb antigo, para a migração ser só trocar o tipo.
- Parâmetros no host: o reverb tinha 8 por instância (com bypass); agora são 7 + 7 + 7 + 5 + 8 = 34 por instância de cada tipo. Total: 187 → 239.
- A cadeia padrão troca `reverb1` por `room1` (o tipo padrão do reverb era Room).
- O que Low Damp, High Damp e Mod fazem em cada motor está na tabela do TBX-415 no roadmap.

### Preset: formato versão 2 (ADR-005)

- A versão do formato sobe de 1 para 2. `migrateV1toV2` troca cada bloco `{ "id": "reverbN", "type": "reverb", "params": { "type": t, ... } }` por `{ "id": "<t>N", "type": "<t>" }`, com t = room, hall, plate ou spring (índice 0 a 3; ausente = room), mantendo `bypass` e os outros parâmetros. Os que o bloco novo não tem (ex.: `predelay` na mola) são ignorados, pela regra 6 do ADR-005.
- O estado antigo do host em XML ("versão 0") passa pela mesma troca.
- Os presets de fábrica são regravados na versão 2.
- A automação de `reverbN.*` em sessões antigas do DAW se perde, porque esses ids deixam de existir. O projeto ainda não teve release.

### DSP

- `Source/dsp/Reverb.*` substitui o `FdnReverb`: a parte comum a todos os tipos (pré-delay, lei do Mix, nível do wet, `ScopedNoDenormals`) mais um motor por base, escolhido na construção. Mesma forma de um Block do ADR-004 (`prepare`, `process`, `reset`, `getLatencySamples`). Cada bloco tem um `Reverb` com o seu motor.
- Decay de 0 a 1 vira RT60 por tabela calibrada com impulso, por tipo. Room, Hall, Plate e Spring mantêm as faixas do TBX-413 (os presets não mudam de tamanho); Cloud tem faixa própria e longa, calibrada ouvindo.
- A lei do Mix (`MixLaw.h`) continua, com o nível do wet calibrado com sinal de guitarra por tipo e por Decay. Mix 0 sai bit a bit igual à entrada.

### Tempo real

- Só o `prepare` aloca. Tudo o que realoca nas bases fica fixo nele (lista acima). `ScopedNoDenormals` no `process`.
- **Pré-delay** é uma linha nossa, suavizada, antes do motor, com o pré-delay interno de cada base em 0. Resolve a alocação do Freeverb3, as reflexões do Dragonfly fora do pré-delay e o salto do CloudSeed. A mola não usa pré-delay.
- **Sem troca de tipo no áudio:** cada bloco tem um motor só. Com mix 0 e no `reset()`, o motor pára e é limpo em partes, uma a cada 128 amostras: o CloudSeed em 30, a mola em 5, Room e Hall em 2, e a linha de pré-delay em uma parte própria. Nenhum bloco zera tudo de uma vez; a 192 kHz o pior bloco limpando ficou em 129 µs. Enquanto limpa, o motor não processa; depois, a entrada volta em 15 ms.
- **Latência:** `getLatencySamples()` continua 0. A mola reduz a taxa por 2 internamente e atrasa o wet ~2 ms; o seco não atrasa.

## Consequências

- **Memória:** o CloudSeed corrigido ocupa ~16 MB por instância a 48 kHz e ~64 MB a 192 kHz; as 2 instâncias do Cloud existem no pool mesmo fora da cadeia. A dos outros motores é medida no passo de testes e anotada aqui.
- **CPU:** medida por tipo (média e pior caso) no passo de testes; o `FdnReverb` atual é a referência.
- **Build:** código de terceiros passa a compilar no macOS, Windows e Linux; os avisos dele ficam escondidos (`SYSTEM` ou opções por arquivo). O CI é que confirma Windows e Linux.
- **Som:** presets e sessões com reverb mudam de som, como no TBX-408 e no TBX-413. Os presets de fábrica com reverb são revistos.
- **Interface:** cada bloco novo ganha cor e categoria de Reverberação (`BlockStyle`) e quadros na galeria.
- **Mola:** mono, banda até ~12 kHz.
- **Ajustes da implementação (2026-12-18):** o RT60 mínimo da Room ficou em 0,4 s (era 0,3 no TBX-413), porque as reflexões e a difusão do Dragonfly não deixam a cauda abaixo de ~0,36 s. No Cloud, o Normal já modula (é o som da audição), então o Mod é conferido por modular mais sem mudar a altura média, e não por "90% a ±10 cents". Os defeitos de terceiros achados nos testes estão nos `PATCHES.md`.
- **Licença:** o binário continua AGPL-3; o código GPL-3 e MIT entra com o aviso original. O Cloud absorve o TBX-704.
- Os testes do `EffectsTestsC` são reescritos para o `Reverb` (lista no TBX-415) e fixam os números como limites de regressão.

## Plano de reversão

Para tirar uma base só: apontar o bloco para outro motor e remover a pasta em `ThirdParty/` (ou o `FetchContent` do `chowdsp_utils`, no caso da mola). Voltar ao bloco Reverb único pede uma migração v2 → v3 que faça o caminho inverso (Cloud cai em Hall).
