# ADR-006: Pitch shift (Signalsmith Stretch e PSOLA próprio)

- Status: accepted (aprovado pelo usuário em 2026-12-17, ao testar e dar o TBX-409 como feito)
- Data: 2026-12-17
- Aprovação: usuário, em 2026-12-17

> **2026-12-28, TBX-744:** o Harmonizer saiu do Timbrex, a pedido do usuário: não gostou do som. O PSOLA abaixo fica como histórico; Pitch e Octaver continuam.

## Contexto

O TBX-409 pede três blocos: Pitch (transposição), Harmonizer (vozes em intervalo fixo) e Octaver (oitava abaixo e acima). Ao vivo, com guitarra, os critérios que decidem são três: a nota precisa sair afinada, a voz transposta não pode chegar tarde demais, e o processamento não pode alocar memória nem ter picos de CPU na thread de áudio.

Medidas a 48 kHz, feitas antes da escolha:

| Algoritmo | Atraso da voz | Notas isoladas (guitarra sintetizada, YIN) | Acordes |
|---|---|---|---|
| Signalsmith Stretch, bloco de 1024 | 21 ms | sem tom nas notas graves | espalha |
| Signalsmith Stretch, bloco de 2048 | 43 ms | até ~5 cents; em tons estáveis, até ~16 | espalha os graves (13 a 29% da energia nos harmônicos certos, contra ~90% no seco) |
| Signalsmith Stretch, padrão (5760) | 120 ms | até ~44 cents no Mi grave | correto (81 a 100%) |
| Granular (2 leituras com crossfade) | ~20 ms | perde a nota em parte dos casos; soa ondulado | ondula |
| PSOLA com YIN | ~29 ms | 0 cents | falha (um período só) |

A causa do erro do Stretch está na própria biblioteca. Ao transpor, a fase de saída usa o desvio de frequência da entrada sem escalar, então o erro cresce quando a janela encurta. Com 0 semitons a saída é exata.

O usuário ouviu os quatro algoritmos numa guitarra sintetizada, com notas graves, uma melodia e um acorde de Mi.

## Opções consideradas

1. **Signalsmith Stretch em todos os blocos.** É polifônico, mas a voz chega 43 ms depois e as notas saem alguns cents fora.
2. **PSOLA em todos.** É afinado e tem pouco atraso, mas não funciona em acordes.
3. **Granular.** Não traz dependência, mas soa ondulado e perde a nota em casos comuns.
4. **Misto (escolhido):** PSOLA no Harmonizer, que é usado com notas isoladas, e Signalsmith com bloco de 43 ms no Pitch e no Octaver, que precisam de acordes.

## Decisão

- **Dependência:** Signalsmith Stretch 1.4.0 e signalsmith-linear 0.6.4, ambos MIT (compatíveis com a AGPL-3), via `FetchContent` com tag fixa. No macOS a FFT vem do Accelerate, que é do sistema; nas outras plataformas, da FFT própria da biblioteca. Os cabeçalhos entram como `SYSTEM`.
- **Pitch e Octaver** (`Source/dsp/PitchShifter.*`): um `SignalsmithStretch` mono por voz, `configure(1, 43 ms, 43/4 ms)` em amostras da taxa atual, sem `splitComputation`, com semente fixa para a saída ser determinística.
- **Harmonizer** (`Source/dsp/Harmonizer.*`): PSOLA próprio.
  - O `YinDetector` do afinador mede o período a cada 5 ms, com janela de 256 amostras a 12 kHz.
  - As marcas de análise ficam a um período de distância, cada uma ajustada ao pico positivo da onda a até 1/4 de período da posição prevista. Os grãos têm 2 períodos com janela de Hann. A fonte do grão é lida em posição fracionária, com interpolação de Hermite.
  - Sem o ajuste ao pico, o nível da voz variava até ~5 dB em +7 conforme a fase em que a nota começava (achado da revisão).
  - Sem tom, os grãos usam 5 ms; o último período vale por mais 100 ms quando a detecção falha.
  - A latência informada é de 2 períodos de 70 Hz mais 3 amostras (~29 ms), para o grão mais grave já ter entrado inteiro. A voz chega entre esse valor e ele mais 1 período da nota (31,6 ms a 196 Hz).
  - Abaixo de 70 Hz (Drop C, 7 cordas) a nota é tratada como sem tom. Descer o limite a 60 Hz custaria ~4 ms a mais de latência.
- **Latência:** só a voz transposta atrasa. O seco passa sem atraso e intacto, e `getLatencySamples()` continua 0, como num delay. A voz sai da média de L e R e entra igual nos dois canais, enquanto o seco segue estéreo.
- **Tempo real:** só o `prepare` aloca.
  - Os buffers do Stretch são dimensionados no `configure`. As cópias de estado (`stashedInput = stft.input`) usam `assign` com o mesmo tamanho, e a cópia da entrada fica limitada a bloco + intervalo, então não é preciso partir o buffer do host.
  - O `TimbrexEffectsTestsD` conta 0 alocações em `process`, setters e `reset`, com silêncio, tom, silêncio e ruído, a 22,05, 48 e 192 kHz, e blocos de 1 e 4096. O `TimbrexTests` faz a mesma conta na cadeia, com intervalo trocando durante o áudio.
  - O Stretch processa sempre, mesmo com ganho 0, para a voz voltar sem resto velho.
- **Build:** CMake 3.24+ (o Stretch pede). No MSVC, `/bigobj` no `PitchShifter.cpp`. Fora do macOS a FFT é a embutida: as medidas de CPU daqui não valem para ela, e o Windows e o Linux só ficam verificados pelo CI.

## Consequências

- **CPU** (bloco de 128 a 48 kHz, macOS):
  - Pitch com 1 voz: ~8 µs de média (0,3%) e pior caso de 40 a 120 µs.
  - Octaver com 2 vozes: ~16 µs (0,6%) e pior caso de 75 a 180 µs.
  - Harmonizer: ~12 µs (0,45%) e pior caso de 35 a 70 µs.
  - Os picos do Stretch vêm da FFT feita de uma vez a cada intervalo. A 192 kHz, com 2 vozes, o pior caso medido na revisão foi 266 µs de 667 µs (40% do prazo).
  - Instâncias que entram na cadeia no mesmo bloco fazem a FFT no mesmo instante: com 2 Octavers e 2 Pitches são até 6 vozes alinhadas, o que pode estourar o prazo a 192 kHz com blocos pequenos.
  - O `splitComputation` espalharia esse custo, mas acrescenta um intervalo (~11 ms) de latência. Fica para o TBX-701 (orçamento de processamento).
- **Limites conhecidos, que o usuário aceitou ouvindo:**
  - No Pitch e no Octaver a voz chega ~43 ms depois do seco.
  - Em tons estáveis, a afinação do Stretch erra até ~16 cents: sai aguda subindo e grave descendo.
  - Em acordes, o Stretch transpõe, mas espalha. No acorde de 110 + 139 Hz em +6, 37% da energia vai para os harmônicos transpostos e 8% fica nos originais; o seco teria ~90% nos harmônicos. Em 220 + 277 Hz, são 69%.
  - No Harmonizer, acordes falham.
- Os testes em `Tests/EffectsTestsD.cpp` fixam esses números como limites de regressão, e os comentários dizem de onde eles vêm.
- O shimmer do reverb (TBX-413) pode usar o `PitchShifter`, porque ali a latência não importa.

## Plano de reversão

Trocar o algoritmo de um bloco não muda os ids de parâmetro (o preset não muda). Para tirar o Stretch: remover as duas declarações do `FetchContent`, o link `signalsmith-stretch` e o `PitchShifter`, e apontar Pitch e Octaver para outro DSP com a mesma interface (`setVoice`, `setDryGain`, `process`).
