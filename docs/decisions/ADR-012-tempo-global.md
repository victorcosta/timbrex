# ADR-012: Tempo global, Tap e Sync

- Status: accepted em 2026-12-28, pelo usuário. Implementado em 2026-12-28 (TBX-506).
- Tarefa: TBX-506 (Global Tempo / Tap Tempo)
- Relaciona: ADR-004 (parâmetros), ADR-005 (formato de preset, que passa à versão 6), ADR-009 (caudas), ADR-010 (cenas)
- Maquete: `docs/design/global-tempo.html`

## Contexto

O usuário quer um andamento do Timbrex, por Tap ou digitado, que os efeitos possam seguir. São dois usos: uma música com vários presets (o BPM fica) e um BPM para cada preset (o BPM troca).

O que o código já tem:

- O processador lê o BPM do host e guarda o último válido. Só o Dual Delay usa: com Sync ligado (o padrão) segue o host; sem host, usa o Tempo do próprio bloco, de 40 a 240 BPM.
- O Delay e o Tremolo perderam o Sync na TBX-412, até existir este tempo global. O Tremolo ainda tem o caminho de sync no DSP, testado. A Division do Delay já vale sobre o Time.
- `TapTempo` já faz a média dos toques.

O que atrapalha, se nada for feito:

1. **Dual Delay de presets existentes.** No app, com Sync ligado, ele toca no Tempo do bloco. Passar a seguir um BPM global mudaria o som desses presets.
2. **Chaves antigas nos arquivos.** Presets de antes da TBX-412 ainda trazem `sync` (Delay e Tremolo) e `division` (Tremolo), hoje ignoradas. Se os nomes voltarem sem cuidado, esses presets passam a sincronizar sozinhos.
3. **Caudas.** O bloco que virou cauda congela os parâmetros, mas recebe o BPM de agora: o eco do preset anterior mudaria de tempo na troca.
4. **Tempo cortado pela metade.** O Delay (até 2 s) e o Dual Delay (até 6 s) dividem por 2 o que não cabe. Medido: Delay com Time 600 em 1/1 toca a 1200 ms, e não a 2400; Dual Delay em 1/1 com a DAW a 30 BPM toca a 4000 ms, e não a 8000.
5. **Glissando do Delay.** Mudar o tempo desliza a afinação por 50 ms ("whoosh"). Com Tap e BPM isso aconteceria o tempo todo.

## Decisão proposta

### 1. Global ou Preset

Um ajuste geral, escolhido no painel do tempo, com dois valores:

| | **Preset** (padrão) | **Global** |
|---|---|---|
| Trocar de preset | entra o BPM salvo no preset | o BPM fica |
| Preset sem BPM salvo | o BPM fica | o BPM fica |
| Mudar o BPM | marca o preset como modificado | não mexe no preset |
| Salvar o preset | grava o BPM de agora | mantém o BPM que o preset já tinha; um preset novo fica sem BPM |

**Por que geral, e não por preset:** com a escolha dentro de cada preset, o que acontece na troca dependeria do preset que chega, e a pessoa não teria como prever. O Helix também usa um ajuste geral ([Tempo Select](https://manuals.line6.com/en/helix-stadium/live/global-settings)).

**Por que Preset é o padrão:** é o único que mantém o som dos presets que já existem (§7).

**Onde fica guardado:** no app, nas preferências, junto com o último BPM global. No plugin, na sessão da DAW: um projeto não muda o outro. Uma instância nova começa com a preferência.

**Regra geral: mudar de modo ou de fonte nunca muda o BPM que está soando.**

- **Preset → Global:** o BPM de agora vira o global.
- **Global → Preset:** o BPM de agora fica até a próxima troca de preset. Se o preset aberto tem outro valor salvo, o painel mostra "Saved in this preset: 96 BPM" com o botão **Use 96**.

### 2. Qual BPM vale

O **BPM ativo** é um só, e todo efeito com Sync ligado o segue.

- **No app:** o BPM do Timbrex.
- **No plugin:** a opção **Follow host tempo**, ligada por padrão e guardada na sessão.

| Follow host tempo | O que a DAW faz | BPM ativo | A barra mostra | Tap e campo |
|---|---|---|---|---|
| ligada | informa de 20 a 999 BPM | **exatamente o da DAW**, mesmo fora da faixa manual de 40 a 240 | `Host` | desativados, com o motivo na dica |
| ligada | muda durante a reprodução | acompanha | `Host` | desativados |
| ligada | para de informar | o último válido | `Host (last)` | desativados |
| ligada | nunca informou nesta abertura | o do Timbrex | `Preset` ou `Global` | ativos |
| ligada | valor inválido: não numérico, zero, negativo, abaixo de 20 ou acima de 999 | o último válido (ou o do Timbrex, se nunca houve um) | `Host (last)`; a dica diz o valor recebido e a faixa aceita | desativados |
| desligada | qualquer coisa | o do Timbrex | `Preset` ou `Global` | ativos |

- **Fora da faixa manual:** a faixa de 40 a 240 vale só para digitar e para o Tap. A 300 BPM da DAW, 1/4 são 200 ms; a 30, 1/1 são 8 s. Ao desligar Follow host tempo, o valor que soava fica (300, por exemplo) até a pessoa mudar.
- **Como se vê o último valor:** a origem passa de `Host` para `Host (last)`, com um ícone de elo partido, para não depender só da cor. A barra de status avisa uma vez: "Your DAW stopped sending the tempo. Keeping 128 BPM." O painel repete a frase e oferece **Use Timbrex tempo**. O leitor de tela lê a origem junto com o número. A troca só aparece depois de 0,5 s sem valor, para não piscar. Quando a DAW volta a informar, volta a `Host`.
- Se a DAW para de chamar o plugin (transporte parado, em algumas), não há como saber que parou de informar: continua `Host`.
- Desligar a opção é o jeito de usar o BPM manual ou do preset dentro da DAW. O valor de partida é o que estava soando.
- Com a DAW no comando, trocar de preset não muda o BPM. O valor salvo no preset continua guardado.
- **Limite:** alguns hosts informam 120 por conta própria quando não têm andamento, e o Timbrex não tem como distinguir.

### 3. BPM e Tap

- **Faixa manual:** 40 a 240 BPM, passo de 0,1. Padrão: 120. O valor guardado aceita de 20 a 999, só para poder manter o que veio da DAW.
- **Digitar:** aceita ponto ou vírgula. Texto inválido ou fora da faixa não muda nada: o campo volta ao valor anterior e a barra de status diz "Enter 40 to 240 BPM". Escape cancela.
- **Tap:** vale a partir do segundo toque, com a média dos últimos quatro intervalos, arredondada para BPM inteiro. Conta o momento em que o botão desce. Dois segundos parado recomeça. Um ritmo fora da faixa é ignorado, e não levado ao limite.
- **Atalho:** tecla **B** (de "beat"). O T é do afinador. Conferido no código: livre no editor (as letras em uso são T, e N, S e Z com Cmd/Ctrl). Não age enquanto se digita em qualquer campo, nem com o seletor de blocos, o navegador de presets, a primeira abertura ou o painel de atualização abertos; com Cmd, Ctrl ou Alt também não. A repetição da tecla segurada não conta. Numa DAW, o host pode ficar com a tecla.
- **Desfazer:** um valor digitado é um passo; uma série de toques também.
- **MIDI no futuro:** o Tap é uma função só do processador, que recebe o momento do toque. A TBX-501 (MIDI learn) só precisará chamá-la.

### 4. Efeitos

| Efeito | Com Sync | Figuras |
|---|---|---|
| **Delay** | a batida é o BPM; o Time e o Tap do bloco ficam desativados | as 7 atuais |
| **Dual Delay** | já tem; passa a seguir o BPM ativo, e não só o host | as 13 atuais, uma por lado |
| **Tremolo** | um ciclo por figura; o Rate fica desativado | 15: `4/1`, `2/1`, `1/1`, e 1/2 a 1/16 comum, pontuada e tercina |
| **Chorus** e **Flanger** (o mesmo bloco) | idem | as mesmas 15 |
| **Phaser** | idem | as mesmas 15 |
| **Rotary** | uma figura para Slow e outra para Fast. A corneta segue a figura; o tambor mantém a proporção física. A aceleração entre Slow e Fast continua | Slow: 1/1, 1/2, 1/4. Fast: 1/8, 1/8T, 1/16 |

- **Sync vem desligado** nos quatro efeitos que o ganham. No Dual Delay continua ligado.
- `1/1` são quatro semínimas, seja qual for o compasso.
- **A figura escolhida nunca é trocada.** Toda figura vale no tempo exato, em qualquer BPM aceito:
  - **Delay e Dual Delay** passam a ter memória para 12 s (1/1 a 20 BPM). Assim 1/1 a 80 BPM são 3 s. Não sobra combinação sem suporte, então não é preciso aviso;
  - **modulações** podem passar do limite do knob (10 ou 20 Hz) quando a figura pede: 1/16T a 240 BPM são 24 Hz.
- **Com Sync desligado,** Time vezes Division também deixa de ser cortado. Presets antigos que dependiam do corte são convertidos (§7).
- **Fora desta tarefa:** Wah automático, pré-delay dos reverbs e Mod Rate do Delay; o motivo está na tabela abaixo.
- **Início do ciclo na batida (TBX-743, decisões do usuário em 2026-12-28):** com Sync ligado, Tremolo, Chorus, Flanger e Phaser começam o ciclo na batida. O Tremolo está no volume máximo nela.
  - **DAW:** vale a posição da música enquanto ela toca e o BPM é o dela. Parada, sem posição ou com Follow host tempo desligado, o ciclo roda livre.
  - **Tap:** cada toque é uma batida, desde o primeiro (o BPM só muda a partir do segundo). Vale quando o BPM é o do Timbrex, também no plugin. Antes do primeiro toque, o ciclo roda livre.
  - **Cenas e presets** não mudam a origem: o bloco novo entra na fase da música.
  - **Salto, loop ou troca de figura:** o ciclo chega à posição certa em até 50 ms depois do último, sem degrau.
  - **Rotary fica fora:** só a velocidade segue o tempo. Corneta e tambor têm inércia e velocidades próprias; alinhar pede validação de ouvido.
  - **Limite:** a latência dos blocos anteriores (poucos ms, só com reamostragem) não é descontada.

#### Comparação com outras pedaleiras

Lido nos manuais em 2026-12-28. "–" quer dizer que o manual não fala disso, não que o recurso não exista.

| O que segue o tempo | Timbrex, com a TBX-506 | Helix 3.80 | Fractal (Axe-Fx III, FM9, FM3) | Quad Cortex 3.2 | BOSS GT-1000CORE | Kemper 5.5 |
|---|---|---|---|---|---|---|
| Delay | sim | sim | sim | sim | sim | sim |
| Delay com figura por lado | sim (Dual Delay) | – | sim | – | sim | sim |
| Tremolo | sim | sim | sim | sim ¹ | sim | sim |
| Chorus | sim | ² | sim | sim ¹ | sim | – |
| Flanger | sim | ² | sim | sim ¹ | sim | sim |
| Phaser | sim | ² | sim | sim ¹ | sim | sim |
| Rotary | sim, Slow e Fast separados | ² | sim, uma velocidade | sim ¹ | sim, Slow e Fast separados | – |
| Wah automático com LFO | não temos | – | – | – | sim | – |
| Modulação do reverb | não | – | sim | – | – | – |
| BPM global ou por preset | os dois | os dois, e por snapshot | – | os dois | por preset | os dois |
| Tempo que não cabe | sempre cabe | – | delay até 16 s (8 s no FM3) | a figura é limitada | cai para 1/2 ou 1/4 | – |

¹ O manual descreve o Sync como parâmetro comum dos efeitos, sem listar quais. ² Speed e Rate aceitam figura, mas o manual avisa que nem todos, sem dizer quais.

Fontes: [Helix](https://line6.com/data/6/0a00051afda2673ccc1cc8e68/application/pdf/Helix%203.80%20Owner's%20Manual%20-%20English%20.pdf), [Fractal Blocks Guide](https://www.fractalaudio.com/downloads/manuals/fas-guides/Fractal-Audio-Blocks-Guide.pdf), [Quad Cortex](https://downloads.neuraldsp.com/file/quad-cortex/Quad%20Cortex%20User%20Manual%20v3.2.0.pdf), [GT-1000CORE](https://files.kraftmusic.com/media/ownersmanual/Boss_GT-1000CORE_Parameter_Guide.pdf), [Kemper](https://tcfurlong.com/wp-content/uploads/KEMPER-PROFILER-Main-Manual-5.5-English.pdf).

#### O que vale sincronizar entre os nossos blocos

| Bloco | Vale? | Por quê |
|---|---|---|
| Delay, Dual Delay, Tremolo | **sim, essencial** | o ritmo se ouve direto, e os cinco têm |
| Phaser, Chorus, Flanger | **sim** | varreduras lentas, de 1 a 4 compassos, acompanham a música |
| Rotary | **sim, a validar de ouvido** | a BOSS e a Fractal têm; foge do Leslie real |
| Pré-delay dos reverbs | não agora | possível, mas só as figuras curtas cabem em 200 ms, e nenhum dos cinco manuais mostra |
| Mod Rate do Delay e Mod dos reverbs | não | é um movimento sutil; amarrar ao tempo quase não se ouve |
| Wah automático | não como está | segue a força da palhetada; pediria um modo novo, com LFO, como na BOSS |
| Gate, Compressor, EQ, Amp, Cab, drives, Boost, Pitch, Octaver | não | não têm ciclo nem repetição |

Efeitos rítmicos que as outras têm e o Timbrex não: slicer ou tremolo por padrões, auto-pan e filtro com LFO. Ficam como ideias, sem tarefa.

### 5. Trocas e caudas

- **Memória do Delay:** o buffer do JUCE não serve para 12 s, porque o `reset` limpa tudo no callback. Medido: 159 µs a 192k/32, de um prazo de 167 (hoje, com 2 s, 25 µs). O Delay passa a ter um buffer próprio, com reset por contador, como o Dual Delay e o Mix.
  - **CPU:** no protótipo, sem os filtros, aumentar de 2 para 12 s não mudou o custo (0,51 e 0,47 µs por bloco a 48k/128; o Delay completo de hoje, 1,3 µs).
  - **Memória por bloco:** Delay de 0,8 para 4,6 MB a 48 kHz (18,4 a 192 kHz); Dual Delay de 2,3 para 4,6 MB (18,4). O pior caso, oito blocos a 192 kHz, são 147 MB.
  - **Cauda:** com ecos de até 12 s, o bloco só é dado como terminado depois de 12 s de silêncio.
- **Delay com Sync:** passa a trocar de tempo com crossfade de 40 ms, como o Dual Delay, sem deslizar a afinação. Com Sync desligado, girar o Time continua como hoje.
- **Tremolo, Chorus, Phaser e Rotary:** a velocidade muda em rampa, sem salto de fase.
- **Mudar o BPM tocando:** o que já está gravado no delay volta no espaçamento novo.
- **Trocar de preset ou de cena:** a cauda guarda o BPM em que nasceu e termina no tempo antigo. O BPM novo entra junto com a cadeia nova, nunca antes. Quando a cadeia é a mesma, um delay com Sync cujo BPM mudou é tratado como alterado, para a cauda antiga terminar certa. (O manual do Helix, sem isso, [recomenda evitar delays sincronizados](https://line6.com/data/6/0a00051afda2673ccc1cc8e68/application/pdf/Helix%203.80%20Owner's%20Manual%20-%20English%20.pdf) quando o andamento muda por preset.)

### 6. Cenas

O BPM é **um só para as quatro cenas**. Trocar de cena nunca muda o andamento. O Sync e a figura de cada efeito são da cena, como os outros ajustes: a cena A pode ter 1/4 e a B 1/8 pontuada. BPM por cena pode vir depois, sem mudar o que está aqui.

### 7. Presets, sessões e automação

- **Formato 6:** `global.bpm`, opcional. Todo preset salvo passa a levar a versão 6, porque a leitura precisa saber se os ajustes do Delay e as chaves `sync` já são os novos. Um Timbrex anterior abre com o aviso de versão mais nova; só existem builds de teste. Se houver Sync ligado, o arquivo diz: "Synced effects use their own tempo."
- **Regra para presets e sessões até a versão 5: abrir com o mesmo som, nos dois modos.** O que muda na leitura:

| Caso | Hoje (medido) | Depois |
|---|---|---|
| **App**, Dual Delay com Sync | toca no Tempo do bloco. Dois, a 90 e 130 BPM em 1/4: ecos em 667 e 462 ms | o Sync de **cada** Dual Delay abre **desligado**: cada um mantém o seu Tempo, sejam quantos forem. Aviso: "Dual Delay keeps its own tempo. Turn Sync on to follow the Timbrex tempo." |
| **Plugin**, Dual Delay com Sync | segue a DAW: a 120 BPM, os dois em 500 ms | igual: Sync ligado e Follow host tempo ligado |
| **Plugin**, a DAW nunca informa BPM | cada um no seu Tempo | o BPM do preset passa a ser o Tempo do primeiro; um segundo, ou o mesmo noutra cena, com outro Tempo mudaria. **É a única exceção conhecida,** aceita pelo usuário. Uma sessão antiga abre sempre em Preset e com Follow host tempo ligado. Um arquivo de preset aberto em Global, com a DAW já tocando sem informar BPM, onde o preset não muda o BPM, abre com o Sync de cada um desligado, como no app |
| Dual Delay com Sync desligado | o Tempo do bloco | igual |
| Delay cujo tempo era cortado | Time 600 em 1/1: 1200 ms. Time 1500 em 1/1: 1500 ms | a figura é convertida para a que soava: 1/2 no primeiro caso, 1/4 no segundo. Mesmo tempo, exato, em cada cena |
| Chaves antigas `sync` (Delay, Tremolo) e `division` (Tremolo) | ignoradas | descartadas |
| Dual Delay com a DAW abaixo de 40 BPM, em 1/1 (ou abaixo de 30, em 1/2 pontuada) | cortado pela metade | passa ao tempo certo. Muda de propósito |

- **Aviso no arquivo (`downgrade`):** diz o que uma versão que lê até o formato 5 (a 0.2.0) perde: o Sync, delays acima de 2 s, ou nada. Ela já abre os caminhos paralelos.
- **Limite do corte de hoje:** 1999 ms. Time 500 em 1/1 (2000 ms) também era cortado, e também é convertido.
- A conversão só vale na leitura; o arquivo original não é alterado até a pessoa salvar.
- **Automação gravada na DAW** que mexa em Time ou Division do Delay acima de 2 s passa a ouvir o tempo inteiro. Não há como converter.
- **Sessões da DAW:** o estado ganha uma parte `session` com modo, fonte e BPM; ela não vai para o arquivo de preset.
- **A migração só conta como pronta** com os testes do item 8 passando, sobre arquivos gravados pela versão de hoje e guardados no repositório antes da primeira mudança.
- **Parâmetros:** 41 novos, todos no fim da lista, com `versionHint` 6: `tempo` (o BPM do Timbrex) e, nas quatro instâncias, Sync (Delay, Tremolo, Chorus, Phaser, Rotary), Division (Tremolo, Chorus, Phaser) e as duas do Rotary. De 712 para 753. IDs, ordem e valores dos existentes não mudam. As figuras do Delay não ganham opções, porque isso deslocaria a automação já gravada.
- **Automação do BPM:** muda o que se ouve, mas não é salva no preset (ADR-010 §5). Com a DAW no comando, não tem efeito.
- Modo e fonte **não** são parâmetros do host: automatizá-los causaria justamente a troca inesperada que se quer evitar.

### 8. Thread de áudio

O BPM do Timbrex é um atômico, lido uma vez por callback junto com os outros parâmetros (`beginParams`/`endParams`). Sem alocação, trava, disco ou rede. O Tap e o texto são tratados na interface.

### 9. Interface

Na barra superior, antes do Tuner: o BPM, a origem embaixo dele (`Preset`, `Global` ou `Host`) e o botão **Tap**, que pisca a cada toque. Um clique no BPM abre o painel já com o número selecionado para digitar; nele ficam também a escolha entre Preset e Global e, no plugin, a opção do host. Em 1280 px cabe no espaço livre. Em 960 px não cabe com todos os textos; das duas opções da maquete, o usuário escolheu a B:

- **A:** New, Save e Tuner só com ícone, os de hoje. O ＋ de New fica igual ao de acrescentar bloco, e o do Tuner parece um velocímetro, ao lado do BPM. Sobra mais espaço para o nome do preset.
- **B (escolhida):** Save mantém o texto, por ser a ação principal; New ganha um ícone de documento novo, para não se confundir com o ＋ da cadeia; Tuner passa a um diapasão. Custa uns 45 px do nome do preset: um de 19 letras já sai com reticências.

Nas duas, o botão tem 32 px, com nome na dica e no leitor de tela, e o contraste do ícone é 14,4:1 em New e Tuner e 9,3:1 em Save (o mínimo da WCAG para ícones é 3:1).

## Alternativas

| Alternativa | Por que não |
|---|---|
| Escolha gravada em cada preset | a troca fica imprevisível; dá para acrescentar depois |
| Preset sempre com BPM salvo, mesmo no modo Global | presets em que ninguém escolheu um andamento passariam a impor 120 |
| O BPM do Timbrex sempre acima da DAW | muda sessões que já seguem o host |
| Faixa de 20 a 300 BPM | abaixo de 40 as figuras longas não cabem nos delays |
| Dividir por 2 o que não cabe, como a BOSS | recusado pelo usuário: muda a figura sem avisar |
| Presets antigos: adotar o Tempo do primeiro Dual Delay como BPM | muda o som com dois Tempos diferentes e no modo Global |
| Nada de BPM na lista do host | impediria automação e, depois, MIDI num knob |

## Testes de aceite

1. **Delays, com impulso:** Delay e Dual Delay em todas as figuras a 20, 40, 80, 97,3, 120, 240 e 999 BPM, em 44,1, 48, 96 e 192 kHz, sempre no tempo exato (1/1 a 80 = 3000 ms).
2. **Modulações:** ciclo medido em cada figura (erro até 1 %) no Tremolo, Chorus, Flanger, Phaser e nas duas velocidades do Rotary; dois efeitos com figuras diferentes no mesmo BPM.
3. **Sync desligado:** saída idêntica, amostra a amostra, à versão de hoje em todos os efeitos, inclusive no Delay com o buffer novo, enquanto o tempo não passa de 2 s.
4. **Mudar BPM e figura tocando:** sem estalo (até 1,2x o regime) e sem deslize de afinação no Delay; Tap repetido, digitação e rampa de andamento da DAW.
5. **Tap:** média, reinício, toque duplo, ritmo fora da faixa, tecla repetida.
6. **DAW simulada:** valor válido, 30 e 300 BPM (fora da faixa manual), 19 e 1000 (recusados), ausente desde o começo, que some no meio e volta, que muda a cada bloco, NaN, infinito, zero e negativo; o texto da origem em cada caso; ligar e desligar Follow host tempo sem salto.
7. **Presets e cenas:** os dois modos, nas trocas com cadeia igual e diferente; mudar de modo não muda o BPM; a cauda mantém o tempo antigo; cena não muda o BPM; salvar no modo Global não altera o BPM do preset.
8. **Compatibilidade:** cada linha da tabela do §7, comparando o áudio com o da versão de hoje, como arquivo e como sessão, no app e no plugin, nos dois modos e com cenas diferentes; um, dois e quatro Dual Delays; arquivos das versões 0 a 5; ordem e IDs dos 712 parâmetros; um arquivo da versão 6 lido pela versão anterior.
9. **Tempo real:** nenhuma alocação no callback, ThreadSanitizer e AddressSanitizer, custo de CPU.
10. **Interface:** 1280×800 e 960×600, teclado, leitor de tela, estados `Host`, `Host (last)`, `Preset` e `Global`; AU e VST3 numa DAW de verdade.

## Riscos

- **Rotary com Sync** foge do Leslie real, que tem velocidades fixas. Vem desligado e precisa do ouvido do usuário.
- **Parâmetros novos em blocos antigos:** entram no fim, fora da pasta do bloco no host ("Delay 1 Sync" num grupo à parte). A alternativa mudaria a ordem dos que já existem.
- **Troca de preset com o BPM junto** mexe na parte mais delicada do motor (ADR-009 e ADR-010). Exige revisão do code-reviewer.
- **Teclado na DAW:** o atalho pode não chegar ao plugin. O botão sempre funciona.

## Etapas, depois de aprovado

1. BPM ativo, prioridade do host, modos, formato 6 e migração.
2. Sync no Delay e no Dual Delay, com as caudas.
3. Sync no Tremolo, Chorus/Flanger, Phaser e Rotary.
4. Barra superior, painel, atalho e avisos.
5. Sanitizers, DAW e teste de ouvido do usuário.

## Decisões do usuário (2026-12-28)

1. Modo **Preset** como padrão, com Global disponível.
2. **Sync no Rotary** nesta entrega, desligado; validação tocando.
3. **Início do ciclo na batida:** feito na TBX-743 (Beat Alignment); regras no §4.
4. **A figura escolhida nunca é reduzida:** Delay e Dual Delay com 12 s.
5. **Presets antigos no app** abrem com o Sync do Dual Delay desligado, com aviso.
6. **Exceção do plugin aceita:** dois ou mais Dual Delays com Tempos diferentes, numa DAW que nunca informa BPM; só o primeiro mantém o tempo.
7. **Tecla B** para o Tap, e a **opção B** da barra em 960 px.

## Reversão

Antes de uma versão publicada, basta retirar. Depois, a leitura do formato 6 e os 41 parâmetros ficam para sempre; o Sync pode ser desligado sem quebrar arquivos.
