# ADR-008: Orçamento de processamento em tempo real

- Status: proposed
- Data: 2026-12-22
- Aprovação: pendente (usuário). Implementado no TBX-702 com os padrões provisórios do roadmap; ver "Implementação"
- Relaciona: ADR-004 (pool de instâncias, `ChainRunner`, troca sem trava), TBX-701 (este estudo), TBX-702 (implementação)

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
- **Atenuante:** a adoção acontece com o ganho da troca em 0 (fade-out de 10 ms antes), então um estouro nesse callback cai num trecho já em silêncio. A troca já custa ~20 ms de vazio (ADR-004 §4).

### 8. Memória e prepare (bytes vivos no malloc)

- **Processor:** 2,7 MB construído; 54 MB preparado a 48k/128, 208 MB a 192k/1024. `prepareToPlay` de todo o pool: 5,4 ms a 48 kHz, 26 ms a 192 kHz.
- **Por instância (48 kHz / 192 kHz):** Cloud 18 / 71 MB; Plate 2,5 / 11; Spring 2,1 / 8,1; amp com a captura padrão 1,4 / 7,7; Delay 0,7 / 2,9; cab 0,9 / 2,5; Octaver 0,6 / 2,3; Pitch 0,3 / 1,2; pedais 0,06 / 0,12; o resto ~0.
- **As 2 instâncias de Cloud são 2/3 da memória do pool.** Um pool pré-criado com 8 instâncias por tipo passaria de 800 MB a 192 kHz.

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
| **D1. Pool maior pré-criado** (`maxInstances` 2 → N) | Como hoje, com mais instâncias | Uma linha por tipo | Memória ×N/2 (N = 8: ~216 MB a 48 kHz, ~830 MB a 192 kHz) e `prepareToPlay` ×N/2; teto continua fixo |
| **D2. Parâmetros para N instâncias, DSP criado sob demanda** | Os grupos de parâmetro de N instâncias por tipo existem desde a abertura; o objeto `Block` só é criado (e preparado) quando a instância entra pela primeira vez, na thread da interface, e vive até o fim da sessão | Memória e `prepare` só do que foi usado; troca sem trava (ADR-004 B2) intacta: a thread de áudio nunca vê um bloco liberado; ids, automação e presets iguais | Teto continua existindo (N), só que largo; ~163 parâmetros a mais por instância de cada tipo (N = 4: ~657 no total; N = 8: ~1310); criação concorre com `prepareToPlay` (resolve com o `chainMutex`) |
| **D3. Slots genéricos** ("Bloco 7: Parâmetro 3") | ADR-004 A1 | Número de parâmetros pequeno e fixo | Automação muda de efeito ao reordenar ou trocar o tipo; nomes e faixas errados no host; quebra a automação gravada sobre `delay1.time`. Descartada no ADR-004 e continua descartada |
| **D4. Híbrido** | Instâncias 1..N com parâmetros no host; acima de N, sem parâmetros de host (só interface, preset e cena) | Sem teto nenhum | Segundo armazenamento de parâmetros (anexos da interface, desfazer, cenas, MIDI learn precisam enxergar os dois); muito código para um caso raro |

## Decisão (proposta)

**A3 + B3 + C2 + D2.**

### 1. Estimativa (A3)

- **Medido no callback:** o `ChainRunner` mede cada bloco que processa (dois `juce::Time::getHighResolutionTicks()` por bloco) e guarda, só na thread de áudio, uma média exponencial (~0,5 s) e um pico com decaimento lento (~2 s). Publica os dois em `std::atomic<float>` do `Block` (store relaxado, um escritor). Bloco desligado e parado não é medido: guarda o último valor.
- **Tabela de fallback** (`Source/chain/BlockCost.*`, gerada deste bench): custo por amostra de cada tipo a 48 kHz, com e sem estéreo, e o excesso de pico em µs. Escalada pela taxa (blocos na taxa do host) e pelo buffer.
- **Fator `k`** = soma dos custos medidos ÷ soma da tabela, sobre os blocos da cadeia atual (limitado a 0,5..4; 1,5 com a cadeia vazia, o fator do callback real medido aqui). Absorve máquina e callback real.
- **Inserir o tipo X na posição i:** `carga_nova = carga_medida + custo(X)`, com `custo(X)` = a medida de uma instância de X nesta configuração, se houver; senão a tabela × `k`, no estado estéreo da posição i (os pedais custam 1,8× depois de um bloco que sai estéreo).
- **Amp:** a captura é cronometrada ao carregar, na thread da interface (o `NamAmp` já roda a rede no prewarm), × `k`. **Cab:** pela tabela, conforme o tamanho da IR e o buffer.
- **Pico estimado** `P = (média + Σ excessos) ÷ prazo`, com o excesso de cada bloco medido (pico − média) ou o da tabela.
- **Mudança de taxa ou de buffer** (`prepareToPlay`): zera as medidas; até ~0,5 s de áudio, usa a tabela × o último `k`; depois, volta a medir. A cadeia em execução nunca é mexida.

### 2. Regras (B3), sobre o pico estimado P da parte do Timbrex

| P depois da edição | Ação |
|---|---|
| < 70 % | Faz, sem aviso |
| 70 a 85 % | Faz e avisa (medidor âmbar; "Close to the CPU limit") |
| 85 a 100 % | Pede confirmação ("May cause dropouts. Add anyway?"), sugerindo buffer maior |
| ≥ 100 % | Recusa, mantém a cadeia em execução e diz por quê ("Not enough CPU at 32 samples; try a larger buffer") |

Justificativa:

- Estouros começam com o p99 real a ~97 % (§5). O modelo erra até −10 pontos em cadeias longas (§4): com P = 85 %, o real pode chegar a ~95 %. Com P ≥ 100 %, o estouro é provável.
- Os 30 pontos abaixo de 70 % cobrem o erro do modelo (±10), a variação entre rodadas (≤ 3 %), outros processos (+5 % perto do limite, §5), picos de knob dos reverbs (15 a 45 µs) e o que o host e o driver gastam fora do `processBlock`.
- O pico da troca (até 130 µs a 192k/32, §7) não entra: cai no trecho já em silêncio do fade.
- **Vale para edições da interface que aumentam a carga:** adicionar, trocar o modelo (TBX-722), religar um bloco desligado, carregar uma captura. **Nunca bloqueia** automação, cena, preset, sessão do host nem mudança de configuração de áudio: carrega e avisa (medidor vermelho, mensagem na barra de status), porque recusar quebraria sessões salvas.

### 3. Telemetria (C2)

Na thread de áudio, só cargas e stores atômicos relaxados, sem alocação, sem trava bloqueante, sem I/O:

- **Total:** o `ScopedTimer` do `AudioProcessLoadMeasurer` continua (média exponencial e `getXRunCount()`, que já são atômicos). Acrescentar `std::atomic<float> cpuPeak`: o callback grava `max(cpuPeak, carga deste callback)`; o timer lê e zera com `exchange(0)`, o mesmo padrão de `inputPeak`/`outputPeak`.
- **Por bloco:** média e pico no `Block`, como em §1. Custo estimado: ~10 a 20 ns por bloco (~1 µs com 54 blocos, 0,15 % de um prazo de 667 µs). Medir no TBX-702 com `--bench 1` antes e depois.
- **Standalone:** os estouros reais do dispositivo (`AudioIODevice::getXRunCount()`), que contam também o que acontece fora do `processBlock`.
- **Interface:** o timer de 10 Hz que já existe lê tudo, calcula P e a folga, e atualiza a barra de status. O medidor mostra média e pico (forma exata com o designer-ui; o `cpuLoad` de 1 s sozinho esconde os picos).

### 4. Teto por tipo (D2)

- **N = 8 instâncias por tipo** (proposta; ver decisões pendentes). Os grupos das instâncias 3..N entram **no fim** do layout, depois do limitador, com `ParameterID { id, 3 }`, para não mudar o índice dos parâmetros existentes (o mesmo cuidado do limitador). Ids iguais aos de hoje: `delay3.time`, "Delay 3: Time".
- **Pool:** `std::array<std::unique_ptr<Block>, Σ N>` fixo (não realoca), com entradas vazias até a primeira vez que a instância entra (`addBlock`, `replaceBlock`, preset, estado do host). A criação e o `prepare` com a configuração atual acontecem com o `chainMutex`, antes de publicar a cadeia; o `prepareToPlay` prepara só as criadas, com a mesma trava. O bloco nunca é apagado durante a sessão: é a garantia do ADR-004 (C3), sem o "cemitério" que derrubou a opção C2 lá.
- **`kPoolSize`** passa a Σ N (216 com 27 tipos × 8; a `Chain` vira um array de 1,7 KB) e um limite de tamanho de cadeia na interface, se o designer-ui quiser.
- **Presets e sessões:** formato igual (ADR-005). Presets antigos e sessões abrem iguais (ids 1 e 2 não mudam). Um preset novo com `delay5` aberto numa versão antiga cai na regra 5 do ADR-005 (instância livre ou aviso).
- **Automação:** a gravada sobre as instâncias 1 e 2 continua valendo; as novas instâncias aparecem como pastas novas no host.
- **Menu de adicionar:** a regra de §2 substitui o "máximo de 2"; o teto N só aparece como último recurso ("Delay: 8 of 8 in use").

## Implementação (TBX-702, 2026-12-22)

Segue a proposta (A3 + B3 + C2 + D2), com **N = 4** e os limites 70 / 85 / 100 %. Código: `Source/chain/Budget.*` (tabela, estimativa e regras, funções puras), `ChainRunner::addLoad` (medição), `TimbrexProcessor::getEstimatedPeak/checkAdd/checkReplace/loadBlockFile (…, gate)`, `obtainBlock` (pool), `ui::StatusBar`, `ui::BlockSelector`, `ui::ConfirmBanner`.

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

- **Avisa, confirma ou recusa:** acrescentar, trocar de modelo e carregar captura ou IR (biblioteca, arrastar e soltar, "Outro arquivo…").
- **Só avisa:** preset (de fábrica e do usuário), sessão do host, automação, reordenar, desfazer/refazer, "Localizar…" e mudança de taxa ou de buffer.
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

- A tabela supõe custo proporcional à taxa: a 192 kHz superestima os reverbs em ~2× até eles serem medidos (0,5 s).
- Máquina mais lenta que a do bench: até haver um pedal ou efeito medido, a tabela usa o fator 1,5 desta máquina.
- Não medido: host de plugin (Logic, Reaper), Windows, Linux, Intel, nem a lista de automação com 665 parâmetros.

## Consequências

- Edições que caberiam na máquina deixam de ser barradas pelo teto de 2; as que não caberiam passam a ser barradas, inclusive com 2 por tipo (hoje o pool inteiro já estoura a 96 kHz).
- Contratos novos ou alterados: `Block` ganha dois atômicos de custo; `ChainRunner::runBlock` cronometra; `TimbrexProcessor` ganha `cpuPeak`, a estimativa (função pura sobre a tabela e as medidas, testável sem áudio) e o pool preguiçoso; `BlockTypeInfo::maxInstances` = N; nova tabela `BlockCost`.
- Memória cai para o que a sessão usa (hoje 54 a 208 MB fixos; uma cadeia `padrao` usa ~4 a 15 MB).
- O host passa a mostrar ~1310 parâmetros (N = 8) em vez de 331. Medir no TBX-702 a abertura e a lista de automação em Logic e Reaper.
- A primeira inserção de um tipo que ainda não rodou depende da tabela × `k` (erro esperado ±20 %); a regra de 70 % absorve isso.
- `docs/ARCHITECTURE.md` (§1 pool, medidor) e o ADR-004 (§1 instâncias, consequências) recebem nota quando o TBX-702 entrar.

## O que depende do usuário

1. **Limites** 70 / 85 / 100 % e se o plugin também recusa (proposta: sim, nos dois; no plugin, outros plugins dividem o prazo e o Timbrex não os vê).
2. **Bloco desligado conta no orçamento?** Proposta: **conta**, como se estivesse ligado, porque automação, cena e MIDI podem ligá-lo no palco sem passar pela confirmação. A alternativa (não contar) economiza orçamento, mas deixa estalar ao trocar de cena.
3. **N por tipo:** 8 (~1310 parâmetros) ou 4 (~657). Ou D4 se a exigência for "sem teto nenhum".
4. **Medidor:** mostrar média e pico, ou só a folga ("CPU 42 % · margin 28 %"). Fica com o designer-ui depois da escolha.
5. **Presets de fábrica** acima de 70 % numa máquina fraca: abrir e avisar (proposta) ou ter versões "leves".

## Plano de reversão

- Antes da primeira versão publicada, tudo é reversível.
- A estimativa, as regras e a telemetria são internas: desligar a regra volta ao comportamento de hoje (só o medidor), sem mudar formato nem parâmetros.
- O pool preguiçoso volta a pré-criar tudo trocando a criação sob demanda por um laço no construtor, sem mudar ids.
- Subir N é compatível (acrescenta parâmetros no fim); **baixar N depois de publicado quebra automação e presets** com as instâncias acima do novo N, então escolher N com folga e não baixar.
