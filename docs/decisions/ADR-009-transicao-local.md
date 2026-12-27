# ADR-009: Transição local ao mudar um bloco

- Status: accepted (aprovado pelo usuário em 2026-12-23, depois do teste do protótipo)
- Data: 2026-12-22
- Relaciona: ADR-004 §3 (troca da cadeia), ADR-008 (orçamento, Revisão §3), TBX-727 (Local Block Transition), TBX-729 (Delay Echo Click)

## Contexto

Acrescentar, remover ou trocar um bloco publica uma cadeia nova, e o `ChainRunner` faz fade da saída inteira: ~18 ms abaixo de −1 dB e ~11 ms abaixo de −6 dB (29 e 21 ms com buffer de 1024). A queda leva junto a cauda de delay e reverb de todos os outros blocos.

Os testes mostraram um segundo defeito. O fade age só na saída: dentro da cadeia a mudança é brusca, e um Delay depois do bloco trocado **grava** esse degrau e o devolve no eco. O maior salto entre amostras chega a 25x o do regime.

## Opções consideradas

1. **Rampa `wet` em série** (ponto de partida do roadmap): o bloco que sai vai para o seco enquanto o que entra, logo depois dele, vem do seco.
2. **Dois caminhos em paralelo, sem preparo:** os dois blocos recebem o mesmo sinal, e a saída passa de um ao outro em 10 ms.
3. **Paralelo com preparo (proposta):** antes da passagem, quem entra roda 10 ms sem se ouvir, com a entrada subindo em rampa.

Medida em 66 casos (22 edições; seno, acorde e acorde 4x mais forte; Delay e Room depois do bloco), 48 kHz/128:

| | Casos acima de 1,2x o regime | Pior salto | Queda do resto da cadeia |
|---|---:|---:|---:|
| Fade atual | 47 | 24,6x | silêncio |
| 1. Série | 19 | 10,5x | 0,7 dB |
| 3. Paralelo com preparo | **0** | **1,08x** | 0,7 dB |

- **A opção 1 falha com pedais.** O seco dela é atrasado pela latência do pedal (6 amostras). Quando o bloco entra ou sai, o sinal pula essas 6 amostras (até 8x). Em paralelo não há pulo.
- **A opção 2 falha com Delay, Pitch e Harmonizer** (até 12,7x, medido sem descontar o nível). Eles guardam o começo brusco do sinal e o soltam depois da transição. O preparo resolve, e também esconde o começo de uma captura.
- O custo de CPU das três é o mesmo: os dois blocos rodando.

## Decisão

### 1. Quando a transição é local

A thread de áudio compara a cadeia ativa com a nova. O início e o fim iguais são descartados; o que sobra decide:

| Diferença | O que acontece |
|---|---|
| nenhuma | adota, sem fade |
| um bloco entra ou sai | **local** |
| um bloco dá lugar a outro | **local**, se os dois couberem no prazo (§2) |
| reordenar, ou mais de um bloco | fade da cadeia inteira, como hoje |
| preset, New Preset e estado do host que mudam a cadeia | fade da cadeia inteira: valores e arquivos de todos os blocos mudam junto |

A mudança de latência **não** tira a transição local, ao contrário do que o ADR-008 supunha. Os pedais têm 6 amostras de latência; excluí-los deixaria de fora o caso mais comum.

### 2. Custo e o que não cabe

- Acrescentar e remover não têm custo extra: roda, no máximo, a cadeia maior das duas. Só a **troca** junta dois blocos, por ~20 ms (10 de preparo e 10 de passagem) ou um callback, o que for maior.
- Antes de publicar, `replaceTransition` soma os dois na estimativa do ADR-008. A partir de **85 %**, a troca usa o fade da cadeia inteira, em que os dois nunca rodam juntos. O usuário não é perguntado. Em trocas seguidas o áudio pode ainda estar numa cadeia anterior; por isso a conta usa o mais pesado dos blocos que ele pode estar tocando (as cadeias que o `ChainRunner` ainda guarda).

Callback mais caro na troca (µs; Apple M5, laço contínuo, mediana de 3 rodadas de 24 trocas, com outros builds na máquina). "Estouros" soma as 72 trocas:

| Configuração (prazo) | Par | Fade | Local | Local, % do prazo | Estouros fade / local | Estimado |
|---|---|---:|---:|---:|---:|---:|
| 48k/32 (667) | amp ↔ amp | 56 | 102 | 15 | 0 / 0 | 21–26 % |
| | Cloud ↔ Cloud | 19 | 26 | 4 | 0 / 0 | 7–10 % |
| 48k/128 (2667) | amp ↔ amp | 195 | 370 | 14 | 0 / 0 | 16–17 % |
| | Cloud ↔ Cloud | 71 | 79 | 3 | 0 / 0 | 6–7 % |
| 96k/64 (667) | amp ↔ amp | 110 | 202 | 30 | 0 / 0 | 37–38 % |
| | amp ↔ amp, com outro amp e um Hall na cadeia | 215 | 304 | 46 | 0 / 0 | 56–61 % |
| 192k/32 (167) | amp ↔ Yellow Distortion | 60 | 92 | 55 | 0 / 1 | 78–87 % |
| | amp ↔ amp | 66 | 115 | 69 | 2 / 1 | 107–126 % → fade |
| | amp ↔ amp, com outro amp e um Hall na cadeia | 137 | 191 | 114 | 8 / **57** | 165–188 % → fade |
| | Octaver ↔ Pitch | 312 | 330 | 198 | 72 / 72 | já estoura em regime |

- Refeito com a máquina livre (24 trocas por modo): 15 % do prazo em 48k/32, 13 % em 48k/128, 27 % em 96k/64 e 63 % em 192k/32 (amp ↔ amp). Nenhum estouro na transição, fora o Octaver ↔ Pitch a 192k/32 (já estoura em regime) e 1 em 24 no caso com outro amp e Hall a 192k/32, que a regra manda para o fade.
- "amp ↔ amp" é o pior caso teórico: `replaceBlock` não troca um tipo por ele mesmo, e trocar a captura de um amp usa um modelo por vez.
- Dois reverbs somam pouco, porque um reverb que entra passa os primeiros milissegundos limpando a memória.
- A última linha com 57 estouros é o que a regra de 85 % evita.

### 3. Latência

- Não há compensação dentro da transição: a passagem já é entre dois sinais com atrasos diferentes, e o que vem depois recebe um sinal contínuo.
- O preço é um filtro pente por menos de 10 ms, no meio da passagem. Com um pedal **desligado** que sai, o resto cai 0,4 dB em 500 Hz e 3,2 dB em 2 kHz, e 4 kHz se anula por um instante. Ligado, o pedal já muda o timbre.
- O host é avisado pelo timer, até 100 ms depois, como hoje. Pitch, Octaver e Harmonizer informam 0.

### 4. Caudas

O tempo que o bloco ainda soaria (−60 dB) e o custo de mantê-lo rodando, a 48k/128:

| | Delay, Feedback 35 / 90 % (380 ms) | Room | Plate | Spring | Hall | Cloud |
|---|---:|---:|---:|---:|---:|---:|
| Decay médio | 2,7 s | 0,7 s | 1,4 s | 1,4 s | 2,1 s | 5,2 s |
| Decay máximo | 25 s | 1,4 s | 2,9 s | 3,6 s | 4,9 s | 12,9 s |
| CPU | 0,03 % | 0,6 % | 0,2 % | 0,3 % | 0,6 % | 1,9 % |

| Opção | O que se ouve | Custo |
|---|---|---|
| **Cortar em 10 ms (substituída pelo §6)** | a cauda do bloco removido some rápido, sem estalo; nota e caudas dos outros continuam | nenhum |
| Fade mais longo (ex.: 200 ms) | some mais macio | dois blocos por mais tempo |
| Deixar terminar | o efeito removido ainda soa por segundos (estimado: ~1,5 min com 1,5 s e Feedback 90 %) e alimenta os blocos seguintes | CPU acima; a instância fica ocupada, então tirar e pôr de volta teria de cortar a cauda ou esperar |

Cortar é igual ao que o bloco já faz ao ser desligado. Deixar terminar só faz sentido valendo também para o desligar, com um controle: é outra tarefa, se o usuário quiser.

### 5. Threads

- `activeGeneration` só avança no fim da transição. Com isso, a coleta de cadeias, a limpeza do arquivo (`pendingClears`) e a readição (`excludedFromChain`) esperam o bloco parar de soar, sem código novo.
- Uma publicação durante a transição espera o fim dela. Se vierem várias, vale a última; se a diferença passar de um bloco, é fade. Uma edição publicada logo depois de um preset que o áudio ainda não pegou continua sendo fade (`Chain::lastWhole`).
- Desfazer uma remoção antes da limpeza não recarrega mais o arquivo. Recarregar o mesmo modelo com o amp soando estalava (16x o regime, medido no protótipo antes da correção).
- O buffer do segundo caminho é alocado no `prepare`. Nada novo aloca nem trava na thread de áudio.
- A interface de `Block` não muda.

### 6. Caudas naturais (estratégia aprovada pelo usuário em 2026-12-22)

O usuário prefere que a cauda de Delay, Dual Delay e reverbs termine sozinha ao remover ou trocar o bloco. Isto substitui o corte em 10 ms do §4.

**Como funciona**
- O bloco que sai vira uma **cauda**: a entrada dele vai a zero em 10 ms, e a saída, que passa a ser só o efeito, é somada na posição em que ele estava. O som direto segue pelo caminho novo. Os blocos seguintes processam a cauda, como antes, inclusive quando um deles é trocado; quem tomou o lugar do bloco que saiu, não. Ao mover blocos, cada um continua do mesmo lado da cauda, a não ser que passe por ela.
- O objeto de áudio se solta do id: os parâmetros ficam congelados no valor da remoção (o Dual Delay com Sync ainda acompanha o BPM do host), e o id fica livre. Pôr um Delay de volta, desfazer ou trocar outra vez cria um objeto novo na thread da interface, sem mexer na cauda. Hoje o objeto nunca é apagado (ADR-008 §4); só as caudas passariam a ser, pela interface, depois do fim.
- A cauda termina abaixo de −100 dBFS (a proposta dizia −80; um amp de muito ganho pode vir depois) por mais tempo que o maior intervalo entre dois ecos (sem isso, o silêncio entre ecos longos pareceria o fim).

**Custo de cada cauda** (medido: bench de 2026-12-22, laço contínuo, em % do prazo; memória por bloco)

| | Delay | Dual Delay | Room | Hall | Plate | Spring | Cloud |
|---|---:|---:|---:|---:|---:|---:|---:|
| 48k/128 | 0,25 | 0,05 | 1,0 | 0,7 | 0,3 | 0,4 | 1,9 |
| 96k/64 | 0,4 | 0,1 | 1,4 | 1,2 | 0,6 | 0,7 | 3,7 |
| 192k/32 | 0,5 | 0,2 | 1,9 | 1,9 | 1,1 | 2,2 | 7,4 |
| MB a 48 / 192 kHz | 0,7 / 2,9 | 2,2 / 8,8 | 0,7 / 2,0 | 0,4 / 1,4 | 2,5 / 11 | 2,1 / 8,1 | 18 / 71 |

**Limites propostos**
- **60 s por cauda**, com o fade nos últimos 5 s. Os reverbs terminam sozinhos antes (até 13 s). Só ecos longos com Feedback alto chegam lá. Calculado: em 90 %, ecos acima de 0,9 s; em 80 %, acima de 1,9 s. Sem limite, o Delay iria a cerca de 2 min e o Dual Delay a 6,5 min.
- **4 caudas ao mesmo tempo.** A quinta faz a mais antiga sumir em 0,2 s. Pior caso, 4 Clouds: 7,6 % do prazo a 48k/128 e 284 MB a 192 kHz.
- **Orçamento do ADR-008:** cadeia e caudas somadas não ficam em 85 % ou mais: a cada edição ou arquivo carregado, a mais antiga some em 0,2 s até caber. Por isso as perguntas ao usuário não contam as caudas; o medidor mostra o uso real, com elas. Uma troca de bloco continua local se couber sem as caudas e a soma com elas ficar abaixo de 100 %; senão, usa o fade da cadeia inteira, sem caudas.

**Preset:** tratado à parte, numa segunda etapa, a TBX-730 (Preset Tails; como ficou: §8). A cauda passaria para o preset novo só quando depois do bloco há apenas delays e reverbs, que iriam juntos; ela seria somada na saída, fora do fade. Com amp, drive, EQ ou outro bloco depois, seria preciso manter também esse bloco e o arquivo dele rodando; sem ele a cauda mudaria de timbre e de nível. Nesse caso fica o fade de hoje.

**Sem cauda natural:**

| Situação | O que acontece |
|---|---|
| preset e New, com outro bloco ligado depois do efeito | fade atual (os outros casos: §8) |
| comparar A/B, abrir sessão ou estado do host | fade atual: a cauda de um som atrapalharia ouvir o outro |
| troca de taxa ou de buffer, fechar | a cauda para |
| troca que não cabe no prazo (85 %) | fade da cadeia inteira, sem cauda |
| bloco desligado ou com Mix em 0 | não há cauda |
| desligar um bloco sem removê-lo | corta em 10 ms, como hoje |
| reordenar | a cauda continua, com a queda de ~18 ms do fade |

**Medido no protótipo:** a saída depois da remoção é o som direto mais a cauda que o bloco faria sozinho, sem erro mensurável (Delay, Dual Delay, Room, Hall, Plate e Spring; o Cloud tem fases ao acaso e foi comparado pelo nível). O risco previsto de o volume subir com Mix alto não apareceu: com um acorde contínuo e Mix de 30 a 100 %, os 300 ms depois ficam entre 0,5 dB abaixo e 0,4 dB acima de antes.

### 7. O fade da cadeia inteira (TBX-729, 2026-12-23)

O fade que continua valendo para preset, reordenar e mais de um bloco escondia só a saída. Quem guarda som gravava o degrau e o devolvia no eco.

- **Entrada de quem guarda som** (`Block::keepsSound`: delays, reverbs, Pitch, Harmonizer e Octaver): segue o mesmo fade.
- **Depois de adotar:** 10 ms em silêncio, em que a entrada dos blocos novos sobe em rampa, como no preparo do §2. Então vem o fade-in.
- **Arquivos do preset:** com o áudio rodando, amp e cab que mudam de arquivo entram como blocos novos, já carregados e com os parâmetros aplicados (`loadFreshBlocks`, `swapIn`). Os antigos são apagados depois da troca, como as caudas. Com o mesmo arquivo, o bloco fica.
- **Arquivo trocado direto no bloco** (TBX-732; carregar, remover, desfazer): também entra como bloco novo já carregado, mas pela transição local do §1. Os dois têm o mesmo id e se cruzam, sem vazio. Se não couberem juntos no prazo (§2), é o fade da cadeia inteira.
- **Preço:** a troca de preset fica mais longa e mais funda.

### 8. Caudas na troca de preset (TBX-730, 2026-12-24)

A segunda etapa do §6. Ao carregar um preset ou usar New, os delays e reverbs do **fim da cadeia** terminam de soar.

- **Quais:** os que têm depois deles só outros delays e reverbs, ou blocos por onde o som passa sem mudar nem atrasar (desligados ou com Mix em 0). Um pedal desligado atrasa 6 amostras, então conta como outro bloco; Amp e Cab também, por causa do arquivo. Os desligados saem junto, sem religar no meio da troca.
- **No fade:** a rampa de 10 ms vai para a entrada desses efeitos, e não para a saída deles. O som direto sai igual ao de antes; os ecos e a reverberação não caem.
- **Depois da troca:** eles viram um grupo separado, somado depois do fade da cadeia nova. Dentro do grupo continuam em série: o eco do Delay ainda passa pelo Hall. O reverb só termina depois que o delay antes dele terminou.
- **Ajustes:** são congelados antes de os parâmetros do preset novo serem aplicados. O id fica livre, e o preset novo pode ter o mesmo Delay com outros valores.
- **Volume de saída:** é do preset. O volume novo viaja com a cadeia (`Chain::volume`), entra no silêncio da troca, e a cauda compensa a diferença (até 12 dB). O botão Volume continua mandando nela.
- **Limites:** os do §6 (4 caudas, 60 s, 85 %).
- **Sem cauda:** comparar A/B, abrir sessão ou estado do host, e um preset carregado antes de a troca anterior chegar ao áudio.
- **Mesma cadeia e mesmos arquivos:** não há troca nem queda, como antes; os blocos seguem com os ajustes novos, e o eco que ainda soa os acompanha. A exceção é um volume diferente com a cauda de um preset anterior soando: aí há troca, para a cauda não pular de nível.

## Limites conhecidos

- **Pares com polaridade oposta:** entre dois sons muito diferentes a soma pode se cancelar por poucos milissegundos (Yellow → ODC em 220 Hz: −7 dB abaixo do mais fraco). É dentro do bloco trocado.
- **TBX-729 (Delay Echo Click) continua** ao carregar preset e ao desfazer New Preset, que usam o fade. Com uma mudança de um bloco só, o estalo some:

| Maior salto, Delay de 380 ms e Mix 0,7 | Regime | Antes | Com o protótipo |
|---|---:|---:|---:|
| `wavenet_a1_standard`, desfazer remover o amp | 0,089 | 0,157 | 0,089 |
| `A2`, desfazer remover o amp | 0,019 | 0,044 | 0,019 |
| `wavenet_a1_standard`, carregar preset | 0,089 | 0,156 | 0,156 |
| `A2`, carregar preset | 0,019 | 0,039 | 0,039 |

- **Pitch, Harmonizer e Octaver** têm atraso interno que não informam. Medido ao entrar, com acorde a 48k/128, o nível nos primeiros 150 ms fica dentro da variação que o efeito já tem em regime (no Harmonizer a 100 %, 0,2 dB abaixo dela).
- **Desligar e religar** um bloco continua na rampa `wet` em série e pode ter o mesmo começo brusco num Delay. Não foi medido.
- Medido em laço contínuo, numa máquina só. O callback real custa de 1,2 a 2x mais (ADR-008 §5). Nenhum host nem dispositivo foi testado.

## Consequências

- Escolher modelos no Block Selector deixa de cortar o som, e as caudas dos outros blocos continuam.
- `Chain` ganha o campo `transition`; `ChainRunner`, a transição; o processor, `replaceTransition`.
- O usuário não sabe quando uma troca caiu no fade por falta de prazo. Nesse caso o som é o de hoje.

## Plano de reversão

Publicar sempre com `Transition::whole` devolve o comportamento atual. Não há mudança de parâmetro, preset ou interface.
