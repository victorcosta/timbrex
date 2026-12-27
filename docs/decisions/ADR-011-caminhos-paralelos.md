# ADR-011: Caminhos paralelos

- Status: accepted (aprovado pelo usuário em 2026-12-26; ainda não implementado, e depende do que o protótipo provar)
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

Cinco controles, num bloco fixo chamado **Mix**: `Level` e `Pan` de cada caminho, e `Invert B`.

- **Soma:** no centro, cada caminho entra com metade. Dois caminhos iguais soam como um só, sem subir o volume. Todo à esquerda, o caminho sai inteiro em L e nada em R. Com A à esquerda e B à direita, cada lado tem o volume de um caminho.
- **Caminho estéreo:** no centro mantém os lados. Ao ir para um lado, o outro é somado a ele, para nada sumir.
- **Level:** Off a +12 dB, 0 dB de fábrica. **Invert B** inverte a polaridade: duas capturas podem se cancelar nos graves.
- **São da cena:** uma cena pode usar só o amp A, e outra os dois.
- **No host:** cinco parâmetros novos, no fim da lista. A automação que já existe não muda.

### 3. Alinhamento

O caminho mais curto recebe um atraso igual à diferença de latência entre os dois. A latência informada ao host passa a ser: antes + o maior dos dois caminhos + depois. Só a latência conhecida é alinhada; a distância do microfone gravada numa captura ou IR, não.

### 4. Criar, mudar e desfazer

| Ação | O que acontece |
|---|---|
| **Add Parallel Path** num bloco | A fica com ele, e B começa com uma **cópia** (mesmos ajustes e arquivo). O som não muda até você mexer. Depois, troque o modelo ou a captura do B |
| **Run in Parallel with X** | o bloco vai para o caminho B, ao lado do anterior. É o caso do delay e do reverb |
| Arrastar um cartão | entre os caminhos, para antes ou para depois |
| Tirar o último bloco de um caminho | ele fica como **Dry**: passa o sinal limpo, útil para somar limpo e distorcido |
| **Remove Path A / B** | os blocos do caminho saem, e os do outro voltam à fila |

Cada ação é um passo de desfazer. O limite de quatro blocos por tipo continua: sem vaga, a cópia é recusada com aviso.

### 5. Trocas no som

- **Mudar um bloco dentro de um caminho:** a transição local do ADR-009. Se a latência do caminho muda, o atraso do outro passa do valor antigo ao novo nos mesmos 10 ms.
- **Criar a divisão com a cópia:** sem corte, porque a soma é igual ao que já tocava.
- **Remover um caminho ou mover um bloco entre eles:** o fade da cadeia inteira (~30 ms), com as caudas.
- **Troca de cena:** nada muda no ADR-010.
- **Caudas na troca de preset:** cada caminho leva as dele, com o nível e o pan que tinha.

### 6. CPU

Os dois caminhos rodam um depois do outro, na mesma thread de áudio, e a estimativa soma os dois. Dividir entre núcleos fica fora: em buffers pequenos, sincronizar as threads custa parte do ganho e aumenta o risco de estouro.

### 7. Formato versão 5

```json
"chain": [ { "id": "gate1" }, { "id": "amp1" }, { "id": "hall1" } ],
"parallel": { "from": 1, "to": 2, "b": [ { "id": "amp2" } ] }
```

- `chain` traz antes, o caminho A e depois. `from` e `to` marcam o trecho do A, e `b` traz os blocos do B. Uma versão antiga abre só com o caminho A, com aviso, em vez de pôr um amp dentro do outro.
- Os controles do Mix entram nas cenas, como os de um bloco.
- Sem divisão, `parallel` não é gravado. Versões 0 a 4 abrem iguais.

### 8. Interface

Na área da divisão, os cartões ficam em duas linhas, na altura compacta (64 px), com A em cima. O Mix é um cartão estreito na união. A cadeia de 240 px comporta as duas linhas; na janela baixa ela passa de 104 para 176 px só quando há divisão.

## A provar no protótipo

- [ ] dois caminhos iguais dão a mesma saída da cadeia simples, amostra a amostra
- [ ] alinhamento com pedais e com amp reamostrado, inclusive ao trocar bloco com som tocando, sem estalo (até 1,2x o regime)
- [ ] pior callback com dois amps, dois cabs, delay e reverb em 48k/128 e 96k/64
- [ ] criar a divisão com som tocando, sem corte

## Consequências

- Quem usa índice na cadeia (transições, caudas, orçamento, indicador mono/estéreo e tela) passa a olhar também o trecho. São cerca de 40 pontos no processor.
- Arrastar um preset da versão 5 para um Timbrex antigo perde o caminho B, com aviso.
- Divisão por frequência, chave A/B na entrada e saídas separadas por caminho ficam para depois.

## Plano de reversão

Antes de uma versão publicada, voltar é retirar a divisão e `parallel`. Depois, a leitura da versão 5 fica para sempre; `chain` com o caminho A garante um som coerente mesmo sem ela.
