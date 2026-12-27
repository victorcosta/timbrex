# ADR-008: Orçamento de processamento em tempo real

- Status: accepted (aprovado pelo usuário em 2026-12-23; o que falta validar está em "Situação")
- Data: 2026-12-22; revisada no mesmo dia depois dos comentários do usuário
- Relaciona: ADR-004 (pool de instâncias, `ChainRunner`, troca sem trava), TBX-701 (este estudo), TBX-702 (implementação)

## Situação

| Assunto | Decisão | Aprovado | Implementado | Falta validar |
|---|---|---|---|---|
| Instâncias por tipo | **N = 4** | sim | sim: 665 parâmetros, blocos criados sob demanda, mensagem no limite | lista de automação num host com interface |
| Regra de CPU | avisar e pedir confirmação, **sem impedir**, também acima de 100 % (Revisão §1) | sim | sim | uso real, ao vivo |
| Trava opcional | preferência do app, desligada por padrão (Revisão §1) | sim | sim | uso real, ao vivo |
| Blocos desligados | contam na estimativa, que é conservadora | sim | sim | uso com cenas (TBX-503), ainda não existem |
| Medidor | barra compacta e painel de detalhes (Revisão §2) | sim: medidor, detalhes e avisos aprovados no uso | sim, com os ajustes pedidos | leitor de tela real; leitura no palco |
| Medição e estimativa do pico | medir no callback, com tabela para o que não rodou | sim, com o aceite final | sim | outras máquinas, hosts e interfaces de áudio |
| Troca de cadeia | transição local, com caudas naturais: ADR-009, TBX-727 (Local Block Transition) | sim | sim | DAW e dispositivo real |

As aprovações da tabela são do usuário, em 2026-12-22, e o aceite final, em 2026-12-23. A coluna "Falta validar" continua aberta (TBX-702, Medidor de recursos).

De "Contexto" a "Opções consideradas" está o estudo original (TBX-701). As correções posteriores estão marcadas.

## Contexto

Cada callback de áudio tem um prazo de `amostras do bloco ÷ taxa de amostragem` (128 a 48 kHz = 2667 µs; 32 a 192 kHz = 167 µs). Hoje o Timbrex tem duas proteções indiretas e nenhuma direta:

- o teto de `maxInstances` = 2 por tipo (ADR-004), que limita parâmetros e memória, não CPU;
- o medidor de TBX-106 (`TimbrexProcessor::getCpuLoad`): `juce::AudioProcessLoadMeasurer` (média exponencial com fator 0,2 por callback, try-lock, contador de estouros) lido pelo timer a 10 Hz e médio de novo em 1 s. Mostra a carga média; esconde os picos.

O TBX-702 (aprovado) troca o teto fixo pelo orçamento medido. Este ADR registra as medições do TBX-701 e propõe como estimar o custo antes de inserir um bloco, as regras para avisar, confirmar ou recusar uma edição, a telemetria, e como o teto por tipo sai sem quebrar automação, identidade dos blocos e presets.

## Método

- **Ferramenta:** `TimbrexTests --bench [seções] [captura.nam]` (`Tests/TestMain.cpp`, `benchBudget`; não roda no ctest). Seções: 1 custo por bloco e cadeia; 2 laço contínuo, thread de tempo real e callback do CoreAudio; 3 troca de cadeia; 4 memória e prepare. A rodada completa leva ~7 min.
- **O que mede:** o `processBlock` inteiro (ganho, cadeia, volume, limitador ligado), com a cadeia montada pela API do processor (`addBlock`, `loadBlockFile`, `removeBlock`), como a interface faz. Custo de um bloco = média com o bloco − média da cadeia vazia (0,3 a 6 µs). Por configuração: média, desvio-padrão, p99, pior, callbacks acima do prazo, em ≥ 500 callbacks ou 1 s de áudio, depois de 0,5 s de aquecimento.
- **Estado dos blocos:** knobs (`AudioParameterFloat`) a 60 % da faixa (no padrão o Mix dos reverbs é 0 e o reverb não processa); chaves e modos no padrão. Sinal: tons de 110 Hz a 3 kHz, pico ~0,6 (1,0 = 1 V), mono (L = R) como a guitarra entra.
- **Arquivos:** amp com `wavenet_a1_standard.nam` (WaveNet padrão, sem taxa declarada, roda na taxa do host) e `A2.nam` (48 kHz declarada, reamostrada); também uma captura WaveNet padrão real do usuário (48 kHz declarada). Gabinete com IR sintética de 2048 amostras (43 ms) e de 24000 (500 ms).
- **Configurações:** buffers 32, 64, 128, 256, 512 e 1024 × taxas 44,1, 48, 96 e 192 kHz (24), 27 tipos + 2 variantes, e 27 tipos depois de um efeito estéreo (o Rotary, que deixa L ≠ R).
- **Cadeias reais:** `padrao` (gate, amp, cab, delay, room); `dois-amps` (gate, green drive, amp, cab, amp, cab, delay, hall); `pesada` (gate, compressor, octaver, rato, amp, cab, eq, harmonizer, chorus, delay, cloud, rotary); `pool-cheio` (as 54 instâncias do pool, 2 de cada tipo, inclusive 2 amps e 2 Clouds).
- **Thread:** o laço contínuo roda na thread principal com QoS `USER_INTERACTIVE` (núcleos de desempenho). A seção 2 compara com o callback de verdade do CoreAudio (saída padrão, "MacBook Pro Speakers", saída zerada), que é o que o app usa.
- **Máquina:** Apple M5 (MacBook Pro Mac17,2; 4 núcleos de desempenho + 6 de eficiência), 24 GB, macOS 26.6.1, na tomada, build Release. Uma máquina só.
- **Repetição:** a rodada completa foi feita duas vezes (as tabelas são da segunda), mais uma com a captura do usuário (seções 1 e 2) e uma com 10 processos `yes` ocupando todos os núcleos (seção 2).

## Resultados

### 1. Custo por bloco (laço contínuo)

Custo médio em µs e em % do prazo. "Depois de estéreo" é o custo do mesmo bloco com L ≠ R na entrada (só importa nos pedais; nos demais a diferença fica no ruído de ±4 µs). "Excesso p99" = p99 − média do callback com o bloco, em µs: o pico que o bloco acrescenta.

| Bloco | 48k/128 µs | % | depois de estéreo µs | % 48k/32 | % 96k/128 | % 192k/32 | excesso p99 48k/32 | excesso p99 192k/32 | sai estéreo |
|---|---:|---:|---:|---:|---:|---:|---:|---:|:-:|
| amp (WaveNet padrão, sem taxa) | 159,5 | 5,98 | 162 | 6,81 | 11,25 | 23,82 | 20 | 8 | |
| amp (captura real, 48 kHz) | 86,6 | 3,25 | — | 3,88 | 3,77 | 6,18 | 9 | 3 | |
| amp (A2) | 86,4 | 3,24 | — | 3,97 | 3,71 | 6,24 | 9 | 2 | |
| cab (IR 43 ms) | 11,1 | 0,42 | 13 | 0,57 | 0,84 | 2,82 | 3 | 2 | |
| cab (IR 500 ms) | 25,1 | 0,94 | — | 2,43 | 1,67 | 20,58 | 6 | 7 | |
| yellowdist | 104,8 | 3,93 | 196 | 4,20 | 7,49 | 14,46 | 7 | 8 | |
| odc | 72,1 | 2,70 | 131 | 2,77 | 5,24 | 9,96 | 6 | 6 | |
| cruncher | 67,6 | 2,53 | 119 | 2,73 | 5,30 | 12,84 | 9 | 10 | |
| bbdrive | 54,6 | 2,05 | 95 | 2,11 | 3,89 | 7,80 | 1 | 3 | |
| greendrive | 50,7 | 1,90 | 86 | 1,95 | 3,55 | 6,60 | 4 | 3 | |
| cloud | 50,7 | 1,90 | 44 | 1,98 | 3,64 | 7,20 | 4 | 3 | sim |
| centauro | 47,1 | 1,77 | 79 | 1,81 | 3,47 | 7,44 | 4 | 11 | |
| rato | 42,7 | 1,60 | 82 | 1,81 | 3,23 | 6,84 | 19 | 4 | |
| room | 25,7 | 0,96 | 18 | 0,97 | 1,43 | 1,74 | 1 | 0 | sim |
| hall | 19,0 | 0,71 | 13 | 0,75 | 1,12 | 1,68 | 1 | 0 | sim |
| octaver | 15,7 | 0,59 | 12 | 0,58 | 1,15 | 2,22 | 58 | 213 | |
| harmonizer | 11,5 | 0,43 | 6 | 0,43 | 0,71 | 1,74 | 19 | 78 | |
| drive | 9,8 | 0,37 | 5 | 0,36 | 0,71 | 1,38 | 0 | 0 | |
| spring | 9,0 | 0,34 | 4 | 0,36 | 0,66 | 2,04 | 5 | 37 | |
| pitch | 8,4 | 0,31 | 4 | 0,30 | 0,60 | 1,20 | 30 | 112 | |
| plate | 8,2 | 0,31 | 3 | 0,33 | 0,51 | 0,90 | 0 | 0 | sim |
| delay | 5,8 | 0,22 | 3 | 0,21 | 0,34 | 0,30 | 0 | 0 | |
| rotary | 2,7 | 0,10 | — | 0,10 | 0,20 | 0,36 | 0 | 0 | sim |
| eq, compressor, chorus, phaser, wah, tremolo, gate | 0,5 a 1,9 | ≤ 0,07 | — | ≤ 0,07 | ≤ 0,14 | ≤ 0,24 | 0 | 0 | chorus e phaser |

### 2. Como o custo escala

- **A maioria dos blocos tem custo fixo por amostra:** a % do prazo quase não muda com o buffer e dobra com a taxa (yellowdist: 3,9 % a 48 kHz, 7,5 % a 96, 14,5 % a 192, em qualquer buffer).
- **NAM depende da captura:** a que declara 48 kHz é reamostrada e custa quase o mesmo em qualquer taxa (captura real: 3,3 % a 48k/128, 4,4 % a 192k/128); a sem taxa roda na taxa do host e custa 4× a 192 kHz. Entre arquiteturas, o custo varia ~30× (lstm 0,2 %, A2 2,3 %, WaveNet padrão 5,5 % no bench do TBX-107).
- **A convolução depende do buffer e do tamanho da IR:** IR de 500 ms custa 0,3 % a 48k/1024 e 20,6 % a 192k/32.
- **Custo fixo do processBlock** (cadeia vazia, com limitador): 0,3 µs a 32 amostras, 6 µs a 1024.

### 3. Estéreo dobra o custo dos pedais

Os pedais (`PedalBase`) calculam um canal só quando L = R. Depois de um bloco que sai estéreo (room, hall, plate, cloud, chorus, phaser, rotary), eles custam 1,6 a 1,9× (yellowdist 105 → 196 µs). Gate, amp e cab são mono: somam L e R e devolvem L = R. Somar os custos medidos com L = R subestima o `pool-cheio` em 30 a 37 %; com o estado estéreo percorrido ao longo da cadeia, o erro cai para −2 a −12 %.

### 4. Cadeias reais × soma dos blocos

Média medida / estimada (soma com estado estéreo) / soma simples, em % do prazo, e o p99 medido:

| Cadeia | 44,1k/128 | 48k/32 | 48k/128 | 96k/128 | 192k/128 | 192k/32 |
|---|---|---|---|---|---|---|
| padrao | 6,0 / 7,1 / 7,1 (p99 8) | 7,3 / 8,6 / 8,6 (p99 9) | 6,6 / 7,6 / 7,6 (p99 8) | 12,5 / 14,0 / 14,0 (p99 14) | 24,7 / 26,1 / 26,1 (p99 27) | 31,9 / 29,0 / 29,0 (p99 98†) |
| dois-amps | 13,2 / 14,6 / 14,6 (p99 14) | 16,6 / 17,8 / 17,8 (p99 21) | 14,7 / 15,7 / 15,7 (p99 18) | 28,7 / 29,3 / 29,3 (p99 31) | 55,6 / 56,0 / 56,0 (p99 61) | 63,0 / 62,3 / 62,3 (p99 71) |
| pesada | 10,0 / 10,3 / 10,8 (p99 12) | 11,8 / 12,3 / 12,8 (p99 22) | 13,2† / 10,9 / 11,4 (p99 31†) | 21,2 / 21,6 / 21,8 (p99 31) | 41,0 / 42,8 / 42,8 (p99 76) | 45,4 / 46,4 / 46,5 (p99 179) |
| pool-cheio | 80,8 / 72,5 / 56,5 (p99 93) | 91,4 / 87,6 / 63,1 (p99 123) | 89,6 / 79,3 / 58,8 (p99 101) | 170,9 / 163,7 / 112,0 (p99 234) | 330,3 / 320,6 / 219,5 (p99 435) | 345,5 / 328,2 / 230,2 (p99 733) |

† preempção do sistema no laço contínuo (pior de 350 % e 55 %); não se repete na outra rodada.

- **Erro da soma com estéreo** nas 84 combinações cadeia × configuração com carga abaixo de 100 %: de −10,3 a +3,1 pontos do prazo (−17 a +19 % relativos). Cadeias curtas saem superestimadas (até +3 pontos); cadeias longas, subestimadas (até −10 pontos no `pool-cheio`, provavelmente pressão de cache com 54 blocos).
- **Prever a partir da cadeia medida** (`dois-amps` = `padrao` medida + diferença da tabela): −6 a +4 %.
- **Tabela fixa de uma configuração** (48k/128, escalada pelo buffer) para as outras: −17 a +34 %, até +11 pontos. Medir na configuração em uso é melhor que escalar.
- **Pico da cadeia:** média estimada + soma dos excessos p99 dos blocos acerta ou superestima o p99 em 67 de 72 combinações (mediana +2,9 pontos); as 5 que erram são preempção do laço contínuo. Média + só o maior excesso subestima em metade dos casos.
- **Variação entre rodadas:** média das cadeias, mediana 0,8 % e p90 2,7 %; custo de blocos acima de 20 µs, mediana 1,2 % e p90 5,5 %.

### 5. Laço contínuo × callback real × carga concorrente

| Cadeia, 48 kHz | contínuo µs | CoreAudio µs | razão | CoreAudio p99 | CoreAudio sob carga total µs (p99) |
|---|---:|---:|---:|---:|---|
| padrao /128 | 171 | 258 | 1,51 | 10,4 % | 173 (6,8 %) |
| padrao /32 | 47 | 71 | 1,52 | 16,4 % | 48 (7,8 %) |
| dois-amps /128 | 387 | 585 | 1,51 | 22,5 % | 401 (15,5 %) |
| dois-amps /32 | 106 | 124 | 1,17 | 26,5 % | 110 (17,2 %) |
| pesada /128 | 287 | 437 | 1,52 | 20,0 % | 297 (13,5 %) |
| pool-cheio /128 | 2309 | 2342 | 1,01 | 97,7 %, 0 a 5 estouros em 3 s | 2469 (101,5 %, 43 estouros em 3 s) |
| pool-cheio /32 | 602 | 610 | 1,01 | 124 %, 300 estouros em 3 s | 633 (123 %, 388 estouros) |

- **No callback real o mesmo trabalho custa 1,2 a 2,0× o laço contínuo com carga leve** (com a captura real: padrao 1,6× a 128 e 2,0× a 32), e 1,01× perto da saturação. O processador baixa o clock e esfria o cache entre callbacks curtos. Por isso a tabela do laço contínuo não serve sozinha: precisa de um fator medido no callback de verdade.
- **Os estouros começam quando o p99 passa de ~97 % do prazo.**
- **Com todos os núcleos ocupados por outros processos**, a thread de áudio do CoreAudio continua protegida: cadeias leves ficam até mais baratas (clock alto), e a cadeia no limite custa ~5 % a mais e estoura ~10× mais. O laço contínuo sem tempo real, ao contrário, sofre preempções de até 19 ms.
- **Thread de tempo real fora do workgroup do CoreAudio** (`juce::Thread::startRealtimeThread`, ritmada) custou 3,4 a 4,4× o laço contínuo: provavelmente vai para os núcleos de eficiência. Qualquer thread auxiliar de áudio futura precisa entrar no `AudioWorkgroup` do dispositivo.

### 6. Picos

- **Pitch, Harmonizer e Octaver** processam em saltos (hops): o excesso p99 é fixo em µs e cresce com a taxa (Octaver: 58 µs a 48 kHz, 213 µs a 192 kHz), em qualquer buffer. Sozinho, o Octaver a 192k/32 tem p99 de 127 a 131 % do prazo, com média de 2,2 %. Uma regra só pela média deixaria isso passar.
- **Amp:** excesso de 10 a 20 µs em buffers pequenos.
- **Reverbs mexendo em knob** (`TimbrexEffectsTestsC`, Decay mudando a cada 50 blocos): pior bloco 15 a 45 µs acima da média, inclusive a limpeza em partes depois de um `reset()` (Cloud 70 µs contra 49 de média; Spring a 192 kHz 59 contra 14).

### 7. Troca de cadeia

Pior callback em 0,1 s logo depois de inserir o bloco na cadeia `padrao`, contra 0,1 s em regime 0,2 s depois (duas rodadas):

- **48k/128:** no nível do ruído (até 87 µs, 3 % do prazo).
- **192k/32:** a adoção (o `reset()` do bloco que entra e o primeiro salto) acrescenta até ~130 µs: cloud +58 / +100, plate +80 / +54, octaver +127 / +66, room +49 / +27, delay até +24. É até 75 % do prazo de 167 µs. O Pitch e o Octaver já passam do prazo em regime nessa configuração (§6).
- ~~**Atenuante:** a adoção acontece com o ganho da troca em 0, então um estouro nesse callback cai num trecho já em silêncio.~~ **Corrigido na revisão:** o silêncio esconde o estalo do Timbrex, mas um callback fora do prazo atrasa o dispositivo ou o host inteiro, inclusive as outras faixas. Medidas novas em "Revisão §3".

### 8. Memória e prepare (bytes vivos no malloc)

- **Processor:** 2,7 MB construído; 54 MB preparado a 48k/128, 208 MB a 192k/1024. `prepareToPlay` de todo o pool: 5,4 ms a 48 kHz, 26 ms a 192 kHz.
- **Por instância (48 kHz / 192 kHz):** Cloud 18 / 71 MB; Plate 2,5 / 11; Spring 2,1 / 8,1; amp com a captura padrão 1,4 / 7,7; Delay 0,7 / 2,9; cab 0,9 / 2,5; Octaver 0,6 / 2,3; Pitch 0,3 / 1,2; pedais 0,06 / 0,12; o resto ~0.
- **As 2 instâncias de Cloud são 2/3 da memória do pool.** Multiplicar um pool pré-criado multiplicaria isso; por isso a decisão cria os blocos sob demanda.

### 9. O teto atual não protege a CPU

Com o teto de 2 por tipo, o pool inteiro já ocupa 89 % do prazo a 48k/128 (estoura no p99), 171 % a 96k/128 e 330 % a 192k/128 nesta máquina, que é rápida. A cadeia `dois-amps` passa de 50 % a 192 kHz. O teto limita parâmetros e memória; quem precisa limitar a CPU é o orçamento.

## Hipóteses e limitações

- Uma máquina só (Apple M5). Nenhuma medida em Intel, Windows, Linux nem em Apple Silicon mais antigo. A proposta não depende de números absolutos: mede na máquina do usuário.
- Nenhum host de plugin medido (Logic, Reaper, Live). No plugin, o prazo é dividido com o resto do projeto, e o Timbrex só vê a própria parte.
- CoreAudio só a 48 kHz, 32 e 128, com os alto-falantes internos. Não medi a interface USB do usuário.
- Knobs a 60 % e modos no padrão; não varri parâmetros. Picos de automação só dos reverbs (testes do TBX-415). Bypass em rampa (cópia do seco e mistura) não foi medido à parte.
- Sinal de amplitude fixa; os pedais com Newton podem iterar mais com sinal mais quente.
- O "excesso p99" do laço contínuo inclui preempções raras do sistema; no callback real elas não aparecem.
- Carga sustentada de minutos (aquecimento térmico) não foi testada.
- O custo da telemetria por bloco (abaixo) é estimado pela leitura do relógio (`mach_absolute_time` 5 ns, `steady_clock` 13 ns), não medido dentro do `ChainRunner`.

## Opções consideradas

### A. Estimar o impacto antes de inserir

| Opção | Como é | Prós | Contras |
|---|---|---|---|
| **A1. Tabela fixa** de custo relativo por tipo, medida aqui | Distribuída com o app; × um fator da máquina | Zero medição no usuário | Erra −17 a +34 % mesmo nesta máquina; não sabe a captura NAM (30× de variação), a IR, o estado estéreo nem o fator do callback real (1,2 a 2,0×) |
| **A2. Calibração em segundo plano** | Uma thread roda cada tipo numa instância de reserva a cada mudança de configuração | Mede na máquina do usuário | Instâncias de reserva (memória: Cloud 18 a 71 MB), outra thread competindo com o áudio, e ainda é um laço contínuo (o fator do callback real continua desconhecido) |
| **A3. Medição contínua por bloco no callback real + tabela para o que não foi medido** | O `ChainRunner` cronometra cada bloco; a tabela (A1) só para tipos que ainda não rodaram nesta configuração, escalada pelo fator `k` = medido ÷ tabela da cadeia atual | Mede o que importa (máquina, captura, IR, estéreo, parâmetros, callback real); recalibra sozinha; sem thread nova | Dois relógios por bloco por callback (~10 a 20 ns); o primeiro bloco de um tipo novo ainda é estimado pela tabela |

### B. Regras

| Opção | Como é | Contras |
|---|---|---|
| **B1. Só avisar** | Medidor e mensagem; nunca bloqueia | Deixa montar uma cadeia que estala ao vivo |
| **B2. Limites pela média** | Avisar/confirmar/recusar pela carga média | Deixa passar os picos (Octaver a 192k/32: média 2 %, p99 131 %) |
| **B3. Limites pelo pico estimado** | Média estimada + soma dos excessos dos blocos | Superestima quando os picos não coincidem (até +54 pontos a 192k/32, numa cadeia que já passa de 100 %) |

### C. Telemetria

| Opção | Como é | Contras |
|---|---|---|
| **C1. Manter o `cpuLoad` médio** | O que existe | Sem pico, sem custo por bloco |
| **C2. Pico + estouros + custo por bloco em atômicos** | A thread de áudio grava, o timer de 10 Hz lê | Uns floats atômicos por bloco |
| **C3. Fila de amostras para a interface** (`AbstractFifo`) | Cada callback empurra seus tempos | Mais código, sem ganho para um medidor de 10 Hz |

### D. O teto por tipo (TBX-702)

Restrição do ADR-004: VST3 e AU precisam de todos os parâmetros declarados na criação; ids de parâmetro (`delay1.time`) já estão em automações e presets; baixar o número de instâncias quebra os dois.

| Opção | Como é | Prós | Contras |
|---|---|---|---|
| **D1. Pool maior pré-criado** (`maxInstances` 2 → N) | Como hoje, com mais instâncias | Uma linha por tipo | Memória e `prepareToPlay` ×N/2 (N = 4: ~108 MB a 48 kHz, ~416 MB a 192 kHz); teto continua fixo |
| **D2. Parâmetros para N instâncias, DSP criado sob demanda** | Os grupos de parâmetro de N instâncias por tipo existem desde a abertura; o objeto `Block` só é criado (e preparado) quando a instância entra pela primeira vez, na thread da interface, e vive até o fim da sessão | Memória e `prepare` só do que foi usado; troca sem trava (ADR-004 B2) intacta: a thread de áudio nunca vê um bloco liberado; ids, automação e presets iguais | Teto continua existindo (N), só que largo; 165 parâmetros a mais para cada instância acrescentada a todos os tipos (N = 4: 665 no total); criação concorre com `prepareToPlay` (resolve com o `chainMutex`) |
| **D3. Slots genéricos** ("Bloco 7: Parâmetro 3") | ADR-004 A1 | Número de parâmetros pequeno e fixo | Automação muda de efeito ao reordenar ou trocar o tipo; nomes e faixas errados no host; quebra a automação gravada sobre `delay1.time`. Descartada no ADR-004 e continua descartada |
| **D4. Híbrido** | Instâncias 1..N com parâmetros no host; acima de N, sem parâmetros de host (só interface, preset e cena) | Sem teto nenhum | Segundo armazenamento de parâmetros (anexos da interface, desfazer, cenas, MIDI learn precisam enxergar os dois); muito código para um caso raro |

## Decisão

- **D2 com N = 4:** aprovada e implementada.
- **A3 + C2** (estimar e medir): implementadas; falta validar em outras máquinas e hosts.
- **B** (regras): a B3 original recusava a partir de 100 %. Foi trocada por aviso e confirmação, sem recusa (Revisão §1), aprovada e implementada.

### Limite de instâncias (aprovado)

- **4 instâncias por tipo** (28 tipos, até 112 blocos). O host vê **665 parâmetros**: os 335 que já existiam, nos mesmos índices, e 330 das instâncias 3 e 4, no fim da lista e com versionHint 3.
- **IDs, presets e automação** das instâncias 1 e 2 não mudam. As novas seguem o mesmo padrão (`delay3.time`, "Delay 3: Time"). Um preset com `delay3` aberto numa versão antiga cai na regra 5 do ADR-005 (instância livre ou aviso).
- **Ressalva no AU:** o Logic e o GarageBand usam o índice, e o JUCE ordena os parâmetros do AU por versionHint e depois por hash do id. Os parâmetros mais novos das instâncias 1 e 2 (como Rato e Big Fuzz) também têm versionHint 3 e podem mudar de índice nesses hosts. O risco é baixo enquanto não houver versão publicada.
- **Pool sob demanda:** o bloco é criado e preparado quando entra na cadeia pela primeira vez, com o `chainMutex`, antes de publicar. Nunca é apagado na sessão (garantia do ADR-004).
- **No limite, a interface diz:** o cartão mostra "4 of 4 in use" com a dica "Delete one to free a slot", e escolhê-lo mostra "Tremolo: all 4 are in use. Delete one to add another." na barra de status.
- **Ampliação futura (não implementada):** dá para subir N sem quebrar o que foi gravado, com uma condição. As instâncias 5 em diante entram numa **passada nova, depois da 3 e da 4 de todos os tipos**, e com versionHint maior que o da última versão publicada. Só aumentar `maxInstances` mudaria o índice das instâncias 3 e 4. **Baixar N depois de publicado quebra automação e presets.**

### Estimativa (A3), como proposta

- **Medido no callback:** o `ChainRunner` mede cada bloco que processa (dois `juce::Time::getHighResolutionTicks()` por bloco) e guarda, só na thread de áudio, uma média exponencial (~0,5 s) e um pico com decaimento lento (~2 s). Publica os dois em `std::atomic<float>` do `Block` (store relaxado, um escritor). Bloco desligado e parado não é medido: guarda o último valor.
- **Tabela de fallback** (`Source/chain/BlockCost.*`, gerada deste bench): custo por amostra de cada tipo a 48 kHz, com e sem estéreo, e o excesso de pico em µs. Escalada pela taxa (blocos na taxa do host) e pelo buffer.
- **Fator `k`** = soma dos custos medidos ÷ soma da tabela, sobre os blocos da cadeia atual (limitado a 0,5..4; 1,5 com a cadeia vazia, o fator do callback real medido aqui). Absorve máquina e callback real.
- **Inserir o tipo X na posição i:** `carga_nova = carga_medida + custo(X)`, com `custo(X)` = a medida de uma instância de X nesta configuração, se houver; senão a tabela × `k`, no estado estéreo da posição i (os pedais custam 1,8× depois de um bloco que sai estéreo).
- **Amp:** a captura é cronometrada ao carregar, na thread da interface (o `NamAmp` já roda a rede no prewarm), × `k`. **Cab:** pela tabela, conforme o tamanho da IR e o buffer.
- **Pico estimado** `P = (média + Σ excessos) ÷ prazo`, com o excesso de cada bloco medido (pico − média) ou o da tabela.
- **Mudança de taxa ou de buffer** (`prepareToPlay`): zera as medidas; até ~0,5 s de áudio, usa a tabela × o último `k`; depois, volta a medir. A cadeia em execução nunca é mexida.

### Telemetria (C2), como proposta

Na thread de áudio, só cargas e stores atômicos relaxados, sem alocação, sem trava bloqueante, sem I/O:

- **Total:** o `ScopedTimer` do `AudioProcessLoadMeasurer` continua (média exponencial e `getXRunCount()`, que já são atômicos). Acrescentar `std::atomic<float> cpuPeak`: o callback grava `max(cpuPeak, carga deste callback)`; o timer lê e zera com `exchange(0)`, o mesmo padrão de `inputPeak`/`outputPeak`.
- **Por bloco:** média e pico no `Block`, como em §1. Custo estimado: ~10 a 20 ns por bloco (~1 µs com 54 blocos, 0,15 % de um prazo de 667 µs). Medir no TBX-702 com `--bench 1` antes e depois.
- **Standalone:** os estouros reais do dispositivo (`AudioIODevice::getXRunCount()`), que contam também o que acontece fora do `processBlock`.
- **Interface:** o timer de 10 Hz que já existe lê tudo, calcula P e a folga, e atualiza a barra de status. O medidor mostra média e pico (forma exata com o designer-ui; o `cpuLoad` de 1 s sozinho esconde os picos).

## Implementação (TBX-702, 2026-12-22)

A3 + C2 + D2, com **N = 4** e as faixas de 70 / 85 / 100 %. A primeira versão recusava a partir de 100 %; a regra em vigor é a da Revisão §1. Código: `Source/chain/Budget.*` (tabela, estimativa e regras, funções puras), `ChainRunner::addLoad` (medição), `TimbrexProcessor::getEstimatedPeak/checkAdd/checkReplace/loadBlockFile (…, gate)`, `obtainBlock` (pool), `ui::StatusBar`, `ui::BlockSelector`, `ui::ConfirmBanner`.

### Onde divergiu da proposta

| Proposta | Implementado | Por quê |
|---|---|---|
| Média exponencial de 0,5 s e pico com decaimento de 2 s, atualizados a cada callback | Janelas de 0,5 s de áudio por bloco; a média publicada é a média com a anterior; o pico é o **segundo** callback mais longo da janela e cai à metade por janela | Menos conta por callback. O segundo mais longo pega os saltos (Pitch, Octaver), que se repetem, e ignora uma preempção isolada, que recusaria edições por engano |
| Captura cronometrada × `k` | Captura × 1,5 fixo (o fator do callback), e o amp e o cab fora do cálculo de `k` | A captura já é medida na máquina do usuário; `k` contaria a velocidade da máquina duas vezes |
| `k` = medido ÷ tabela (1,5 com a cadeia vazia) | O mesmo, puxado para o valor anterior com o peso de 1 % do prazo | Uma cadeia só de blocos de 1 µs daria um `k` sem sentido |
| Medida de qualquer instância do tipo | Só das instâncias que estão na cadeia | A medida de um bloco que saiu envelhece, e não se sabe se foi feita em estéreo |
| (não previsto) | Bloco ligado que mede menos de 1/4 da tabela (Mix em 0) conta pela tabela | Mesmo motivo do bloco desligado: um knob o põe para trabalhar sem passar pela regra |
| "Religar um bloco" passa pela regra | Não passa | O desligado já conta no pico estimado; ligar não o muda |

Amp e cab sem arquivo custam zero (o sinal só passa); a regra vale ao **carregar** o arquivo, antes de ele entrar. Uma edição que não aumenta o pico nunca é barrada, mesmo com a cadeia acima de 100 %.

### Onde as regras se aplicam

- **Avisa ou pede confirmação:** acrescentar, trocar de modelo e carregar captura ou IR (biblioteca, arrastar e soltar, "Outro arquivo…").
- **Só avisa:** preset (de fábrica e do usuário), sessão do host, automação, reordenar, desfazer/refazer, "Localizar…" e mudança de taxa ou de buffer.
- **A trava opcional** só vale para o primeiro grupo: preset, sessão, automação, desfazer e refazer nunca são barrados.
- Quem aplica é a interface. A API do processor (`addBlock`, `replaceBlock`) não barra nada; `check*` só responde.

### Medidas (Apple M5, 48 kHz salvo indicação)

- **Custo da medição:** 13 ns por bloco; 0,73 µs por callback com 56 blocos vazios (laço do `ChainRunner` inteiro), contra ~1 µs estimado. `--bench 1` antes × depois, 1536 linhas: mediana −0,03 % nos custos acima de 20 µs (p10 −11 %, p90 +12 %: ruído de outros processos na máquina).
- **Pico estimado × p99 do CoreAudio** (`--bench 2`, linhas `estimativa`), em % do prazo:

| Cadeia | média real | p99 real | estimado, blocos medidos | estimado, pela tabela |
|---|---:|---:|---:|---:|
| padrao /128 | 6,6 | 7,2 | 8,0 | 9,3 |
| dois-amps /128 | 15,3 | 16,1 | 17,7 | 18,6 |
| pesada /128 | 11,5 | 14,3 | 16,2 | 16,4 |
| pool-cheio (56 blocos) /128 | 112,5 | 122,8 | 141,4 | 138,9 |
| padrao /32 | 7,6 | 8,7 | 8,9 | 14,1 |
| dois-amps /32 | 16,7 | 17,8 | 19,3 | 27,2 |
| pesada /32 | 12,5 | 23,2 | 28,6 | 30,9 |
| pool-cheio /32 | 115,9 | 148,2 | 186,6 | 198,6 |

  Nenhum caso subestimou o p99. O erro é para mais: até 6 pontos com os blocos medidos e até 10 pela tabela, nas cadeias que cabem.
- **Memória do processor preparado:** 54,2 → 3,3 MB (48k/128) e 208,5 → 8,7 MB (192k/1024), com a cadeia padrão. `prepareToPlay`: 6,3 → 0,7 ms e 18,8 → 1,9 ms.
- **Parâmetros no host:** 335 → 665. Os 335 ficam nos mesmos índices; os novos têm versionHint 3. Ler o preset inteiro (o editor faz a 10 Hz) leva 0,2 ms com 12 blocos.

### Limites conhecidos

- O pico da tabela cresce com a taxa só nos blocos em saltos (Pitch, Harmonizer, Octaver) e na Spring. A primeira versão multiplicava todos e, a 192k/32, recusaria uma captura comum; corrigido na revisão de código.
- A tabela supõe custo proporcional à taxa: a 192 kHz superestima os reverbs em ~2× até eles serem medidos (0,5 s).
- Máquina mais lenta que a do bench: até haver um pedal ou efeito medido, a tabela usa o fator 1,5 desta máquina.
- O que não foi testado está em "Validação".

## Revisão (2026-12-22)

### 1. Regras de CPU: a estimativa avisa, o usuário decide (aprovada e implementada)

| Pico estimado | O que acontece |
|---|---|
| até 70 % | nada |
| 70 a 85 % | faz e avisa: "Close to the CPU limit (estimated peak ~78%)." |
| 85 a 100 % | pergunta: "… may cause dropouts (estimated peak ~91%)." |
| a partir de 100 % | pergunta mais forte, com borda vermelha: "… is likely to cause dropouts (estimated peak ~118%)." |

- **Dá sempre para seguir**, também só pelo teclado (a pergunta abre no Cancel, e Tab vai à ação), com "Add Anyway", "Change Anyway" ou "Load Anyway".
- **Repetição** (`budget::needsConfirm`): depois de um "sim", o app só pergunta de novo se o pico estimado subir **mais de 5 pontos** acima do aceito ou **passar de 100 %**.
  - Edições pequenas somam: o valor aceito não sobe com elas, só com um novo "sim".
  - O valor aceito **desce com a cadeia**: tirar um bloco não deixa crédito para outro.
  - A oscilação da medida não mexe nele: só uma mudança na cadeia ou nos arquivos.
  - Ele é esquecido se, na hora da edição, a cadeia estiver abaixo de 80 %, e também ao trocar de preset, de lado A/B, de taxa ou de buffer. (O A/B saiu na TBX-503: as quatro cenas usam a mesma cadeia, e o "sim" vale para todas.)
  - Toda edição sem pergunta acima de 70 % ainda mostra o aviso na barra de status.
- **Pergunta velha não age:** se a cadeia, os arquivos, o preset ou o áudio mudarem, ela fecha.
- **Trava opcional:** Settings, "Block edits above 100% estimated CPU", desligada por padrão. É preferência do app, fora de presets e sessões.
  - **Não dá para contornar aos poucos:** o custo de uma captura é cronometrado uma vez por combinação dos itens abaixo e reaproveitado; o de uma IR é calculado pelo comprimento. Assim, com a cadeia acima de 100 %, só entra um arquivo que não pesa mais que o atual, sem folga para o ruído do relógio.
  - **O mesmo cálculo antes e depois (TBX-740, 2026-12-27):** ao trocar o arquivo de um bloco, os dois lados da comparação são estimados. Comparar o "antes" medido com o "depois" estimado deixava passar uma captura mais pesada, sem perguntar, se o sistema tivesse interrompido o áudio enquanto o bloco era medido.
  - **O que define o custo de uma captura** (`CostKey`, em `Source/dsp/NamAmp.cpp`):

    | Item | Por que conta |
    |---|---|
    | Rede: arquitetura e toda a configuração do arquivo, sem os pesos | camadas, canais e tamanho mudam as contas; os pesos, não |
    | Taxa em que a rede roda | a declarada na captura, ou a do host se ela não declarar. A 96 kHz, a mesma WaveNet custa 8,3 % sem taxa declarada e 4,7 % declarando 48 kHz |
    | Taxa do host | se for diferente da taxa da rede, há reamostragem na entrada e na saída |
    | Buffer máximo | buffers pequenos custam mais por amostra |

    O tempo é o do caminho inteiro, **com a reamostragem**. A primeira versão cronometrava só a rede: uma rede pequena a 192k/32 aparecia com 0,15 % e gastava 0,8 %. Agora o estimado fica a cerca de 2 % do medido (`testCaptureCost`). Limite: se o host mandar pedaços bem menores que o buffer máximo, o custo real é um pouco maior.
  - **Fora da trava, por decisão do usuário:** preset, sessão, automação, desfazer e refazer. **Reordenar só avisa**, mesmo quando aumenta a carga (um efeito estéreo antes dos pedais). "Locate…", que devolve o arquivo de um preset ou sessão, também só avisa.
- **Sugestão** (`budget::suggestBuffer`): o menor buffer até 1024 em que a estimativa fica abaixo de 70 %. O texto diz "may help" e "with more latency", e no plugin, "in your host". Se nenhum bastar, sugere remover um bloco. A redução da taxa só aparece acima de 48 kHz: costuma aliviar, mas aumenta a latência com o mesmo buffer, e uma captura NAM que já declara 48 kHz quase não fica mais leve.
- **Reordenar** continua só avisando.

### 2. Medidor (aprovado e implementado)

Maquete: `docs/design/cpu-meter.html`. Código: `Source/ui/panels/CpuMeter.*`.

- **Barra:** média, com um marcador no pico, e "CPU 12%". A estimativa aparece a partir de 70 %; "Calibrating…", enquanto algum bloco ligado não foi medido; a contagem de falhas, por 10 s depois de uma.
- **Painel** (clique, Enter ou Espaço; Tab chega ao Reset; Escape fecha): média e pico do último segundo, pico estimado e contagem desde o Reset. Explica que o valor é o tempo do Timbrex em relação ao prazo do áudio e não o uso total da CPU, que a estimativa é conservadora porque conta os blocos desligados, e que não garante áudio sem falhas.
- **Contagem:**

| Onde | Nome | O que conta |
|---|---|---|
| Standalone, dispositivo que informa | Dropouts | o contador do dispositivo, que pode ter outras causas |
| Standalone, dispositivo que não informa | Late blocks | callbacks do Timbrex acima do prazo, com a explicação no painel |
| Plugin | Late blocks | o mesmo; o texto diz que não são os dropouts do host |

- **Reset zera só essa contagem.** Média, pico e estimativa não mudam. O total sobrevive a mudanças de taxa e de buffer. O bounce offline não conta, porque não tem prazo.
- **Legibilidade na janela mínima (960×600), verificada em teste:** o medidor e a mensagem cabem inteiros no pior caso; o painel cabe na janela; texto com contraste de pelo menos 4,5:1 e marcador de 14:1. Imagens geradas a 75, 100, 150 e 200 %. O marcador é mais alto que a barra e tem contorno escuro, para não sumir quando encosta na média.

### 3. Troca de cadeia

`--bench 3` (Apple M5, laço contínuo, mediana de 15 trocas, duas rodadas, cadeia de base com a captura padrão).

**Callback mais pesado na troca, contra o regime:**

| Configuração | Trocar um bloco | Trocar um preset inteiro (5 → 13 blocos) |
|---|---|---|
| 48k/128 | até +23 µs (1 % do prazo) | sem aumento relevante |
| 96k/64 | até +34 µs (5 %)* | sem aumento |
| 48k/32 | até +23 µs (3 %)* | sem aumento relevante |
| 192k/32 | Octaver +74, Plate +48, Pitch +46, Room +20 µs | de 131–140 para **180–182 µs, com prazo de 167: passa do prazo em 14 e em 15 das 15 trocas** |

\* Só a segunda rodada; a primeira teve interferência do sistema.

- **O risco é real em taxa alta com buffer pequeno.** Nas outras configurações medidas, nesta máquina, a troca quase não pesa.
- **Separar o `reset()` do processamento não resolve:** um protótipo, descartado, ficou em 174 µs, com 12 estouros em 15 trocas. Isso indica que o custo está na primeira passada dos blocos novos, provavelmente com o cache frio.
- **A estimativa não soma esse pico.** Nesse teste a 192k/32, a cadeia grande já ocupa ~80 % do prazo em regime.

**A queda de volume que se ouve** (48 kHz):

| Buffer | Abaixo de −1 dB | Abaixo de −6 dB | Silêncio (−40 dB) |
|---|---:|---:|---:|
| 32 a 512 | ~18 ms | ~11 ms | até 1 ms |
| 1024 | 29,5 ms | 21,5 ms | 11,5 ms |

- Não são 20 ms de silêncio, e sim um mergulho rápido do volume. A expectativa é passar despercebido entre notas e aparecer como um soluço numa nota ou acorde sustentado. **É hipótese: falta o ouvido do usuário.**
- Ele pega a saída inteira, inclusive a cauda de delay e reverb, mesmo quando a troca é de um pedal só.

**Direção para o TBX-727 (Local Block Transition), a validar antes de adotar:**

1. **Acrescentar, remover e trocar um bloco: transição local.** Só o bloco que muda entra ou sai em 10 ms, com a rampa `wet` que já existe para ligar e desligar; o resto do som não cai. Na troca, os dois blocos rodam juntos por 10 ms, e esse custo entra na estimativa. Blocos que mudam a latência continuam com o fade atual.
2. **Preset e reordenar:** mantêm o fade, adotando a cadeia nova no meio do callback, para a queda não se esticar em buffers grandes.
3. **192k/32:** documentar o risco. Diluir a entrada dos blocos em vários callbacks só se um caso real pedir.

**Efeito nos blocos seguintes:** já implementado. `checkReplace` recalcula a cadeia inteira com o estado mono ou estéreo de cada posição. No teste, Tremolo → Chorus antes de dois pedais leva o pico de 12,9 para 22,9 %.

### 4. No Block Selector (TBX-722), implementado

- Acima de 100 % o cartão mostra "Likely dropouts" e **pode ser escolhido**: abre a pergunta com a sugestão. Com a trava ligada, mostra "Blocked above 100%" e escolhê-lo diz onde desligar.
- "Near the CPU limit", "May cause dropouts" e a mensagem do limite de 4 continuam.

## Validação

| Cenário | Situação |
|---|---|
| Presets e sessões antigos (formatos 1 e 2, estado XML), instâncias 3 e 4 no estado do host | testado (`TimbrexTests`) |
| Índices e ids dos parâmetros antigos na lista do JUCE | testado (`TimbrexTests`) |
| Acrescentar, trocar e religar blocos; carregar captura; mudar taxa e buffer | testado (`TimbrexTests`, `TimbrexUiGallery`) |
| Confirmação, trava (inclusive capturas cada vez mais pesadas), repetição da pergunta, "sim" por lado do A/B, teclado, contadores e Reset | testado (`TimbrexUiGallery`, `TimbrexTests`) |
| Medidor e painel em 960×600, a 75, 100, 150 e 200 % | testado em imagem gerada; barra vista no app real a 1280×800 |
| Contador de dropouts do dispositivo (CoreAudio) e dispositivo que não informa | **não testado** com hardware: só os textos e a soma ao reabrir ou trocar de dispositivo |
| Host que divide o buffer em pedaços muito pequenos | **não testado**: o prazo é contado por chamada e pode inflar o pico e os Late blocks |
| Leitor de tela (VoiceOver) | **não testado**: só os textos expostos |
| AU na validação da Apple (`auval`), com os 665 parâmetros | passou em 2026-12-22, já com as regras e o medidor novos |
| CoreAudio com os alto-falantes internos, 48 kHz, 32 e 128 amostras | medido |
| GarageBand (instalado): abrir, automatizar, salvar e reabrir | **não testado** |
| Logic, uso geral | **validado pelo usuário** em outra máquina (2026-12-22): funciona bem no uso dele. Versão recente, com o medidor e o Cruncher no seletor; modelo da máquina não informado |
| Logic: cadeia pesada com o medidor, automação (inclusive instâncias 3 e 4), salvar e reabrir | **feito pelo usuário** (relatado em 2026-12-23, sem detalhes) |
| Reaper | **não testado**: não está instalado nesta máquina |
| Automação gravada num host com uma versão anterior | **não testado** |
| VST3 em qualquer host | **não testado**: só compila |
| Interface USB; 96 e 192 kHz num dispositivo real | **não testado** |
| Mac mais antigo, Intel, Windows, Linux | **não testado** |
| Uso contínuo de muitos minutos, bateria, modo de pouca energia | **não testado** |

**Tudo foi medido num único Apple M5.** Os percentuais e a tabela de custos não valem para outras máquinas. O app mede na máquina do usuário, mas a primeira estimativa parte desta tabela.

## Consequências

- O limite por tipo deixa de fazer o papel de proteção de CPU: isso passa à estimativa, com a decisão na mão do usuário.
- `Block` ganha dois atômicos de custo; `ChainRunner::runBlock` cronometra; `TimbrexProcessor` ganha o pico, a estimativa e o pool sob demanda.
- A memória cai para o que a sessão usa: 54,2 → 3,3 MB com a cadeia padrão a 48k/128.
- Tipo novo precisa de uma linha na tabela de `Source/chain/Budget.cpp`.

## O que depende do usuário

1. ~~Aceite final do ADR, depois de testar no Logic cadeia pesada, automação, salvar e reabrir~~ (feito, 2026-12-23).
2. A solução do TBX-727 (Local Block Transition), depois do estudo.

## Plano de reversão

- A estimativa, as regras e o medidor são internos: dá para desligar sem mudar formato nem parâmetros.
- O pool volta a pré-criar tudo com um laço no construtor, sem mudar ids.
- N só pode baixar antes da primeira versão publicada.
