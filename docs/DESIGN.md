# Timbrex: design da interface

Referência visual navegável: `docs/design/mockup.html` (abra no navegador). Este documento é a fonte de verdade; o mockup é a ilustração. Se os dois divergirem, vale este documento.

## 1. Conceito: "palco à meia-luz"

O Timbrex parece uma pedaleira montada num palco escuro: fundo grafite, peças com leve relevo e o brilho âmbar de válvula marcando o que está ligado. Nada de foto realista de pedal, couro ou parafuso. A sensação de equipamento vem da cor, da luz e de controles que respondem bem ao toque.

Três princípios guiam cada decisão:

1. **O som primeiro.** A tela nunca disputa atenção com o que o guitarrista está ouvindo. Cor forte só onde há sinal ou ação.
2. **Entendível em 5 segundos.** O sinal anda da esquerda para a direita, como num pedalboard de verdade. Clicou num bloco, os controles dele aparecem embaixo. Sem menus escondidos para as tarefas principais.
3. **Nunca perder um timbre.** Desfazer sempre disponível, preset modificado sinalizado e confirmação antes de descartar.

## 2. Estrutura da tela

Janela padrão de 1280×800 na tela (escala 100%), redimensionável, com escala de 75% a 200% (engrenagem, ou Cmd/Ctrl + / − / 0; fica salva nas preferências). O mínimo é de 960×600 de área da interface: muda a escala, a janela na tela acompanha (em 200%, 1920×1200). Ao mudar a escala a janela mantém o tamanho na tela, até o mínimo.

```
┌──────────────────────────────────────────────────────────────────────────┐
│ BARRA SUPERIOR (56)  logo · ◀ preset ▶ · novo · salvar · ABCD · ↶ ↷ · BPM · afinador · ⚙ │
├────┬──────────────────────────────────────────────────────┬─────┬────────┤
│ IN │  CADEIA (240)                                        │ VOL │  OUT   │
│ ▮  │  [Gate]──[Drive]──[Amp NAM]──[Cab]───────[Delay]──＋  │  ◠  │   ▮    │
├────┴──────────────────────────────────────────────────────┴─────┴────────┤
│ PAINEL DO BLOCO SELECIONADO (resto da altura)                            │
│  título + liga/desliga  │  controles grandes  │  navegador (amp/gabinete)  │
├──────────────────────────────────────────────────────────────────────────┤
│ STATUS (28)  48 kHz · 128 amostras · 5.3 ms · CPU ▮▯ 12% · mensagens                │
└──────────────────────────────────────────────────────────────────────────┘
```

- **Barra superior:** marca, seletor de preset (setas para anterior e próximo; clique no nome abre o navegador), indicador de modificado (ponto âmbar), New (preset novo), salvar, as quatro cenas do preset (A, B, C e D), desfazer/refazer, tempo (BPM com a origem, e Tap), afinador e configurações de áudio. Na janela estreita, New (documento novo) e Tuner (diapasão) ficam só com o ícone, e o nome vai para a dica; o Save mantém o texto.
- **Cadeia:** cartões de bloco ligados por um "cabo". O medidor de entrada fica na ponta esquerda. Na ponta direita, o **volume de saída** (`outputGain`, knob S com rótulo "Volume" numa coluna estreita, categoria Dynamics; no host o parâmetro se chama "Output Volume") fica imediatamente antes do medidor OUT — último controle pelo qual o sinal passa, sempre visível, sem precisar selecionar um bloco. O botão ＋ no fim da faixa (e entre blocos, ao passar o mouse) adiciona um bloco.
- **Cadeia compacta (TBX-724):** com a janela abaixo de 700 px de altura lógica (ex.: 960×600, ou 1280×800 com escala de 125%), a cadeia passa de 240 para 104 px. Os cartões ficam com 64 px de altura: ícone de 16 px e nome na 1ª linha, valor-chave na 2ª (com reticências), footswitch à direita, faixa da categoria no topo; os medidores encolhem para 56 px. Seleção, footswitch, arraste, clique direito, teclado e leitor de tela continuam iguais. A altura que sobra vai para o painel do bloco.
- **Painel do bloco:** controles do bloco selecionado, em tamanho confortável. No amp e no gabinete, o lado direito vira o navegador de arquivos (capturas `.nam`, IRs `.wav`).
- **Status:** informação técnica discreta e mensagens não bloqueantes. Com mensagem na tela e menos de 1200 px, taxa, buffer e latência dão lugar a ela.
  - **Medidor de CPU** (TBX-702, ADR-008; maquete em `docs/design/cpu-meter.html`): barra de 56×6 px em `bg.sunken` com a média cheia e um marcador de pico de 2×12 px em `text.primary` com contorno `bg.sunken`, depois "CPU 12%". Cor: `success`, `accent` a partir de 70 % estimados, `danger` a partir de 85 %. Só quando importam: "Est. peak ~78%", "Calibrating…" e, por 10 s, "Dropouts N" ou "Late blocks N". Valor estimado leva sempre "~".
  - **Painel de CPU:** abre no medidor (clique, Enter ou Espaço), 380 px de largura, logo acima dele; clicar fora ou Escape fecha e devolve o foco.

## 3. Tokens

Todos os valores vivem em `Source/ui/Theme.h`. Nenhum componente usa cor, fonte ou medida fora do tema.

### Cores de base

| Token | Hex | Uso |
|---|---|---|
| `bg.sunken` | `#0D0E10` | trilhos de knob, fundo dos medidores, campos de texto (como no mockup) |
| `bg.base` | `#121316` | fundo da janela |
| `bg.raised` | `#1B1D22` | barra superior, status, cartões |
| `bg.panel` | `#23262D` | painel do bloco, botões |
| `bg.hover` | `#2A2E36` | hover de lista e menu, toast, botão ligado |
| `line` | `#2E323A` | bordas e divisórias (1 px) |
| `line.strong` | `#3D424C` | borda em hover, cabo, corpo de knob e footswitch |
| `text.primary` | `#ECEDEF` | títulos e valores |
| `text.secondary` | `#A3A8B3` | rótulos |
| `text.muted` | `#878D99` | dicas e itens desligados, sobre `bg.raised` ou `bg.panel` (sobre `bg.hover` ou linha destacada, use `text.secondary`) |
| `text.onAccent` | `#1A1206` | texto sobre fundo `accent` (botão primário) |
| `accent` | `#F2A93B` | âmbar de válvula: ligado, selecionado, foco principal |
| `accent.hover` | `#FFBE5C` | hover do acento |
| `danger` | `#EA716A` | clip, erro (passa 4,5:1 como texto até sobre `bg.hover`) |
| `success` | `#3FB950` | afinador afinado, tudo certo |
| `focus` | `#8AB4FF` | anel de foco do teclado (2 px) |

### Cores por categoria de bloco

Cada bloco tem uma cor que aparece na faixa do cartão, no arco dos knobs e no LED. Ajuda a achar o bloco de olho.

| Categoria | Hex | Blocos |
|---|---|---|
| Dynamics | `#8B95A7` | gate, compressor |
| Drive | `#E8743B` | overdrive, boost, fuzz |
| Amp | `#F2A93B` | captura NAM |
| Cab | `#C4956A` | IR |
| EQ & Filters | `#4FB7C9` | EQ, wah |
| Modulation | `#3FB6A8` | chorus, flanger, phaser, tremolo |
| Delay | `#5B8DEF` | delay |
| Reverb | `#9D7CF2` | reverb |
| Pitch | `#E05D9C` | pitch shift, oitavador |

Texto sobre fundo escuro precisa de contraste de pelo menos 4,5:1. As cores de categoria servem para arcos, faixas e LEDs, não para texto pequeno.

Contraste medido na revisão de design (TBX-311, WCAG):
- `text.primary` e `text.secondary`: pelo menos 4,8:1 sobre qualquer fundo do tema, inclusive a linha destacada em âmbar.
- `accent`: pelo menos 5,8:1 sobre qualquer fundo; `text.onAccent` sobre `accent`, 9,3:1.
- `text.muted` (4,5 sobre `bg.panel`) e `danger` (4,6 sobre `bg.hover`) foram clareados nessa revisão. Antes davam 3,1 e 3,7.

### Tipografia

Fonte **Inter** (licença OFL), embutida no binário via `juce_add_binary_data`. Valores numéricos usam algarismos tabulares, para o número não "dançar" enquanto o knob gira.

| Token | Tamanho / peso | Uso |
|---|---|---|
| `type.display` | 28 / 600 | nome do bloco no painel |
| `type.title` | 18 / 600 | nome do preset |
| `type.body` | 14 / 400 | texto geral, itens de lista |
| `type.bodyStrong` | 14 / 600 | nome do bloco no cartão |
| `type.label` | 12 / 500, caixa alta, espaçamento +6% | rótulos de knob, títulos de seção |
| `type.value` | 13 / 500, tabular | valores de parâmetro |
| `type.small` | 11 / 400 | status, dicas |
| `type.tunerNote` | 120 / 600 | nota do afinador |

### Espaçamento, raios e sombras

- Grade de 4 px: `4, 8, 12, 16, 24, 32, 48`.
- Raios: `6` (botões e campos), `10` (cartões), `14` (painéis).
- Relevo: cartão com gradiente vertical sutil (`bg.raised` +3% no topo) e sombra `0 2 8 #000 40%`. Bloco selecionado ganha borda de 1,5 px na cor da categoria e um halo suave da mesma cor.

## 4. Componentes

### Knob
- Arco de 270°, trilho em `bg.sunken` e valor na cor da categoria. Corpo circular com gradiente leve e ponteiro claro.
- Tamanhos: `L` 72 px (painel), `S` 36 px (dentro do cartão, se houver).
- Rótulo embaixo, em `type.label`. **Enquanto mexe ou com o mouse em cima, o rótulo vira o valor** (`-12,0 dB`, `380 ms`, `35%`).
- Arrastar na vertical ou horizontal; Shift dá ajuste fino; rolagem funciona; duplo clique volta ao padrão; setas do teclado com foco; clique direito abre um campo para digitar o valor (e, no M5, "Aprender MIDI").
- Ponto de padrão marcado no trilho com um tique discreto.
- Desabilitado (parâmetro que não vale no modo atual, ex.: Feedback do chorus): trilho, arco e ponteiro apagados, sem resposta ao mouse.
- Faixa sem efeito (quando o limite real depende de outro controle, ex.: atraso do chorus 5 a 30 ms e do flanger 0,2 a 10 ms): essa parte do trilho fica tracejada, o arco que a cobre fica apagado e o valor mostra "(limite)" quando é cortado.

### Painel dos amps modelados (TBX-713)
- Primeiro os knobs que o amp original tem, na ordem dele. Um knob que é do Timbrex (o Output) vem no fim, depois de uma linha vertical em `line` e sob a legenda "TIMBREX", em `text.muted`. A dica e o leitor de tela dizem que o original não tem esse controle.
- Uma chave que o original não tem (o Mode do Vocare) fica na linha das chaves, embaixo, e a dica e o leitor de tela também dizem que é do Timbrex.
- Sem biblioteca de arquivos. Se o amp não traz gabinete, o subtítulo diz "Add a Cab after it".

### Painel do Albus (TBX-713, ADR-013, `docs/design/albus.html`)
- Uma linha de knobs grandes em quatro grupos, com a legenda em cima e uma linha vertical entre eles: Clean, Overdrive, Power e Timbrex. As chaves ficam embaixo do grupo que mudam, e não no rodapé.
- Voice (Rock, Jazz, PAB) são botões encostados, sempre à vista; Deep, Bright e o canal overdrive ("On") são interruptores.
- O que não tem efeito fica com 50 % de opacidade, mas continua girando: o Bass no PAB, e Overdrive e Ratio com o canal desligado. A dica diz o motivo.

### Painel do Albus Cab (TBX-754, `docs/design/albus-cab.html`)
- Um cartão por falante, com o desenho da caixa e os microfones dele. O cartão que soa tem a borda em `cabinet`; o desenho do outro fica apagado. O cabeçalho diz o falante, o microfone e a caixa.
- Clicar no cartão escolhe o falante e volta ao último microfone usado nele. Cada microfone é um botão de opção com foco, setas e Espaço.

### Painel do Dreamer Cab (TBX-751, `docs/design/dreamer-cab.html`)
- Lista dos 7 microfones à esquerda; falante centralizado, de frente, com os quatro pontos; Low Cut, High Cut e Volume à direita (em coluna na janela estreita). O cabeçalho diz o que soa ("SM57 · Cap Edge" e "Close mic").
- Só aparecem as posições que o microfone tem. Ponto escolhido em `cabinet`, maior; os outros com contorno em `text.secondary`. Cada opção tem foco, setas dentro do grupo e Espaço; para o leitor de tela, é um botão de opção com estado.
- O que o pacote não confirma fica na dica, e não no desenho: a distância dos de perto.

### Painel do Vocare Cab (TBX-753)
- Cinco microfones e seis blends em duas colunas, seguidos de Regular/EQ; Low Cut, High Cut e Volume ficam à direita. O cabeçalho diz a captação e o voicing ("SM57 · Regular") e se é "Single mic" ou "Blend".
- Abaixo de 1160 px de largura, Regular e EQ ficam lado a lado acima dos três knobs. A frase auxiliar cede espaço; a dica e o nome acessível do EQ continuam dizendo "EQ is brighter and more polished.".
- Cada escolha é um botão de opção com foco, setas dentro do grupo e Espaço. O painel não afirma posição, distância, captura ou gravação.

### Painel Updates (TBX-736)
- Abre em Settings → "Check for updates...", sob o botão: versão instalada, versão mais nova, mensagem, notas em texto simples e os botões "View on GitHub", "Check Again" e "Close". Não baixa nada.
- 400 px de largura. Clicar fora ou Escape fecha e devolve o foco ao Settings. "View on GitHub" só é âmbar quando há versão nova.
- **Ponto âmbar de 7 px** no canto do Settings: a última consulta achou uma versão mais nova. Fica até ela ser instalada. A dica e o nome acessível dizem qual é.
- A consulta automática (só no app, uma por dia) nunca abre nada nem mostra erro.

### Caminhos paralelos (TBX-708, `docs/design/parallel-paths.html`)
- Só aparecem quando a cadeia está dividida. Dois caminhos em linhas de cartões compactos (64 px), A em cima, com um ＋ de 28 px no fim de cada um. Caminho sem blocos: caixa tracejada "Dry".
- **Split** (28 px, texto na vertical) e **Mix** (84 px, com Level e Pan de cada caminho, `Dly` em linha própria apenas fora de 0,0 ms, e "Stereo" quando sai estéreo). Sem Mix, as linhas terminam em **L** e **R** (96 px), com o Level e uma segunda linha: "to mono" quando o caminho é estéreo, o atraso quando não é 0,0 ms, ou os dois ("mono · 7.5 ms"), e o botão **Add Mix**.
- Na janela baixa a faixa passa de 104 para 176 px enquanto a cadeia está dividida. Se não couber na largura, rola.
- **Arrastar:** um cartão, para qualquer trecho (linha âmbar no destino); o Split ou o Mix, para o lado (borda tracejada nos blocos que ele vai atravessar).
- **Quando o som pode mudar ou algo se perde**, a `ConfirmBanner` pergunta, diz o motivo, e o botão diz a ação ("Copy to Both Paths", "Keep Rato"). Ela cresce até três linhas de explicação.
- **Menu do cartão:** "Add Parallel Path", "Split to L and R", "Run in Parallel with …"; nos caminhos, "Move to Path B" e "Remove Path A". O que não dá aparece desativado, com o motivo. **Menu do Mix e das saídas:** pôr ou tirar o Mix, remover um caminho.
- **Painel do Mix:** Level, Pan e Delay (0,0 a 40,0 ms) de cada caminho e Invert B. Delay vem antes da combinação, inclusive sem Mix; sua dica avisa que o Haas pode criar comb filtering quando a saída vira mono. Sem Mix o Pan fica desativado, e a dica diz que nem a automação da DAW o faz valer.

### Botões de cena (TBX-503, `docs/design/preset-scenes.html`)
- Quatro botões de 34×32 px colados, na barra superior, no lugar do antigo A/B. Selecionada: texto em `accent`, fundo `bg.hover` e traço de 2 px embaixo.
- **Borda tracejada** e letra em `text.muted`: a cena ainda segue a A. Somem na primeira edição. A dica e o nome acessível dizem o mesmo em palavras.
- O clique não leva o foco do teclado: Espaço continua ligando e desligando o bloco selecionado.
- Menu: `Copy X to Y`, `Copy X to all scenes` e `Reset Scene` (desativado na A e em quem a segue). Se alguma cena editada seria substituída, a `ConfirmBanner` pergunta e diz qual.
- Desfazer um ajuste de outra cena vai para ela e avisa: "Undone in Scene B".

### Footswitch (liga/desliga)
- Botão redondo com LED. Ligado: LED na cor da categoria com brilho. Desligado: LED apagado, e o cartão inteiro fica com 50% de opacidade.
- Atalho: Espaço liga/desliga o bloco selecionado.
- No cartão, o clique na chave só liga ou desliga: não seleciona o bloco, não troca o painel e não leva o foco do teclado (TBX-734).

### Cartão de bloco
- 132×176 px. Faixa de 4 px no topo na cor da categoria, ícone de linha (24 px), nome, valor-chave (ex.: nome da captura no amp, tempo no delay), indicador mono/estéreo e o footswitch.
- Estados: normal, hover (eleva 1 px e clareia a borda), selecionado (borda e halo da categoria), desligado (50%), arrastando (sombra maior, 3° de rotação, lugar de destino marcado com linha âmbar).
- Aceita arquivo arrastado: `.nam` no amp, `.wav`/`.aiff` no gabinete. Ao passar com o arquivo, a borda fica tracejada em `accent` (vale mais que a seleção); sobre um cartão que não aceita aquele arquivo não há borda, e ao soltar o status explica a recusa.
- Reordenar: o cartão arrastado segue o mouse na horizontal e uma linha âmbar, desenhada por cima, marca o vão de destino; soltar chama `moveBlock`. Sem linha = mesmo lugar. A cadeia rola sozinha perto das bordas.

- **Indicador mono/estéreo** (TBX-735; maquete em `docs/design/stereo-indicator.html`): 28×10 px, logo acima do footswitch. Uma linha = mono, duas = estéreo, em `text.secondary`, com uma seta em `text.primary` no meio.
  - Mostra o sinal real naquele ponto da cadeia, não o que o bloco saberia fazer. Desligado ou com Mix em 0%, o sinal passa como chegou.
  - Linhas de entrada que se juntam na seta: o efeito parte da soma de L e R.
  - A dica e a descrição acessível do cartão dizem o formato ("Stereo In → Mono Out") e, quando preciso, o motivo. Clicar nele seleciona o bloco.

### Dicas (tooltips)
- Caixa em `bg.hover` com borda `line` e raio 6, texto em `type.small`, à esquerda, até 320 px de largura. Abre para o lado do mouse com mais espaço, sem cobri-lo.

### Tempo (TBX-506, ADR-012, maquete `global-tempo.html`)
- **Na barra:** caixa de 134×32 px. À esquerda o BPM e, embaixo, a origem: `Preset`, `Global`, `Host` ou `Host (last)`. As duas da DAW em `accent`; `Host (last)` leva também o ícone de elo partido, para não depender só da cor. À direita, o Tap, que acende em `accent` por 120 ms a cada toque e conta quando o botão desce.
- **Painel:** clique no BPM. O número já vem selecionado; Enter aplica e fecha, Escape cancela, e um valor inválido volta ao anterior com "Enter 40 to 240 BPM" na barra de status. No plugin aparece Follow host tempo; com a DAW no comando, o resto fica desativado.
- **Efeito com Sync:** o controle que o tempo substitui (Rate, Time, Tempo e Tap) se apaga, com o motivo na dica. O cabeçalho das modulações mostra "120 BPM · 4.00 Hz", o rodapé do Delay o eco real, e o cartão a figura no lugar do Rate ou do Time.

### Painel do Dual Delay
- No cabeçalho, à esquerda do liga/desliga, duas linhas em `text.secondary`: de onde vem o andamento (`Manual tempo`, `Timbrex tempo`, `Host tempo` ou `Host tempo … (last received)`) e o tempo real dos ecos. No Ping-Pong, `L 375 ms, then R +500 ms`, porque R conta a partir de L.
- Com Sync, Tap e Tempo ficam desativados, e a dica diz para desligar o Sync.

### Medidor
- Vertical, 10 px de largura, em `bg.sunken`. Pico e RMS (RMS mais opaco). Verde-âmbar até -6 dBFS, âmbar até -1 e `danger` a partir daí, com retenção de clip de 2 s (clique zera).
- Marcas em 0, -6, -12, -24 e -48 dB.

### Confirmação dentro da janela
- Faixa de 56 px sobre o rodapé do painel (`ConfirmBanner`), em `bg.panel` com borda `accent`: pergunta, a ação em `danger` e Cancel, que abre com o foco. Escape cancela. Embaixo da pergunta, em `type.small`, o que tentar. Usada também pelo New quando há mudanças não salvas ("Discard Changes"). Usada quando uma edição pode causar falhas no áudio (a partir de 85 % estimados); acima de 100 % a borda fica em `danger`. O usuário pode sempre seguir, a menos que ligue a trava em Settings. No seletor de blocos, o cartão mostra antes "Near the CPU limit", "May cause dropouts" ou "Likely dropouts".

### Seletor de preset
- `◀  Nome do preset  ▶` com ponto âmbar quando há mudança não salva. Clique no nome abre o navegador (busca, pastas, favoritos, presets de fábrica).
- **Excluir (TBX-726):** a linha selecionada do navegador tem a lixeira (`IconButton`, "Delete preset <nome>"); também Delete/Backspace na lista e clique direito → **Delete**. A `ConfirmBanner` pergunta por cima do navegador. Preset do usuário vai para a Lixeira do sistema (se falhar, nada é apagado e a mensagem aparece); o de fábrica some da lista, de ← → e da primeira abertura, e a linha **Restore factory presets** no fim da seção Factory traz todos de volta. Excluir o preset aberto não muda o som: ele vira "Untitled".

### Navegador de capturas e IRs
- Lista com busca no topo, filtro por favoritos e pasta da biblioteca configurável.
- Cada item: estrela de favorito, nome, metadados do `.nam` quando existirem (equipamento, tipo de timbre, arquitetura A1/A2, taxa) e a duração no caso de IR.
- Clique carrega; setas ↑ ↓ trocam e já tocam, para comparar rápido.
- Como ficou (TBX-306):
  - **Topo:** busca com lupa e botão "Pasta…" ao lado. A pasta é a mesma da biblioteca de presets, e as subpastas entram também.
  - **Abas:** Todas e Favoritas. Não há aba Recentes; a do mockup ficou de fora até alguém pedir.
  - **Teclado:** ↑ ↓ andam na hora e carregam 120 ms depois da última tecla, para segurar a seta não empilhar cargas. F marca a favorita, e o leitor de tela lê nome, detalhe, selo e estado de cada linha.
  - **Lista:** linha de 44 px com estrela (clique marca a favorita), nome e metadados em `text.muted`, e selo à direita. O selo A2 vai em `accent`; A1, LSTM e IR vão neutros. O item carregado fica destacado em âmbar.
  - **Embaixo:** "Outro arquivo…" (fora da biblioteca) e "Remover". Com arquivo ausente, aparecem o aviso em cima e "Localizar…" primário embaixo.
  - **Soltar:** arquivo solto sobre o painel do amp ou do gabinete carrega, com a mesma borda tracejada dos cartões.
  - **Busca:** procura no nome, no detalhe e no selo ("A2" lista só as A2).
  - **Estado vazio:** a lista explica onde pôr os arquivos.
  - **Amp sem captura:** uma linha acima dos knobs diz que o som passa limpo e que dá para arrastar ou escolher na biblioteca (§6).
  - **Link do TONE3000:** com o amp sem captura, aparece acima dos botões só quando a lista ainda mostra pelo menos 2 itens. Na janela mínima, a lista vem primeiro.

### Afinador
- Sobreposição de tela cheia em fundo escurecido, com nota grande, desvio em cents e ponteiro. Fica verde (`success`) dentro de ±2 cents. Por padrão, silencia a saída enquanto está aberto. Atalho: T.

### Toast
- Mensagem curta no canto inferior direito, some em 4 s; erros ficam até serem fechados. Nunca usar janela modal para aviso.
- Como ficou (TBX-311):
  - A mensagem aparece no lado direito da barra de status, não num cartão flutuante, para não cobrir nenhum controle.
  - Aviso comum em `text.secondary`, some em 4 s. Erro em `danger`, com × no fim, e fica até ser fechado com clique ou trocado por outra mensagem.
  - Sem mensagem, o lugar mostra as dicas de atalho em `text.muted`.

## 5. Interações

| Ação | Como |
|---|---|
| Selecionar bloco | clique no cartão, fora da chave |
| Ligar/desligar bloco | footswitch (sem mudar a seleção) ou Espaço |
| Reordenar | arrastar o cartão |
| Adicionar bloco | ＋ no fim da cadeia: abre o seletor de blocos (Add Block) no lugar do painel, com categorias, modelos e busca (TBX-722, `docs/design/block-selector.html`) |
| Trocar o modelo | clique no nome do bloco no painel (chevron): o mesmo seletor em Change Model; o bloco novo entra na mesma posição, num desfazer só |
| Remover bloco | Delete/Backspace com o bloco selecionado, ou clique direito no cartão → **Delete** (com ícone de lixeira) |
| Trocar preset | ◀ ▶ ou ← → |
| Preset novo | Cmd/Ctrl+N, ou New na barra e no navegador: cadeia vazia e "Untitled"; ganho de entrada e volume ficam; um desfazer só (TBX-725) |
| Salvar | Cmd/Ctrl+S |
| Excluir preset | Delete/Backspace na lista do navegador, lixeira da linha ou clique direito → **Delete**; sempre com confirmação (TBX-726) |
| Desfazer / refazer | Cmd/Ctrl+Z / Shift+Cmd/Ctrl+Z |
| Tuner | T |
| Tocar o tempo (Tap) | B; não age enquanto se digita, com o navegador de presets, o seletor de blocos ou a primeira abertura abertos, nem com a DAW no comando |
| Trocar de cena | botões A a D, ou teclas 1 a 4 |
| Copiar ou resetar uma cena | clique direito no botão dela, Shift+F10 com ele em foco, ou o menu do leitor de tela |
| Reordenar sem o mouse | Alt+← / Alt+→ com o bloco selecionado; com caminhos, atravessa o Split e o Mix, e Alt+↑ / Alt+↓ troca de caminho |
| Mover o Split ou o Mix sem o mouse | Alt+← / Alt+→ com ele em foco |
| Dividir, juntar ou remover caminhos | clique direito no cartão ou no Mix (Shift+F10 no Mix) |
| Escala da interface | Cmd/Ctrl + (aumenta), − (diminui), 0 (100%) |
| Selecionar / ligar com o cartão em foco | Enter seleciona; Espaço liga/desliga |
| Fechar primeira abertura / afinador | Esc |

Salvar, desfazer/refazer e trocar preset por ← → dependem da API de presets e de desfazer (TBX-206/307) e ainda não estão ligados.

## 6. Facilidade de uso

- **Primeira abertura:** três passos curtos. 1) escolher interface de áudio e canal de entrada; 2) calibrar a entrada ("toque o mais forte que puder por 5 segundos", e o ganho é ajustado para pico perto de -12 dBFS); 3) escolher um preset inicial. Dá para pular (botão ou Esc) e refazer depois em Configurações (engrenagem). O passo 1 mostra o nível de entrada ao vivo, para confirmar interface e canal; escolher o dispositivo é no menu Options do app ou no host do plugin. A calibração só ajusta o parâmetro global de ganho de entrada; sem sinal, não muda nada e orienta voltar ao passo 1. O passo 3 lista os presets iniciais quando o navegador de presets existir (TBX-307).
- **Sem captura carregada**, o bloco de amp mostra um estado vazio convidativo: "With no capture, the amp passes the sound through clean. Drag a .nam file here or choose one from the library.", com link para o TONE3000.
- **Taxa diferente da captura:** aviso no toast e no status, sem bloquear.
- **Mensagens** sempre em inglês simples (regra de idioma do `AGENTS.md`, 2026-12-21), dizendo o que aconteceu e o que fazer.

## 7. Acessibilidade

- Tudo alcançável por teclado, com ordem de Tab lógica (barra superior → cadeia → painel) e anel de foco visível em `focus`.
- Todo controle tem nome e valor acessíveis (handlers de acessibilidade do JUCE), para leitores de tela.
- Contraste de texto de pelo menos 4,5:1.
- Opção "Reduce motion" (Settings) desliga as animações e fica salva nas preferências.
- Tab e Shift+Tab percorrem barra superior, cadeia (um foco por cartão) e painel, da esquerda para a direita. As sobreposições (afinador, primeira abertura) prendem o foco enquanto abertas.

## 8. Movimento

- Duração de 120 a 180 ms, com curva ease-out. LED acende em 80 ms e apaga em 200 ms.
- Animação só para explicar mudança de estado (selecionar, reordenar, abrir painel). Nada decorativo em loop.
- Medidores atualizam a 30 fps com queda suave; a UI nunca pode pesar na thread de áudio.

## 9. Ícone e marca

- Wordmark "timbrex" em minúsculas, Inter 600, com o "x" em `accent` e 1,5× maior que o resto, na mesma linha de base (pedido do usuário em 2026-12-15).
- Ícone do app: o "x" âmbar da marca (Inter 600, degradê de `accent`) sobre um quadrado grafite arredondado, na grade de ícones do macOS (forma de 824/1024, raio ~22%). Legível em 16 px. Substitui a válvula prevista antes, por escolha do usuário. Desenhado em `Source/ui/AppIcon.h`; o PNG `Resources/icon/icon.png` (ICON_BIG do `juce_add_plugin`) é gerado com `TimbrexUiGallery --icon <pasta>`.
