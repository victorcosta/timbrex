# Timbrex: roadmap

Plano mestre do projeto. Os agentes pegam daqui a próxima tarefa aberta, na ordem, e ao concluir marcam `[x]` e preenchem as **Evidências**.

**Próxima tarefa: TBX-101.**

Legenda de modelos: **Opus** (arquitetura, decisões difíceis) · **Sonnet** (DSP, UI, planejamento, revisão) · **Haiku** (código de tarefa bem definida, testes, CI). Modelo é preferência: se o Haiku travar duas vezes, suba para o Sonnet.

Ordem dos marcos: M1 → M2 → M3 → M4 → M5 → M6. O M3 pode começar assim que o TBX-202 estiver pronto.

---

## M0: Fundação ✅

- [x] **TBX-001: Projeto CMake + JUCE 8 + NAM Core.** App standalone, VST3 e AU. JUCE 8.0.15 e NAM Core v0.6.2 via FetchContent.
- [x] **TBX-002: Bloco de amp NAM.** `NamAmp` carrega `.nam` fora da thread de áudio e troca sem bloquear.
- [x] **TBX-003: Cadeia fixa inicial.** Ganho de entrada, noise gate, amp, IR de gabinete, delay, reverb e volume. Estado salvo com o projeto do host.
- [x] **TBX-004: Testes.** `TimbrexTests` carrega 4 capturas de exemplo (WaveNet A1, LSTM, A2) e testa o delay.
  - Evidências: build e `ctest` verdes no Linux (100% de 1 teste; WaveNet A1, LSTM, A2 e A1 standard carregam e processam). Ainda não compilado no macOS.
- [x] **TBX-005: Estrutura de agentes e documentação.** `AGENTS.md`, `CLAUDE.md`, papéis, workflows, roadmap, arquitetura e design.

---

## M1: Base sólida

### TBX-101: Compilar e rodar no macOS
- **Modelo:** Haiku · **Papel:** devops-engineer
- **Objetivo:** confirmar que o projeto compila e toca no Mac do usuário.
- **Aceite:**
  - [ ] `cmake -B build -DCMAKE_BUILD_TYPE=Release -DTIMBREX_BUILD_TESTS=ON && cmake --build build -j` sem erro
  - [ ] `ctest --test-dir build --output-on-failure` verde
  - [ ] `Timbrex.app` abre, aparece a permissão de microfone, e com uma captura + IR o som sai sem estalos
  - [ ] VST3 e AU carregam num host (Logic, Reaper ou o AudioPluginHost do JUCE)
- **Evidências:**

### TBX-102: CI no GitHub Actions
- **Modelo:** Haiku · **Papel:** devops-engineer · **Depende de:** TBX-101
- **Objetivo:** build e testes em macOS, Windows e Linux a cada push e PR.
- **Arquivos:** `.github/workflows/ci.yml` (já existe um rascunho)
- **Aceite:**
  - [ ] os três sistemas verdes
  - [ ] cache do `_deps` do CMake para o build não baixar tudo sempre
  - [ ] artefatos (app e plugins) anexados a cada execução
- **Evidências:**

### TBX-103: Reamostragem para a taxa da captura
- **Modelo:** Sonnet · **Papel:** dsp-engineer
- **Objetivo:** a captura soar fiel mesmo com o host em 44,1 kHz ou 96 kHz.
- **Arquivos:** `Source/dsp/NamAmp.*`, `Tests/TestMain.cpp`
- **Notas:** referência: `ResamplingContainer` do AudioDSPTools (MIT), usado pelo plugin oficial do NAM. Não alocar na thread de áudio; a latência extra deve ser informada ao host (`setLatencySamples`).
- **Aceite:**
  - [ ] host a 44,1 kHz com captura de 48 kHz: saída comparada à renderização a 48 kHz com erro < -40 dB
  - [ ] sem reamostragem quando as taxas são iguais
  - [ ] o aviso de taxa diferente sai da interface
- **Evidências:**

### TBX-104: Volume equilibrado entre capturas
- **Modelo:** Sonnet · **Papel:** dsp-engineer
- **Objetivo:** trocar de captura sem levar um susto de volume.
- **Notas:** use o metadado de loudness do `.nam` quando existir (conferir a API em `NAM/dsp.h`); sem metadado, não ajusta.
- **Aceite:**
  - [ ] opção "Normalizar volume" ligada por padrão
  - [ ] duas capturas de exemplo com loudness diferente saem com diferença < 2 dB
- **Evidências:**

### TBX-105: Afinador cromático
- **Modelo:** Sonnet · **Papel:** dsp-engineer (detecção) + designer-ui (tela, depois do M3)
- **Objetivo:** afinar sem sair do app.
- **Notas:** algoritmo YIN sobre a entrada, numa thread separada; a thread de áudio só copia amostras para um buffer circular sem lock.
- **Aceite:**
  - [ ] precisão de ±1 cent em senos de 82 Hz a 1 kHz (teste automatizado)
  - [ ] silencia a saída enquanto aberto (configurável)
- **Evidências:**

### TBX-106: CPU e latência na barra de status
- **Modelo:** Haiku · **Papel:** developer
- **Aceite:**
  - [ ] mostra taxa, buffer, latência em ms e % de CPU (média móvel de 1 s), usando `juce::AudioProcessLoadMeasurer`
- **Evidências:**

### TBX-107: Teste de desempenho do NAM
- **Modelo:** Haiku · **Papel:** qa-engineer
- **Aceite:**
  - [ ] `TimbrexTests --bench` mede tempo médio por bloco de 128 amostras para cada captura de exemplo e imprime % do tempo real
- **Evidências:**

---

## M2: Cadeia modular

### TBX-201: ADR-004 (modelo de blocos e troca da cadeia)
- **Modelo:** Opus · **Papel:** software-architect
- **Objetivo:** decidir interface `Block`, como a cadeia é trocada sem bloquear e como os parâmetros ficam fixos para o host (slots).
- **Aceite:**
  - [ ] ADR-004 em `docs/decisions/` com opções, decisão e reversão
  - [ ] aprovado pelo usuário
- **Evidências:**

### TBX-202: Interface `Block` e adaptação dos blocos atuais
- **Modelo:** Sonnet · **Papel:** dsp-engineer · **Depende de:** TBX-201
- **Aceite:**
  - [ ] gate, amp, gabinete, delay e reverb implementam `Block`
  - [ ] som idêntico ao da cadeia fixa (teste comparando as duas saídas)
- **Evidências:**

### TBX-203: `Chain` com troca sem bloquear
- **Modelo:** Sonnet (revisão obrigatória do code-reviewer) · **Papel:** dsp-engineer
- **Aceite:**
  - [ ] trocar a cadeia 1.000 vezes enquanto o áudio roda não gera crash, vazamento nem alocação na thread de áudio (teste de estresse)
- **Evidências:**

### TBX-204: Parâmetros por bloco e automação
- **Modelo:** Sonnet · **Papel:** dsp-engineer
- **Aceite:**
  - [ ] cada parâmetro de bloco aparece no host com nome legível ("Delay 1: Tempo")
  - [ ] automação no host funciona após reordenar os blocos
- **Evidências:**

### TBX-205: Adicionar, remover, reordenar e desligar blocos
- **Modelo:** Haiku · **Papel:** developer · **Depende de:** TBX-203
- **Aceite:**
  - [ ] operações disponíveis na API do processor e cobertas por teste
- **Evidências:**

### TBX-206: Presets `.timbrex`
- **Modelo:** Sonnet · **Papel:** software-architect (formato) + developer
- **Aceite:**
  - [ ] salvar e carregar preserva cadeia, parâmetros e arquivos
  - [ ] arquivo ausente não quebra o preset (bloco marcado, opção de localizar)
  - [ ] formato documentado em `docs/ARCHITECTURE.md` §6 com versão
- **Evidências:**

### TBX-207: Desfazer e refazer
- **Modelo:** Haiku · **Papel:** developer
- **Aceite:**
  - [ ] parâmetros, adicionar/remover/mover bloco e trocar arquivo entram no `juce::UndoManager`
- **Evidências:**

---

## M3: Design system e interface nova

Tudo aqui segue `docs/DESIGN.md` e o `docs/design/mockup.html`.

### TBX-301: Tema e fonte
- **Modelo:** Haiku · **Papel:** developer
- **Aceite:**
  - [ ] `Source/ui/Theme.h` com todos os tokens do DESIGN.md §3
  - [ ] Inter embutida via `juce_add_binary_data` e usada como fonte padrão
- **Evidências:**

### TBX-302: LookAndFeel
- **Modelo:** Sonnet · **Papel:** designer-ui
- **Aceite:**
  - [ ] botões, listas, menus, campos e barras de rolagem no estilo do tema
- **Evidências:**

### TBX-303: Componentes base
- **Modelo:** Sonnet · **Papel:** designer-ui
- **Aceite:**
  - [ ] Knob, Footswitch, Meter, BlockCard e IconButton conforme DESIGN.md §4, com todos os estados
  - [ ] cada componente com foco de teclado e nome acessível
- **Evidências:**

### TBX-304: Layout principal
- **Modelo:** Sonnet · **Papel:** designer-ui · **Depende de:** TBX-303, TBX-205
- **Aceite:**
  - [ ] barra superior, cadeia, painel do bloco e status como no DESIGN.md §2
  - [ ] print do app ao lado do mockup, sem desvios não justificados
- **Evidências:**

### TBX-305: Arrastar e soltar
- **Modelo:** Sonnet · **Papel:** designer-ui
- **Aceite:**
  - [ ] reordenar cartões arrastando, com indicação do destino
  - [ ] soltar `.nam` no amp e `.wav`/`.aiff` no gabinete
- **Evidências:**

### TBX-306: Biblioteca de capturas e IRs
- **Modelo:** Sonnet · **Papel:** designer-ui + developer
- **Aceite:**
  - [ ] pasta de biblioteca configurável, indexada em segundo plano
  - [ ] busca, favoritos, metadados do `.nam`, troca rápida com ↑ ↓
- **Evidências:**

### TBX-307: Navegador de presets e presets de fábrica
- **Modelo:** Sonnet (UI) + Haiku (presets) · **Papel:** designer-ui, developer
- **Aceite:**
  - [ ] navegador com busca e pastas; indicador de modificado; A/B
  - [ ] 5 presets de fábrica (limpo, crunch, high gain, ambiente, solo) usando só blocos internos e as capturas de exemplo do NAM
- **Evidências:**

### TBX-308: Primeira abertura e calibração de entrada
- **Modelo:** Sonnet · **Papel:** designer-ui
- **Aceite:**
  - [ ] os 3 passos do DESIGN.md §6, com opção de pular
  - [ ] calibração deixa o pico perto de -12 dBFS (teste com sinal sintético)
- **Evidências:**

### TBX-309: Atalhos e acessibilidade
- **Modelo:** Haiku · **Papel:** developer
- **Aceite:**
  - [ ] atalhos do DESIGN.md §5; ordem de Tab lógica; VoiceOver lê nome e valor dos knobs
- **Evidências:**

### TBX-310: Escala e redimensionamento
- **Modelo:** Haiku · **Papel:** developer
- **Aceite:**
  - [ ] janela redimensionável (mín. 960×600) e escala de 75% a 200% salva nas preferências
- **Evidências:**

### TBX-311: Revisão de design
- **Modelo:** Sonnet · **Papel:** designer-ui + code-reviewer
- **Aceite:**
  - [ ] checklist do DESIGN.md (tokens, estados, contraste, foco, movimento) conferido em todas as telas
- **Evidências:**

---

## M4: Efeitos

Cada efeito é um `Block`, com teste automatizado, parâmetros suavizados e cor de categoria. **Modelo:** Sonnet (dsp-engineer) para o algoritmo; Haiku (developer) para ligar na UI e nos presets.

- [ ] **TBX-401: Drive** (boost, overdrive e fuzz; waveshaper com tone e oversampling 4×)
- [ ] **TBX-402: Compressor** (ataque, release, ratio, mix)
- [ ] **TBX-403: EQ paramétrico** (5 bandas + low cut e high cut; também dentro do gabinete)
- [ ] **TBX-404: Chorus e flanger**
- [ ] **TBX-405: Phaser**
- [ ] **TBX-406: Tremolo** (com sync no tempo)
- [ ] **TBX-407: Delay completo** (tap tempo, sync com o host, ping-pong, filtro e modulação nas repetições)
- [ ] **TBX-408: Reverb com tipos** (room, hall, plate, num FDN próprio)
- [ ] **TBX-409: Pitch shift, harmonizador e oitavador** (proposta: Signalsmith Stretch, MIT; precisa de aprovação por ser dependência nova)
- [ ] **TBX-410: Wah** (automático e por pedal de expressão)
- [ ] **TBX-411: Reverb por convolução** (IR de sala)

Para cada um, o aceite mínimo é: teste com impulso e seno; sem NaN/Inf; sem estalo ao mexer nos parâmetros; CPU medida.

---

## M5: Controle ao vivo

- [ ] **TBX-501: MIDI learn** (clique direito no knob → "Aprender MIDI"). Sonnet.
- [ ] **TBX-502: Pedal de expressão** (mapeia CC para qualquer parâmetro, com faixa mín./máx.). Haiku.
- [ ] **TBX-503: Cenas por preset** (até 4 variações trocadas sem corte de som). Sonnet.
- [ ] **TBX-504: Modo palco** (tela simplificada, nome do preset e cenas em tamanho grande). Sonnet (designer-ui).
- [ ] **TBX-505: Looper** (gravar, sobrepor, desfazer camada). Sonnet.

---

## M6: Distribuição

- [ ] **TBX-601: Ícone e identidade visual** (DESIGN.md §9). Sonnet (designer-ui).
- [ ] **TBX-602: Assinatura e notarização no macOS** (precisa de conta Apple Developer). Haiku.
- [ ] **TBX-603: Instalador para Windows** (Inno Setup). Haiku.
- [ ] **TBX-604: Release automática no GitHub ao criar tag** (publicar exige autorização). Haiku.
- [ ] **TBX-605: README com GIF, prints e guia de uso.** Haiku.
- [ ] **TBX-606: (Opcional) Baixar capturas do TONE3000 dentro do app** (verificar API e termos; ADR antes). Opus.
