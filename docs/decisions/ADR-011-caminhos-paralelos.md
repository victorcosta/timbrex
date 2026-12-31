# ADR-011: Caminhos paralelos

- Status: accepted em 2026-12-26. Em 2026-12-27 o usuário aprovou uma divisão por cadeia, o Mix opcional (§2b, alternativa 1), arrastar Split, Mix e cartões (§4b, com pergunta fora dos casos seguros) e a lista `splits` com o aviso no arquivo (§7 e §7b). Implementado, com o atraso por caminho (§2), testado no app e aprovado pelo usuário em 2026-12-27.
- Data: 2026-12-26
- Tarefa: TBX-708 (Cadeia livre com caminhos paralelos)
- Relaciona: ADR-004 (cadeia e troca sem trava), ADR-005 (formato, que passa à versão 5), ADR-008 (orçamento), ADR-009 (transições e caudas), ADR-010 (cenas)
- Maquete: `docs/design/parallel-paths.html`

## Contexto

A cadeia é uma fila só. O usuário quer dividir a guitarra em dois caminhos e juntá-los antes da saída: um amp de cada lado, ou delay num caminho e reverb no outro.

O que o código já garante:

- A cadeia é uma lista plana, imutável, publicada sem trava. Cenas, desfazer, caudas e automação seguem o id do bloco, não a posição.
- Cada bloco informa a própria latência, e um bloco desligado atrasa o sinal na mesma medida.

Medido em 2026-12-26 (Apple M5):

| | 48k/128 | 96k/64 |
|---|---|---|
| 1 amp + cab, captura do Twin do usuário | 2,4 % do prazo | 3,8 % |
| 2 amps + 2 cabs, a mesma captura | 4,8 % | 7,5 % |
| 2 amps + 2 cabs, WaveNet padrão | 9,3 % (p99 17 %) | 19,4 % (p99 44 %) |
| Latência de cada pedal com oversampling | 6 amostras | 6 amostras |
| Latência do Amp com captura de 48 kHz | 0 | 138 amostras |

Sem alinhar, 6 amostras de diferença entre os caminhos cancelam a região de 4 kHz na soma, e 138 amostras a 96 kHz, a de 350 Hz.

## Opções para a forma da cadeia

| Opção | Benefício | Custo |
|---|---|---|
| **1. Uma divisão por cadeia, com dois caminhos (recomendada)** | cobre os dois exemplos; a cadeia continua uma lista plana, com quatro trechos: antes, A, B e depois | sem divisões dentro de divisões |
| 2. Várias divisões, uma depois da outra | mais arranjos | tela mais complexa; pode vir depois sem mudar o desenho |
| 3. Grafo livre, com cabos | qualquer ligação | outra tela, validação de ciclos, desfazer e transições refeitos |

## Decisão

### 1. Forma

`antes → divisão → A e B → união → depois`. A divisão manda o mesmo sinal aos dois caminhos. A união soma os dois e segue para os blocos de depois. A forma é do preset e igual nas quatro cenas; o liga/desliga e os ajustes de cada bloco continuam por cena.

### 2. União

Sete controles, num bloco fixo chamado **Mix**: `Level`, `Pan` e `Delay` de cada caminho, e `Invert B`.

- **Soma:** no centro, cada caminho entra com metade. Dois caminhos iguais soam como um só, sem subir o volume. Todo à esquerda, o caminho sai inteiro em L e nada em R. Com A à esquerda e B à direita, cada lado tem o volume de um caminho.
- **Caminho estéreo:** no centro mantém os lados. Ao ir para um lado, o outro é somado a ele: no extremo, (L + R) / 2. O que estiver em oposição de fase entre L e R cancela.
- **Level:** Off a +12 dB, 0 dB de fábrica. **Invert B** inverte a polaridade: duas capturas podem se cancelar nos graves.
- **Delay A / B:** 0,0 a 40,0 ms, passo de 0,1 ms, padrão 0,0 ms. O knob usa `skew=0,5`: 1 ms ocupa mais curso que numa escala linear e 20 ms fica depois da metade, favorecendo os ajustes pequenos. Cada caminho recebe o mesmo atraso fracionário nos seus dois canais, antes de Level, Pan, Invert e soma; logo preserva a imagem estéreo de cada caminho. A linha circular é preparada fora do callback (até 8.192 amostras por canal a 192 kHz), o reset só invalida o histórico e não limpa memória na thread de áudio. A leitura usa Lagrange de terceira ordem (linear só abaixo de uma amostra), e uma mudança troca os taps com smoothstep em 20 ms. Girar o knob com som tocando encadeia várias dessas trocas: o usuário ouviu um leve estalo e uma leve desafinação enquanto gira, e aceitou. Trocar de cena não tem esse efeito. Uma nova mudança durante a transição termina a atual e parte para o valor mais recente.
- **Haas e mono:** atraso diferente entre caminhos é escolha artística, não compensação de latência. Não muda a latência informada à DAW nem o alinhamento automático do §3. O Timbrex não corrige o efeito abaixo; só a dica do knob avisa.
  - **Separados** (A em L e B em R na saída estéreo, com ou sem Mix): cada lado mantém o timbre, e o atraso só abre a imagem.
  - **Somados** (saída mono, ou Mix com os Pans no centro, mesmo em estéreo): há comb filtering. Com caminhos iguais e diferença D entre os atrasos, o nível em cada frequência f é |cos(π f D)|: some em 1/(2D), 3/(2D)..., e fica inteiro em 1/D, 2/D... Com 1 ms, somem 500, 1500 e 2500 Hz; com 10 ms, 50, 150 e 250 Hz.
  - Com um caminho mais baixo os vales ficam mais rasos, e o Invert B troca os picos pelos vales. Caminhos diferentes só interferem no que têm em comum. O mesmo atraso nos dois não muda o timbre.
  - A soma também pode acontecer fora do Timbrex: uma caixa mono ou a DAW em mono.
- **São da cena:** uma cena pode usar só o amp A, e outra os dois.
- **No host:** sete parâmetros novos, no fim da lista. A automação que já existe não muda.

### 2b. Mix opcional (pedido e aprovado pelo usuário em 2026-12-27)

Sem Mix, os caminhos vão separados até a saída. Com Mix, eles se juntam e a cadeia continua, como no §2.

A saída do Timbrex tem dois canais (L e R). O que fazer com um caminho que já é estéreo, sem Mix:

| Alternativa | Como soa | Limite |
|---|---|---|
| **1. A em L e B em R (aprovada pelo usuário em 2026-12-27)** | cada caminho sai no seu lado. Um caminho estéreo é somado a mono, (L + R) / 2: a largura se perde, e o que estiver em oposição de fase entre L e R cancela | dois caminhos estéreos não cabem lado a lado em duas saídas |
| 2. Saídas separadas: A em 1/2 e B em 3/4 | cada caminho mantém o seu estéreo, e cada um vai a uma saída da interface ou a um canal da DAW | precisa de 4 saídas, de escolher as saídas no app, e de a DAW aceitar várias saídas num efeito (Logic e GarageBand só aceitam em instrumentos, a confirmar). Com 2 saídas, cai na alternativa 1. Tarefa própria |
| 3. Sem Mix não existe; o Mix vem pronto com A em L e B em R | igual à 1 no som | o Mix sempre aparece na tela |

**Na alternativa 1:**
- **Níveis sem Mix**, com Level em 0 dB: L = (A_L + A_R) / 2 e R = (B_L + B_R) / 2. Conteúdo igual nos dois canais mantém o nível; sem relação entre eles, cai cerca de 3 dB; em oposição de fase, cancela.
- **Saída mono** (faixa mono da DAW, ou o app com uma saída), com ou sem Mix: (A_L + A_R + B_L + B_R) / 4, com o Level de cada caminho. O Pan não vale. Dois caminhos iguais mantêm o nível; em oposição de fase, cancelam, e o Invert B serve para corrigir isso.
- **Volume e Delay:** cada caminho tem Level e Delay no fim, junto da etiqueta L ou R. São os mesmos parâmetros `mix1.levela`, `mix1.levelb`, `mix1.delaya` e `mix1.delayb`; o atraso continua antes da saída L/R. O Pan não vale, porque o lado é fixo, e o Invert B continua.
- **Depois dos caminhos** não há blocos. O + no fim oferece **Add Mix**.
- **Pôr o Mix:** ele entra com A em L, B em R e os mesmos Levels, então o som não muda. Depois disso dá para acrescentar blocos depois dele.
- **Tirar o Mix:** só se não houver blocos depois dele; se houver, a mensagem pede para tirá-los ou levá-los para os caminhos. Se o Pan não estava nos extremos, o som muda: o app pergunta antes.
- **No som:** a mesma união do §2, com os lados fixos. Pôr e tirar o Mix não corta nem mexe nas caudas, porque a cadeia é a mesma.
- **Montar direto pela tela:** no menu do bloco, **Split to L and R**. O bloco e os que vêm depois dele ficam no A, e o B começa como cópia deles. Sem vaga para algum, o app pergunta se o B começa vazio (Dry). Se a cadeia já saía estéreo, avisa que cada lado passa a ser mono.
- **Preset:** `"joined": false` na divisão; Level, Pan e Invert continuam gravados. **Cenas:** ter Mix é do preset, como a divisão; Level e Pan são da cena. **Automação:** sem Mix, os Pans existem na DAW e não fazem efeito; a dica do Level diz isso. **Desfazer:** pôr e tirar o Mix são um passo cada.
- **Tela:** sem Mix, as duas linhas vão até o fim da cadeia, com "L" e "R" e o Level de cada uma. Com Mix, como no §8.

### 3. Alinhamento

O caminho mais curto recebe um atraso igual à diferença de latência entre os dois. A latência informada ao host passa a ser: antes + o maior dos dois caminhos + depois. Só a latência conhecida é alinhada; a distância do microfone gravada numa captura ou IR, não.

### 4. Criar, mudar e desfazer

**O caminho B começa como cópia:** é uma segunda instância do mesmo tipo (`amp1` → `amp2`), com os mesmos ajustes e o mesmo arquivo. Ela ocupa uma das quatro vagas do tipo e tem seus próprios parâmetros no host. Sem vaga, a opção fica desativada com o motivo ("all 4 Amp blocks are in use"). Quem não quer a cópia usa **Run in Parallel with X**, que não cria nada.

| Ação | O que acontece |
|---|---|
| **Add Parallel Path** num bloco | A fica com ele, e B começa com uma **cópia** (mesmos ajustes e arquivo). O som não muda até você mexer. Depois, troque o modelo ou a captura do B |
| **Run in Parallel with X** | o bloco vai para o caminho B, ao lado do anterior. É o caso do delay e do reverb |
| Arrastar um cartão | entre os caminhos, para antes ou para depois |
| Tirar o último bloco de um caminho | ele fica como **Dry**: passa o sinal limpo, útil para somar limpo e distorcido |
| **Remove Path A / B** | os blocos do caminho saem, e os do outro voltam à fila |

**Mover o Split e o Mix** (proposta de 2026-12-27, maquete): arrastar o ponto para o lado, ou Alt+←/→ com ele selecionado.

| Ao atravessar um bloco comum | Resultado | Impacto |
|---|---|---|
| **1. Copiar para os dois caminhos (recomendada)** | cada caminho fica com o seu; o som não muda até você mexer, mas amp, drive e compressor trabalham em cada caminho em vez da soma | gasta uma vaga do tipo e mais CPU; sem vaga, o ponto para e a barra de status diz por quê |
| 2. O bloco vai só para o A | o B perde o bloco (passar o Mix por um Cab deixa o B sem gabinete) | não gasta vaga, mas o som muda na hora |
| 3. Não mover os pontos | só arrastar cartões | o mais simples; para um Cab de cada lado são duas ações |

- **De volta para dentro:** blocos iguais (mesmo tipo, ajustes e arquivo) no fim dos dois caminhos viram um só. Diferentes, o ponto para: arraste o cartão.
- **Os dois caminhos vazios:** a divisão some.
- **No som:** mover um ponto é o fade da cadeia inteira (~30 ms), com as caudas; vários passos num arraste são uma troca só.

Cada ação é um passo de desfazer.

### 4b. Quando mover um ponto não muda o som (medido e aprovado em 2026-12-27)

Medido com `TimbrexTests --move`: notas de guitarra que se renovam, um Green Drive no caminho A, um EQ e um Chorus no B, e quatro ajustes do Mix (centro; centro com o B a -9 dB; A em L e B em R; A meio à esquerda com o B no centro a -6 dB). O número é quanto a saída muda, em dB abaixo do sinal; -40 ou menos conta como igual.

| Bloco atravessado | Split para a esquerda | Mix para a direita, no centro | Mix para a direita, A em L e B em R |
|---|---|---|---|
| EQ, Delay, Tremolo, Wah no pedal | igual | igual | igual |
| Boost | igual | igual neste nível; com sinal forte ele satura | igual neste nível |
| Cab, Hall, Plate, Spring, Chorus, Phaser, Rotary, Dual Delay | igual | igual | **muda** (-3 a -10 dB): o bloco soma ou mistura os lados que o Mix ia separar |
| Amp, Compressor, os 8 drives, Wah automático | igual | **muda** (-5 a -27 dB, e até 5,8 dB mais baixo): distorcer cada caminho não é o mesmo que distorcer a soma | **muda** |
| Gate | igual | igual só com o sinal acima do limiar | **muda** |
| Room, Cloud | muda (-38 e -13 dB): o reverb tem sorteio ou modulação própria | muda | muda |
| Pitch, Harmonizer, Octaver | igual se os dois começam juntos | **muda** muito: o tom é detectado em cada caminho | **muda** |

**Mesmos ajustes não bastam.** O mesmo bloco, com os mesmos ajustes e o mesmo sinal, ligado 1,4 s depois:

| | Diferença |
|---|---|
| Gate, Amp, Cab, Compressor, EQ, Wah, drives, Boost, Delay, Dual Delay, Spring | nenhuma (-65 dB ou menos): o estado antigo se perde |
| Hall, Room | -22 e -26 dB: outra modulação na cauda |
| Plate, Cloud, Chorus, Phaser, Tremolo, Rotary, Pitch, Harmonizer, Octaver | -12 a +2 dB: cada um está noutro ponto do movimento |

Juntar dois Chorus iguais, por exemplo, faria os dois lados oscilarem juntos, e o som perderia abertura.

**Regras propostas** (o som nunca muda em silêncio):

- **Split para a esquerda, por cima de X:** automático, menos com Room, Cloud, Pitch e Octaver, cujo estado não se copia com o som tocando (até 2,4 dB de diferença por um instante, medido no protótipo). Nesses, o app pergunta.
- **Mix para a direita, por cima de X:**
  - automático com EQ, Delay, Tremolo e Wah no pedal, com qualquer Pan e Level;
  - automático com Cab, Hall, Plate, Spring, Chorus, Phaser, Rotary e Dual Delay, se os dois Pans estão no centro **em todas as cenas**;
  - nos outros casos o ponto para, e a pergunta diz o motivo: "Each path would drive its own Rato, so the sound will change." Opções: **Copy to Both Paths** ou **Cancel**. A alternativa sugerida é arrastar o cartão para um caminho só.
- **Pontos para dentro (juntar dois blocos num só):** automático só se as três condições valem:
  1. mesmo tipo, mesmo arquivo e mesmos ajustes em **todas as cenas**, sem automação mexendo neles agora;
  2. é um bloco da primeira linha da tabela de estados, sem movimento próprio;
  3. ao juntar pelo Mix, a regra de linearidade acima também vale.

  Se algo falha, o ponto para e diz o quê: "Amp 1 and Amp 2 have different settings in Scene C." Nada é descartado; o usuário apaga ou arrasta o bloco que quiser.
- **Delay e reverb com cauda soando:** os de antes terminam no lugar em que estavam, com os ajustes de antes. Quando esse lugar fica antes do bloco novo (Split para a esquerda, ou Mix de volta), o eco passa também por ele e repete um pouco mais: até 3,4 dB a mais no primeiro segundo, medido com um Delay. O app avisa.
- **Como as regras são conferidas:** `testPointMoves` sorteia ajustes, Levels, Pans, polaridade e nível de entrada, em todos os tipos, e exige que a saída não mude onde o app não pergunta. Com a regra desligada de propósito, o teste falha em 45 casos.
- **Vagas:** sem vaga do tipo, a cópia não é possível, e a mensagem diz por quê.
- **CPU:** a regra do ADR-008 não muda: aviso e confirmação por padrão; bloqueio só com a trava opcional ligada.
- **As medidas não são prova geral:** valem para os sinais e ajustes testados. Só entra na lista automática o tipo com uma condição verificável no código; na dúvida, o app pergunta.
- **Cenas:** a cópia recebe, em cada cena, os ajustes do original naquela cena.
- **Automação:** a cópia tem parâmetros próprios na DAW (`amp2.*`). A barra avisa: "Automation of Amp 1 now affects only path A". Ao juntar, o bloco que sai deixa de ter efeito, e a barra avisa também. O limite de quatro blocos por tipo continua: sem vaga, a cópia é recusada com aviso.

### 5. Trocas no som

- **Mudar um bloco dentro de um caminho:** a transição local do ADR-009. Se a latência do caminho muda, o atraso do outro passa do valor antigo ao novo nos mesmos 10 ms.
- **Criar a divisão com a cópia:** sem corte, porque a soma é igual ao que já tocava.
- **Remover um caminho ou mover um bloco entre eles:** o fade da cadeia inteira (~30 ms), com as caudas.
- **Troca de cena:** nada muda no ADR-010.
- **Caudas na troca de preset:** cada caminho leva as dele, com o nível e o pan que tinha.

### 6. CPU

Os dois caminhos rodam um depois do outro, na mesma thread de áudio, e a estimativa soma os dois. Dividir entre núcleos fica fora: em buffers pequenos, sincronizar as threads custa parte do ganho e aumenta o risco de estouro.

### 7. Formato versão 5, pronto para várias divisões

```json
"chain": [ { "id": "gate1" }, { "id": "amp1" }, { "id": "cab1" }, { "id": "hall1" } ],
"splits": [ { "at": 1, "a": 2, "joined": true, "b": [ { "id": "amp2" }, { "id": "cab2" } ], "mix": { "levela": 0, "pana": -1, "delaya": 0, "levelb": 0, "panb": 1, "delayb": 0, "invertb": false } } ]
```

- `chain` traz a cadeia como uma fila: antes, o caminho A e depois. Uma versão antiga abre só com o A, com aviso, e o som continua coerente.
- `splits` é uma lista, em ordem. Cada item diz onde o A começa em `chain` (`at`), quantos blocos ele tem (`a`, 0 = Dry), os blocos do B e os ajustes do Mix daquela cena. Blocos do B usam o mesmo formato dos de `chain`.
- Nas cenas, os ajustes do Mix entram por divisão: `"scenes": { "B": { "split1": { "pana": 0 } } }`. Os blocos do B entram pelo id, como os outros.
- **Agora:** uma divisão. Um arquivo com mais de uma abre com a primeira; as outras ficam só com o caminho A delas, com aviso.
- **Quando houver várias:**
  - um arquivo de hoje é uma lista de um item e abre igual, sem conversão;
  - gravar mais de uma sobe o formato para a versão 7 (a 6 ficou com o tempo global, ADR-012), para este Timbrex avisar antes de salvar por cima e perder as outras;
  - os parâmetros `mix1.*` ficam como estão, e a segunda divisão acrescenta `mix2.*` no fim da lista do host. A automação de hoje continua valendo.
- **Garantia para o futuro:** na etapa 2 entram no repositório arquivos da versão 5 (caso de referência, caminho vazio de cada lado, divisão no começo e no fim, Mix diferente por cena) com a saída de áudio medida. Quem ampliar o suporte tem de abri-los com o mesmo som.
- **O que muda no código para ampliar:** o motor hoje tem quatro trechos fixos (antes, A, B e depois) e uma união. Transições, caudas, alinhamento e estimativa já trabalham por trecho; os limites, a união e os atrasos passam a ser uma lista. A tela precisa de mais espaço.
- Sem divisão, `splits` não é gravado, e as versões 0 a 4 abrem iguais.

### 7b. Compatibilidade (aprovada em 2026-12-27)

- **Hoje (verificado):** um Timbrex que lê um preset de formato mais novo carrega o que entende e mostra "Preset from a newer Timbrex version: only what this version understands was loaded". **Mas salvar por cima gravava sem perguntar**, embora o ADR-005 (regra 3) peça um aviso antes. Era um defeito antigo.
- **Na primeira versão com caminhos:**
  - **Ao salvar um preset de formato mais novo:** o Save pergunta antes: "This preset was made in a newer Timbrex. Saving over it loses what this version can't open." A ação é **Save a Copy**, que abre o salvar com o nome e " (copy)". Substituir o original só escrevendo o nome dele e clicando em **Replace**. *Já implementado.*
  - **Numa sessão da DAW de versão mais nova:** o app avisa ao abrir a janela. Quem salva a sessão é a DAW; o Timbrex não consegue impedir. *Já implementado.*
  - **Arquivo diz o que se perde:** o preset de formato 5 com divisão leva `"downgrade": "Only path A of the split is loaded. It may sound different."`. Desta versão em diante, um Timbrex mais antigo que o arquivo mostra esse texto em vez do aviso genérico. Vale para as próximas mudanças de formato também.
- **O que não dá para mudar:** as builds de teste já baixadas (formato 3) abrem só o caminho A, mostram o aviso genérico e gravam por cima sem perguntar. Ainda não há versão publicada, então o risco fica só com quem testa a build de teste.
- **Várias divisões no futuro:** gravar mais de uma sobe o formato para 7, e esta versão abre a primeira divisão e avisa com o texto do arquivo.
- **Alternativa descartada:** gravar de um jeito que as versões antigas recusem o arquivo. O original ficaria protegido, mas uma sessão da DAW abriria sem o som do projeto, o que é pior.
- **Testes:** arquivos de formato 5 no repositório, com o som medido (caso de referência, sem Mix, caminho vazio, divisão no começo e no fim, Mix por cena), mais um arquivo de formato 7 feito à mão com duas divisões, aberto por esta versão.

### 8. Interface

Com Mix: os dois caminhos se juntam no cartão Mix e a cadeia continua. Sem Mix: as linhas vão até o fim, com L e R. Os dois casos estão na maquete.

Na área da divisão, os cartões ficam em duas linhas, na altura compacta (64 px), com A em cima. O Mix é um cartão estreito na união. A cadeia de 240 px comporta as duas linhas; na janela baixa ela passa de 104 para 176 px só quando há divisão.

### 9. Testes de aceite

- **Caso de referência:** Gate, divisão, Green Drive, Amp, Cab e Delay no A, Compressor, Amp e Cab no B, Mix com A à esquerda e B à direita, Hall depois. L tem que sair igual ao caminho A sozinho, R igual ao B, e o Hall mantém os lados separados. **Já passa no código**, sem a tela.
- **Mix:** Level (Off, 0 e +12 dB), Pan nos extremos e no centro, Invert, caminho já estéreo indo para um lado, saída mono. **Já passa**.
- **Delay Haas:** 0,0 ms é transparente; impulso de 5,3 ms mede a posição certa em 44,1/48/96/192 kHz e buffers de 32/128/1024; Lagrange no pior tap fracionário a 44,1 kHz não perde mais que 0,8 dB em 10 kHz; automação consecutiva fica finita e sem salto; reset não lê história anterior; `amount == 0` é idêntico ao sinal anterior; Delay A/B não alteram a latência declarada ao host.
- **Depois da união:** cada tipo de efeito com L e R diferentes na entrada, conferindo quais mantêm os lados e quais somam, contra a tabela do indicador estéreo.
- **Preset e sessão da DAW:** ida e volta do caso de referência, com cenas; arquivo da versão 5 com duas divisões abrindo neste Timbrex; versões 0 a 4 abrindo iguais.
- **Cenas e desfazer:** Mix diferente por cena; criar, mover pontos e cartões, e remover caminhos, com desfazer e refazer tudo voltando ao começo e ao fim.
- **Tela:** galeria em 1280×800 e 960×600, teclado, leitor de tela e indicador mono/estéreo nos dois caminhos.

## A provar no protótipo

- [x] dois caminhos iguais dão a mesma saída da cadeia simples, amostra a amostra
- [x] alinhamento com pedais e com amp reamostrado, inclusive ao trocar bloco com som tocando, sem estalo (até 1,2x o regime)
- [x] custo do callback com dois amps, dois cabs, delay e reverb em 48k/128 e 96k/64
- [x] criar a divisão com som tocando, sem corte

### Resultados do protótipo (2026-12-26)

Código fora da `develop`, em `.claude/worktrees/proto-503`, sem commit. Medido num Mac com Apple M5.

- **Dividir com som tocando:** sem corte nem estalo nos 29 tipos de bloco (salto até 1,01x o regime). A cópia soa como o original em 23 deles. Nos reverbs a diferença é de até 0,4 dB; no Cloud, no Pitch e no Octaver, de até 2,4 dB por um instante, porque o estado deles não dá para copiar no áudio.
- **Como a cópia continua o original:** delay e reverb ouvem antes o passado (`InputHistory`, do ADR-010). Chorus, Phaser, Tremolo, Rotary e Harmonizer copiam o estado no começo do callback em que a divisão entra; sem isso, o som caía até 5,6 dB.
- **Alinhamento:** exato. Com 6 amostras num caminho só, 4 kHz soma inteiro. Pôr, tirar e trocar um amp reamostrado (138 amostras a 96 kHz) num caminho não estala.
- **Mexer num caminho com som tocando:** 11 edições testadas, salto até 0,93x o regime. Só tirar um caminho usa o fade da cadeia inteira.
- **CPU** (um caminho com amp, cab e delay, o outro com amp, cab e room, a captura do Twin):

  | | mediana | p99 |
  |---|---|---|
  | 48k/128 | 5,9 % do prazo | 11 % |
  | 96k/64 | 9,5 % | 26 % |

- **Uso ao acaso:** 2.400 ações com o áudio rodando, com cenas e 81 divisões, sem alocar no áudio e sem avisos do ThreadSanitizer e do AddressSanitizer.
- **Quem não divide:** a suíte antiga passa inteira. A lista de parâmetros do host só cresce no fim, de 705 para 710 (712 com o Delay A/B).
- **Feito depois do protótipo (2026-12-27):** caudas de cada caminho na troca de preset, estimativa de CPU com os dois caminhos e revisão do código de áudio (8 problemas, todos corrigidos; a segunda leitura achou mais 2, corrigidos).
- **Falta:** preset, cenas, desfazer, mover cartões e pontos, indicador mono/estéreo e tela.

### Resultados do Delay Haas (2026-12-27)

Medido no mesmo Mac Apple M5 do protótipo, com `TimbrexTests --parallel`:

- **Impulso e taxa:** `5,3 ms` chegou à posição temporal esperada em 44,1, 48, 96 e 192 kHz, com callbacks de 32, 128 e 1.024 amostras. Em `0,0 ms`, a união sem Mix ficou transparente dentro de `1e-6`.
- **Interpolação:** no pior tap fracionário (`220,5` amostras a 44,1 kHz), um seno de 10 kHz perdeu `0,74 dB`; o limite do teste é `0,8 dB`.
- **Automação:** mudanças `0 → 15 → 40 → 0 ms` durante os crossfades ficaram finitas; o maior salto adjacente observado foi `0,0115` para seno de 440 Hz a 48 kHz. `amount == 0` devolveu cada amostra original.
- **Saída mono:** com senos iguais nos dois caminhos e 1 ms só no B, 8 frequências de 100 Hz a 3,3 kHz bateram com a conta do §2 (erro menor que `0,00001`), com e sem Mix. Pelo processador inteiro, numa faixa mono, 500 Hz some e 1 kHz fica igual. Em estéreo, com A em L e B em R, os dois lados mantêm o nível.
- **Estado e host:** reset O(1) não leu conteúdo anterior; cenas, preset v5, estado da DAW e undo/redo mantiveram Delay A/B; os delays não alteraram a latência declarada à DAW.
- **CPU:** em 48 kHz/128, com sinal contínuo e três medições, o `PathMix` custou de `0,68` a `0,89 µs` em 0 ms e de `1,48` a `1,71 µs` com A e B em 40 ms: cerca de `0,8 µs` a mais por callback (`0,03%` do prazo de `2.667 µs`).
- **AddressSanitizer:** testes de caminhos e galeria sem erro de memória, em build otimizado (`RelWithDebInfo`). Em Debug, duas edições a 96 kHz falham (trocar o amp do B por EQ e tirar a captura dele): a captura custa 26,6 % do prazo nesse build, a estimativa dá 85,5 % e 85,3 %, e acima de 85 % o app usa o fade da cadeia inteira. Com o custo da captura fixo em 1 %, no mesmo binário, as duas passam.
- **ThreadSanitizer** (depois das mudanças em `prepare`, `startLocal` e `startFork`): nenhuma corrida de dados nos testes de caminhos, de cenas, na suíte principal e na galeria. A galeria só vai até o fim com os tempos medidos de CPU reduzidos numa cópia, porque a lentidão do build aciona os avisos de CPU.
- **Limite conhecido:** nos 20 ms da troca soam dois atrasos ao mesmo tempo, então algumas frequências podem cair por um instante. Não foi medido.
- **Interface automática:** galeria verde em 1280×800 e 960×600, com Delay A/B no painel, dica sobre comb filtering, controles ativos sem Mix e resumo apenas quando o atraso é diferente de zero.

**Teste do usuário no app (2026-12-27): aprovado.** Ao girar o Delay com som tocando há um estalinho e uma desafinação, que ele considera normais; ao trocar de cena, não.

## Consequências

- Quem usa índice na cadeia (transições, caudas, orçamento, indicador mono/estéreo e tela) passa a olhar também o trecho. São cerca de 40 pontos no processor.
- Arrastar um preset da versão 5 para um Timbrex antigo perde o caminho B, com aviso.
- Divisão por frequência, chave A/B na entrada e saídas separadas por caminho ficam para depois. Duas guitarras independentes e ligação livre estão registradas na TBX-742 (Dual Input), para depois do MIDI; nada aqui as bloqueia.

## Plano de reversão

Antes de uma versão publicada, voltar é retirar a divisão e `splits`. Depois, a leitura da versão 5 fica para sempre; `chain` com o caminho A garante um som coerente mesmo sem ela.
