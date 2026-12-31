# ADR-013: Albus, o amp modelado do Dumble Overdrive Special

- Status: **accepted** em 2026-12-30, pelo usuário: o nº 124 de 1988, os controles e o knob Overdrive linear. O layout do painel, por grupo, foi escolhido na maquete no mesmo dia. Circuito, bloco e painel implementados em 2026-12-31; falta o usuário aprovar de ouvido.
- Tarefa: TBX-713 (amps modelados)
- Maquete: `docs/design/albus.html`
- Relaciona: ADR-004 (blocos e parâmetros), ADR-005 (formato de preset, que não muda), ADR-008 (orçamento de CPU), ADR-010 (cenas)

## Contexto

O Albus é o terceiro amp modelado do circuito, depois do Dreamer e do Vocare. Três coisas o separam deles:

1. **Não há folha de fábrica.** Cada Overdrive Special é diferente, e o que existe é engenharia reversa.
2. **Tem dois canais.** O Overdrive põe mais dois triodos em série com o canal limpo.
3. **Tem Master e muitas chaves**, que mudam a ligação da equalização.

### O que existe de fonte

| Fonte | O que dá | Limite |
|---|---|---|
| [Nº 124, versão de 1988](https://github.com/mathgeek2/dumble_124_simulation), folha 1.4 do Amp Garage | circuito completo, com os valores e cinco tensões medidas | a folha foi **modernizada** por um construtor em 2025; os valores originais aparecem apagados ao fundo |
| [Perguntas e medidas do nº 124](https://ampgarage.com/forum/viewtopic.php?t=5719) | tensões e trimmers do amp real, lidos por quem o examinou | relatos de fórum; a data da modificação varia entre 1986 e 1988 |
| [Circuito do começo dos anos 80](https://ampgarage.com/forum/viewtopic.php?t=4382) | parte dos valores, de um único relato | sem folha, sem tensões e sem alguns valores da equalização |
| [Hammond 1750W](https://www.hammfg.com/files/parts/pdf/1750W.pdf) | transformador de saída, substituto direto do 022889 da Fender que o nº 124 usa | é a peça de reposição, não a original |

O repositório do nº 124 não declara licença. Usamos só os valores dos componentes, que são dados; o netlist e o código são nossos, e nenhum arquivo dele entra no projeto.

### O que a simulação mostrou

Circuito refeito a partir da folha, com os valores originais e a nossa 12AX7, no ngspice 47. A saída é uma carga de 4 Ω, e não um alto-falante.

**A leitura do circuito confere.** A fonte foi ajustada para dar os 440 V medidos na placa das 6L6. As outras tensões saíram sozinhas:

| Ponto | Medido no nº 124 | Simulação |
|---|---|---|
| placas do pré limpo | 190 V | 187 V |
| placas do Overdrive | 200 V | 193 V |
| inversor, placa do lado do sinal | 280 V | 291 V |
| inversor, placa do lado da realimentação | 290 V | 287 V |

O maior erro é de 4 %.

**O que cada chave faz**, com todos os knobs no meio, em dB contra a posição Rock:

| Posição | 100 Hz | 400 Hz | 800 Hz | 3,2 kHz | 6,4 kHz |
|---|---|---|---|---|---|
| Jazz | −14,3 | −10,4 | −6,0 | −4,6 | −4,0 |
| PAB (posição central) | −2,2 | +11,6 | +12,8 | +6,9 | +5,9 |
| Deep | +1,8 | +9,2 | +8,8 | +1,9 | +0,7 |
| Bright | +0,1 | +1,4 | +4,0 | +11,3 | +14,0 |

- **O PAB não precisa de botão próprio.** No nº 124, a posição central da chave Rock/Jazz já o liga. Ligá-lo pelo relé do pedal dá o mesmo som: até 0,7 dB de diferença de 200 Hz para cima, e até 1,8 dB em 50 Hz.
- **Com o PAB, o Bass não age, e o Middle muda no máximo 0,8 dB.** É do circuito, não defeito.
- **"Deep" reforça os médios**, apesar do nome. É assim que o painel do amp real o chama.
- **O Bright depende do Volume:** os valores acima são com ele no meio. No máximo, o efeito some.

**Onde a distorção nasce.** Seno de 220 Hz e 0,2 V, Overdrive ligado:

| Knob Overdrive (curva A) | 3º triodo | 4º triodo |
|---|---|---|
| 0,2 | 5 % | 3 % |
| 0,5 | 5 % | 24 % |
| 1 | 6 % | 40 % |

O quarto triodo faz quase todo o trabalho, e a potência fica limpa: com o Master em 0,4, saem 4 a 5 W de um amp de 100 W. O som saturado do Albus vem do pré, ao contrário do Dreamer e do Vocare.

**Com guitarra real** (Volume 50 %, Overdrive 60 %, Master 35 %, voz Rock), a potência muda a forma de onda em 2 %. Nos ataques fortes com o PAB, ela já satura.

**O Overdrive sai muito mais alto que o limpo:** 16 a 22 dB, com o Ratio no meio. Por isso os knobs não começam todos no meio: Volume 60 %, Middle 60 %, Bass 45 %, Overdrive 60 %, Ratio 12 %, Master 70 % e Presence 40 %. Com guitarra gravada, o limpo fica a uns 3 dB do Dreamer, e o Overdrive, de 3 a 6 dB acima do limpo.

**O modelo de 6L6 daquela simulação não serve para a potência saturada.** Com ele, o amp dá cerca de 51 W com 26 % de distorção, metade do esperado para quatro 6L6GC. No Vocare, a primeira EL84 teve um problema parecido, corrigido com as curvas do fabricante.

## Opções consideradas

### Qual Dumble

1. **Nº 124, versão de 1988, com os valores originais (recomendada).** Sem HRM, com a equalização "Skyliner". É a única com circuito completo e tensões medidas para conferir.
2. **O mesmo, com as modernizações de 2025.** Descartada: é a receita de uma réplica, não o amp.
3. **O circuito de 1982**, mais perto do pedal da UAD que originou o pedido. Com os valores conhecidos, tem 6 dB a menos em 100 Hz e 2 dB a mais em 800 Hz no canal limpo. Faltam valores e não há tensões: o resultado seria em parte invenção. Fica possível depois, como variante.
4. **HRM**, com uma segunda equalização depois do Overdrive. Fica fora: é outro circuito, e não achamos folha com medidas.

### Como tratar os dois canais

1. **Um bloco com a chave Overdrive (recomendada).** O pré limpo é o mesmo nos dois canais, como no original.
2. **Dois blocos, limpo e Overdrive.** Duplicaria o amp inteiro, e trocar de canal custaria duas instâncias.

## Decisão

### 1. Circuito

Nº 124 de 1988, entrada normal, com os valores originais no lugar das modernizações:

| Trecho | Folha 1.4 | Albus | Diferença |
|---|---|---|---|
| Entrada do Overdrive | 220 a 470 kΩ e trimmer de 100 kΩ | 220 kΩ e trimmer de 345,5 kΩ, parado em 100 kΩ, como foi medido | 0,1 dB com 470 kΩ; 4,6 dB com 220 kΩ |
| Trimmer do inversor | 10 kΩ | 5 kΩ, no centro | sem efeito no centro |
| Transformador de saída | três saídas | só a de 4 Ω | nenhuma na saída de 4 Ω |
| Reservatório da fonte | 2 × 220 µF | 2 × 300 µF, em série | muda a queda da fonte; a medir |

Os trimmers ficam fixos, porque são internos no amp real.

**Fica fora:** entrada FET, loop de efeitos, meia potência e HRM. No nº 124, a rede do loop só age com um cabo no Send, então tirá-la não muda o som.

### 2. Controles

| Parte | Controles |
|---|---|
| Limpo | Volume, Treble, Middle, Bass |
| Chaves | Voice (Rock / Jazz / PAB), Deep, Bright |
| Overdrive | liga/desliga, Overdrive, Ratio |
| Potência | Master, Presence |
| Do Timbrex | Output, separado pela linha e pela legenda, como nos outros amps |

- **Overdrive** é o ganho entre os dois triodos, e **Ratio** é o nível de saída do canal. A folha chama o primeiro de "Level", o que confunde: ele muda a distorção, não o volume.
- **Curva do knob Overdrive: linear.** A folha diz logarítmica, mas dois relatos de quem mexeu no amp dizem que é linear. Pesa: no meio do curso são 14 dB de diferença.
- São 14 parâmetros por instância, com o bypass, e 56 no total de quatro. Entram no fim da lista; os ids atuais e o formato do preset não mudam.

### 3. DSP

A mesma solução do Dreamer e do Vocare (`Source/dsp/TubeCircuit.h`), sem dependência nova. O amp vira três redes ligadas pelas grades:

| Rede | O que tem |
|---|---|
| 1 | os dois triodos limpos, equalização e Volume |
| 2 | os dois triodos do Overdrive e o Ratio |
| 3 | Master, inversor, potência, transformador, alto-falante, realimentação e Presence |

A proposta previa quatro. No código, o Master entrou na rede da potência, o que dispensa aproximar a ligação entre os dois.

- **Os dois triodos limpos ficam na mesma rede.** Há uma realimentação da placa para a grade do segundo (40 MΩ), que tira cerca de 3 dB dos graves aos médios. Separá-los poria um atraso dentro desse laço.
- **O Presence e o Master são portas extras da rede 3**, como o Cut no Vocare. Assim, girá-los não refaz a rede toda.
- **6L6GC nova**, ajustada às curvas do fabricante, como foi feito com a 6V6 e a EL84.

### 4. Troca de canal

Com o canal limpo, o amp real liga a entrada do Overdrive ao terra, e os dois triodos ficam em repouso. O Albus faz igual e **não os calcula** enquanto estão parados, o que poupa CPU.

Na troca, os contatos do relé viram uma rampa de 50 ms, como a chave Mode do Vocare: sem estalo, também por cena. A latência é a mesma nos dois canais. Ao voltar, o canal parte do repouso com a fonte daquele momento, que pode estar cedida.

### 5. Gabinete

Bloco separado, como nos outros dois: TBX-754 (Albus Cab), com a pesquisa dos falantes.

O circuito precisa da impedância de um alto-falante, e usa o **Electro-Voice EVM12L**, o preferido de Dumble segundo a [Guitar World](https://www.guitarworld.com/features/alexander-dumble-amps-legacy). A [folha do fabricante](https://products.electrovoice.com/binary/EVM12L%20Engineering%20Data%20Sheet.pdf) dá a ressonância (55 Hz, Qes 0,245 e Qms 4,37); a indutância terá de vir de outra fonte. São dois de 8 Ω em paralelo, para casar com a saída de 4 Ω.

## Consequências

**Custo medido (2026-12-30), em 48k/128, no Apple M5, com guitarra gravada:** 150 a 176 µs no canal limpo e 204 a 227 µs com o Overdrive (6 a 9 % do prazo). Com os knobs girando sem parar, 12 %. No mesmo teste, o Dreamer gasta 195 a 204 e o Vocare, 187 a 194. A estimativa de antes do protótipo:

| | 4× | 8× |
|---|---|---|
| Canal limpo | 150 a 240 µs (6 a 9 %) | 300 a 480 µs (11 a 18 %) |
| Overdrive no máximo | 180 a 290 µs (7 a 11 %) | 360 a 580 µs (14 a 22 %) |

Conta: ~13 µs por triodo do pré e ~125 µs pela potência, medidos no Dreamer, com até 1,6 vez pela saturação. O Vocare, medido, gasta 265 µs.

- **Oversampling: 4×.** O aliasing medido no pior ajuste (−35 dB) é parecido com o do Dreamer (−34 a −51) e o do Vocare (−30 a −37). Quase toda a distorção nasce num só triodo, e o capacitor de 270 pF dele já amacia os agudos. Subir a 8× só se o aliasing medido pedir, e só no pré.
- **Latência:** 6 amostras a 48 kHz, 4 a 96 kHz e 0 a 192 kHz, se ficar em 4×.
- **Cenas:** cada uma guarda canal, chaves e knobs, sem mudança de formato.
- **Interface:** nove knobs e quatro chaves, o painel mais cheio dos amps. Na maquete, o usuário escolheu o layout por grupo: Clean, Overdrive, Power e Timbrex, com cada chave junto dos knobs que ela muda. O Bass fica apagado no PAB, e Overdrive e Ratio, com o canal desligado; todos continuam ajustáveis.

**Limites que o usuário aceita ao aprovar:**

- É um exemplar de 1988, reconstruído por engenharia reversa. Não é "o" Dumble, nem o de 1982.
- O transformador e o alto-falante são peças de reposição ou parecidas.
- A polarização das 6L6 e a resistência da fonte do nº 124 não foram encontradas. A primeira é −45 V, que dá um repouso típico de 40 mA por válvula; a segunda, 50 Ω, dá os 440 V medidos.
- Suposições sem prova na folha: Treble linear e filtros de 22 µF depois do choke (o valor original está ilegível).
- Não há curva de impedância publicada do EVM12L. A ressonância é a da folha dele; a bobina, a do Celestion Blue.
- Capturas do TONE3000 servem só de comparação. As achadas não dizem se são de um amp original, e várias são de réplicas do nº 102.

## Validação

O mesmo plano da TBX-713:

1. Netlist próprio em `Tests/spice/amps.py`: tensões contra as da tabela, a até 5 %.
2. Cada estágio, knob e chave contra o ngspice: até 0,5 dB, e forma de onda saturada abaixo de −40 dB.
3. Potência máxima e distorção da 6L6GC nova contra as folhas do fabricante.
4. Troca de canal e de chave tocando: sem estalo, com latência igual e 0 alocações.
5. CPU em 48k/32, 48k/128, 96k/64 e 192k/32, e aliasing com o Overdrive no máximo.
6. Aprovação de ouvido do usuário, com guitarra real.

## Plano de reversão

O bloco é novo e isolado. Antes de uma versão publicada, basta tirá-lo do catálogo. Depois, presets que o usem abririam sem ele, com o aviso que já existe para bloco desconhecido.
