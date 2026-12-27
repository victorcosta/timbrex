# ADR-010: Cenas do preset

- Status: accepted (aprovado pelo usuário em 2026-12-24; a transição do §7 foi provada em protótipo, escolhida pelo usuário no mesmo dia e integrada, com dados, formato, desfazer e interface; faltam os testes do usuário e numa DAW)
- Data: 2026-12-24
- Tarefa: TBX-503 (Preset Scenes)
- Relaciona: ADR-004 (ids e cadeia), ADR-005 (formato, que passa à versão 4), ADR-008 (orçamento), ADR-009 (transições e caudas)
- As dez regras do roadmap foram aprovadas no mesmo dia. A primeira foi revista a pedido do usuário e é a do §2.

## Contexto

O A/B guarda dois presets inteiros na janela do editor. Não é salvo, some ao fechar a janela e recarrega tudo a cada troca. O usuário quer quatro cenas (A, B, C e D) sobre uma única cadeia, próprias para tocar ao vivo. Outra cadeia é outro preset.

O que o código já garante:

- Os ids de bloco e de parâmetro são estáveis (ADR-004).
- Um bloco desligado não roda, mas conta na latência e na estimativa de CPU. Trocar de cena não muda a latência nem passa do pior caso já estimado.
- Toda edição de bloco feita na interface passa por um gesto de parâmetro (`GestureTracker`). A automação do host, não.
- Nenhum arquivo ou sessão guarda o A/B, então não há duas cadeias a migrar.

## Decisão

### 1. O que é de cada cena

| Da cena | Do preset, igual nas quatro |
|---|---|
| parâmetros de cada bloco | blocos e ordem |
| liga/desliga de cada bloco | captura e IR |
| | ganho de entrada e volume de saída |

As cenas ficam no `TimbrexProcessor`, sob o `chainMutex`, por id de parâmetro. Fechar a janela não perde nada.

### 2. B, C e D começam iguais à A

Uma cena que nunca foi editada precisa de uma regra para quando a A muda.

| | 1. Acompanha a A até ser editada (recomendada) | 2. Cópia fixa da A |
|---|---|---|
| Funciona assim | a cena não tem ajustes próprios e soa como a A; na primeira edição ela copia a A inteira, recebe a mudança e fica independente | a cena copia a A num certo momento e não muda mais com ela |
| Vantagens | sempre igual à A até você mexer; corrigir a A corrige as que ainda não foram feitas; só visitar uma cena não muda nada | depois da cópia, nada feito na A chega às outras |
| Desvantagens | quem visita a B, gosta e não mexe pode estranhar que ela mude com a A | depende de quando copiar: ao criar o preset, a A ainda está vazia; na primeira visita, passar pela B cedo demais guarda um timbre incompleto, sem aviso |
| Remédio | a interface mostra quais cenas ainda seguem a A; `Copy A to B` fixa a B como está | copiar a A de novo à mão |

**Recomendação: a opção 1.** No exemplo do usuário, a C começa igual à A mesmo depois de a B ser editada.

Descartada: a ligação por parâmetro, em que a B guardaria só as diferenças. Mexer na A mudaria o resto de uma B já pronta, contra o pedido de que cada cena mantenha os seus ajustes.

**O que conta como edição:** mexer num parâmetro de bloco ou ligar/desligar um bloco pela interface. Não contam trocar de cena, a automação, nem o ganho de entrada e o volume de saída.

**Consequências:**

- Editada, a cena não volta a seguir a A sozinha, mesmo que os valores fiquem iguais. Desfazer a primeira edição devolve a ligação.
- A cena A tem sempre ajustes próprios.
- `Copy X to Y` torna a Y independente e é um passo de desfazer. Copiar por cima da A muda também as que a seguem, e a barra de status diz quais.

### 3. Mudanças na cadeia

| Mudança | Nas cenas |
|---|---|
| Acrescentar | mesmos valores em todas; ligado na cena atual e, se ela é a A, nas que a seguem; desligado nas outras. Se a cena atual segue a A, ela fica independente |
| Remover | sai das quatro; desfazer devolve os ajustes de cada uma |
| Trocar o modelo | cada cena mantém o liga/desliga e os parâmetros de mesmo papel (`carriedParameters`); o resto vai ao padrão |
| Reordenar | nada muda |

### 4. Desfazer

Cada ajuste de bloco guarda a cena em que foi feito. Desfazer vai para essa cena e desfaz ali. Mudanças na cadeia, `Copy` e `Reset` (§9) desfazem nas quatro, sem trocar a cena atual. Trocar de cena não é um passo; no meio de um arraste, cada cena fica com a sua parte dele. Carregar um preset limpa o histórico, como hoje.

### 5. Automação

A automação manda no que se ouve e não altera a cena guardada.

- A cena muda só com edições da interface (§2).
- Ao trocar de cena, os valores vão ao host sem gesto. Onde há automação, a DAW retoma no ponto seguinte.
- Ids e faixas não mudam: a automação que já existe continua valendo.
- **Limite:** o que se mexe nos controles genéricos da DAW soa, mas não fica na cena nem é salvo no preset. Hoje fica.
- **Risco a testar em DAW:** em Write, Touch ou Latch, a DAW pode gravar a troca de cena como automação.

### 6. Formato versão 4

```json
"scene": "B",
"chain": [ { "id": "delay1", "type": "delay", "bypass": false, "params": { "mix": 0.3 } } ],
"scenes": {
  "A": { "delay1": { "bypass": true,  "params": { "mix": 0.1 } } },
  "B": { "delay1": { "bypass": false, "params": { "mix": 0.3 } } }
}
```

- Cena ausente em `scenes` segue a A. Aqui, C e D. Se B, C e D seguem a A, `scenes` não é gravado.
- `chain` repete a cena atual, para uma versão antiga do Timbrex abrir com o mesmo som e o aviso de sempre. Na leitura da versão 4 vale `scenes`.
- **Versões 0 a 3:** a A recebe os valores do arquivo, e as outras a seguem. O som é o mesmo.
- O preset abre na cena em que foi salvo. A sessão da DAW usa o mesmo formato.
- "Modificado" compara tudo, menos `scene`: só trocar de cena não acende o ponto.

### 7. Troca no áudio

A cena chega inteira, no começo de um callback, junto com a cadeia publicada. Não há fade da saída, porque a cadeia é a mesma.

- **Parâmetros:** pelas rampas de cada bloco. Medido em 163 parâmetros, do padrão a um extremo: 157 sem estalo (até 1,2x o regime).
- **Liga/desliga:** a rampa de 10 ms que já existe, em quantos blocos for preciso.
- **Delay e reverb que mudam:** o bloco com os ajustes antigos vira cauda no mesmo lugar, e um novo entra. A entrada passa de um ao outro em 10 ms, e o som direto continua sem queda. Os que só desligam viram cauda também.
- **Limites das caudas:** os do ADR-009 (4, 60 s e 85 %). Sem folga de CPU, o bloco é trocado assim mesmo e a cauda mais velha encurta.
- **Os 6 parâmetros que estalam:** `delay.time`, `delay.division`, `room.mix` e `hall.mix` devem se resolver com o bloco novo. `gate.threshold` e `eq.b5gain` precisam de correção própria.
- **Ecos prontos (decidido pelo usuário em 2026-12-24):** se a cena nova abaixa o som direto (Mix acima de 50 %), o delay ou reverb novo processa antes, fora da thread de áudio, os últimos segundos do que entrou no bloco. Os ecos dele já existem na troca, e o volume não cai. A passagem continua em 10 ms.
- **Trocas seguidas:** vale a última; espera-se o fim dos 10 ms em andamento.

A mesma transição serve a presets de mesma cadeia, ponto deixado em aberto na TBX-730 (Preset Tails).

### 8. Interface

Quatro botões no lugar do A/B (`docs/design/preset-scenes.html`), com teclas 1 a 4 e clique direito para copiar. A cena que ainda segue a A tem borda tracejada, e a dica diz `Same as A until you edit it`. O Save grava as quatro.

### 9. Reset Scene (aprovado pelo usuário em 2026-12-24)

Clique direito numa cena → `Reset Scene`, com confirmação na `ConfirmBanner`.

- **B, C e D:** a cena perde os ajustes próprios e volta a seguir a A (§2), como uma cena nova. Alternativa: cópia fixa da A, que já existe em `Copy A to B`.
- **Cena A, ou cena que ainda segue a A:** desativado. A A não tem referência; pôr os blocos no padrão mudaria também as que a seguem. Voltar ao que está salvo é outra função, fora desta proposta.
- **Cena selecionada:** não muda. O reset de outra cena não altera o som nem envia nada ao host. O da selecionada usa a transição do §7.
- **Desfazer:** devolve os ajustes e a independência, sem trocar a cena selecionada. Vale também para `Copy`: a regra do §4 (ir para a cena da mudança) é só para ajustes de bloco.
- **"Modificado":** acende pela comparação do §6, e apaga se o preset salvo já tinha a cena seguindo a A.
- **Automação:** nada gravado é alterado. O reset usa os valores guardados da A, não os que a automação está tocando. Na cena selecionada, vale o risco do §5 em Write, Touch e Latch.
- **`Copy` por cima de uma cena já editada:** pede a mesma confirmação, porque também substitui ajustes. Se os ajustes já são iguais, não pergunta.

## Opções descartadas para a troca

- **Recarregar o preset, como o A/B:** cai no fade da saída inteira.
- **Mudar parâmetro por parâmetro pela interface:** a cena soaria pela metade por alguns callbacks.
- **Quatro cadeias rodando em paralelo:** troca perfeita, mas até quatro vezes a CPU e a memória, inclusive das capturas.

## A provar no protótipo, antes de integrar

- [x] som direto sem queda com vários delays e reverbs trocando juntos, inclusive com Mix acima de 50 %: **resolvido com os ecos prontos, escolhidos pelo usuário com a guitarra** (resultados abaixo)
- [x] pior callback da troca em 48k/128 e 96k/64
- [x] valores aplicados no áudio e avisados ao host sem perder automação que chegue no meio
- [ ] comportamento de uma DAW em Read, Write, Touch e Latch, em AU e VST3

Se o primeiro ou o segundo falhar, a transição volta para decisão do usuário.

### Resultados do protótipo (2026-12-24)

Código fora da `develop`, em `.claude/worktrees/proto-503`, sem commit. Medido num Mac com Apple M5.

- **Som direto:** passa do nível de uma cena ao da outra em 10 ms, sem ficar abaixo dos dois. Até quatro delays e reverbs trocando juntos saem iguais à soma calculada dos blocos de antes e novos (diferença até 0,008, vinda do Hall).
- **Mix acima de 50 % (decidido):** a cena nova já abaixa o som direto, mas os ecos dela ainda não chegaram.
  - **Decisão do usuário (2026-12-24):** a troca deve ser a mais rápida possível. O ponto de partida é a passagem de 10 ms; a descida do som direto em 600 ms foi descartada. Depois de comparar as três alternativas abaixo com a guitarra, ele escolheu **10 ms + ecos prontos**.
  - Alternativas no app do protótipo, com guitarra sintetizada, delay em 75 % (500 ms) e Hall em 70 %:

    | Alternativa | Queda contra o menor dos dois sons | Resposta da cena (48k/128, até) | Impacto |
    |---|---|---|---|
    | 10 ms | 11 dB, ~750 ms abaixo de -3 dB | 3 ms | nenhum custo a mais |
    | 10 ms + ecos prontos | 0,8 dB | 7 ms (9 ms em 96k/64) | o efeito novo ouve antes o que acabou de ser tocado (2,5 s nos delays, 0,75 s nos reverbs), fora do áudio; ouvem-se ecos de notas da cena anterior com os ajustes da nova; ~2 MB por delay ou reverb em 48 kHz |
    | 10 ms + direto em 150 ms | 10 dB, ~650 ms abaixo de -3 dB | 3 ms | ajuda pouco com delay; sobe 2 dB no começo |

  - Os ecos prontos só entram quando a cena nova abaixa o som direto; as outras trocas ficam nos 10 ms simples.
- **Estalos:** nenhum claro. Com ecos prontos, duas sequências de nove trocas (a cada 5 e a cada 64 ms) ficaram no limite do teste (1,20x e 1,21x, para 1,2x), a explicar na integração. Os cinco efeitos trocando juntos também deram 1,21x, mas ali o próprio sinal mede 1,20x. Bloco novo também para delay ou reverb que estava desligado ou em Mix 0: mudar no lugar deu 11x e 4,6x o regime.
- **CPU, com amp capturado, dois delays e dois reverbs:** pior callback da troca com 23 % do prazo em 48k/128 e 61 % em 96k/64, dentro do que a cadeia parada também atinge. Do clique ao som: até 3,5 ms.
- **Valores:** 3.000 trocas com o áudio rodando, nenhum callback com meia cena; nenhum ponto de automação perdido depois da troca. Nenhuma alocação no áudio, e nenhum aviso do ThreadSanitizer nem do AddressSanitizer.
- **Mudança no §7:** a interface escreve os parâmetros pelo caminho normal do host **antes**, e o áudio segue com uma cópia dos valores antigos até a cena entrar. O inverso (aplicar no áudio e avisar depois) poderia gravar por cima da automação.
- **Sem folga de CPU:** o bloco é trocado assim mesmo e a cauda mais velha encurta, porque mudar no lugar estala.
- **Resolvido na integração (2026-12-24):**
  - Os casos no limite eram só o som mais alto, com muitos ecos somados: medido o degrau entre amostras, ele fica em até 0,11 % do pico.
  - `gate.threshold`: o ganho de antes e o novo se cruzam em 10 ms. `eq`: os coeficientes vão de um valor ao outro por amostra. 178 mudanças de parâmetro no lugar, de um extremo ao outro, sem estalo. O Delay do Chorus desafina ao andar, como num pedal, e fica fora dessa conta.
  - Presets de mesma cadeia e mesmos arquivos usam a mesma transição.
  - O que tocou enquanto a cena esperava é ouvido aos poucos, no máximo três callbacks de som por callback, para não pesar num só. Resposta da cena com ecos prontos: até 8 ms em 48k/128 e 9 ms em 96k/64 (`TimbrexTests --bench-scenes`), fora pausas do sistema.
- **Limite:** há 16 vagas para caudas. Mais de quatro cenas em ~0,3 s, com quatro delays e reverbs mudando, fazem o bloco mudar no lugar, e isso pode estalar.
- **Falta:** medir num computador mais lento.

## Consequências

- O A/B sai. Comparar duas cadeias passa a exigir dois presets.
- Um segundo desenho de estado entra no processor: os valores guardados e os que soam podem diferir quando há automação.
- Memória: alguns KB por preset.
- Escolher cena por MIDI e por um parâmetro `Scene` no host fica para a TBX-501 (MIDI learn). O plugin ainda não recebe MIDI.
- A TBX-708 (caminhos paralelos) já nasce com cenas, e a versão 5 do formato parte desta.

## Plano de reversão

Antes de uma versão publicada, voltar é retirar `scenes` e o seletor. Depois, a leitura da versão 4 fica para sempre; `chain` com a cena atual garante o som mesmo sem cenas.
