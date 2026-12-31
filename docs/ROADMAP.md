# Timbrex: roadmap

Plano mestre do projeto. Este topo diz onde cada tarefa está; o detalhe, com aceite e evidências, vem depois, na seção de cada uma (`grep -n "TBX-XXX"`).

| Seção | O que tem |
|---|---|
| [1. Falta validar](#1-falta-validar) | feito, à espera de um teste ou de uma decisão |
| [2. Não feito](#2-não-feito) | a fila, na ordem de execução |
| [3. Feito e validado](#3-feito-e-validado-pelo-usuário) | testado e aprovado pelo usuário |
| [4. Feito, sem validação registrada](#4-feito-sem-validação-registrada-do-usuário) | passou nos testes; não há registro de aprovação do usuário |
| [Detalhe das tarefas](#detalhe-das-tarefas) | aceite, decisões e evidências, por marco |

**Ao trabalhar aqui:** pegue a primeira tarefa da seção 2. Ao concluir, marque `[x]` no detalhe, preencha as **Evidências** e mude a tarefa de seção neste topo: para a 1 se falta o usuário testar, para a 3 depois que ele aprovar.

Atualizado em 2026-12-31.

---

## 1. Falta validar

### Espera o usuário

| Tarefa | Onde está | O que falta |
|---|---|---|
| TBX-736 (Update Check) | na `main` | testar o painel (Settings → "Check for updates...") e aprovar |
| TBX-751 (Dreamer Cab) | na `develop` (`c38713d`), aprovado de ouvido | e-mail original do autor; aviso de licença nos pacotes (TBX-752) |
| TBX-604 (Release automática) | 0.2.0 publicada pelo usuário em 2026-12-28; README na `main` (PR #15) | registrar o teste dos pacotes no Mac e no Windows |
| TBX-752 (Third-Party Notices) | rascunho do arquivo guardado com o usuário, fora do repositório; nada no projeto | aprovar o arquivo e a mudança no workflow; conferir os zips do CI |

### Conferências que ficaram abertas

De tarefas já feitas. Nenhuma tem defeito conhecido: só não há registro do teste.

| O que testar | Tarefas |
|---|---|
| **Numa DAW** | TBX-506 (Global Tempo / Tap Tempo: AU e VST3, com a DAW mudando e parando de informar o BPM), TBX-743 (o pulso na batida: play, loop e salto), TBX-744 (sessão da 0.2.0 com o Harmonizer e automação), TBX-204 e TBX-417 (automação), TBX-503 (automação com cenas: AU no GarageBand e VST3 em outra), TBX-703 (Logic e outras), TBX-708 (sessão longa), TBX-727 (compensação de latência), TBX-736 (Update Check) |
| **No Windows** | TBX-703 (Dual Delay), TBX-708 (caminhos paralelos; o CI do PR #13 testa), TBX-736 (Update Check) |
| **Em outro computador** | TBX-733 (Test Downloads, num Mac com Intel) |
| **Som** | TBX-506 (tocando: Tap, troca de BPM e o Sync do Rotary), TBX-743 (o Tremolo na batida, e a afinação do Chorus nos 50 ms depois de um salto), TBX-105 (afinador com guitarra), TBX-727 (estalos a 96 e 192 kHz) |

### Medições intermitentes

Testes que falharam uma vez e passaram ao repetir, sem mudança no código. **A execução em que falharam conta como reprovada.**

- **Big Fuzz, p99 do bloco de 32 amostras a 192 kHz** (`TimbrexEffectsTestsA`, 2026-12-30):

  | | Falhou | Ao repetir | Limite |
  |---|---|---|---|
  | p99 a 192 kHz | 85,7 µs (o melhor de 3 tentativas) | 48,7 µs | 83,3 µs |
  | p99 a 44,1 kHz, na mesma execução | 288 µs | 59 µs | 363 µs |

  - **Causa: a máquina ocupada, não o pedal.** O código dele não mudou. Numa sonda que mede uma vez por rodada, passou do limite em 13 de 60 rodadas com o Mac em uso normal, e em todas com 10 ou mais processos ocupando a CPU.
  - O pedal gasta ~50 µs de CPU num núcleo rápido do M5 e ~106 num econômico. O teste roda sem prioridade de áudio, e o macOS às vezes o põe num econômico ou o interrompe.
  - **No app**, com a prioridade e o ritmo de uma thread de áudio: média de 25 µs, p99 de 55 µs (33 % do prazo) e nenhum bloco perdido.
  - Tentado sem sucesso: prioridade de tempo real sem pausas (o macOS a rebaixa, e fica pior) e prioridade interativa (não muda). O limite não foi afrouxado. Para acabar com a intermitência, o teste teria de medir no ritmo do áudio, como o `--bench`: não feito.
- **Galeria, "arrastar o Split por cima do Gate"** (`TimbrexUiGallery`, 2026-12-30): falhou em 1 de 4 execuções. O teste arrasta o mouse numa janela de verdade, com o Mac em uso; a causa provável é essa interferência, mas não foi provada.

- **Dreamer Cab, CPU a 192 kHz/32 trocando sem parar** (`TimbrexCabTests`, 2026-12-30): média de 10,0 µs (6,01 % do prazo, limite 5 %) em 1 de 6 execuções; nas outras, 4,1 a 4,4 µs. Rodou junto com a suíte completa; a causa provável é a máquina ocupada, mas não foi provada.

**Anotações antigas sem decisão:** ajustes de gosto da TBX-311 (Revisão de design) e, na TBX-408 (Reverb com tipos), presets salvos antes de 2026-12-16, que soam com mais efeito.

---

## 2. Não feito

| | Tarefa | Observação |
|---|---|---|
| **Versão atual** | | |
| 1 | TBX-713 (amps modelados) | Dreamer (2026-12-29), Vocare (2026-12-30) e Albus (2026-12-31) aprovados pelo usuário, tocando. ADR-013 (Albus) e ADR-014 (Dreamer e Vocare) aceitos. Falta comparar o Dreamer e o Albus com capturas |
| 2 | TBX-746 (Brit 800) e TBX-747 (Brit 2000) | 2203 e DSL100, escolhidos pelo usuário (2026-12-29); depois do Dreamer, que define a solução |
| 4 | TBX-749 (Meridian) e TBX-748 (Elation) | 5150 e Ecstasy 101B, logo depois dos Marshalls (usuário, 2026-12-29); só pesquisa e planejamento por enquanto |
| 5 | TBX-709 (acoplamento da UI) | atualizar o graphify antes de iniciar |
| 6 | TBX-707 (transposição da afinação) | |
| 7 | TBX-411 (reverb por convolução) | |
| 8 | TBX-601 (ícone e identidade visual) | |
| 9 | TBX-605 (README com GIF e guia de uso) | |
| 10 | TBX-603 (Instalador para Windows) | |
| 11 | TBX-737 (Update Install) | exige ADR próprio; o usuário decide entre deixar de aceitar o macOS 11 e usar o Sparkle antigo |
| **Controle ao vivo** | | |
| 12 | TBX-501 (MIDI learn) e TBX-502 (pedal de expressão) | |
| 13 | TBX-705 (oitavador polifônico) e TBX-706 (pitch bend) | depois do MIDI |
| 14 | TBX-504 (Modo palco) e TBX-505 (Looper) | |
| **Versão futura** | | |
| 15 | TBX-742 (Dual Input) | depois do MIDI; exige ADR |
| 16 | TBX-606 (capturas do TONE3000 no app) | opcional; exige ADR |
| 17 | TBX-750 (Dreamer Normal) | o canal Normal do Dreamer; só registrado |
| **Por último** | | |
| 18 | TBX-602 (assinatura e notarização no macOS) | conta paga da Apple |
| 19 | TBX-731 (Linux de volta ao CI) | |

- **Decidido pelo usuário:** a ordem relativa de TBX-713, 709, 603 e 737; TBX-748 e TBX-749 logo depois de TBX-746 e TBX-747; o MIDI antes de TBX-705, 706 e 742; TBX-602 e TBX-731 no fim. As demais posições são proposta, para ele ajustar.
- **Sem custo financeiro por enquanto** (usuário, 2026-12-24): nada que exija pagamento entra na fila agora. Por isso a TBX-602 fica por último, e a TBX-737 vem antes dela, sem assinatura paga.
- **Descartadas:** TBX-710 (ping-pong do Delay), porque o modo Ping-Pong do Dual Delay (TBX-703) ocupa o lugar dela; TBX-711 (harmonizador diatônico), porque o Harmonizer sai do app (TBX-744).
- **Build de teste do README:** é a da `main` com a 0.2.0 (`ec3fca9`, 2026-12-28). O README aponta para a versão mais recente e deixa a build de teste como opção.

---

## 3. Feito e validado pelo usuário

| Área | Tarefa | Validada em |
|---|---|---|
| **Base** | TBX-101 (macOS: som com guitarra e plugin numa DAW) | 2026-12-16 |
| | TBX-201 (modelo da cadeia, ADR-004) | 2026-12-15 |
| | TBX-701 (orçamento de CPU, ADR-008) e TBX-702 (medidor de recursos) | 2026-12-22 |
| | TBX-733 (Test Downloads), no Windows | 2026-12-24 |
| **Drives** | TBX-712 (Green Drive, BB Drive, Centauro e ODC), TBX-714 (chave 808/TS9), TBX-715 (excluir o Drive genérico), TBX-716 (Yellow Distortion), TBX-717 (Rato), TBX-718 (Cruncher), TBX-719 (Big Fuzz), TBX-720 (Boost), TBX-728 (Drive Review) | 2026-12-22 |
| **Outros efeitos** | TBX-409 (Pitch e Octaver; o Harmonizer sai na TBX-744) | 2026-12-17 |
| | TBX-415 (cinco reverbs, com o Cloud da TBX-704), TBX-416 (limitador de saída), TBX-417 (EQ e Gain no Amp; cortes e Volume no Cab) | 2026-12-21 |
| | TBX-414 (Rotary) e TBX-703 (Dual Delay) | 2026-12-23 |
| **Cadeia e interface** | TBX-721 (Block Context Menu), TBX-722 (Block Selector), TBX-723 (UI Language), TBX-724 (Compact Chain), TBX-725 (New Preset) | 2026-12-22 |
| | TBX-726 (Delete Presets) | 2026-12-23 |
| | TBX-734 (Toggle Only) e TBX-735 (Stereo Indicator) | 2026-12-24 |
| | TBX-708 (caminhos paralelos, ADR-011) | 2026-12-27 |
| | TBX-503 (Preset Scenes, ADR-010) | 2026-12-28 |
| **Trocas com som tocando** | TBX-727 (Local Block Transition, ADR-009), TBX-729 (Delay Echo Click), TBX-732 (Capture Swap Click) | 2026-12-23 |
| | TBX-730 (Preset Tails) | 2026-12-28 |
| **Amps e gabinetes** | TBX-753 (Vocare Cab) | 2026-12-30 |
| | TBX-754 (Albus Cab) | 2026-12-31 |

---

## 4. Feito, sem validação registrada do usuário

Tudo aqui passou nos testes e está em uso no app. Só não há registro de o usuário ter testado e aprovado cada item.

| Marco | Tarefas |
|---|---|
| **M0** | TBX-001 (projeto), TBX-002 (amp NAM), TBX-003 (cadeia fixa inicial), TBX-004 (testes), TBX-005 (agentes e documentação) |
| **M1** | TBX-102 (CI), TBX-103 (reamostragem), TBX-104 (volume entre capturas), TBX-105 (afinador), TBX-106 (CPU na barra), TBX-107 (desempenho do NAM), TBX-108 (`SlimmableContainer`) |
| **M2** | TBX-202 (`Block`), TBX-203 (`Chain`), TBX-204 (parâmetros e automação), TBX-205 (editar a cadeia), TBX-206 (presets), TBX-207 (desfazer) |
| **M3** | TBX-301 (tema), TBX-302 (LookAndFeel), TBX-303 (componentes), TBX-304 (layout), TBX-305 (arrastar e soltar), TBX-306 (biblioteca), TBX-307 (navegador de presets), TBX-308 (primeira abertura), TBX-309 (atalhos e acessibilidade), TBX-310 (escala), TBX-311 (revisão de design), TBX-312 (volume de saída) |
| **M4** | TBX-402 (Compressor), TBX-403 (EQ), TBX-404 (Chorus), TBX-405 (Phaser), TBX-406 (Tremolo), TBX-407 (Delay), TBX-410 (Wah), TBX-412 (figura rítmica do Delay) |
| **Versão 0.3.0** | TBX-506 (Global Tempo / Tap Tempo, ADR-012), TBX-743 (Beat Alignment) e TBX-744 (Remove Harmonizer), concluídas em 2026-12-28 com a limitação de não terem sido testadas à mão numa DAW; TBX-738 (Percent Entry), TBX-745 (Stale Preset List), TBX-741 (Latency Race) e TBX-739 (Test Temp Files) |
| **Depois** | TBX-740 (Budget Test Flake): só teste e regra de CPU, conferida por medições e pelo CI |

**Substituídas por outras:** TBX-401 (Drive genérico), pela TBX-715; TBX-408 e TBX-413 (reverbs anteriores), pela TBX-415.

---

# Detalhe das tarefas

Legenda de modelos: **Opus** (arquitetura, decisões difíceis) · **Sonnet** (DSP, UI, planejamento, revisão) · **Haiku** (código de tarefa bem definida, testes, CI). Modelo é preferência: se o Haiku travar duas vezes, suba para o Sonnet.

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
  - [x] `cmake -B build -DCMAKE_BUILD_TYPE=Release -DTIMBREX_BUILD_TESTS=ON && cmake --build build -j` sem erro
  - [x] `ctest --test-dir build --output-on-failure` verde
  - [x] `Timbrex.app` abre, aparece a permissão de microfone, e com uma captura + IR o som sai sem estalos (som com guitarra dado como validado pelo usuário em 2026-12-16)
  - [x] VST3 e AU carregam num host (Logic, Reaper ou o AudioPluginHost do JUCE) (host de linha de comando com a API de hospedagem do JUCE, a mesma do AudioPluginHost; DAW com interface dada como validada pelo usuário em 2026-12-16)
- **Evidências:** macOS 26 (Apple Silicon), Xcode, CMake 4.5.1 + Ninja via Homebrew. `sh dev.sh` compila e abre o app; `ctest` 100% verde. `auval -v aufx Tbx1 Tmbx`: AU VALIDATION SUCCEEDED.
  - (2026-12-16) Sem Reaper/Logic na máquina (só GarageBand, que não abre VST3). Host mínimo fora do repositório (`/tmp/tbx101-host`, `juce_add_console_app` com o JUCE 8.0.15 de `build/_deps`, `AudioPluginFormatManager` + `createPluginInstance`, o mesmo caminho do AudioPluginHost): para 44,1, 48 e 96 kHz instancia, `prepareToPlay(256)`, processa 2 s de seno de 220 Hz a -12 dBFS e confere saída finita e não silenciosa, ida e volta do estado e editor presente.
    - **VST3** (`build/Timbrex_artefacts/Release/VST3/Timbrex.vst3`, build de 2026-12-15 com o TBX-312): carrega nas 3 taxas, 2 canais, 142 parâmetros, latência 0, pico -18,0 dBFS (-12 de entrada com o volume de saída padrão de -6 dB), estado de 1363 bytes.
    - **AU** (`aufx Tbx1 Tmbx`, o instalado em `~/Library/Audio/Plug-Ins/Components`): carrega nas 3 taxas, mas é uma cópia **antiga** (2026-12-15 00:31: 11 parâmetros, estado de 880 bytes), não o build atual. O CMake usa `COPY_PLUGIN_AFTER_BUILD FALSE`, então o AU instalado não acompanha o build: para testar no GarageBand/Logic, copiar `build/Timbrex_artefacts/Release/AU/Timbrex.component` por cima.
  - Som com guitarra e o plugin numa DAW com interface: o usuário deu como validados em 2026-12-16 (não houve registro do teste em si).

### TBX-102: CI no GitHub Actions
- **Modelo:** Haiku · **Papel:** devops-engineer · **Depende de:** TBX-101
- **Objetivo:** build e testes em macOS, Windows e Linux a cada push e PR.
- **Arquivos:** `.github/workflows/ci.yml` (já existe um rascunho)
- **Aceite:**
  - [x] os três sistemas verdes
  - [x] cache do `_deps` do CMake para o build não baixar tudo sempre
  - [x] artefatos (app e plugins) anexados a cada execução
- **Evidências:** run 49454775835 (commit inicial): macOS, Windows e Linux `success`. Caches `deps-<SO>-<hash do CMakeLists>` de ~260 MB por SO. Artefatos `timbrex-macOS` (6 MB), `timbrex-Windows` (5 MB), `timbrex-Linux` (7 MB). Workflow com `permissions: contents: read`.

### TBX-103: Reamostragem para a taxa da captura
- **Modelo:** Sonnet · **Papel:** dsp-engineer
- **Objetivo:** a captura soar fiel mesmo com o host em 44,1 kHz ou 96 kHz.
- **Arquivos:** `Source/dsp/NamAmp.*`, `Tests/TestMain.cpp`
- **Notas:** referência: `ResamplingContainer` do AudioDSPTools (MIT), usado pelo plugin oficial do NAM. Não alocar na thread de áudio; a latência extra deve ser informada ao host (`setLatencySamples`).
- **Aceite:**
  - [x] host a 44,1 kHz com captura de 48 kHz: saída comparada à renderização a 48 kHz com erro < -40 dB
  - [x] sem reamostragem quando as taxas são iguais
  - [x] o aviso de taxa diferente sai da interface
- **Evidências:** reamostrador próprio (`Source/dsp/Resampler.h`, sinc Kaiser polifásico, sem dependência nova). `sh dev.sh test` passa (ctest 1/1). Saída de `build/TimbrexTests_artefacts/Release/TimbrexTests`: reamostrador 44,1↔48 e 96↔48 kHz com erro de ~-90 dB contra o seno analítico; host 44,1 kHz com captura 48 kHz vs. render nativo 48 kHz reamostrado, alinhado pela latência informada (70 amostras, 1,59 ms): erro -85,1 dB (`wavenet.nam`) e -89,7 dB (`A2.nam`), blocos de tamanho variável (256, 100, 37, 1...); com taxas iguais a saída é idêntica bit a bit à da rede direta e a latência é 0; bloco maior que o preparado passa intacto. Latência repassada ao host por `setLatencySamples` no timer da interface (e em `prepareToPlay`). Não medido: CPU do reamostrador; aviso removido de `PluginEditor.cpp` (compila, app não foi aberto para conferir).

### TBX-104: Volume equilibrado entre capturas
- **Modelo:** Sonnet · **Papel:** dsp-engineer
- **Objetivo:** trocar de captura sem levar um susto de volume.
- **Notas:** use o metadado de loudness do `.nam` quando existir (conferir a API em `NAM/dsp.h`); sem metadado, não ajusta.
- **Aceite:**
  - [x] opção "Normalizar volume" ligada por padrão
  - [x] duas capturas de exemplo com loudness diferente saem com diferença < 2 dB
- **Evidências:** API `nam::DSP::HasLoudness()/GetLoudness()`; alvo -18 dB (o do plugin oficial do NAM), ganho limitado a ±24 dB, rampa de 50 ms (`SmoothedValue`); parâmetro `normalizeLoudness` (bool, padrão ligado) e botão na interface. `sh dev.sh test` passa. Os `example_models` com metadado (`wavenet` -20,0, `lstm` -37,8, `A2` -24,0) não equalizam com sinais de teste (metadado não acompanha o nível real nesses modelos de exemplo), então o teste usa uma cópia temporária do `wavenet.nam` com o último peso (head_scale) 4x menor e o loudness do metadado ajustado: sem normalizar diferem 12,04 dB; normalizadas, 0,00 dB (< 2). Sem metadado (`wavenet_a1_standard.nam`) o volume não muda. Ligar a opção no meio do sinal (`lstm.nam`, +20 dB) não gera degrau (maior salto 0,0010 vs 0,0011 em regime; com a rampa zerada o teste falha, 0,0509). Interface não conferida visualmente.

### TBX-105: Afinador cromático
- **Modelo:** Sonnet · **Papel:** dsp-engineer (detecção) + designer-ui (tela, depois do M3)
- **Objetivo:** afinar sem sair do app.
- **Notas:** algoritmo YIN sobre a entrada, numa thread separada; a thread de áudio só copia amostras para um buffer circular sem lock.
- **Aceite:**
  - [x] precisão de ±1 cent em senos de 82 Hz a 1 kHz (teste automatizado)
  - [x] silencia a saída enquanto aberto (configurável)
- **Evidências:** `Source/dsp/Tuner.*`. `YinDetector` (YIN, de Cheveigné & Kawahara 2002): análise grossa com o sinal decimado para ~12 kHz (média de blocos), janela de 1024 amostras decimadas, faixa 60 Hz a 1,4 kHz, e refino do período na taxa original com parabólica; sem tom (silêncio ou sem vale abaixo de 0,35) devolve 0. `Tuner`: `push()` na thread de áudio só copia para um `juce::AbstractFifo` (buffer alocado em `prepare`, nada se o afinador está fechado, descarta se encher); uma `juce::Thread` própria (prioridade baixa, ciclo de 30 ms, dormindo enquanto fechado) roda o YIN e publica a frequência num atomic; `getReading()` devolve nota, oitava, cents e Hz (A4 = 440 Hz) para a interface. A leitura some depois de ~180 ms sem tom. Entrada lida depois do ganho de entrada e antes do gate/amp. Parâmetro `tunerMute` ("Silenciar ao afinar", padrão ligado): `applyOutputMute()` aplica rampa de 20 ms (`SmoothedValue`) no fim da cadeia; o editor fecha o afinador no destrutor para nunca deixar a saída muda. `sh dev.sh test` passa (2/2). Saída de `TimbrexTests`: 44,1 kHz e 48 kHz, 13 frequências (82,41; 87,31; 98; 110; 130,81; 146,83; 196; 246,94; 329,63; 440; 659,26; 880; 1000 Hz) com 2 fases cada: pior erro 0,010 cents (44,1 kHz, em 1000 Hz) e 0,005 cents (48 kHz, em 659,26 Hz), limite 1; 82,41 Hz com 2º e 3º harmônicos fortes: 0,001 / 0,000 cents; silêncio: sem tom; pelo FIFO e thread em ritmo de tempo real, 110 Hz: 110,00 Hz, 0,00 cents; silêncio apaga a leitura; fechado, a saída fica intacta; abrir silencia com rampa (maior salto 0,00105 por amostra = 1/(0,02 s x 48 kHz), final 0), desligar a opção e fechar voltam o som sem degrau. Custo: 0,164 ms por análise a 48 kHz (~0,5% de um núcleo a ~33 análises/s), na thread do afinador, nada na de áudio além da cópia. Editor provisório: botão "Afinador", opção "Silenciar ao afinar" e leitura (nota, cents, Hz) no cabeçalho. Não verificado: a leitura com uma guitarra real e a interface vista rodando (a captura de tela do macOS falhou neste ambiente).

### TBX-106: CPU e latência na barra de status
- **Modelo:** Haiku · **Papel:** developer
- **Aceite:**
  - [x] mostra taxa, buffer, latência em ms e % de CPU (média móvel de 1 s), usando `juce::AudioProcessLoadMeasurer`
- **Evidências:** `processBlock` mede com `AudioProcessLoadMeasurer::ScopedTimer`; o timer de 10 Hz do processor guarda as últimas 10 leituras de `getLoadAsProportion()` (o medidor do JUCE só suaviza por bloco) e publica a média de 1 s em `getCpuLoad()`. `getBlockSize()` vem de `prepareToPlay`. O editor mostra no canto direito do rodapé, por exemplo, `48,0 kHz · buffer 128 · latência 2,7 ms · CPU 3%`, com latência = (buffer + `getLatencySamples()` informado ao host) / taxa; não inclui conversor/driver do dispositivo. `sh dev.sh test` passa (2/2) e o app abre (`pgrep -lx Timbrex`). Não verificado: os valores na tela (captura de tela indisponível) nem a conferência contra `docs/DESIGN.md`; a barra provisória usa os tokens do `Theme.h`.

### TBX-107: Teste de desempenho do NAM
- **Modelo:** Haiku · **Papel:** qa-engineer
- **Aceite:**
  - [x] `TimbrexTests --bench` mede tempo médio por bloco de 128 amostras para cada captura de exemplo e imprime % do tempo real
- **Evidências:** `build/TimbrexTests_artefacts/Release/TimbrexTests --bench` (build Release, Apple M5 arm64; só com a flag, o ctest não roda). 3000 blocos de 128 amostras a 48 kHz depois de 200 de aquecimento, um bloco = 2,667 ms de tempo real. Média por bloco: `wavenet.nam` 0,006 ms = 0,2%; `lstm.nam` 0,006 ms = 0,2%; `A2.nam` 0,070 ms = 2,6 a 2,7%; `wavenet_a1_standard.nam` 0,169 a 0,175 ms = 6,3 a 6,6% (duas execuções). p99: 0,2 a 0,6% / 0,2 a 0,4% / 5,9 a 6,4% / 11,8 a 13,3%. O "pior bloco" oscila entre execuções (até 190% no `wavenet_a1_standard` e 101% no `A2`): são picos isolados do escalonador do macOS, não custo do modelo. `wavenet.nam` e `lstm.nam` de exemplo são redes minúsculas, por isso o custo quase nulo; o `wavenet_a1_standard` é o mais representativo de uma captura padrão.

### TBX-108: Carregar capturas NAM `SlimmableContainer`
- **Papel:** dsp-engineer + code-reviewer
- **Prioridade:** investigar antes de retomar TBX-206.
- **Relato:** ao carregar um `.nam`, o app informa `não foi possivel ler a captura: No config parser registered for architeture: SlimmableContainer` (mensagem relatada). Arquivo e versão do formato a confirmar.
- **Investigação:** verificar `architecture` e `version` da captura, versão e commit do NAM Core efetivamente compilados, registro do parser e inclusão da implementação no alvo `nam_core`. O [upstream já documenta `SlimmableContainer`](https://github.com/sdatkinson/NeuralAmpModelerCore/releases). Conferir no build local se o suporte está presente e chega aos binários do app, VST3 e AU. Respeitar a decisão de usar `nam_core` como biblioteca OBJECT.
- **Aceite:**
  - [x] reproduzir a falha, identificar a causa e registrar o commit do NAM Core utilizado
  - [x] carregar pelo fluxo normal uma captura `SlimmableContainer` válida de formato suportado e processar áudio com saída finita. Cobrir o caso com um teste de regressão e preservar o carregamento das capturas de exemplo já suportadas
  - [x] ao selecionar arquivo inválido ou de formato incompatível, exibir mensagem acionável em português e preservar a captura ativa. Manter carregamento e preparação fora da thread de áudio
  - [x] verificar build e testes e registrar quais pontos de entrada foram exercitados. Confirmar a captura original quando houver acesso ao arquivo
- **Evidências:** (2026-12-15)
  - **Captura original:** `Fender 65' Twin Reverb_2x12_WARM_SM57.nam` (TONE3000, `t3k_id` 756221): `"architecture": "SlimmableContainer"`, `"version": "0.7.0"`, dois submodelos `WaveNet` 0.7.0 (`max_value` 0,5 e 1). Formato suportado pelo NAM Core usado.
  - **NAM Core:** tag `v0.6.2`, commit `c52bc01c510fefeb466b674a6f4441719f690177` (pin do `CMakeLists.txt`, igual ao compilado em `build/_deps`). `NAM/container.cpp` registra `SlimmableContainer` por inicializador estático (`_register_SlimmableContainer`).
  - **Causa demonstrada:** o `juce_add_plugin` empacota o código compartilhado (incluindo os objetos do `nam_core` OBJECT) na biblioteca **estática** `libTimbrex_SharedCode.a`, e só ela é ligada no app, VST3 e AU. O linker descarta desse arquivo os membros que ninguém referencia, e `container.cpp.o` (SlimmableContainer) e `sequential.cpp.o` (Sequential) só têm o registro estático. Resultado: o ADR-002 (OBJECT) protegia os testes, mas não os binários que o usuário abre.
    - `ar -t build/Timbrex_artefacts/Release/libTimbrex_SharedCode.a`: `container.cpp.o` está no arquivo.
    - Binário final do app antes da correção: o texto exclusivo de `container.cpp` (`SlimmableContainer: 'submodels' must be a non-empty array`) e o de `sequential.cpp` aparecem **0** vezes; o de `get_dsp.cpp` aparece 1 vez. Mesmo resultado no VST3 e no AU.
    - `TimbrexTests` nunca pegou isso: liga o `nam_core` direto no executável (sem a biblioteca estática), então `A2.nam` (também `SlimmableContainer`) sempre carregou ali. A captura original também carrega numa reprodução isolada com `NamAmp` ligado direto (com e sem LTO).
    - WaveNet e LSTM continuaram funcionando no app porque outros objetos referenciam os seus arquivos, então o linker os mantém.
  - **Correção (`CMakeLists.txt`):** `target_sources(Timbrex_<formato> PRIVATE $<TARGET_OBJECTS:nam_core>)` para cada formato (Standalone, VST3, AU). Os objetos do NAM entram direto em cada binário final e os registros estáticos ficam. `nam_core` continua OBJECT (ADR-002). Nada muda em threading: `loadModel` e o prewarm continuam fora da thread de áudio.
  - **Mensagens de erro (`Source/dsp/NamAmp.cpp`, `classifyNamError`):** a exceção do NAM Core vira mensagem em português que distingue arquitetura não suportada, versão do formato não suportada, arquivo ilegível (permissão ou disco) e arquivo corrompido. Em qualquer erro o `NamAmp` não troca `pending`/`active`: a captura em uso continua tocando.
  - **Testes:**
    - `TimbrexNamArchitectures` (novo, `Tests/CheckNamArchitectures.cmake`): confere nos binários finais do app, VST3 e AU os textos exclusivos de `container.cpp` e `sequential.cpp`. **Falhou com os binários anteriores à correção** (rodado antes de recompilar) e **passa depois**.
    - `testSlimmableContainer` (novo, em `TimbrexTests`): `A2.nam` (`SlimmableContainer`) carrega por `NamAmp::loadModel` e processa 48000 amostras finitas e não silenciosas; arquitetura inexistente e JSON corrompido devolvem erro em português e preservam a captura ativa, que continua processando.
    - `testNamAmpSwap`: corrigido um estouro de buffer no próprio teste (o último bloco não era limitado a 48000 − pos); achado com ASan, não era bug do NAM Core nem do `NamAmp`.
  - **`sh dev.sh test`:** `TimbrexTests`, `TimbrexNamArchitectures`, `TimbrexEffectsTestsA` e `TimbrexEffectsTestsB` passam (WaveNet, LSTM, A2 e as demais capturas de exemplo continuam carregando). `TimbrexUiGallery` tem 20 falhas **pré-existentes e não relacionadas**, todas do TBX-307 (navegador de presets, A/B, busca, "Localizar…"), ainda em andamento.
  - **O que foi exercitado:** `NamAmp::loadModel` (testes e reprodução isolada, incluindo a captura original) e a presença do código nos três binários finais (teste novo). **Ainda não exercitado:** abrir a captura original pelo bloco Amp no app rodando (o app foi reaberto com a correção para o usuário conferir) e carregar o VST3/AU num host.

---

## M2: Cadeia modular

### TBX-201: ADR-004 (modelo de blocos e troca da cadeia)
- **Modelo:** Opus · **Papel:** software-architect
- **Objetivo:** decidir interface `Block`, como a cadeia é trocada sem bloquear e como os parâmetros ficam fixos para o host (slots).
- **Aceite:**
  - [x] ADR-004 em `docs/decisions/` com opções, decisão e reversão
  - [x] aprovado pelo usuário
- **Evidências:** `docs/decisions/ADR-004-cadeia-de-blocos.md` e `ADR-005-formato-preset.md` aceitos em 2026-12-15. Respostas do usuário: 2 instâncias por tipo; vazio de ~20 ms ao mudar a estrutura é aceitável; preset guarda `inputGain` e `outputGain` (`global`).

### TBX-202: Interface `Block` e adaptação dos blocos atuais
- **Modelo:** Sonnet · **Papel:** dsp-engineer · **Depende de:** TBX-201
- **Aceite:**
  - [x] gate, amp, gabinete, delay e reverb implementam `Block`
  - [x] som idêntico ao da cadeia fixa (teste comparando as duas saídas)
- **Evidências:** `Source/chain/Block.h` e `BlockTypes.cpp` (blocos gate, amp, cab, delay, reverb). `TimbrexTests` ("Cadeia de blocos = cadeia fixa"): o processor com a cadeia padrão e uma cópia fiel do `processBlock` antigo, com wavenet.nam, IR sintética, delay e reverb ligados, dão saída idêntica bit a bit em L e R (96.000 amostras); o mesmo com os valores vindos de um estado salvo pelo M0/M1. Antes de trocar o código, a cópia de referência foi conferida contra o processor antigo (bit a bit) e uma mutação proposital (média 0,4999 em vez de 0,5) fez o teste falhar. Revisão do NamAmp feita junto: troca sem `SpinLock` (o prewarm não deixa mais o áudio passar sem amp), bypass com latência atrasa o seco e `reset()` ao religar; testes de `prepare()` com taxa nova depois de `loadModel`, troca A→B com loudness diferente (rampa, maior passo 0,00175 contra 0,00157 da rampa de 50 ms) e `clearModel` zerando a latência. Bench da cadeia completa (wavenet + IR + delay + reverb, 128 amostras a 48 kHz, `--bench`): antes média 0,6–0,7% do tempo real, p99 1,4–1,6%; depois média 0,4–0,5%, p99 0,6–0,8%.

### TBX-203: `Chain` com troca sem bloquear
- **Modelo:** Sonnet (revisão obrigatória do code-reviewer) · **Papel:** dsp-engineer
- **Aceite:**
  - [x] trocar a cadeia 1.000 vezes enquanto o áudio roda não gera crash, vazamento nem alocação na thread de áudio (teste de estresse)
- **Evidências:** `Source/chain/Chain.*` (`ChainRunner`: ponteiro atômico + geração, fade de 10 + 10 ms). `TimbrexTests` ("1.000 trocas com o audio rodando"): uma thread de áudio simulada roda o pool real (amp reamostrando a 44,1 kHz, IR, delay e reverb) enquanto a interface publica 1.000 cadeias aleatórias, liga/desliga blocos e recarrega a captura 10 vezes; ~810 trocas aplicadas em ~8.000 blocos, saída sempre finita, 0 `new`/0 `delete` na thread de áudio (operator new global instrumentado, conferido antes com um `new` de prova) e só a cadeia ativa guardada no fim. Não depende de tempo: o áudio roda até adotar a última cadeia. Revisado pelo code-reviewer (TSan/ASan limpos, 0 malloc na thread de áudio); os defeitos da revisão foram corrigidos (remoção diferida do arquivo, adoção do amp desligado, estado, bpm do host). Teste novo `TimbrexTests` ("Processor: 1.000 operacoes na cadeia com o audio rodando"): o mesmo estresse pelo `TimbrexProcessor` de verdade (`addBlock`/`removeBlock`/`moveBlock`, `chainMutex`, timer e GC chamados à mão, `processBlock` numa thread): 344 adições, 342 remoções, 314 movimentos, ~25.000 blocos de áudio, 0 `new`/0 `delete`, saída finita, última cadeia adotada e só a ativa guardada; termina por contagem de blocos, sem tempo.

### TBX-204: Parâmetros por bloco e automação
- **Modelo:** Sonnet · **Papel:** dsp-engineer
- **Aceite:**
  - [x] cada parâmetro de bloco aparece no host com nome legível ("Delay 1: Tempo")
  - [x] automação no host funciona após reordenar os blocos
- **Evidências:** 29 parâmetros (3 globais + 2 instâncias de gate, amp, gabinete, delay e reverb), ids `<instância>.<parâmetro>` versão 2, uma pasta por instância ("Delay 1"). `TimbrexTests` ("Parametros por bloco e automacao"): nomes como "Delay 1: Tempo" e "Gabinete 2: Desligado", ids únicos, pasta "Delay 1"; com a cadeia `delay2, delay1` reordenada, o objeto de parâmetro guardado antes ("Delay 1: Tempo") põe o eco em 10 ms e, automatizado para 20 ms, move o eco. Ainda não conferido num host real (VST3/AU).

### TBX-205: Adicionar, remover, reordenar e desligar blocos
- **Modelo:** Haiku · **Papel:** developer · **Depende de:** TBX-203
- **Aceite:**
  - [x] operações disponíveis na API do processor e cobertas por teste
- **Evidências:** `TimbrexProcessor::getChain/addBlock/removeBlock/moveBlock/setBlockEnabled/loadBlockFile/clearBlockFile/getBlockFile`. `TimbrexTests` ("API da cadeia no processor"): instância livre de menor número, máximo de 2 por tipo, tipo desconhecido, parâmetros de volta ao padrão ao adicionar, mover, ids e posições inválidos, bypass pelo parâmetro, remover limpa o arquivo; desligar o delay (rampa de 10 ms) e mudar a estrutura com som tocando sem degrau; com o amp reamostrando, desligado sai o seco atrasado pela latência (impulso inteiro na amostra 70) e a latência informada não muda. Estado: ida e volta (cadeia, parâmetros, arquivos) e estado antigo do M0/M1 convertido (ids, `namPath`/`irPath`, resto no padrão). O editor provisório usa os ids novos; a interface nova da cadeia é o TBX-304.

### TBX-206: Presets `.timbrex`
- **Modelo:** Sonnet · **Papel:** software-architect (formato) + developer
- **Aceite:**
  - [x] salvar e carregar preserva cadeia, parâmetros e arquivos
  - [x] arquivo ausente não quebra o preset (bloco marcado, opção de localizar)
  - [x] formato documentado em `docs/ARCHITECTURE.md` §6 com versão
- **Evidências:** (2026-12-15)
  - Código: `Source/presets/PresetFormat.*` (JSON do ADR-005: `toJson`, `fromJson`, `fromLegacyXml` para a versão 0 e o XML provisório do M2), `Source/presets/PresetManager.*` (pasta de biblioteca na preferência `libraryFolder` de `ui::Preferences` (`Timbrex.ui.settings`), padrão `~/Documents/Timbrex/Biblioteca`; caminho relativo com absoluto de reserva; busca biblioteca, absoluto, pasta do preset), `TimbrexProcessor` (`capturePreset`, `applyPreset`, `loadPreset/savePreset/getPresetJson/loadPresetJson`, `getMissingFile/locateMissingFile`, `get/setLibraryFolder`). `getStateInformation/setStateInformation` usam o mesmo JSON (com `global` e `name`); o estado antigo em XML (cabeçalho do `copyXmlToBinary`) é convertido.
  - `TimbrexTests` (`testPresetRoundTrip`, `testPresetFiles`, `testPresetMigration`, `testRaceFixes`): ida e volta de cadeia (8 blocos, 2 delays), todos os parâmetros com valor exato, bypass, arquivos (amp e gabinete) e `global`; saída de dois processors **idêntica bit a bit** (L e R) depois de salvar e carregar; estado do host com o mesmo JSON; busca de arquivo na ordem biblioteca, absoluto, pasta do preset; arquivo ausente e captura inválida marcam o bloco sem derrubar o preset, a referência original é salva de novo, `locateMissingFile` resolve (e desfazer volta ao "não encontrado"); migração da versão 0 e do XML provisório (ordem da cadeia, parâmetros, bypass, arquivos, global, o resto no padrão); tipo e parâmetro desconhecidos ignorados, valor fora da faixa limitado, id repetido usa a instância livre, versão mais nova avisa; JSON inválido, `format` errado, sem `version` ou sem `chain`, estado vazio e arquivo inexistente não mudam nada e devolvem o erro.
  - `sh dev.sh test` (build/): 4/4 testes passaram (TimbrexTests 'Todos os testes passaram.', TimbrexUiGallery, EffectsTestsA e B).
  - Achados da revisão (junto): remover e readicionar o mesmo id antes da troca ser adotada não estala (o bloco readicionado fica fora da cadeia publicada até a limpeza do arquivo velho, o timer limpa e republica; maior salto 0,0072 contra 0,4455 antes, regime 0,0013); estado que aponta arquivo ausente num bloco que já tinha arquivo limpa a captura antiga e marca o bloco (som idêntico ao de um bloco que nunca teve captura); `Drive::latency` virou `std::atomic<int>`.
  - Segunda revisão (code-reviewer, TBX-206/207), corrigida e coberta por `testReviewFixes` em `TimbrexTests` (2026-12-15):
    - **Bloqueante:** JSON aninhado demais derrubava o host por estouro de pilha (o parser do JUCE é recursivo). Agora `fromJson` recusa texto acima de 4 MB e profundidade acima de 16 antes do parse, e `loadPreset` confere o tamanho do arquivo antes de ler. Testes: 100 mil níveis em `chain` e em `params` (arquivo e estado do host) e arquivo de 10 MB são recusados sem mudar nada.
    - Desfazer a remoção de amp ou gabinete sem arquivo, com o áudio parado, deixava o bloco fora da cadeia publicada; corrigido, e o teste confere a cadeia **publicada**.
    - Desfazer depois de estado vindo do host por outra thread duplicava blocos; os desfazer/refazer estruturais conferem o estado antes de agir.
    - Limites: no máximo 64 blocos e 64 parâmetros por bloco, nome com até 128 caracteres, também no XML antigo.
    - `version` é comparada como número inteiro de 1 a 1e6 (1e300, 4294967297, 1.5, 0, -3 e "1" são recusados).
    - Floats gravados na forma decimal mais curta (0.35, não 0.349999994…), com ida e volta exata.
    - `LoadResult::newerVersion` e `isPresetFromNewerVersion()` marcam o preset de versão mais nova, para a UI avisar antes de salvar por cima (ADR-005 §3).
    - A pasta de biblioteca é lida antes da trava em `capturePreset`.
    - Verificado também com ASan e UBSan (`TimbrexTests` em build de depuração com sanitizers): sem erros.
  - Decisões: o preset **guarda `global`** (ganho de entrada e volume de saída), conforme pedido do usuário. O afinador (`tunerMute`) não faz parte do preset nem do estado (antes ia no XML). Carregar preset não é desfazível (limpa o histórico). Salvar usa o nome do arquivo como nome do preset.
  - **A UI precisa ligar (TBX-307):** seletor de preset (`loadPreset`, `getPresetName`), Salvar (`savePreset`), A/B (dois textos de `getPresetJson()` e `loadPresetJson`; "modificado" = `getPresetJson()` diferente do carregado), pasta de biblioteca (`get/setLibraryFolder`), e no painel do bloco "arquivo não encontrado" (`getMissingFile(id)`, nome em `.getFileName()`) com **Localizar…** (`locateMissingFile(id, file)`).

### TBX-207: Desfazer e refazer
- **Modelo:** Haiku · **Papel:** developer
- **Aceite:**
  - [x] parâmetros, adicionar/remover/mover bloco e trocar arquivo entram no `juce::UndoManager`
- **Evidências:** (2026-12-15)
  - Código: `TimbrexProcessor::undoManager` (`getUndoManager`, `canUndo/canRedo/undo/redo`). Parâmetros: um `GestureTracker` (`AudioProcessorParameter::Listener`) abre uma transação no começo do gesto (`beginChangeGesture`, que os `SliderAttachment`/`ParameterAttachment` já fazem) e grava valor de antes e de depois no fim: um arraste de knob = um desfazer; clique sem mexer e automação do host não entram. `addBlock/removeBlock/moveBlock/loadBlockFile/clearBlockFile/locateMissingFile/setBlockEnabled` são uma transação cada. Adicionar devolve os parâmetros de antes ao desfazer; remover devolve o bloco no mesmo lugar e recarrega o arquivo.
  - `TimbrexTests` (`testUndo`): arraste de 7 passos = 1 desfazer e 1 refazer; dois arrastes = dois desfazeres; ligar/desligar; adicionar (padrão ao entrar, valores de antes ao desfazer); mover (e mover para o mesmo lugar não cria ação); remover com arquivo (volta no mesmo lugar com o arquivo); trocar arquivo (troca que falha não entra no histórico), remover arquivo; sequência de 9 ações = 9 desfazeres que levam ao JSON inicial e 9 refazeres ao final; carregar preset limpa o histórico; o `UndoManager` avisa o ouvinte de mudança.
  - **A UI precisa ligar:** botões Desfazer/Refazer da TopBar: `processor.undo()/redo()`, habilitar por `canUndo()/canRedo()` e atualizar em `processor.getUndoManager().addChangeListener(...)` (a notificação é assíncrona). Atalhos Cmd/Ctrl+Z e Shift+Cmd/Ctrl+Z.
  - Limitação: o histórico guarda só gestos de parâmetro e ações estruturais; mudar um parâmetro por código sem `beginChangeGesture/endChangeGesture` (ou automação) não é desfazível. O interruptor "Silenciar ao afinar" também passa por gesto e entra no histórico.

---

## M3: Design system e interface nova

Tudo aqui segue `docs/DESIGN.md` e o `docs/design/mockup.html`.

### TBX-301: Tema e fonte
- **Modelo:** Haiku · **Papel:** developer
- **Aceite:**
  - [x] `Source/ui/Theme.h` com todos os tokens do DESIGN.md §3
  - [x] Inter embutida via `juce_add_binary_data` e usada como fonte padrão
- **Evidências:** (2026-12-15)
  - `Source/ui/Theme.h` (+ `Theme.cpp`): todas as cores de base e por categoria, tipografia, espaço, raios, medidas e movimento do DESIGN.md §3. Tokens novos (já no DESIGN.md): `bg.hover`, `line.strong`, `text.onAccent`, `type.bodyStrong`.
  - Inter Regular/Medium/SemiBold (v4.1, OFL, `Resources/fonts/`, +1,25 MB no binário) via `juce_add_binary_data(TimbrexAssets)`; fonte padrão do LookAndFeel (`getTypefaceForFont`) e de `Theme::font()`.
  - `cmake --build build -j` e `ctest --test-dir build --output-on-failure`: 2/2 passaram (TimbrexTests, TimbrexUiGallery). A galeria confirma: fonte "Inter" carregada, `type.value` com algarismos tabulares ('1111' e '0000' com a mesma largura), `labelText` com acentos, contraste >= 4,5:1 de text.primary/secondary/onAccent.
  - Visto em `/tmp/timbrex-ui/tokens.png` e `lookandfeel.png` (seção Tipografia).

### TBX-302: LookAndFeel
- **Modelo:** Sonnet · **Papel:** designer-ui
- **Aceite:**
  - [x] botões, listas, menus, campos e barras de rolagem no estilo do tema
- **Evidências:** (2026-12-15)
  - `Source/ui/LookAndFeel.{h,cpp}` (`TimbrexLookAndFeel`): botões (normal, primário, hover, pressionado, desabilitado, ligado), interruptor, campo de texto, combo, menu (itens, ticado, atalho, submenu, separador, cabeçalho), lista (`drawListRow`), barra de rolagem, anel de foco. Aplicado no editor atual (`PluginEditor.*`, 3 linhas).
  - Visto em `/tmp/timbrex-ui/lookandfeel.png` (renderização offscreen). O menu da imagem é desenhado chamando as funções do LookAndFeel, não um `PopupMenu` real numa janela; o anel de foco de botões/campos comuns (precisa foco real) e o editor rodando com o LookAndFeel não foram vistos.

### TBX-303: Componentes base
- **Modelo:** Sonnet · **Papel:** designer-ui
- **Aceite:**
  - [x] Knob, Footswitch, Meter, BlockCard e IconButton conforme DESIGN.md §4, com todos os estados
  - [x] cada componente com foco de teclado e nome acessível
- **Evidências:** (2026-12-15)
  - `Source/ui/components/`: `Knob` (juce::Slider), `Footswitch` e `IconButton` (juce::Button), `Meter`, `BlockCard`, no namespace `ui` (o editor provisório ainda tem um `Knob` próprio).
  - Estados vistos em `/tmp/timbrex-ui/componentes.png`: knob (normal, foco com rótulo virando valor, mín., máx., desabilitado, S, campo de valor), footswitch (ligado, desligado, hover, pressionado, foco, desabilitado), icon button (idem + toggle), medidor (silêncio, -12/-18, -3/-9, clip com marca vermelha), cartão (normal, hover, selecionado, desligado 50%, arrastando, foco, destino + arquivo por cima). Hover/pressionado dos botões forçados chamando `paintButton` direto.
  - `./build/TimbrexUiGallery_artefacts/Release/TimbrexUiGallery /tmp/timbrex-ui` (ctest: `TimbrexUiGallery`): 0 falhas. Checa nome acessível de cada componente, valor lido pelo leitor de tela do knob (`'3,5 dB'`, papel slider), ação `toggle`/`press`, estado "selecionado" do cartão, setas, duplo clique, Shift = ajuste fino 10x (4,80 dB contra 0,50 dB), clique direito + valor digitado, escala e queda (40 dB/s), clip 2 s, Enter/Espaço.
  - Revisão de código (2026-12-17): Viewport dos knobs sem parada de Tab; Tab rola até o knob focado; roda sobre knob rola o painel (Cmd/Ctrl mexe no valor); Esc fecha erro do status; amp vazio a 960x600 sem scrollbar; "Abrir pasta" e aviso de arquivo ausente sem corte; A/B off em text.secondary; erros NAM sem texto cru do parser.
  - VoiceOver: validado pelo usuário em 2026-12-30.
  - Não verificado: Tab entre componentes com janela real, arrastar o cartão, soltar arquivo (TBX-305), animações (galeria roda com "Reduzir movimento" ligado).

### TBX-304: Layout principal
- **Modelo:** Sonnet · **Papel:** designer-ui · **Depende de:** TBX-303, TBX-205
- **Aceite:**
  - [x] barra superior, cadeia, painel do bloco e status como no DESIGN.md §2
  - [x] print do app ao lado do mockup, sem desvios não justificados (render offscreen; captura de tela do macOS bloqueada)
- **Evidências:** (2026-12-15)
  - Código: `Source/PluginEditor.{h,cpp}` (reescrito) e `Source/ui/panels/{TopBar,ChainView,BlockPanel,StatusBar,Tuner}`, `Source/ui/BlockStyle.h`. Janela 1280×800 (mín. 960×600): barra 56, cadeia 240, painel no resto, status 28. Painel genérico: knobs, interruptores e combos vêm do grupo de parâmetros da instância (`delay1.*`) sem `<id>.bypass`, que é o footswitch; cor e ícone pela categoria do tipo; amp e gabinete ganham o painel do arquivo (nome, Carregar/Trocar, Remover). Os 7 efeitos novos aparecem sozinhos quando virarem blocos, desde que `BlockStyle.h` os reconheça (já cobre drive, compressor, eq, chorus, phaser, tremolo, wah). Cadeia: ＋ com menu por categoria, clique direito no cartão (menu), Espaço liga/desliga, Delete remove, T abre o afinador. Status: taxa, buffer, latência (buffer + atraso informado) e CPU do processor, mais mensagens.
  - Build e testes (build-ui): `cmake --build build-ui -j && ctest --test-dir build-ui --output-on-failure`: 4/4 passaram (TimbrexTests, TimbrexUiGallery, TimbrexEffectsTestsA/B). `TimbrexUiGallery` cria o `TimbrexEditor` com o `TimbrexProcessor` real e confere: amp1 selecionado ao abrir, 5 cartões da cadeia padrão, 1 interruptor no amp, reverb desligado pelo parâmetro aparece desligado no cartão (e religado), delay com 3 knobs (primeiro "Tempo"), `addBlock("delay")` aparece como 6º cartão, botão Afinador liga/desliga o `Tuner`, texto decimal com vírgula.
  - PNGs (renderização offscreen via `createComponentSnapshot`, `/tmp/timbrex-ui/`): `editor.png` (amp com captura, reverb desligado), `editor-delay.png`, `editor-cab.png` (gabinete vazio, 6 cartões), `editor-afinador.png`, `editor-960x600.png`. Vistos com Read e comparados ao mockup: estrutura, proporções, faixa e ícone da categoria, LED e footswitch, cabo, medidores IN/OUT nas pontas, ＋ tracejado, painel com chip da categoria, knobs com rótulo em caixa alta, painel do arquivo à direita, status batem. Em 960×600 a cadeia ganha barra de rolagem horizontal e os knobs continuam centrados.
  - Não verificado: o app rodando em janela (captura bloqueada, e não foi aberto o app do usuário), animações (a galeria usa "Reduzir movimento"), hover e foco de teclado no editor inteiro, menus e seletor de arquivo reais, escala 150%/200%, VoiceOver. O afinador foi visto só sem sinal ("Toque uma corda").
  - Desvios do mockup, com motivo:
    - O amp não tem knobs de ganho/tom (o mockup tem): o bloco do processor só tem "Normalizar volume". O painel mostra esse interruptor e a nota "O timbre deste bloco vem do arquivo carregado". Entram sozinhos se o amp ganhar parâmetros.
    - Seletor de preset, Salvar, A/B, Desfazer/Refazer e Configurações estão no lugar certo, mas desabilitados: dependem de TBX-206/207/307 e de configurações de áudio. O nome é fixo, "Sem título".
    - Navegador do painel (abas Todas/Favoritas/Recentes, busca, lista) trocado por um painel simples de arquivo com Carregar/Trocar/Remover (TBX-306).
    - Cartão mostra o valor-chave do primeiro parâmetro mais o mix ("380 ms · 0%"), não um valor escolhido por bloco: o `BlockTypeInfo` não tem esse dado.
    - Categoria, subtítulo e filtro de arquivo são deduzidos do id do tipo em `BlockStyle.h` (`shortcut:` no código).
  - Pendências de API do processor (não criadas, fora do escopo): textos de parâmetro saem com ponto decimal (`formatDb` em `chain/BlockTypes.cpp`), e a UI converte para vírgula; `BlockTypeInfo` sem categoria/subtítulo/tipo de arquivo; sem API de preset, desfazer ou nome do preset; `loadBlockFile` não devolve metadados da captura.
  - Para o TBX-305 (arrastar e soltar): `BlockCard` já tem os estados "arrastando" e "destino"; falta o `ChainView` tratar o arraste (hoje o clique só seleciona), chamar `processor.moveBlock(id, index)` e a linha âmbar de destino; `FileDragAndDropTarget` no cartão do amp (`.nam`) e do gabinete (`.wav/.aif/.aiff`) chamando `loadBlockFile`, com o filtro que já está em `BlockStyle::fileFilter`.
  - Para o TBX-306 (biblioteca): o lado direito do `BlockPanel` (`fileArea`, 360 px, desenhado em `paint`) é onde entram busca, favoritos, lista e setas ↑ ↓; hoje só tem nome do arquivo e Carregar/Trocar/Remover (`FileChooser` assíncrono). Metadados do `.nam` e duração da IR precisam de leitura no processor ou em módulo novo.
  - Para o TBX-307 (presets): `TopBar` tem o espaço do seletor (`presetBox`, nome fixo `presetName`), Salvar, A/B e Desfazer/Refazer desabilitados; falta o ponto âmbar de modificado, o navegador (clique no nome) e ligar os botões à API de presets do processor.

### TBX-305: Arrastar e soltar
- **Modelo:** Sonnet · **Papel:** designer-ui
- **Aceite:**
  - [x] reordenar cartões arrastando, com indicação do destino
  - [x] soltar `.nam` no amp e `.wav`/`.aiff` no gabinete
- **Evidências:** (2026-12-15)
  - Código: `ChainView` (`mouseDown/Drag/Up` dos cartões, `FileDragAndDropTarget`), `BlockCard` (borda tracejada agora vale mais que a seleção; `isFileDropHint`), `BlockStyle.h` (`acceptsFile`, `loadFileIntoBlock`, dividido com o botão Carregar do `BlockPanel`). Arrasto: limiar de 6 px, o cartão segue o mouse na horizontal (85%, 3°), o lugar de destino é o mais próximo do centro do cartão e a linha âmbar (`Strip::paintOverChildren`) marca o vão; soltar chama `processor.moveBlock(id, destino)` e reordena os cartões sem reconstruí-los; arrastar pelo footswitch não arrasta; a cadeia rola nas bordas (`Viewport::autoScroll`). Arquivo: o cartão sob o mouse decide; `.nam` no Amp e `.wav/.aif/.aiff` no Gabinete carregam por `loadBlockFile` e selecionam o bloco; extensão errada, bloco sem arquivo, solto fora dos cartões e `.nam` inválido (recusa do processor) viram mensagem de erro no status sem trocar o arquivo atual.
  - Ajustes do painel junto (pedidos à parte): chorus (knob Atraso com a faixa que vale em cada modo, texto "10 ms (limite)", Realimentação desabilitada no modo Chorus; `Knob::setUsableRange`), subtítulos (wah "Filtro wah", chorus "Chorus e flanger", phaser, tremolo, eq) e menu do ＋ (12 tipos, esgotado desabilitado: já estava certo).
  - `cmake --build build-ui -j` e `TimbrexUiGallery /tmp/timbrex-ui`: 0 falhas, com testes novos (`testInteractions`): arrastar Gate para o 4º lugar muda a cadeia para `amp1,cab1,delay1,gate1,reverb1` e os cartões nas posições novas; para o 1º e para o último; mesmo lugar e movimento de 3 px não mudam nada; footswitch não arrasta; `.nam` de exemplo solto no Amp carrega (`wavenet_a1_standard`), IR `.wav` gerada solta no Gabinete carrega; `.wav` no Amp, `.nam` no Gabinete, `.txt`, arquivo no Delay, fora dos cartões e `.nam` falso são recusados com mensagem e o arquivo anterior fica; hint tracejado só quando o arquivo serve; chorus: Realimentação desabilitada no modo Chorus e habilitada no Flanger (pelo parâmetro, como o host faria), atraso 20 ms no flanger mostra "10 ms (limite)", 2 ms no chorus mostra "5,0 ms (limite)"; menu do ＋ com 12 itens, "Delay (máximo de 2)" desabilitado com 2 delays e habilitado de novo ao remover.
  - PNGs (offscreen, `/tmp/timbrex-ui/`, vistos com Read): `arrastar-meio.png` (Gate a meio caminho, linha âmbar no vão antes do Reverb), `soltar-nam-por-cima.png` (Amp selecionado com a borda tracejada), `chorus.png` (Realimentação apagada, trilho do atraso tracejado abaixo de 5 ms), `flanger.png` (atraso em 20 ms: arco apagado na faixa sem efeito, "10 ms (limite)").
  - Não verificado: arrastar e soltar com o mouse e o Finder de verdade (os testes chamam os handlers com eventos sintéticos; o roteamento do JUCE até `FileDragAndDropTarget` não foi exercitado), animação de soltar (o cartão encaixa direto; sem animação), cancelar o arraste com Esc, auto-rolagem (a cadeia de 6 cartões cabe na janela de 1280), soltar arquivo no painel do arquivo à direita (só os cartões aceitam; o "Arraste um arquivo .nam aqui" do DESIGN §6 fica para o TBX-306).

### TBX-306: Biblioteca de capturas e IRs
- **Modelo:** Sonnet · **Papel:** designer-ui + developer
- **Aceite:**
  - [x] pasta de biblioteca configurável, indexada em segundo plano
  - [x] busca, favoritos, metadados do `.nam`, troca rápida com ↑ ↓
- **Evidências:** (2026-12-17)
  - Código:
    - `Source/ui/LibraryIndex.*`:
      - Varredura recursiva da pasta de biblioteca numa thread própria, a mesma pasta dos presets (preferência `libraryFolder`, padrão `~/Documents/Timbrex/Biblioteca`). Não segue ciclos de symlink e para em 20 mil arquivos vistos.
      - Cache de metadados do processo inteiro, por data e tamanho, então reabrir a janela não relê nada. Um `rescan` não trava a interface: a varredura em andamento recomeça sozinha, e só o destrutor espera.
      - `.nam`: JSON inteiro (a ordem das chaves varia). Mostra nome, equipamento, timbre, taxa e selo A2 (`SlimmableContainer`), A1 (`WaveNet`) ou o nome da arquitetura. IR: só o cabeçalho, com duração e taxa.
      - Favoritos na preferência `libraryFavorites`, relida antes de gravar.
    - `Source/ui/panels/LibraryBrowser.*`:
      - Busca no nome, no detalhe e no selo, abas Todas e Favoritas, e lista com estrela.
      - Clique ou Enter carrega. ↑ ↓ andam na hora e carregam 120 ms depois. F marca a favorita. O leitor de tela lê cada linha.
      - Clique direito e o item já carregado não recarregam. Se a carga falha, o destaque volta ao que ficou.
    - `BlockPanel`:
      - A biblioteca ocupa o lado direito do amp e do gabinete, com "Outro arquivo…", "Remover" e "Localizar…" embaixo.
      - Aceita o arquivo solto sobre o painel; era a pendência do TBX-305.
      - Com o amp vazio, mostra a linha do DESIGN §6 e o link do TONE3000 (só quando a lista ainda mostra 2 itens).
    - Editor: dono do índice; reindexa ao abrir um painel de amp ou gabinete e ao trocar a pasta.
    - `docs/DESIGN.md` §4 com o que foi decidido. A aba Recentes do mockup ficou de fora: não está no DESIGN.md nem no aceite.
  - `TimbrexUiGallery`, `testLibrary` (passa; `ctest` 6/6):
    - Índice e metadados: selos A1, A2 e LSTM; IR "200 ms · 48 kHz"; `.nam` que não é JSON fica de fora; subpastas entram; varrer de novo acha arquivo novo; favorito persiste entre índices.
    - Navegação: busca "A2"; clique carrega; ↓ e ↑; duas setas seguidas carregam só a última, depois da pausa; clique direito não carrega; leitor de tela; F marca e desmarca.
    - Erros e arquivos: a captura recusada pelo NAM devolve o destaque à que ficou; `.nam` solto no painel carrega e IR é recusada.
    - Telas: a aba Favoritas; o gabinete lista só IRs; na janela mínima 960x600 a lista mostra pelo menos 2 itens; o link some ao reduzir; trocar para uma pasta vazia reindexa.
  - PNGs, vistos e comparados ao mockup (busca, abas, estrela, nome, metadados e selo; item carregado em âmbar):
    - `/tmp/timbrex-ui/biblioteca-amp.png`, `biblioteca-cab.png`, `biblioteca-vazia.png`
    - `biblioteca-amp-vazio.png`, `biblioteca-amp-vazio-960x600.png`
    - `arquivo-nao-encontrado.png` (o aviso fica acima da lista)
  - Revisão do code-reviewer, sem bloqueantes. Vieram dela:
    - Rescan sem travar a interface (antes, `stopThread` de até 4 s na interface).
    - Cache compartilhado pelo processo.
    - Destaque corrigido depois de carga recusada.
    - Pausa curta antes de carregar pelas setas.
    - Acessibilidade: nome das linhas, seleção visível e F.
    - Clique direito; link escondido ao reduzir a janela; texto do amp vazio (DESIGN §6); favoritos entre janelas; symlinks.
  - Não verificado:
    - Mouse, teclado e Finder de verdade no app aberto: os testes chamam os handlers.
    - Desempenho com centenas de capturas reais: a primeira varredura lê cada `.nam` inteiro, de 0,3 a 0,7 MB.
    - Escala 150%/200%.
  - Pendências:
    - O selo A1/A2 é heurístico (`shortcut:` no código): um WaveNet no formato A2 sai como A1.
    - Todo `.wav` na pasta conta como IR, inclusive música.
    - Trocar a pasta da biblioteca troca também a dos presets do usuário (`<pasta>/Presets`), como já era.
    - Soltar no painel um arquivo que não serve não mostra mensagem: o sistema só recusa o arrasto. Nos cartões da cadeia, a mensagem aparece.

### TBX-307: Navegador de presets e presets de fábrica
- **Modelo:** Sonnet (UI) + Haiku (presets) · **Papel:** designer-ui, developer
- **Aceite:**
  - [x] navegador com busca e pastas; indicador de modificado; A/B
  - [x] 5 presets de fábrica (limpo, crunch, high gain, ambiente, solo) usando só blocos internos e as capturas de exemplo do NAM
- **Evidências:** (2026-12-15)
  - Código: `Source/ui/panels/PresetBrowser.*` (busca por nome e pasta, pastas, Enter carrega, confirmação "Descartar e abrir"/"Cancelar" com mudanças não salvas, "salvar como" com nome), `Source/ui/PresetSession.*` (preset atual, ponto de modificado comparando o JSON, A/B, ← → na pasta), barra superior (`TopBar`: seletor, Salvar, A/B, desfazer/refazer ligados ao `UndoManager`), painel do bloco com "Arquivo não encontrado" e **Localizar…**, passo 3 da primeira abertura com os presets iniciais.
  - Presets de fábrica em `Resources/presets/*.timbrex` (embutidos): Limpo Brilhante, Crunch Britânico, High Gain Moderno, Ambiente e Solo Lírico. **Decisão:** as capturas de exemplo do NAM ficam em `build/_deps` e não vão junto com o app, então os presets de fábrica deixam o amp **sem captura** (aguardando a do usuário, sem marcar "arquivo não encontrado") e o som vem dos blocos internos (gate, drive, compressor, EQ, chorus, delay, reverb). Ao carregar, mantêm o ganho de entrada e o volume de saída atuais (calibração do usuário).
  - Fechamento em três subagentes paralelos (navegador; sessão/barra/A/B; arquivo ausente e primeira abertura). Causa real no código: `PresetBrowser::setSearch` só filtrava a lista depois do aviso assíncrono do campo; agora filtra na hora. As demais falhas eram dos testes: histórico de desfazer sujo pela montagem do teste, JSON comparado com CRLF x LF, RMS de A/B medido no transitório de uma janela só, editor sem janela (foco e `isShowing`), captura de teste copiada para pasta inexistente.
  - `sh dev.sh test` (build/): 5/5 testes passam; `TimbrexUiGallery` "Galeria: tudo certo", 0 falhas (eram 20). Inclui: presets de fábrica carregam com a cadeia e os valores do arquivo e som finito; busca ('crunch', pasta 'solos', sem resultado); Enter carrega; subpasta; confirmação e Cancelar; salvar e Cmd+S (novo e por cima, com o JSON gravado igual ao atual); A/B troca o som (RMS estável A 0,0235 x B 0,0437); desfazer/refazer pela barra e por Cmd+Z/Shift+Cmd+Z; arquivo ausente marcado, Localizar resolve e desfazer volta ao ausente; passo 3 com 5 presets.
  - PNGs vistos (offscreen): `preset-navegador-busca.png`, `preset-confirmar.png`, `arquivo-nao-encontrado.png`, `arquivo-localizado.png`, `onboarding-3-presets.png`.
  - Pendências: o caminho completo da captura no painel aparece cortado com reticências; foco real no campo de nome verificado só na galeria (janela real), não no app aberto à mão.

### TBX-308: Primeira abertura e calibração de entrada
- **Modelo:** Sonnet · **Papel:** designer-ui
- **Aceite:**
  - [x] os 3 passos do DESIGN.md §6, com opção de pular
  - [x] calibração deixa o pico perto de -12 dBFS (teste com sinal sintético)
- **Evidências:** (2026-12-15)
  - Código: `Source/ui/Calibration.h` (função pura `compute` e `Session`, janela de 5 s), `Source/ui/panels/Onboarding.{h,cpp}` (overlay `OnboardingOverlay`, 3 passos, Pular/Esc, Voltar/Continuar/Concluir), `Source/ui/Preferences.{h,cpp}` (chave `onboardingDone`), ligado em `PluginEditor.*` (abre sozinho na 1ª vez; a engrenagem da barra, "Calibrar a entrada e refazer a primeira abertura", reabre). A calibração só escreve o parâmetro global `inputGain` do APVTS (com gesto de mudança para o host).
  - `ctest --test-dir build-ui`: `TimbrexUiGallery` passou (182 checagens). Calibração com sinal sintético: seno de -26 dBFS com ganho 0 dB -> +14,0 dB, pico resultante -12,02 dBFS; pico 0 dBFS com +20 dB -> +8 dB; sinal alto com ganho prévio; silêncio ou -60 dBFS -> sem resultado; -40 dBFS -> limitado a +24 dB e avisado. De ponta a ponta com o `TimbrexProcessor` real: seno de amplitude 0,05 entra pelo `processBlock`, o overlay mede 5 s com os picos do `getInputPeak`, o APVTS vai a +14,0 dB e o pico lido depois no processor fica em -12,02 dBFS. Sem sinal: ganho intocado e mensagem "Não chegou sinal...". Overlay: abre sem `onboardingDone`, Continuar/Voltar/Concluir, Concluir e Pular gravam `onboardingDone`, Esc pula, a 2ª abertura não mostra, Tab não sai do overlay, atalhos do editor ficam parados por baixo.
  - PNGs em `/tmp/timbrex-ui/` (vistos com Read): `onboarding-1-sem-sinal.png`, `onboarding-1-entrada.png`, `onboarding-2.png`, `onboarding-2-medindo.png`, `onboarding-2-resultado.png`, `onboarding-2-sem-sinal.png`, `onboarding-3.png`. Tokens, rótulo em caixa alta, botão primário em âmbar, marcas 0/-6/-12/-24/-48 como no medidor.
  - Limites (pendências): o passo 1 mostra o nível de entrada ao vivo e orienta usar Options > Audio/MIDI Settings (app) ou o host (plugin); escolher dispositivo e canal de dentro do editor exige acesso ao `AudioDeviceManager` do app standalone, que o JUCE guarda no wrapper (precisaria de app standalone próprio: decisão de arquitetura). O passo 3 só informa que os presets iniciais chegam com o TBX-307 (não há API de preset); quando existir, é uma lista de botões ali. Não visto: o app rodando em janela (o app do usuário não foi aberto) nem com áudio de verdade.

### TBX-309: Atalhos e acessibilidade
- **Modelo:** Haiku · **Papel:** developer
- **Aceite:**
  - [x] atalhos do DESIGN.md §5; ordem de Tab lógica; VoiceOver lê nome e valor dos knobs (salvar, desfazer/refazer e ← → de preset ligados no TBX-307 e cobertos pela galeria: Cmd+S, Cmd+Z, Shift+Cmd+Z, ← →)
- **Evidências:** (2026-12-15)
  - Código: `PluginEditor.cpp` (`keyPressed`: Espaço, Delete/Backspace, T e Esc já existiam; novos: Alt+←/→ reordena, Cmd/Ctrl +/−/0 muda a escala; T não dispara mais com Cmd/Alt), `ChainView` (ordem de Tab explícita: medidor de entrada, cartões e ＋, medidor de saída; o Viewport deixou de ser parada de Tab; o foco do teclado rola até o cartão fora da vista), `BlockCard` (uma parada de Tab por cartão: Enter seleciona, Espaço liga/desliga), `Tuner` e `Onboarding` (`keyboardFocusContainer`: Tab não sai para o editor por baixo). DESIGN.md §5 e §7 atualizados.
  - `TimbrexUiGallery` (editor real, janela offscreen com foco real): Espaço liga/desliga o amp e o cartão do Gate; Enter no cartão seleciona; Alt+→ e Alt+← reordenam (`gate1,cab1,amp1,...`) e nas pontas não fazem nada; T abre, Esc fecha, Cmd+T não abre; Delete e Backspace removem. Ordem de Tab impressa pelo teste: `Afinador > Configurações > Entrada > Gate > Amp > Gabinete > Delay > Reverb > Adicionar bloco > Saída > Ligar/desligar Delay > Tempo > Repetições > Mix`, e checada: barra, depois cadeia, depois painel, esquerda para a direita. Todos os 14 componentes focáveis têm handler de acessibilidade e nome; os 3 knobs do delay têm título = nome e valor acessível = texto da tela (`'250 ms'` depois de setar 250), papel `slider`.
  - PNGs com foco real do teclado: `foco-cartao.png` (anel azul `focus` no Gate), `foco-knob.png` (anel no knob, rótulo vira "250 ms"), `foco-botao.png` (botão Afinador).
  - VoiceOver: validado pelo usuário em 2026-12-30 (o teste automático só confere o handler do JUCE).
  - Não verificado: Tab com o app rodando em janela.
  - Pendências: Cmd/Ctrl+S, Cmd/Ctrl+Z, Shift+Cmd/Ctrl+Z e ← → (trocar preset) esperam a API de presets e desfazer; o editor devolve "não tratado" nessas teclas, para ligar em `TimbrexEditor::keyPressed` quando existirem. As setas ← → no editor hoje só movem o knob em foco.

### TBX-310: Escala e redimensionamento
- **Modelo:** Haiku · **Papel:** developer
- **Aceite:**
  - [x] janela redimensionável (mín. 960×600) e escala de 75% a 200% salva nas preferências
- **Evidências:** (2026-12-15)
  - Código: `PluginEditor.*` (`setUiScale` por `setScaleFactor`, limites 960×600 a 2560×1600 de área lógica, Cmd/Ctrl +/−/0, menu da engrenagem "Escala da interface" 75% a 200% com a atual marcada, "Reduzir movimento"), `Source/ui/Preferences.{h,cpp}` (`ApplicationProperties`/`PropertiesFile`, app "Timbrex", chaves `uiScale`, `onboardingDone`, `reducedMotion`; cada leitura/gravação abre o arquivo de novo e preserva chaves desconhecidas), `TopBar` (engrenagem habilitada, `onSettings`), `CMakeLists.txt` (+2 linhas em `TIMBREX_UI_SOURCES`). Mudar a escala mantém a janela do mesmo tamanho na tela, até o mínimo.
  - `TimbrexUiGallery`: padrão 100% e 1280×800; mínimo 960×600 no constrainer e segurado ao arrastar menor; 75% -> área lógica 1707×1067 (janela de ~1280 na tela), 150% -> 960×600, 200% -> 960×600 (1920×1200 na tela); 700% e 10% limitados a 200% e 75%; Cmd+=, Cmd+Shift+=, Cmd+-, Cmd+0 e o limite em 200%; escolher 175% no menu aplica e salva; um editor novo abre em 175%. Preferências: ida e volta, valor inválido volta a 100%, `libraryFolder` de outro módulo sobrevive às gravações; a galeria usa um arquivo temporário, nunca o do usuário.
  - PNGs (`/tmp/timbrex-ui/`, vistos com Read; o editor vai dentro de um componente porque a fotografia do JUCE ignora a transformação do próprio componente): `editor-escala-75.png` (1281×801 na tela, mais conteúdo, texto menor), `editor-escala-150.png` (1440×900, cartões e texto maiores, barra de rolagem da cadeia aparece), contra o DESIGN.md.
  - Desvio: o arquivo é `Timbrex.ui.settings` (mesma pasta do `Timbrex.settings`), não o `Timbrex.settings`. O wrapper standalone do JUCE reescreve o `Timbrex.settings` inteiro ao fechar, a partir da cópia lida na abertura, e apagaria as chaves gravadas durante a sessão (escala, `onboardingDone` e também `libraryFolder`). Quem gravar preferências deve usar `ui::Preferences::get/set`.
  - Não verificado: o app rodando em janela (standalone seguindo a escala pelo `MainContentComponent` do JUCE, lido no código; plugin em host), menus e tooltips em 150%/200% (o JUCE usa a escala do componente-alvo; não visto), `Desktop::setGlobalScaleFactor` não foi usado de propósito (afetaria o host). `setScaleFactor` sobrescreve a escala que um host Windows/Linux aplicaria ao editor (`shortcut:` no código); no macOS não há essa escala.

### TBX-311: Revisão de design
- **Modelo:** Sonnet · **Papel:** designer-ui + code-reviewer
- **Aceite:**
  - [x] checklist do DESIGN.md (tokens, estados, contraste, foco, movimento) conferido em todas as telas
- **Evidências:** (2026-12-17)
  - Como foi feito:
    - Contraste calculado (WCAG) para cada par de texto e fundo do tema.
    - `grep` de cores e fontes fora do `Theme.h`.
    - Leitura do código de foco e movimento.
    - Revisão visual dos ~45 PNGs da galeria (todas as telas e estados) pelo designer-ui, com os desvios conferidos nos PNGs antes de corrigir.
  - **Contraste:**
    - `text.muted` (#6B717D) dava 2,4 a 3,9:1, e `danger` como texto dava 3,7 a 4,1:1.
    - Ficaram #878D99 (4,5 sobre `bg.panel`) e #EA716A (4,6 sobre `bg.hover`).
    - Nas linhas destacadas das listas, o texto secundário vai em `text.secondary`.
    - Os demais textos passam com folga (pelo menos 4,8:1). Tabela e regra no DESIGN.md §3.
  - **Tokens:**
    - O polegar do interruptor (#D9DBE0) e o selo da biblioteca (#2C3038) saíram do código e usam tokens.
    - `type.tunerNote` documentado.
    - O app não tem mais cor fora do tema; só o ícone do app (§9), que é a marca.
  - **Foco:** as listas dos navegadores e o link do TONE3000 ganharam o anel. Os demais já tinham.
  - **Estados:** o quadro de componentes cobre os estados do §4. A mensagem de erro (Toast) agora tem × e fecha com clique; o DESIGN.md §4 descreve como ficou (na barra de status).
  - **Movimento:** já conforme: tokens de 150 ms ease-out e LED de 80/200 ms; o `Fade` respeita "Reduzir movimento".
  - **Desvios da revisão visual, corrigidos:**
    - **Janela mínima (960x600):** os knobs do Delay quebravam de linha por cima do título e do rodapé.
      - Agora o layout é adaptativo: L numa linha, depois linhas, depois S e, por último, rolagem vertical.
      - O EQ, com 17 knobs, rola. O teste `testDensePanels` cobre EQ e Delay nos dois tamanhos.
    - **Amp vazio na janela mínima:** o aviso encostava no knob. Agora quebra em 2 linhas e cede as folgas.
    - **Volume de saída:** estava em L (o §2 e o TBX-312 pedem S). Ficou S, com o rótulo "Volume" e uma coluna estreita, a pedido do usuário, para sobrar espaço aos cartões. No host continua "Output Volume".
    - **Texto que não cabia:** era espremido na horizontal; agora é cortado com "…" (`Font::setDefaultMinimumHorizontalScaleFactor (1.0f)`). Os knobs S mantêm 96 px de largura para o rótulo.
    - **Erro de captura corrompida:** mostrava a mensagem crua do parser. Agora é uma frase em português ("Baixe de novo ou escolha outro"), e o detalhe vai para o log.
    - **Cabo:** aparecia através do cartão desligado (50%); agora não passa por baixo dos cartões.
    - **Medidor do passo 1 da primeira abertura:** âmbar sólido a -16 dBFS. Agora usa as cores do medidor da cadeia.
    - **Textos:** subtítulo do Reverb repetia "Reverb" (virou "Reverberação"); aspas retas na biblioteca viraram curvas.
  - `ctest` 6/6. Na galeria, testes novos de mensagem de erro (fecha no ×, não fecha fora) e de painéis densos.
  - Não verificado:
    - Hover e animações reais, escala de 200% e VoiceOver no app aberto.
    - O menu da engrenagem e o do ＋, renderizados só nos quadros da galeria.
  - Pendências (gosto, ficam para decisão do usuário ou para depois):
    - **Cores parecidas:** o azul do Delay (#5B8DEF) é parecido com o do anel de foco (#8AB4FF).
    - **Sinal de menos:** "-80,0 dB" usa hífen e o onboarding usa "−".
    - **Cadeia rolável:** é cortada em seco na borda (sem esmaecimento).
    - **Painel do amp a 1280:** fica com muito espaço vazio em volta de um único knob.
    - **"Echo"/"Tap":** a leitura do delay e o botão Tap seguem em inglês; o "Echo" foi decidido no TBX-412.
    - **Quadros da galeria:** as legendas estão sem acento; é texto do teste, não do app.

### TBX-312: Volume de saída na interface
- **Modelo:** Sonnet · **Papel:** designer-ui
- **Objetivo:** o parâmetro `outputGain` (já existe no processor, -40 a +12 dB, padrão -6 dB) ganha um controle visível e sempre acessível na interface; hoje só é ajustável pelo host (automação) ou pelo preset.
- **Notas:** reutilizar o `Knob` (TBX-303) e o padrão de `SliderAttachment` ao `apvts`; a posição na tela (ao lado do medidor OUT, na barra superior ou outro lugar) fica a critério do designer-ui, seguindo os princípios do DESIGN.md §1 e §2 (sinal da esquerda para a direita, sem menu escondido para controle principal). Atualizar `docs/DESIGN.md` com a decisão de layout. `inputGain` já tem seu próprio uso (calibração do onboarding, TBX-308) e não faz parte desta tarefa.
- **Aceite:**
  - [x] knob de volume de saída visível sem precisar selecionar um bloco, ligado a `ParamIDs::outputGain` (arraste, Shift fino, duplo clique volta ao padrão, clique direito digita valor, foco de teclado e nome acessível, como os demais knobs)
  - [x] rótulo mostra o valor em dB ao interagir ou passar o mouse, como os outros knobs
  - [x] não quebra a automação do host nem o estado salvo (preset e sessão do host continuam controlando o mesmo parâmetro)
  - [x] `docs/DESIGN.md` atualizado com a posição escolhida
- **Evidências:**
  - Posição: ponta OUT da `ChainView`, knob S imediatamente antes do medidor de saída (sinal L→R; TopBar já densa). Cor Dinâmica. `SliderAttachment` em `ParamIDs::outputGain`, mesmo padrão do `BlockPanel` (vírgula decimal, duplo clique = −6 dB).
  - `docs/DESIGN.md` §2: diagrama e texto da cadeia atualizados (VOL + OUT).
  - `ctest --test-dir build-ui`: 5/5 verdes. `TimbrexUiGallery`: binding bidirecional UI↔APVTS, a11y do volume, contagens de knobs do delay filtradas. PNGs em `/tmp/timbrex-ui/editor.png`, `editor-delay.png`, `editor-960x600.png` (rótulo "VOLUME DE SAÍDA" legível em 960×600).
  - Sem commit (pedido do usuário). Sem `inputGain` / thread de áudio.

---

## M4: Efeitos

Cada efeito é um `Block`, com teste automatizado, parâmetros suavizados e cor de categoria. **Modelo:** Sonnet (dsp-engineer) para o algoritmo; Haiku (developer) para ligar na UI e nos presets.

- [x] **TBX-401: Drive** (boost, overdrive e fuzz; waveshaper com tone e oversampling 4×)
  - Ligação na cadeia: `Source/chain/BlockTypes.cpp` (adaptador `Block` + linha no fim de `types`), `Tests/TestMain.cpp` `testEffectBlocks` e `testChainStress`/`testParameters` (`TimbrexTests`, `ctest` 4/4 verde): addBlock, nome no host ("Drive 1: Ganho"), saída finita, efeito com bypass desligado, bypass limpo (no Drive, atrasado em 6 amostras; a latência informada ao host vai de 0 a 6 ao entrar o bloco e a latência não muda com o bypass), 0 alocações na thread de áudio na troca de cadeia. Falta: UI (cor/ícone vêm de `Source/ui/BlockStyle.h`), presets.
- [x] **TBX-402: Compressor** (ataque, release, ratio, mix)
  - Ligação na cadeia: `Source/chain/BlockTypes.cpp` (adaptador `Block` + linha no fim de `types`), `Tests/TestMain.cpp` `testEffectBlocks` e `testChainStress`/`testParameters` (`TimbrexTests`, `ctest` 4/4 verde): addBlock, nome no host ("Compressor 1: Limiar"), saída finita, efeito com bypass desligado, bypass limpo, 0 alocações na thread de áudio na troca de cadeia. Falta: UI (cor/ícone vêm de `Source/ui/BlockStyle.h`), presets.
- [x] **TBX-403: EQ paramétrico** (5 bandas + low cut e high cut) *(o uso dentro do gabinete continua pendente)*
  - Ligação na cadeia: `Source/chain/BlockTypes.cpp` (adaptador `Block` + linha no fim de `types`), `Tests/TestMain.cpp` `testEffectBlocks` e `testChainStress`/`testParameters` (`TimbrexTests`, `ctest` 4/4 verde): addBlock, nome no host ("EQ 1: Banda 2 Ganho"), saída finita, efeito com bypass desligado, bypass limpo, 0 alocações na thread de áudio na troca de cadeia. Falta: UI (cor/ícone vêm de `Source/ui/BlockStyle.h`), presets e EQ dentro do gabinete (pendente).
- [x] **TBX-404: Chorus e flanger**
  - Evidências (DSP): `Source/dsp/Chorus.*` (modos chorus e flanger) com testes em `Tests/EffectsTestsB.cpp` (`TimbrexEffectsTestsB`): atraso modulado medido por impulsos (chorus 12 a 18 ms, flanger 2 a 6 ms), eco do feedback, sem NaN/Inf a 0 dBFS com parâmetros extremos, sem estalo ao mexer; ~1,6 µs por bloco de 128 a 48 kHz (0,06% do orçamento). Ligação na cadeia: `Source/chain/BlockTypes.cpp` (adaptador `Block` + linha no fim de `types`), `Tests/TestMain.cpp` `testEffectBlocks` e `testChainStress`/`testParameters` (`TimbrexTests`, `ctest` 4/4 verde): addBlock, nome no host ("Chorus 1: Taxa"), saída finita, efeito com bypass desligado, bypass limpo, 0 alocações na thread de áudio na troca de cadeia. Falta: UI (cor/ícone vêm de `Source/ui/BlockStyle.h`), presets. O parâmetro "Atraso" é um só: no flanger o DSP limita a 10 ms.
- [x] **TBX-405: Phaser**
  - Evidências (DSP): `Source/dsp/Phaser.*` (2 a 12 estágios all-pass, LFO, feedback) com testes: notches nas frequências previstas (4 estágios: 2 notches; 8: 4), notches que se movem com o LFO, sem NaN/Inf, sem estalo; ~1,4 µs por bloco (4 estágios) e ~3 µs (12 estágios). Falta: ligar na cadeia (Block), UI, parâmetros do host e presets. Ligação na cadeia: `Source/chain/BlockTypes.cpp` (adaptador `Block` + linha no fim de `types`), `Tests/TestMain.cpp` `testEffectBlocks` e `testChainStress`/`testParameters` (`TimbrexTests`, `ctest` 4/4 verde): addBlock, nome no host ("Phaser 1: Frequência central"), saída finita, efeito com bypass desligado, bypass limpo, 0 alocações na thread de áudio na troca de cadeia. Falta: UI (cor/ícone vêm de `Source/ui/BlockStyle.h`), presets.
- [x] **TBX-406: Tremolo** (com sync no tempo)
  - Evidências (DSP): `Source/dsp/Tremolo.*` (seno/triangular, taxa em Hz ou divisão de nota + bpm passado em `process`) com testes: taxa medida (5 Hz; sync a 90/100/120/140 bpm em 1/4, 1/8, 1/8T, 1/8 pontuada, 1/16, 1/1 dentro de 1%), profundidade, mudança de bpm no meio, bpm inválido, sem estalo; ~0,5 µs por bloco. Falta: fase alinhada ao compasso do host exige `ppq` no BlockContext (hoje só `bpm`). Ligação na cadeia: `Source/chain/BlockTypes.cpp` (adaptador `Block` + linha no fim de `types`), `Tests/TestMain.cpp` `testEffectBlocks` e `testChainStress`/`testParameters` (`TimbrexTests`, `ctest` 4/4 verde): addBlock, nome no host ("Tremolo 1: Profundidade"), saída finita, efeito com bypass desligado, bypass limpo, 0 alocações na thread de áudio na troca de cadeia. Falta: UI (cor/ícone vêm de `Source/ui/BlockStyle.h`), presets. Tremolo recebe o bpm do `BlockContext` (teste: 4 ciclos em 2 s a 120 bpm e 2 a 60 bpm, 1/4 com sync); o processor ainda passa `BlockContext {}` (120 bpm fixo): falta ler o bpm do host no `PluginProcessor::processBlock`.
- [x] **TBX-407: Delay completo** (tap tempo, sync com o host, ping-pong, filtro e modulação nas repetições)
  - Evidências (2026-12-16): `Source/dsp/Delay.*` (sync pela divisão do Tremolo e `BlockContext::bpm`, bpm limitado a 20–400, tempo dividido por 2 até caber em 2 s; ping-pong com a entrada em mono na realimentação cruzada; passa-baixas e passa-altas de um polo no laço; modulação de até ±2,5 ms), `Source/dsp/TapTempo.h` (média dos 4 últimos intervalos, recomeça depois de 2 s parado), `DelayBlock` com 7 parâmetros novos (`sync`, `division`, `pingpong`, `lowpass`, `highpass`, `modrate`, `moddepth`; `time`, `feedback` e `mix` iguais), botão **Tap** no painel do delay (escreve `delayN.time` por gesto e desliga o sync). Com os padrões, a saída é bit a bit a do delay antigo. `TimbrexEffectsTestsB`: impulso a 100 ms em 4800/9600/14400 amostras (1; 0,5; 0,25); sync exato (120 bpm 1/4 = 24000, 90 1/8 = 16000, 100 1/8 pontuada = 21600, 120 1/8T = 8000, 140 1/16 = 5143, 60 1/1 = 48000 depois de dividir); bpm de 120 para 60 no meio; ping-pong L 1,00 / R 0,50 / L 0,25; passa-baixas em 1 kHz reduz os agudos da 2ª repetição (razão 1,43 → 0,50); modulação de 240 amostras com profundidade 1; sem NaN/Inf a 0 dBFS com valores extremos; passo máximo < 0,012 em todas as mudanças. CPU: 0,99 µs por bloco de 128 nos padrões e 1,97 µs com tudo ligado (≤ 0,07%). Ligação: "Delay 1: Sincronizar" no host, eco em 24000/48000 amostras com host a 120/60 bpm.
  - Revisão (code-reviewer), corrigido: **depois de um trecho com Mix 0 (o padrão) o eco saía fora do tempo** (herdado do delay antigo: o atalho de mix 0 só empurrava na linha e o ponteiro de leitura do `DelayLine` ficava parado; 100 blocos em mix 0 levavam o eco de 4800 a 30400 amostras). Agora o atalho anda a leitura e o suavizador; teste novo com 1, 100 e 301 blocos em mix 0 (falhava, agora 4800). Ping-pong com o host passando a mono não lê mais memória não inicializada. `testPresetRoundTrip` voltou ao limiar de 1e-4 fixando o ganho de entrada, o volume de saída e o gate (RMS 0,001).
  - Pendências: Tap com sync ligado gera dois passos de desfazer (cada toque é um gesto); os filtros só agem a partir da 2ª repetição (estão no laço); com sync ligado o knob Tempo continua habilitado e é ignorado; o teste do Tap na galeria usa `sleep` de 300 ms e pode oscilar com a máquina carregada; o painel foi visto só offscreen em 1280×800.
- [x] **TBX-408: Reverb com tipos** (room, hall, plate, num FDN próprio)
  - Evidências (2026-12-16): `Source/dsp/FdnReverb.*` (entrada em mono → pré-delay de 0 a 200 ms → 4 all-pass; 8 linhas com razões de 1,00 a 2,47, absorção por linha para o RT60, passa-baixas de um polo no laço para o abafamento, matriz de Hadamard 8×8, um LFO lento por linha; L e R decorrelacionados, correlação de 0,05 a 0,12). Tipos: **Sala** (RT60 de 0,3 a 1,6 s), **Salão** (1,2 a 6 s, escuro), **Placa** (0,6 a 4 s, brilhante). A troca de tipo leva o wet a zero em 15 ms, limpa as linhas e volta; mix 0 para o processamento. `ReverbBlock` com `predelay` e `type` novos (`size`, `damping` e `mix` iguais). `TimbrexEffectsTestsC` (novo): RT60 medido (tamanho 0,5) Sala 0,72 s, Placa 1,51 s, Salão 2,64 s (nominais 0,69 / 1,55 / 2,68, tolerância 15%); pré-delay em 50 e 200 ms a ±4 amostras; abafamento tira de 10 a 21 dB de 6–12 kHz da cauda; 30 s de seno e de ruído a 0 dBFS com parâmetros aleatórios, sem NaN/Inf; passo máximo < 0,012 ao mexer em tudo. CPU: ~1,7 µs por bloco (< 0,1%); mix 0: 0,02 µs. `testChainMatchesFixedChain` continua bit a bit, com a cópia da cadeia fixa usando o mesmo `FdnReverb` (protege ordem, mix e mapeamento; o som do reverb é coberto pelo `EffectsTestsC`).
  - **Ajustes depois do teste do usuário (2026-12-16, delay e reverb):**
    - Ping-pong em pares L/R de mesmo nível (antes R ficava 9 dB abaixo de L com Feedback 0,35). Com Feedback 0 saem duas repetições.
    - Nova lei do Mix (`Source/dsp/MixLaw.h`), com curva quadrática: até 50% o original fica inteiro e o efeito sobe (10% = −28 dB, 25% = −12 dB, 50% = mesmo volume); acima de 50% o original desce até sumir. O wet do reverb foi normalizado para a mesma energia do original (±1,1 dB).
    - Reverb com L e R separados: o ping-pong atravessa o reverb com 15,8 / 12,2 / 11,9 dB de separação em Mix 50 / 75 / 100% (antes 8,1 / 1,3 / 0 dB).
    - Gain (−24 a +24 dB, padrão 0) no Amp e no Cab. Só atua com captura ou IR carregada; ao remover, volta a 0 dB na hora.
    - Presets de fábrica convertidos para soar como antes (a menos de 0,35 dB; High Gain +0,7 dB no reverb).
    - Nomes de blocos, parâmetros, opções e globais em inglês (decisão do usuário; regra no `AGENTS.md`).
    - Revisados pelo code-reviewer. Os testes de estalo também rodam em Mix 50% e 100%, com limite proporcional ao nível do efeito.
    - Pendências: presets salvos pelo usuário e sessões de DAW antigos soam com mais efeito (sem migração do formato; decisão do usuário pendente). A troca de tipo do reverb em Mix alto com tom puro tem passo de 0,024: passa no limite proporcional, e um fade mais longo mudaria o som da troca. Falta ouvir.
  - Mudança de som: presets e sessões com reverb passam a soar com o FDN (tipo Sala). Pendências: `ambiente.timbrex` (tamanho 0,85) talvez fique melhor como Salão; ajuste fino de timbre depende de ouvir; painel não visto rodando.
- [x] **TBX-409: Pitch shift, harmonizador e oitavador** (seção TBX-409 abaixo)
- [x] **TBX-410: Wah** (automático e por pedal de expressão)
  - Evidências (DSP): `Source/dsp/Wah.*` (passa-banda ressonante 400 a 2200 Hz; modo pedal por `setPedalPosition` 0..1 e modo automático por envelope) com testes: pico de ressonância medido acompanha a posição (400, 615, 938, 1436, 2197 Hz para 0, 0,25, 0,5, 0,75, 1), o envelope abre e fecha o filtro, sem NaN/Inf, sem estalo; ~0,9 µs (pedal) e ~1,7 µs (automático) por bloco. Falta: o mapeamento de CC MIDI (TBX-502). Ligação na cadeia: `Source/chain/BlockTypes.cpp` (adaptador `Block` + linha no fim de `types`), `Tests/TestMain.cpp` `testEffectBlocks` e `testChainStress`/`testParameters` (`TimbrexTests`, `ctest` 4/4 verde): addBlock, nome no host ("Wah 1: Pedal"), saída finita, efeito com bypass desligado, bypass limpo, 0 alocações na thread de áudio na troca de cadeia. Falta: UI (cor/ícone vêm de `Source/ui/BlockStyle.h`), presets.
- [ ] **TBX-411: Reverb por convolução** (IR de sala)

### TBX-409: Pitch, Harmonizer e Octaver
> **O Harmonizer sai do Timbrex (usuário, 2026-12-28; TBX-744).** O que está escrito sobre ele abaixo fica como histórico.
- **Modelo:** Opus (ADR), Sonnet (DSP e revisão), Haiku (CMake, ligação e UI) · **Papel:** software-architect → dsp-engineer → developer → code-reviewer (obrigatório: thread de áudio e dependência nova). O usuário aprova ouvindo.
- **Decisões do usuário (2026-12-17):**
  - Três blocos separados (Pitch, Harmonizer, Octaver), com intervalos fixos (cromáticos), sem tonalidade nem escala.
  - Latência: só a voz transposta atrasa. O seco passa sem atraso e `getLatencySamples()` continua 0, como num delay.
  - Algoritmo, escolhido ouvindo WAVs de comparação (Signalsmith com 21 e 43 ms, granular e PSOLA, numa guitarra sintetizada), depois que a medida mostrou que o Signalsmith com pouco atraso desafina as notas graves:
    - **Harmonizer:** PSOLA próprio, com o YIN do afinador.
    - **Pitch e Octaver:** Signalsmith Stretch 1.4.0 (MIT) com bloco de 43 ms. Dependência aprovada.
  - Detalhes, medidas e limites: `docs/decisions/ADR-006-pitch-shift.md`.
- **Parâmetros** (×2 instâncias; contagem de 159 para 187). Os nomes curtos cabem no rótulo do knob:
  - **Pitch** (`pitchN`): Shift (−24 a +24 semitons, padrão +12), Detune (±50 cents), Mix (`MixLaw.h`, 50%).
  - **Harmonizer** (`harmonizerN`): Voice 1 (+4), Level 1 (100%), Voice 2 (+7), Level 2 (50%), Mix (50%).
  - **Octaver** (`octaverN`): Down (voz −12, 50%), Up (voz +12, 0%), Dry (100%).
  - Os blocos são estéreo: a voz sai da média de L e R e entra igual nos dois canais; o seco fica intacto.
- **Aceite:**
  - [x] ADR-006 aprovado (usuário, 2026-12-17; dependência fixada por tag)
  - [x] Pitch, Harmonizer e Octaver na cadeia, com os parâmetros acima
  - [x] intervalos medidos a ±5 cents no Harmonizer. No Pitch e no Octaver, até 16 cents (limite do Stretch com 43 ms, aceito pelo usuário; ADR-006)
  - [x] acordes transpostos no Pitch e no Octaver. Espalham, como medido abaixo (ADR-006). No Harmonizer, acordes não são suportados
  - [x] seco sem atraso; latência da voz medida e anotada (43 ms no Pitch e no Octaver; 29 a 32 ms no Harmonizer); a latência informada ao host não muda
  - [x] tempo real: 0 alocações, CPU de pior caso anotada, sem estalo, sem NaN/Inf, de 22,05 a 192 kHz
  - [x] nível calibrado com tons harmônicos; presets antigos carregam sem mudança (tipos novos, nenhum id antigo mudou)
  - [x] testado pelo usuário no app e dado como feito (2026-12-17). Os painéis também foram vistos na galeria com o editor real
- **Fora do escopo:** harmonia diatônica (tonalidade e escala), Whammy e expressão (TBX-706), shimmer do reverb (o `PitchShifter` serve para ele depois), formantes.
- **Evidências:** (2026-12-17)
  - Código:
    - `Source/dsp/PitchShifter.*`: um Stretch mono por voz, bloco de 43 ms e intervalo de 1/4, semente fixa.
    - `Source/dsp/Harmonizer.*`: PSOLA. YIN a cada 5 ms com janela de 256 a 12 kHz (`YinDetector::prepare` ganhou o parâmetro de janela). Marcas ajustadas ao pico positivo da onda; grãos de 2 períodos com Hann; fonte lida em posição fracionária (Hermite).
    - Adaptadores em `Source/chain/BlockTypes.cpp`, estilo em `Source/ui/BlockStyle.h` (subtítulos Transposição, Harmonizador e Oitavador, na categoria Pitch).
    - CMake 3.24+, `/bigobj` no MSVC, créditos no README.
    - O contador de alocações saiu do `TestMain` para `Tests/AllocCounter.h`.
  - `TimbrexEffectsTestsD` (novo, 102 verificações), 48 kHz:
    - **Afinação (YIN, mediana):**
      - Harmonizer: −0,1 a +0,1 cents em 8 casos (82 a 330 Hz, −12 a +19).
      - Pitch: −7,8 a +15,7 cents (o pior é 82 Hz em +12).
    - **Acordes (tons harmônicos, +6):**
      - 110 + 139 Hz: 37% da energia nos harmônicos transpostos e 8% nos originais.
      - 220 + 277 Hz: 69% nos transpostos e 4% nos originais.
      - O seco teria 2 a 3% nos alvos.
    - **Latência da voz:** 2048 amostras (42,7 ms) no Pitch, com a voz chegando em 40,3 ms. No Harmonizer, 1375 informadas (28,6 ms), com a voz chegando em 31,6 ms a 196 Hz.
    - **Seco:** vozes em 0 e seco em 1 dão L e R bit a bit iguais à entrada.
    - **Nível da voz em relação à entrada** (7 notas de 82 a 440 Hz × 7 intervalos):
      - Pitch: −1,3 a +0,5 dB.
      - Harmonizer: −0,25 a +0,9 dB, igual em 10 fases de início da nota (antes do ajuste ao pico, −4,8 a +0,5 dB em +7).
    - **Sem estalo:** ao mudar intervalo, nível e seco.
    - **Troca de nota (196 → 247 Hz):** 150 ms depois, +7 a 0 cents (Harmonizer) e 3,8 cents (Pitch), sem salto de nível.
    - **Estabilidade:** 10 s de ruído a 0 dBFS com parâmetros aleatórios dão saída finita. 22,05 a 192 kHz com blocos de 1 a 4096 também.
    - **Alocações:** 0 em silêncio, tom, silêncio e ruído, a 22,05, 48 e 192 kHz, com blocos de 1 e 4096.
    - **CPU por bloco de 128:**

      | Bloco | Média | Pior caso |
      |---|---|---|
      | Pitch | 8 µs (0,3%) | 40 a 120 µs |
      | Octaver | 16 µs (0,6%) | 75 a 180 µs |
      | Harmonizer | 12 µs (0,45%) | 35 a 70 µs |
  - `TimbrexTests`:
    - 187 parâmetros; nomes no host ("Pitch 1: Shift", "Harmonizer 1: Voice 2", "Octaver 1: Down").
    - Os 3 blocos fazem efeito, informam latência 0 e passam limpos quando desligados.
    - 0 alocações nas 1.000 trocas de cadeia, com Shift e Voice 1 mudando durante o áudio.
  - `TimbrexUiGallery`: menu do ＋ com 15 tipos. Painéis de Pitch (3 knobs), Harmonizer (5) e Octaver (3) a 1280×800 e 960×600, sem sobreposição e sem rótulo cortado: `/tmp/timbrex-ui/painel-{pitch1,harmonizer1,octaver1}-{1280,960}.png`.
  - `ctest` 7/7.
  - Revisão do code-reviewer, sem bloqueantes. Saíram dela:
    - o ajuste das marcas ao pico (o nível variava até ~5 dB com a fase da nota);
    - o teste de acorde refeito (o anterior não distinguia transpor de nada fazer);
    - o contador de alocações no `EffectsTestsD`;
    - o teste de troca de nota;
    - `/bigobj` e CMake 3.24;
    - os créditos;
    - a proteção sem `prepare`;
    - o Pitch configurando só 1 Stretch.
  - Pendências:
    - Harmonizador com tonalidade (Key e escala): pedido do usuário, fica para o TBX-711.
    - O Stretch com 43 ms desafina até ~16 cents e espalha acordes graves. Se incomodar, a opção é bloco maior (86 ms: acordes de 28% para 70% nos harmônicos certos), com mais atraso.
    - Picos de CPU do Stretch alinhados entre instâncias, que podem pesar a 192 kHz (TBX-701).
    - O Harmonizer trata notas abaixo de 70 Hz como sem tom (Drop C, 7 cordas). Descer a 60 Hz custa ~4 ms de latência.
    - O cartão do Octaver mostra só "50%" (o nível do Down), o que fica ambíguo.
    - Windows e Linux só verificados pelo CI (FFT embutida, sem Accelerate).
    - O TBX-705 (oitavador polifônico) fica parcialmente coberto pelo Octaver: o usuário decide se fecha ou mantém para o caráter do POG.

### TBX-412: Delay: figura rítmica sempre valendo e ping-pong fora por enquanto
- **Modelo:** Sonnet · **Papel:** dsp-engineer (revisão obrigatória do code-reviewer)
- **Origem:** teste do usuário (2026-12-16) depois do TBX-407. Trocar a figura (Division) não muda o eco, porque hoje ela só vale com o Sync ligado. Com o ping-pong ligado o som fica alto demais e estoura (os testes automáticos mostram L e R equilibrados; a causa no app não foi encontrada).
- **Decisão:** o Time (ou o Tap) passa a ser a **batida** (semínima), e a figura vale sempre sobre ela: 1/4 = batida, dotted eighth = 3/4, 1/8 = 1/2, 1/8T = 1/3, 1/16 = 1/4 (as divisões que já existem). Ex.: Time 500 ms com dotted eighth → eco a cada 375 ms. Padrão da figura: **1/4**, para presets e sessões antigos não mudarem de tempo.
- **Aceite:**
  - [x] trocar a figura muda o eco na hora, sem estalo (teste com impulso em todas as divisões)
  - [x] o painel mostra o tempo real do eco (rodapé do delay: "Echo: 375 ms")
  - [x] ping-pong removido do delay e do painel (parâmetro `delayN.pingpong` sai; presets que o trazem carregam sem ele). O que se sabe do problema está no TBX-710
  - [x] botão Sync removido do delay (decisão do usuário, 2026-12-16): parâmetro `delayN.sync` sai e volta com o tempo global (TBX-506). Também saíram `tremoloN.sync` e `tremoloN.division`; o DSP do tremolo mantém o caminho de sync, testado
- **Evidências:** (2026-12-16)
  - Código:
    - `Delay::echoTimeMs` (eco = Time × fator da figura; acima de 1999 ms divide por 2 até caber; NaN vira 0), padrão da Division 1/4. `process()` não recebe mais bpm.
    - Rodapé "Echo: N ms" no painel do delay, por dois `ParameterAttachment` (time e division). O Tap só escreve o Time, que agora é a batida.
    - Contagem de parâmetros de 163 para 155.
  - `TimbrexEffectsTestsB`, impulso com feedback 0 e mix 1 a 48 kHz:
    - 480 ms em 1/4 = 23040 amostras, 500 em 1/8 pontuada = 18000 (375 ms), 480 em 1/8 = 11520, 500 em 1/8T = 8000, 400 em 1/16 = 4800, 480 em 1/2 = 46080, 480 em 1/1 = 92160.
    - Divide por 2 até caber: 1000 em 1/1 = 48000; 1500 em 1/1 e em 1/2 = 72000.
    - Trocar 1/4 → 1/8 pontuada no meio move o eco para 375 ms.
  - Preset antigo sem `division` e com `sync`/`pingpong` carrega com eco = Time. Os 5 presets de fábrica não trazem `division` e não mudam. `ctest` 6/6. Revisado pelo code-reviewer, sem bloqueantes; o NaN no `echoTimeMs` e o texto "Echo" vieram dessa revisão.
  - Pendências:
    - Presets e sessões salvos entre o TBX-407 e este trazem `division: 3` (1/8 pontuada, o padrão de então) e passam a ecoar a Time × 0,75. Corrigir à mão (Division 1/4) ou migrar pelo formato do preset, o que depende de decisão do usuário.
    - Trocar a figura com o eco tocando faz um glissando curto de tom, um "whoosh" de fita, porque o tempo é suavizado em 50 ms. Saltos grandes (1/16 → 1/1) ficam mais evidentes; se incomodar, usar rampa mais longa ou crossfade.
    - O cartão da cadeia mostra o Time (a batida), não o eco.
    - `BlockContext::bpm` continua preenchido pelo playhead sem nenhum bloco usar. O teste do bpm do host (`testHostBpm`, removido) volta no TBX-506.

### TBX-413: Reverb no modelo do Strymon blueSky
- **Modelo:** Sonnet · **Papel:** dsp-engineer + designer-ui (revisão obrigatória do code-reviewer)
- **Origem:** teste do usuário (2026-12-16) depois do TBX-408: ao trocar o tipo, os reverbs soam iguais (parece que só muda o tamanho) e todos são graves demais. O usuário quer os parâmetros do Strymon **blueSky** e um equalizador pequeno no reverb. Hoje os tipos usam o mesmo FDN e só mudam tempos de linha, decaimento e brilho.
- **Referência:** manual do Strymon blueSky (conferir antes de implementar). Pelo que se lembra do pedal: knobs **Decay, Pre-Delay, Mix, Low Damp, High Damp**; chave **Type** (Spring, Plate, Room); chave **Mod** (Normal, Mod, Shimmer).
- **Decisões:**
  - Tipos: **Room, Hall, Plate e Spring**. O Hall fica (decisão do usuário), e o Spring entra.
  - Low Damp e High Damp são o equalizador: tiram grave e agudo da cauda. Padrões menos graves que hoje.
  - Os ids continuam (`reverbN.size` aparece como "Decay", `reverbN.damping` como "High Damp"); `low damp` e `mod` entram como parâmetros novos. O preset não muda de formato.
  - Shimmer só depois do pitch shifter (TBX-409); agora Mod com Normal e Mod.
- **Aceite:**
  - [x] cada tipo com caráter próprio, não só tamanho: **Room** com reflexões iniciais curtas e densas; **Hall** grande, com ataque mais lento e cauda longa; **Plate** denso desde o início, brilhante, sem reflexões iniciais; **Spring** com a dispersão de mola ("boing", chirp). Comprovar com medidas (reflexões iniciais, densidade de eco no tempo, espectro e decaimento por banda) e não só pelo RT60.
  - [x] Low Damp e High Damp atuando na cauda (medido por banda) e padrões que tirem o excesso de grave
  - [x] Mod (Normal, Mod) com modulação audível e sem desafinar
  - [x] lei do Mix (`MixLaw.h`), L e R separados, normalização do nível e testes de estalo continuam valendo
  - [x] presets de fábrica revistos para os tipos e padrões novos, soando perto do que eram
- **Evidências:** (2026-12-16)
  - Referência: manual do blueSky (strymon.net). Knobs Decay, Pre-Delay, Mix, Low Damp, High Damp; chave Mod Normal/Mod/Shimmer. O High do pedal vai de escuro a brilhante; aqui o High Damp mantém o sentido do `damping` (mais = mais escuro), como o Low Damp.
  - Código (`Source/dsp/FdnReverb.*`, mesma classe):
    - Room: 12 reflexões de 2 a 25 ms lidas do pré-delay.
    - Hall: 12 reflexões de 8 a 90 ms, que crescem até ~45 ms; cauda mais escura.
    - Plate: 8 all-pass curtos que vão direto ao wet, e laço quase sem passa-baixas.
    - Spring: 4 linhas (2 molas por lado) com 100 all-pass esticados por linha no laço. A dispersão vai até 3 kHz, com coeficiente negativo: os agudos chegam antes e os graves depois, como na onda de flexão de uma mola.
    - Low Damp: prateleira de 1ª ordem (250 Hz) no laço; RT dos graves = RT dos médios × 0,2^LowDamp. Na mola, a prateleira conta a volta mais lenta dos graves.
    - Saída depois dos filtros do laço: o High Damp vale já na 1ª reflexão.
    - Normalização: média numérica (40 frequências) do modelo de energia na banda da guitarra (100 Hz a 3 kHz), incluindo a perda da interpolação linear, sem ajuste empírico.
    - Depois de limpar (troca de tipo, mix 0) a entrada volta em rampa de 15 ms.
    - Bloco: `lowdamp` (padrão 0,5) e `mod` (Normal/Mod) novos. `size` aparece como "Decay" e `damping` como "High Damp" (padrão 0,4 → 0,3). "Spring" entra no fim do Type, e os índices antigos não mudam. Contagem de parâmetros de 155 para 159.
  - `TimbrexEffectsTestsC`, padrões, impulso, mix 100%:

    | Tipo | 1ª chegada | Reflexões em 30 ms | Densidade 0-20 ms | Pico do envelope | RT60 0,7-2 kHz | Agudos/médios | Graves chegam depois dos agudos |
    |---|---|---|---|---|---|---|---|
    | Room | 1,9 ms | 18 | 0,07 | 0 ms | 0,59 s | 3,6 dB | 0,4 ms |
    | Hall | 8,3 ms | 4 | 0,03 | 90 ms | 2,13 s | 2,9 dB | 1,2 ms |
    | Plate | 0 ms | (contínua) | 0,91 | 15 ms | 1,50 s | 7,5 dB | 0,9 ms |
    | Spring | 33 ms | (contínua) | 0,77 | 35 ms | 1,15 s | -2,5 dB | 21,1 ms |

    Antes, todos chegavam entre 22 e 48 ms, com densidade 0,06 a 0,23 e brilho de 4,8 a 5,8 dB.
  - Low Damp 0 → 1, RT60 de 80-250 Hz: Room 0,69 → 0,33 s, Hall 2,65 → 1,11, Plate 1,53 → 0,53, Spring 1,70 → 0,94. Os médios mudam menos de 15%, e com Low Damp 1 os graves terminam antes dos médios em todos os tipos. Nos padrões (Hall), os graves duram 1,66 s contra 2,13 s dos médios; antes duravam mais que os médios.
  - Mod, seno de 1 kHz: o espectro espalha 7,4 a 30 dB mais que no Normal (de 3% a 34% da energia fora de ±2 Hz), com mais de 90% da energia a ±10 cents e centro a menos de 1 Hz (1,5 cents).
  - Nível medido com sinal de guitarra (ruído de 100 Hz a 3 kHz): wet/entrada de -0,47 a +0,49 dB em 4 tipos × 5 Decay × 3 High Damp × 3 Low Damp × Normal/Mod (tolerância ±1,1). No mix 50%, de -0,18 a -0,04 dB.
    - A primeira versão calibrava em ruído branco e, com guitarra, o efeito saía 2 a 9 dB mais alto e diferente por tipo (Spring +7,7 dB, Plate +3 dB nos padrões). Isso apareceu no teste do usuário ("10% de mix encobre a guitarra").
  - Sem estalo: Low Damp, Mod, trocas para e de Spring, e Decay com Mod em todos os mix iniciais. A troca Plate → Spring dava 0,0126 antes da rampa de entrada e agora dá 0,0046.
  - CPU por bloco de 128 amostras a 48 kHz: Room, Hall e Plate ~5 µs (0,2%); Spring 46 µs (1,7%).
  - Presets de fábrica continuam Room. O High Damp de cada um foi convertido para o mesmo corte do laço antigo (0,5 → 0,38; 0,35 → 0,22; 0,6 → 0,5; 0,45 → 0,32) e ganharam `lowdamp` 0,4.
  - UI: painel genérico, visto no `TimbrexUiGallery` (`/tmp/timbrex-ui/editor-reverb.png`, editor real): 5 knobs na ordem do pedal, Type e Mod no rodapé. Não abri o app interativo. `ctest` 6/6.
  - Revisão do code-reviewer, sem bloqueantes. Vieram dela:
    - Direção do chirp da mola: estava invertida (os agudos chegavam depois) e o teste media o que o código fazia. Agora o coeficiente é negativo e o teste mede a chegada por banda.
    - Teste de reflexões "densas" da Room.
    - Textos: o Hall não é "escuro" (o brilho é parecido com o da Room) e o ajuste de nível era empírico (saiu com a calibração na banda da guitarra).
    - A revisão também rodou uma sonda própria a 22,05, 44,1, 96 e 192 kHz, com blocos de 1 a 480 amostras: nível de -0,43 a +0,82 dB, sem NaN/Inf.
  - Pendências:
    - Sessões e presets de usuário salvos entre o TBX-408 e este mudam de som sem migração. O `damping` tem outro mapa de corte e agora vale já na 1ª reflexão (padrão de 0,4 para 0,3), e quem não tem `lowdamp` carrega com 0,5 (menos grave). Os presets de fábrica foram convertidos à mão. Migrar pela `version` do formato depende de decisão do usuário.
    - No ouvido (usuário, 2026-12-16) o reverb ainda soa estranho: "todos parecem o mesmo algoritmo", sombrio e grave. O volume foi corrigido aqui; o algoritmo vai para o TBX-415 (algoritmos de referência). Também foi notado só por medida: a Spring não tem som direto nem reflexão antes da 1ª chegada (33 ms no Decay 0,5), e o Hall tem brilho parecido com o da Room.
    - Margens apertadas: o Mod do Hall fica com 91,7% da energia a ±10 cents (mínimo 90%). Os testes são determinísticos.
    - Shimmer (TBX-409) e o card da cadeia mostrando o tipo ("Hall · 18%", como no mockup) ficam para depois.

### TBX-414: Rotary (caixa Leslie)
- **Modelo:** Sonnet · **Papel:** dsp-engineer
- **Origem:** pedido do usuário (2026-12-16), junto do tempo global (TBX-506).
- **Aceite:** efeito rotary com velocidade lenta e rápida e transição entre elas; pode seguir o tempo global. Critérios mínimos do M4 (abaixo).
- **Evidências (2026-12-22):**
  - **Implementado:** `Source/dsp/Rotary.*`, bloco `rotary` estéreo (categoria Modulation, "Rotating speaker"), com Speed (Slow/Fast), Balance (tambor x corneta) e Mix (padrão 100%), versionHint 3. `kPoolSize` 52 → 54. Sem Drive e sem tempo global (TBX-506, ainda não existe).
  - **Modelo e fontes:** Smith, Serafin, Abel e Berners (DAFx 2002): rotor como fonte girando num círculo, atraso interpolado (Hermite) pela distância a cada microfone, diretividade. Pekonen, Pihlajamäki e Välimäki (DAFx 2011): crossover de 4ª ordem em 800 Hz e um modulador por rotor. Constantes de inércia e geometria do setBfree (`whirl.c`, GPL-2+; só os números, código próprio). Velocidades do Leslie 147 (HammondWiki): corneta 0,8 / 6,67 Hz, tambor 0,67 / 5,7 Hz.
  - **Medidas** (iguais nas quatro taxas): velocidades a 2%; inércia (constante de tempo) 0,16 / 0,32 s na corneta e 4,1 / 1,4 s no tambor (subida/descida), a 3%; Doppler de ~2,4% de frequência (~±42 cents no Fast), batendo com a geometria; AM de 14,5 dB na corneta e 6,1 dB no tambor; crossover −47/−49 dB fora da banda; estéreo com correlação 0,02; Mix 0 = entrada exata; troca de Speed, Balance e Mix sem estalo; 0 alocações. CPU 2,7 µs por bloco (0,1% a 48 kHz). Latência 0. Um bug achado pelos testes de taxa (a velocidade em float travava antes do alvo a 192 kHz) foi corrigido para double. `ctest` 7/7.
  - **Revisão (code-reviewer), 2026-12-22:** sem bloqueador de tempo real. Corrigido (2026-12-22, teste de bloco que falhava antes): o Speed só chegava ao DSP depois do reset, então um preset ou sessão em Fast abre com os rotores em Slow (o tambor leva ~12 s para acelerar), e o mesmo ao religar o bloco depois de mudar o Speed com ele desligado. Registrar: blocos mono depois do Rotary (Gate, Amp, Cab) juntam L e R e o efeito vira phasing (use o Rotary depois do Cab); o pico pode passar de 0 dBFS dentro da cadeia (+4,5 dB com a corneta virada para o microfone); o filtro girante tem corte um pouco diferente por taxa acima de ~8 kHz.
  - **Aprovado de ouvido pelo usuário (2026-12-23).** Se um dia for ajustar: o Doppler do tambor nos graves (`drumRadius`), a largura do estéreo (`micHalfAngle`; em mono pode soar com phasing), a pulsação da corneta (sem as reflexões da caixa) e a subida lenta do tambor (~12 s até 95%, fiel ao setBfree; `drumAccSeconds`).

### TBX-415: Reverb sobre algoritmos de referência
- **Modelo:** Opus (ADR), Sonnet (DSP, calibração, testes e revisão), Haiku (código de terceiros, bloco, painel e presets) · **Papel:** software-architect → devops-engineer → dsp-engineer → developer → code-reviewer. O usuário aprova cada tipo ouvindo.
- **Origem:** teste do usuário (2026-12-16) depois do TBX-413. O reverb ainda soa estranho, "como se todos fossem o mesmo algoritmo", sombrio e grave, e com 10% de mix encobre a guitarra.
  - O volume foi corrigido no TBX-413: a calibração era em ruído branco e a guitarra saía 2 a 9 dB mais alta.
  - O resto é do algoritmo próprio: Room, Hall e Plate só diferem nos primeiros ~100 ms, e a cauda é a mesma FDN de 8 linhas com um passa-baixas por volta. Os testes do TBX-413 passam, mas medem coerência interna, não qualidade de som.
- **Ideia:** trocar o algoritmo próprio por algoritmos conhecidos, um por tipo, mantendo a interface do blueSky (Decay, Pre-Delay, Mix, Low Damp, High Damp, Type, Mod), os ids de parâmetro e a lei do Mix.
- **Algoritmos e implementações open source conhecidos.** A licença precisa ser compatível com AGPL-3: MIT, BSD, domínio público, GPL-3 e GPL-2 "ou posterior" servem; GPL-2 "somente" não serve.

  | Nome | Autor | Tipo de algoritmo | Licença |
  |---|---|---|---|
  | Freeverb | Jezar | Schroeder/Moorer: 8 combs + 4 all-pass. É o `juce::Reverb`; básico, metálico. | Domínio público |
  | Plate de Dattorro (artigo "Effect Design Part 1", JAES 1997) | Jon Dattorro | Tanque em "8" com all-pass modulados. Referência clássica de plate, livre para implementar a partir do artigo. | Artigo |
  | CloudSeed / CloudSeedCore | Valdemar Erlingsson | Algorítmico (multitap, difusores, linhas com modulação), muito bem avaliado. | MIT (confirmado nos dois; o núcleo está em `GhostNoteAudio/CloudSeedCore` e pede crédito) |
  | Dragonfly Reverb | Michael Willis | Hall, Room, Plate e Early Reflections, sobre algoritmos do Freeverb3 | GPL-3 (confirmado) |
  | Freeverb3 | Teru Kamogashira | Biblioteca com vários algoritmos: progenitor2 (estilo Lexicon/Griesinger), zrev2 (FDN), strev (Dattorro), nrev (CCRMA) | GPL-2 ou posterior (confirmado no cabeçalho, na cópia do Dragonfly) |
  | Reverbs dos módulos Clouds, Rings e Elements | Mutable Instruments (Émilie Gillet) | Laço de all-pass no estilo Griesinger, compacto e bom | MIT no código dos módulos STM32, como o Clouds (confirmado no cabeçalho do reverb); o código AVR é GPL-3 |
  | Plateau | Valley Audio, VCV Rack | Dattorro modificado | GPL-3 ou posterior (confirmado no LICENSE.md) |
  | zita-rev1 | Fons Adriaensen | FDN de 8 linhas bem afinada; há porte no Faust (`re.zita_rev1`) | No Faust, LGPL com exceção que libera o código gerado (confirmado no `reverbs.lib`) |
  | `reverbs.lib` do Faust | Faust | `dattorro_rev`, `jpverb` e `greyhole` (Julian Parker), `zita_rev1`, `freeverb` | Confirmado no `reverbs.lib`: `dattorro_rev` STK-4.3 (tipo MIT); `jpverb`, `greyhole` e `valhallaSupermassive` MIT; `zita_rev1` LGPL com exceção; `vital_rev` e `kb_rom_rev1` GPL-3 (servem); `springreverb` sem licença declarada (conferir) |
  | Galactic, Verbity, kCathedral e outros | airwindows (Chris Johnson) | Dezenas de reverbs pequenos e bem cuidados | MIT (confirmado) |
  | Reverb 1, Reverb 2, Nimbus (porte do Clouds) e Spring Reverb (do ChowDSP) | Surge XT | Efeitos do sintetizador | GPL-3 (confirmado) |
  | Spring Reverb | ChowDSP (Jatin Chowdhury), BYOD | Modelo de mola com dispersão | GPL-3 (confirmado) |
  | JCRev, NRev, PRCRev | STK (CCRMA) | Clássicos de Schroeder/Chowning | Tipo MIT (confirmado) |
  | "Let's Write a Reverb" (ADC 2021) | Signalsmith (Geraint Luff) | Guia prático de FDN com difusão multicanal (Hadamard/Householder) | Sem licença no repositório: só como referência de ideia, sem copiar código |
  | Artigos de mola: "Parametric spring reverberation effect" (JAES 2010) e trabalhos de Bilbao e Parker | Välimäki, Parker e Abel; Bilbao e Parker | Dispersão de mola | Artigo |

- **Rodada de audição (2026-12-17):** guitarra sintetizada passando pelo reverb atual e por 7 candidatos, com nível igual e RT60 igual dentro de cada tipo. Os WAVs ficaram em `/tmp/timbrex-tbx415-audicao/`, e as medidas de cada candidato (RT60 por banda, CPU, memória, alocação ao mudar parâmetros) estão nos relatórios da sessão, resumidos abaixo.
- **Decisões do usuário (2026-12-17):** "aceito qualquer tipo de código, o software é open source" (GPL-3 serve; é compatível com a AGPL-3). Os controles podem mudar conforme o tipo.

  | Tipo | Base | Licença | Origem medida |
  |---|---|---|---|
  | Room | Dragonfly Room: Freeverb3 `progenitor2` + `earlyref` | GPL-3 (Freeverb3: GPL-2 ou posterior) | michaelwillis/dragonfly-reverb `faf0322` |
  | Hall | Dragonfly Hall: Freeverb3 `zrev2` + `earlyref` | GPL-3 | o mesmo |
  | Plate | Dattorro do Plateau | GPL-3 ou posterior | ValleyAudio/ValleyRackFree `86f02e4` (com 3 correções de taxa de amostragem) |
  | Spring | Spring Reverb do ChowDSP (BYOD) | GPL-3; o `chowdsp_utils` é GPL-3 e BSD-3 por módulo | Chowdhury-DSP/BYOD `1cf22b6` e chowdsp_utils `34db5bd` |
  | **Cloud** (tipo novo; absorve o TBX-704) | CloudSeedCore | MIT | GhostNoteAudio/CloudSeedCore `deb21de` |

- **Um bloco por tipo** (decisão do usuário, 2026-12-18): Room, Hall, Plate, Spring e Cloud são pedais próprios, cada um com nome e só os parâmetros que usa, na categoria Reverberação. O bloco `reverb` com seletor de tipo sai. Os ids de parâmetro dentro de cada bloco são os do reverb antigo. Detalhes no ADR-007.

  | Controle (id) | Room | Hall | Plate | Spring | Cloud |
  |---|---|---|---|---|---|
  | Decay (`size`) | RT60 | RT60 | RT60 | RT60 | RT60 |
  | Pre-Delay (`predelay`) | ✓ | ✓ | ✓ | — (mola não tem) | ✓ |
  | Mix (`mix`) | ✓ | ✓ | ✓ | ✓ | ✓ |
  | Low Damp (`lowdamp`) | corte de graves na entrada | RT60 dos graves | corte de graves no tanque | — | prateleira de graves na cauda |
  | High Damp (`damping`) | amortecimento | RT60 dos agudos | corte de agudos no tanque | amortecimento da mola | prateleira de agudos na cauda |
  | Mod (`mod`: Normal ou Mod) | spin e wander | spin e LFO | modulação do tanque | — | modulação das linhas |
  | **Spin** (`spin`, novo) | — | — | — | dispersão (o "boing") | — |
  | **Diffusion** (`diffusion`, novo) | — | — | — | — | difusão da cauda |

  - Decay de 0 a 1 vira uma faixa de RT60 por tipo, por tabela calibrada com impulso. Nem o Freeverb3 nem o CloudSeed entregam o RT60 pedido: o CloudSeed sai ~1,7× mais longo, e o Dragonfly Room precisou de "decay" 0,37 para 0,8 s.
  - As faixas de Room, Hall, Plate e Spring são as do TBX-413, para os presets não mudarem de tamanho. Cloud fica com faixa própria e longa (ex.: 2 a 20 s), calibrada ouvindo.
  - Parâmetros: 187 → 239 (5 blocos × 2 instâncias). O formato do preset sobe para a versão 2: `migrateV1toV2` troca `reverbN` de tipo t pelo bloco `<t>N`. A cadeia padrão troca `reverb1` por `room1`. A automação de `reverbN.*` em sessões antigas se perde.

- **Regras de tempo real (valem para todas as bases):**
  - Tudo o que aloca ou realoca fica fixo no `prepare`: tamanho da sala do Freeverb3, wander do Hall, tamanho das linhas do CloudSeed e escala de tempo do Dattorro.
  - O Pre-Delay é uma linha nossa, suavizada, antes do motor, com o pré-delay interno de cada base em 0. Resolve três problemas medidos: o `setPreDelay` do Freeverb3 aloca; as reflexões iniciais do Dragonfly não passam pelo pré-delay dele; e o pré-delay do CloudSeed salta sem crossfade.
  - O CloudSeed ganha 2 correções: buffers no heap pelo tamanho da taxa real, em vez de 64 MB fixos por instância, e `RandomBuffer` sem alocar ao mudar o Decay.
  - Cada bloco tem um motor só (não há troca de tipo no áudio). Com mix 0 o motor pára e é limpo; o `ClearBuffers` do CloudSeed custa 1 a 2 ms, então a limpeza é feita em fatias, nunca de uma vez num bloco.
  - `ScopedNoDenormals` no process (o Dattorro não se protege de denormais).

- **Passos:**
  1. [x] **ADR-007** (Opus, software-architect): as 5 bases, licenças, o que entra copiado (com as correções e a licença ao lado) e o que entra por `FetchContent` com commit fixo, as regras de tempo real acima, a memória por instância e um bloco por tipo. *Verifica:* o usuário aprova (aprovado em 2026-12-18).
  2. [x] **Código de terceiros** (Haiku, devops-engineer): feito no macOS em 2026-12-18. CI: Windows verde; no Linux falha só a `TimbrexUiGallery` (BadAtom), que já falhava no `main`.
     - `ThirdParty/` com o subconjunto do Freeverb3 que as duas salas usam. O `throw(std::bad_alloc)` dele não compila em C++20, então entra corrigido.
     - `ThirdParty/` também com o Dattorro do Plateau (com as 3 correções) e o CloudSeed (com as 2 correções).
     - Os 4 arquivos da mola do BYOD copiados; o `chowdsp_utils` por `FetchContent`, só os módulos usados.
     - Créditos no README.
     - *Verifica:* build limpo no macOS e no CI (Windows e Linux), e `ctest` verde.
     - Evidências (2026-12-18):
       - `ThirdParty/freeverb3`, `valley`, `cloudseed` e `byod-spring`, cada um com a licença e um `PATCHES.md`. O `chowdsp_utils` entra pelo tarball do commit `34db5bd`, com SHA256 fixo. O `FdnReverb` continua no ar até o passo 3.
       - Build Release no macOS sem erro e sem aviso do código de terceiros; `ctest` com 7 de 7 testes passando.
       - CloudSeed corrigido contra o original, partindo do mesmo programa completo: mesma saída dentro do arredondamento de `float` (diferença relativa de 1,5e-5 a 4,5e-5, de 44,1 a 192 kHz). No laço de áudio, mexendo em Decay, Mod, difusão e prateleiras, foram 0 alocações; o original fez de 2.016 a 8.652.
       - Achado para o passo 3: o CloudSeed precisa de todos os parâmetros definidos antes de tocar. Parâmetro nunca definido fica em 0 *já escalado*; com `LateDiffuseDelay` em 0 o atraso vira o tamanho do buffer e a cauda cresce (`ThirdParty/cloudseed/PATCHES.md`).
       - A mola do BYOD aceita estéreo (2 canais no registro SIMD), não só mono; o passo 3 decide se usa.
  3. [x] **`Source/dsp/Reverb.*`** (Sonnet, dsp-engineer):
     - Substitui o `FdnReverb`: a parte comum (pré-delay, lei do Mix, nível do wet) e um motor por base.
     - Nível calibrado com sinal de guitarra, por tipo e por Decay, e mix 0 bit a bit.
     - O `FdnReverb` sai do projeto (fica para o passo 5, junto com o `ReverbBlock` que o usa).
  4. [x] **Calibração** (Sonnet): tabelas de Decay → RT60 por tipo, nível do wet por tipo e por Decay, e faixas de Low e High Damp medidas por banda.
     - Evidências dos passos 3 e 4 (2026-12-18):
       - `Source/dsp/Reverb.*` (parte comum) e `ReverbEngines*.cpp` (um motor por base; Freeverb3 e mola em arquivos separados por causa de macros e do `using namespace juce`). O `FdnReverb` sai junto com o `ReverbBlock`, no passo 5.
       - `TimbrexReverbCalibration` (`Tests/ReverbCalibration.cpp`, fora do ctest; as medidas ficam em `Tests/ReverbMeasures.h`, as mesmas do teste) mede os motores e imprime as tabelas: Decay → RT60 dos médios por impulso; nível do wet com sinal de guitarra em 5 Decay × 3 High Damp × 3 Low Damp (ou Spin); e, no Cloud, a correção do RT60 pela difusão.
       - Desvios do plano: o mínimo da Room subiu de 0,3 para 0,4 s, porque as reflexões e a difusão do Dragonfly não deixam a cauda abaixo de ~0,36 s. No Mod do Cloud não vale o "90% a ±10 cents": o Normal, que é o da audição, já tem 78 a 87%. O teste exige que o Mod module mais (47%) sem mudar a altura média.
       - Achados corrigidos com patch (`PATCHES.md` de cada pasta):
         - O `mute()` do Freeverb3 deixava os filtros de saída das reflexões com estado.
         - O `reset()` do `chowdsp::DelayLine` não zerava as amostras, e a cauda da mola voltava ~0,2 s depois de um reset.
         - O RT60 da mola mudava com a taxa (1,2 a 2,1 s).
         - As linhas de reflexão da mola tinham 4 vezes a memória necessária.
         - O CloudSeed e a mola ganharam limpeza em partes.
       - Revisão (code-reviewer): nada bloqueante. Corrigidos:
         - A limpeza de uma vez da Spring levava de 600 a 1040 µs a 192 kHz e estourava o bloco de 128; agora limpa em 5 partes. Room e Hall limpam em 2 partes, e o pré-delay é uma parte separada.
         - A grade da difusão do Cloud não tinha o ponto padrão (0,8).
         - O teste de nível ganhou pontos fora da grade, outro ruído e blocos de 32.
         - Agora há teste de estalo com o mix voltando durante a limpeza e CPU a 192 kHz.
         - Faltavam `_u` em alguns literais com acento.
       - `EffectsTestsC` reescrito para o `Reverb`, com 154 verificações passando:
         - RT60 nos 5 tipos × Decay 0, 0,5 e 1, dentro de 8,4% (Spring no Decay 0,5 dá 1,68 s para 1,55; Plate no Decay 0 dá 0,55 s para 0,60). O Cloud também foi conferido com difusão 0 e 1. De 44,1 a 192 kHz fica dentro de 15%.
         - Nível de -0,19 a +0,37 dB (critério ±1,5) na grade, fora dela, com Mod, difusão e blocos de 32.
         - Mix 0 bit a bit, lei do Mix exata e pré-delay de 100 ms com erro de até 0,17 ms.
         - High e Low Damp encurtam o RT60 da banda em 35 a 88%; na Room, o Low Damp tira 8 dB de graves na entrada.
         - Mod sem desafinar: 96 a 99% da energia a ±10 cents.
         - L e R com correlação abaixo de 0,4 (a mola é mono).
         - Sem estalo ao mexer nos controles: maior passo de 0,0076 (critério 0,012).
         - Reset e mix 0 deixam silêncio exato.
         - Cloud no máximo por 2 min, a 48 e 192 kHz: estável, e a cauda cai de 73 a 86 dB em 60 s.
         - 0 alocações (`new`) a 22,05, 48 e 192 kHz, com blocos de 1 e 4096, inclusive com reset. A revisão conferiu também `malloc`: 0.
         - CPU média de 0,2% (Plate) a 1,8% (Cloud) do bloco de 128 a 48 kHz, e até 7,6% (Cloud) a 192 kHz.
         - Pior bloco a 192 kHz: 199 µs (Cloud, ao mudar o Decay). Limpando, o pior é 129 µs (Room), num orçamento de 667 µs.
       - Limites conhecidos:
         - No Cloud com difusão alta e Low Damp 0, os graves duram bem mais que os médios (os difusores ficam no laço).
         - O som do Cloud muda um pouco com blocos de host menores que 64.
         - A 22,05 kHz a Room sai ~20% mais curta e o Cloud ~11%.
  5. [x] **Blocos, preset e painel** (Haiku; designer-ui confere): feito no commit `a328593`.
     - 5 blocos (`room`, `hall`, `plate`, `spring`, `cloud`) no lugar do `ReverbBlock`, na categoria Reverberação (`BlockStyle`).
     - `migrateV1toV2` no `PresetFormat` (e no estado XML antigo), com teste que lê preset v1 de cada tipo; cadeia padrão com `room1`.
     - Quadros da galeria dos 5 blocos, a 1280 e 960.
  6. [x] **Testes** (Sonnet; `EffectsTestsC` reescrito):
     - RT60 por tipo em 3 valores de Decay (±15% da tabela).
     - Low e High Damp medidos por banda onde existem, e Mod sem desafinar.
     - Nível do wet ±1,5 dB com sinal de guitarra, L e R decorrelacionados (menos na mola, que é mono), e mix 0 bit a bit.
     - Sem estalo ao mexer em cada controle.
     - 0 alocações (`AllocCounter`), de 22,05 a 192 kHz, com blocos de 1 a 4096.
     - CPU média e de pior caso, incluindo a limpeza com mix 0, e memória por instância.
     - O teste da cadeia fixa no `TestMain` passa a usar o `Reverb`.
     - Cloud (aceite do TBX-704): no Decay máximo e na difusão máxima, 2 minutos de ruído e depois silêncio. A saída fica finita, sem crescer, e a cauda decai até sumir. Repetir com Mod ligado e a 192 kHz.
  7. [x] **Presets** (Haiku), feito no commit `a328593`: regravar os presets de fábrica com reverb (`ambiente`, `limpo`, `crunch`, `solo`, `highgain`) na versão 2 e ajustá-los para soarem perto do que eram.
  8. [ ] **Revisão e ouvido** (ouvido aprovado em 2026-12-21; não há registro de revisão de código do passo 5): code-reviewer no diff inteiro; depois o usuário ouve cada tipo no app com guitarra, inclusive com mix baixo (10 a 20%), e aprova.

- **Riscos:**
  - Memória: o CloudSeed corrigido ocupa ~16 MB por instância a 48 kHz e ~64 MB a 192 kHz; as 2 instâncias do Cloud existem no pool mesmo fora da cadeia.
  - Pico de CPU na limpeza do CloudSeed.
  - O código copiado precisa compilar no Windows e no Linux.
  - Presets e sessões com reverb mudam de som, como já aconteceu no TBX-408 e no TBX-413, e a automação antiga do reverb no DAW se perde.
  - A mola é mono e reduz a taxa por 2 internamente: a banda vai até ~12 kHz, com 2 ms de atraso no wet.

- **Aceite:**
  - [x] licença de cada código usado conferida no repositório e compatível com AGPL-3 (tabela acima e decisão do usuário)
  - [x] bases escolhidas ouvindo (rodada de audição de 2026-12-17)
  - [x] o usuário ouve e aprova cada tipo (Room, Hall, Plate, Spring, Cloud) com guitarra, inclusive o mix baixo (10-20%) sem encobrir a guitarra
  - [x] continuam valendo os testes do TBX-413: nível com sinal de guitarra, Low e High Damp por banda, Mod sem desafinar, sem estalo, L e R, mix 0 bit a bit e CPU
  - [x] cada tipo é um bloco próprio, com só os controles que usa; presets v1 com reverb abrem no bloco do tipo certo
  - [x] Cloud (vindo do TBX-704): reverb estéreo de cauda longa, difusa e modulada, com Mix, Decay, Pre-Delay e Diffusion; cauda verificada com impulso; estável no Decay máximo por 2 minutos; aprovado de ouvido com o Cloud do BigSky como referência
- **Evidências (2026-12-21):**
  - **Ouvido:** o usuário aprovou os 5 tipos com guitarra ("estão muito bons").
  - **Causa do "soar estranho" (usuário, 2026-12-21):** era o fone. Um plugue P3 (TRRS) na saída P2 (TRS) da interface; com o terra trocado, o fone toca a diferença entre L e R. O que é igual nos dois lados (a guitarra seca) quase some e o que é diferente (cauda do reverb, ecos) sobressai. Com o fone certo o problema não acontece mais. Parte das queixas que levaram ao TBX-413 e a este TBX-415 pode ter vindo daí.
  - **Testes:** `TimbrexEffectsTestsC` e `TimbrexTests` verdes.
    - Nível do wet com sinal de guitarra nos 5 tipos.
    - Low e High Damp medidos por banda. Mod sem desafinar (91 a 99% da energia a ±10 cents).
    - L e R decorrelacionados (|c| < 0,5). Mix 0 bit a bit. Sem estalo (passo máximo < 0,012). CPU média e de pior bloco.
    - Preset v1 com reverb abre no bloco do tipo certo (Hall, Spring e sem tipo viram `hall1`, `spring2` e `room1`), com parâmetros e bypass.
  - **Pendência:** não há registro de revisão de código do passo 5 (blocos, preset v2 e painel, commit `a328593`).

### TBX-416: Limitador de saída
- **Papel:** dsp-engineer
- **Origem:** teste do usuário (2026-12-18): o app soava muito mais baixo que os outros sons do computador e, ao subir o volume, estourava. Diagnóstico com a guitarra gravada (`TimbrexTests --record` e `--probe`):
  - O "estouro" vinha da entrada da interface (USB Audio CODEC), que saturava antes do app: pico parado em -3,7 dBFS com o amontoado típico de corte analógico. O usuário baixou o volume da guitarra e resolveu.
  - O "baixo" é o pico da guitarra 12 a 14 dB acima do volume médio: o pico bate em 0 dBFS antes de o som ficar alto (música no computador fica ~8 a 10 dB). Nada na saída segurava os picos.
- **Feito:** `OutputLimiter` depois do volume de saída, teto -1 dBFS, ligado por padrão. Dois modos, escolhidos no menu Configurações -> Limitador de saída: com antecipação (~1 ms de latência, mais transparente) e sem latência (distorce um pouco no pico). Ligado/modo ficam nas preferências do app (fora do preset e do estado do host), sem automação.
- **Aceite:**
  - [x] os dois modos seguram o pico em -1 dBFS (seno +6 dBFS com picos +12 dBFS, 44,1/48/192 kHz); abaixo do teto o sinal passa intacto; ligar, desligar e trocar o modo sem estalo; latência informada ao host
  - [x] carregar preset não muda o limitador; o ajuste volta ao reabrir o app
  - [x] **o usuário testa com guitarra** (aprovado em 2026-12-21): volume de saída em ~+10/+12 dB soa alto como os outros sons do computador, sem estalo nem distorção audível; comparar os dois modos
  - [x] se +12 dB não bastar com a guitarra mais baixa, avaliar subir o máximo do volume de saída para +24 dB (não foi preciso: o usuário aprovou com o máximo de +12 dB)
- **Evidências:**
  - `ctest` 7/7 (`TimbrexEffectsTestsA`: `testOutputLimiter`; `TimbrexTests`: `testOutputLimiter` no processor). Revisão de código da thread de áudio sem bloqueador; corrigidos o Inf que travaria o modo sem latência, a ordem dos parâmetros (no fim) e automação desligada.
  - Gravação do usuário pelo preset `estouro`, limitador ligado: volume +4,6 dB -> pico -1,0 dBFS, RMS -14,6 dBFS; +8 dB -> RMS -11,8; +12 dB -> RMS -9,9 dBFS (nível de música no computador).

### TBX-417: EQ e Gain de entrada no Amp; Low Cut, High Cut e Volume no Gabinete
- **Papel:** dsp-engineer + designer-ui · code-reviewer obrigatório (thread de áudio)
- **Origem:** pedido do usuário (2026-12-21), antes do próximo pedal. Proposta de viabilidade aprovada com requisitos adicionais (os do aceite abaixo).
- **Decisões:**
  - **Amp:** Gain (entrada, antes da captura) → NAM → Normalize → Bass, Middle, Treble, Presence → Output. O EQ é genérico, não um tone stack: em 0 dB não mexe no som da captura. O id `gain` segue sendo o ganho de saída, só com o nome "Output"; o Gain de entrada é o parâmetro novo `input`.
  - **Gabinete:** IR → Low Cut → High Cut → Volume (o id `gain` com o nome "Volume").
  - **Faixas iniciais** (calibrar ouvindo): Gain −12 a +12 dB. Bass low shelf 120 Hz (Q 0,71), Middle peaking 650 Hz (Q 0,7), Treble peaking 2,8 kHz (Q 0,7), Presence high shelf 5,5 kHz (Q 0,71), todos ±12 dB. Low Cut Off e 20 a 500 Hz; High Cut 1 a 20 kHz e Off; 12 dB/oct, knob em escala logarítmica.
  - Parâmetros novos com `versionHint` 3; os antigos não mudam. O formato do preset não muda: o que o preset não tem carrega no padrão neutro.
  - Sem captura (ou sem IR) o bloco continua passando o sinal intacto.
  - O app não tem "duplicar bloco"; o que existe é adicionar outra instância, que começa neutra.
- **Aceite:**
  - [x] presets, sessões e estados antigos soam bit a bit iguais
  - [x] EQ todo em 0 dB e cortes em Off: saída = entrada, bit a bit, inclusive depois de mexer e voltar
  - [x] peaking: ganho no centro = configurado (±0,5 dB); shelf: metade do ganho (em dB) na frequência de transição e o ganho cheio no platô; cortes: −3 dB na frequência escolhida e 12 dB/oct
  - [x] Gain atua antes da captura (igual a subir a entrada) e Output depois; os dois são independentes
  - [x] sem estalo ao girar, ao entrar e sair do neutro e do Off, em automação rápida e ao carregar ou remover captura/IR (ver a ressalva nas Evidências)
  - [x] sem NaN/Inf com parâmetros extremos e entrada a 0 dBFS, recuperando de NaN na entrada, sem depender do limitador de saída
  - [x] nenhuma alocação, trava ou I/O na thread de áudio
  - [x] 44,1, 48, 96 e 192 kHz; blocos de 1 a 2048 amostras; as duas instâncias de cada bloco
  - [x] bloco novo começa neutro; trocar a captura ou a IR mantém os ajustes; o preset restaura os valores; desfazer e refazer; automação VST3/AU pelo id (ids e versionHint testados; host real não testado)
  - [x] CPU medida, não estimada
  - [x] painéis conferidos rodando na janela mínima, contra o `docs/DESIGN.md` (Amp a 960×600 com rolagem: decisão do usuário, 2026-12-21)
  - [x] **o usuário aprova no ouvido** as frequências do EQ, a faixa do Gain e a inclinação dos cortes (2026-12-21)
- **Evidências (2026-12-21):**
  - **Código:**
    - `Source/dsp/AmpEq.*`: 4 biquads em forma direta I, em double. A TDF2 do `ParametricEq` estalava na rampa a 96 e 192 kHz.
    - `Source/dsp/CutFilter.*`: `StateVariableTPTFilter` com transição de 20 ms para o Off.
    - `AmpBlock` e `CabBlock` em `Source/chain/BlockTypes.cpp`.
    - Parâmetros novos (`input`, `bass`, `middle`, `treble`, `presence`, `lowcut`, `highcut`) com versionHint 3. O id `gain` virou "Output" no Amp e "Volume" no Gabinete.
  - **Testes:** `ctest` 7/7.
    - `TimbrexEffectsTestsA`: 195 checagens do TBX-417 a 44,1, 48, 96 e 192 kHz.
    - `TimbrexTests` (`testAmpCabTone`): 35 checagens, com `testParameters` em 263 parâmetros. O `testChainMatchesFixedChain` continua bit a bit.
    - Medidas a 48 kHz: Bass ±12 dB dá ±6,0 dB a 120 Hz e ±12 dB no platô. O Low Cut em 100 Hz dá −3,0 dB no corte e ~12 dB/oct. O Gain +6 dB fica a 1e-7 da entrada +6 dB, e o EQ do bloco a 1e-7 da captura neutra mais o EQ isolado.
  - **CPU medida** (DSP isolado, bloco de 128 a 48 kHz, mono): EQ do Amp 0,25 µs, Low Cut 0,50 µs, High Cut 0,51 µs (≤ 0,02% do bloco). A cadeia inteira não foi medida.
  - **Revisão (code-reviewer):** sem bloqueador de tempo real. Corrigido:
    - `hasModel()` lido uma vez por bloco.
    - High Cut entre 19.950 e 19.999 Hz aparecia como "20.0 kHz"; agora mostra "19.9 kHz".
    - Testes que faltavam: EQ depois da captura, Gain ≠ Output, saída igual com qualquer tamanho de bloco durante a rampa.
    - O último teste achou um estalo real no `CutFilter`: ao terminar de ir para o Off no meio de um trecho de 32 amostras, o resto do bloco voltava a sair filtrado (até ~46 ms com bloco de 2048), e depois o som pulava para o seco. Corrigido amostra a amostra.
  - **Ressalvas:**
    - Um NaN na entrada estraga o resto daquele bloco; o estado zera no fim do bloco.
    - Ao carregar ou remover a captura ou a IR, os controles novos entram e saem sem estalo, mas a troca do som da captura/IR para o seco continua abrupta (vem de antes desta tarefa).
  - **Interface:**
    - No app rodando: painel do Amp com captura a 1228×828, com os 6 knobs numa linha (Gain, Bass, Middle, Treble, Presence, Output).
    - Na galeria (offscreen): Amp e Gabinete a 1280×800 e a 960×600. O Gabinete fica com Low Cut todo à esquerda, High Cut todo à direita e Volume no centro.
    - A 960×600 o Amp segue a regra do TBX-311 (knob S com rolagem, como o EQ): todos alcançáveis, mas a 2ª linha fica escondida. O usuário decidiu manter a rolagem.
  - **Aprovado no ouvido pelo usuário** (2026-12-21), com as frequências e faixas iniciais.
  - **Pendência:** automação num host real.

Para cada um, o aceite mínimo é: teste com impulso e seno; sem NaN/Inf; sem estalo ao mexer nos parâmetros; CPU medida.

- **Evidências TBX-401/402/403 (DSP):** classes isoladas `Source/dsp/Drive.*`, `Compressor.*`, `ParametricEq.*` (adaptadores `Block` em `Source/chain/BlockTypes.cpp`). Testes em `Tests/EffectsTestsA.cpp` (`TimbrexEffectsTestsA`, passam no `ctest`). CPU por bloco de 128 a 48 kHz estéreo: Drive ~10 µs, Compressor ~1 µs, EQ ~2 µs (cada um < 0,5 % do bloco). Drive informa 6 amostras de latência. **Ligado na cadeia** (ids `<tipo>N.<param>`, `processBypassed` do Drive compensa a latência). **Falta:** UI (knobs/painéis), presets, bpm do host no `BlockContext` (Tremolo sync), EQ dentro do gabinete.

---

## M5: Controle ao vivo

- [ ] **TBX-501: MIDI learn** (clique direito no knob → "Aprender MIDI"). Sonnet.
- [ ] **TBX-502: Pedal de expressão** (mapeia CC para qualquer parâmetro, com faixa mín./máx.). Haiku.
- [x] **TBX-503: Preset Scenes** (quatro cenas por preset no lugar do A/B; proposta detalhada abaixo).
- [ ] **TBX-504: Modo palco** (tela simplificada, nome do preset e cenas em tamanho grande). Sonnet (designer-ui).
- [ ] **TBX-505: Looper** (gravar, sobrepor, desfazer camada). Sonnet.

### TBX-503: Preset Scenes
- **Papel:** software-architect + dsp-engineer + designer-ui · **Risco:** alto (formato de preset e thread de áudio): ADR-010 aprovado antes do código
- **Depende de:** TBX-730 (Preset Tails) · **Relacionado a:** TBX-501 (MIDI learn), TBX-504 (Modo palco), TBX-708 (caminhos paralelos), TBX-727 (Local Block Transition), ADR-004, ADR-005, ADR-008, ADR-009
- **Origem:** previsto no M5 e detalhado pelo usuário (2026-12-24): quatro cenas (A, B, C e D) sobre uma única cadeia, no lugar do A/B. Outra cadeia = outro preset.
- **Estado:** as dez regras foram aprovadas pelo usuário em 2026-12-24, e a primeira foi revista a pedido dele. O ADR-010 (`docs/decisions/ADR-010-cenas-do-preset.md`) foi aprovado no mesmo dia. **Concluída:** na `main` desde 2026-12-26 (PR #10) e validada pelo usuário em 2026-12-28.
- **Posição (aprovada):** depois da TBX-730 (Preset Tails) e antes da TBX-708 (caminhos paralelos). Usa as caudas da primeira, e a segunda também muda o formato do preset, então já nasce com cenas.
- **Hoje (código lido em 2026-12-24):**
  - O A/B são dois textos de preset em `PresetSession`, na janela do editor. Não vai para o arquivo nem para a sessão da DAW, e some ao fechar a janela. Cada troca recarrega o preset inteiro e apaga o desfazer.
  - Logo, nenhum arquivo ou sessão antiga guarda duas cadeias: não há o que migrar do A/B.
  - Bloco desligado já conta na latência e na estimativa de CPU, e não roda. Trocar de cena não muda a latência nem passa do pior caso já estimado.
  - O plugin não recebe MIDI (`NEEDS_MIDI_INPUT FALSE`).
- **Medido (acorde, cada parâmetro do padrão a um extremo de uma vez, 27 tipos, sem Amp e Cab):** 157 de 163 mudam sem estalo (até 1,2x o regime). A tratar ou explicar: `gate.threshold` 19x, `delay.time` 17x, `room.mix` 4,6x, `delay.division` 4,2x, `eq.b5gain` 2,7x e `hall.mix` 2,2x.
- **Arquitetura proposta:**
  - As cenas ficam no `TimbrexProcessor`: valores e liga/desliga por id de bloco. A cena atual vive nos parâmetros, como hoje; as outras, guardadas. Fechar a janela não perde nada.
  - A troca chega inteira à thread de áudio, no começo de um callback, sem alocar nem travar. A interface e o host são avisados depois. Aplicar parâmetro por parâmetro pela interface deixaria ouvir a cena pela metade.
  - Formato versão 4: `chain` continua com a cena atual, para versões antigas abrirem com o mesmo som, e ganha `scenes` e `scene`. Preset antigo abre com a cena A igual ao som de hoje, e as outras a seguem.
  - Memória: alguns KB por preset.
- **Fluxo pedido pelo usuário (2026-12-24):** o timbre nasce na A; B, C e D começam iguais a ela; editar uma cena só muda essa cena; a C começa igual à A mesmo depois de a B ser editada.
- **Regras** (aprovadas em 2026-12-24):

| Assunto | Recomendação | Alternativa |
|---|---|---|
| Cena ainda não editada | segue a A: soa igual a ela, inclusive quando a A muda. Na primeira edição copia a A e fica independente (ADR-010 §2) | cópia fixa da A, feita na criação do preset ou na primeira visita |
| Bloco acrescentado | mesmos valores em todas; ligado na cena atual (se for a A, também nas que a seguem), desligado nas outras | ligado em todas |
| Bloco removido | sai das quatro; desfazer devolve os ajustes das quatro | nenhuma |
| Modelo trocado | cada cena mantém o liga/desliga e o que tem o mesmo papel (`carriedParameters`); o resto no padrão | tudo no padrão |
| Reordenar | nada muda: os ajustes seguem o id do bloco | nenhuma |
| Captura e IR | compartilhadas; para dois amps, dois blocos Amp ligados em cenas diferentes | arquivo por cena, com carga e memória das quatro |
| Volume de saída e ganho de entrada | do preset, iguais nas quatro; o volume do solo vem do Output do Amp, do Volume do Cab ou de um Boost | Volume também por cena |
| Desfazer | vale nas quatro; volta para a cena em que a mudança foi feita. Trocar de cena não é um passo | histórico por cena |
| Ao abrir | a cena em que o preset foi salvo | sempre a A |
| Ponto de "modificado" | qualquer cena alterada acende; só trocar de cena, não | nenhuma |

- **Reset Scene** (pedido e aprovado pelo usuário em 2026-12-24; ADR-010 §9): clique direito, com confirmação e desfazer. B, C e D voltam a seguir a A; na A fica desativado; a cena selecionada não muda. `Copy` por cima de uma cena editada pede a mesma confirmação.
- **Automação da DAW** (opção 1 aprovada):

| Opção | O que acontece | Risco |
|---|---|---|
| 1. A automação manda no que se ouve e não altera a cena guardada (recomendada) | a cena só guarda o que foi mexido na interface; onde há automação, a DAW retoma no ponto seguinte | mudança feita pelos controles genéricos da DAW soa, mas não fica na cena |
| 2. Tudo o que mudar entra na cena, como hoje no preset | mais simples | tocar a música altera as cenas e acende o "modificado" |
| 3. Parâmetro automatizado fica fora das cenas | sem conflito | o plugin não tem como saber com segurança o que está automatizado |

  - Em Write, Touch ou Latch, a DAW pode gravar os valores da troca de cena como automação. A testar em DAW antes de fechar a regra.
  - Os ids dos parâmetros não mudam, então a automação que já existe continua no lugar.
- **Transição:** parâmetros pelas rampas que já existem e liga/desliga em 10 ms, com os 6 casos medidos tratados. Delay e reverb que mudam ou desligam terminam de soar com os ajustes de antes, cada um no seu lugar, com os limites do ADR-009 (4 caudas, 60 s, 85 %). Falta uma transição para vários efeitos na mesma cadeia sem a queda do som direto; ela resolve também a troca entre presets de mesma cadeia, deixada em aberto na TBX-730 (Preset Tails).
- **Interface (maquete: `docs/design/preset-scenes.html`):** quatro botões no lugar do A/B, com teclas 1 a 4 e clique direito para copiar uma cena para outra. O mesmo Save grava as quatro. A 960×600 a caixa do preset cede 68 px.
- **Etapas:** (1) troca no áudio e caudas; (2) dados, formato e desfazer; (3) interface e retirada do A/B. Escolher cena por MIDI e por um parâmetro `Scene` no host fica para a TBX-501 (MIDI learn).
- **O que se perde:** comparar duas cadeias diferentes na mesma janela. Passa a ser feito com dois presets.
- **Aceite:**
  - [x] ADR-010 aprovado, com as regras acima e a emenda do ADR-005 (versão 4)
  - [x] B, C e D soam como a A até serem editadas; o exemplo do usuário (editar a B, voltar à A, abrir a C igual à A) passa em teste; desfazer a primeira edição devolve a ligação
  - [x] Reset Scene e `Copy` com confirmação, desfazer e refazer, sem trocar a cena selecionada; nada muda ao cancelar
  - [x] cada cena guarda os seus ajustes ao ir e voltar, com a janela fechada, no arquivo e na sessão da DAW
  - [x] presets e sessões das versões 0 a 3 abrem com o mesmo som; nada é descartado sem aviso
  - [x] acrescentar, remover, trocar e reordenar seguem as regras nas quatro cenas, com desfazer e refazer
  - [x] troca de cena sem estalo (até 1,2x o regime), sem queda do som direto e sem cena pela metade, também com vários blocos ligando juntos
  - [x] caudas dentro dos limites; pior callback da troca medido em 48k/128 e 96k/64
  - [ ] automação já existente não muda; regra conferida em AU e VST3 numa DAW
  - [ ] interface conferida em 1280×800 e 960×600, com teclado e leitor de tela; `docs/DESIGN.md` atualizado
  - [x] nenhuma alocação nem trava na thread de áudio; aprovado de ouvido pelo usuário
- **Testes:** ida e volta do formato 4 e migração; edições ao acaso nas quatro cenas com desfazer; estalo e nível em cada par de cenas; 600 trocas com o áudio rodando, com ThreadSanitizer; galeria.
- **Evidências:** protótipo da troca no áudio (2026-12-24, fora da `develop`), com resultados no ADR-010. Transição escolhida pelo usuário, testada com a guitarra: 10 ms + ecos prontos (ADR-010 §7). Etapa 1 implementada em 2026-12-24 (`switchTo`), com commit autorizado pelo usuário antes do teste de ouvido. Etapa 2 (dados, formato versão 4 e desfazer) em 2026-12-24 e etapa 3 (interface e retirada do A/B) em 2026-12-25, as duas com commit autorizado antes dos testes do usuário.
- **Roteiro de testes:** o usuário validou a tarefa em 2026-12-28, sem detalhar os itens. Os que seguem abertos não têm resultado registrado:
  - [ ] cenas tocando: timbre na A, editar a B, a C soa como a A, salvar e reabrir o preset
  - [ ] presets de mesma cadeia com Delay ou Reverb diferentes, sem corte nem estalo
  - [ ] Threshold do Gate com uma nota soando, sem estalo
  - [ ] AU no GarageBand: a automação retoma depois da troca de cena; ver se a DAW grava a troca como automação (Read, Write, Touch e Latch, onde houver)
  - [ ] VST3 noutra DAW, com os mesmos passos
  - [x] leitor de tela (VoiceOver) nos botões e no menu de cena (usuário, 2026-12-30)
  - [x] CPU da troca num computador mais lento (usuário, 2026-12-30; sem os números)

### TBX-506: Global Tempo / Tap Tempo
- **Modelo:** Opus (arquitetura) + Sonnet · **Papel:** software-architect + dsp-engineer + designer-ui
- **Situação (2026-12-28): concluída, na `develop`.** As regras estão no ADR-012 (`docs/decisions/ADR-012-tempo-global.md`, aceito), com a comparação com outras pedaleiras, e a barra na maquete `docs/design/global-tempo.html` (opção B em 960 px).
- **Decidido pelo usuário (2026-12-28):** modo Preset como padrão, com Global disponível; Sync no Rotary, desligado, a validar tocando; início do ciclo na batida da DAW em outra tarefa (TBX-743); o Delay nunca reduz a figura escolhida (1/1 a 80 BPM são 3 s); tecla B para o Tap.
- **Origem:** pedido do usuário (2026-12-16), detalhado em 2026-12-28. No app não há de onde tirar o andamento; no plugin só o Dual Delay segue a DAW.
- **Objetivo:** um BPM do Timbrex, por Tap ou digitado, que os efeitos seguem quando o Sync de cada um está ligado. O BPM pode ficar ao trocar de preset (Global) ou vir de cada preset (Preset).
- **Depende de:** nada em aberto. TBX-412 (figuras do Delay), TBX-414 (Rotary), TBX-503 (cenas), TBX-703 (Dual Delay) e TBX-708 (caminhos paralelos) estão prontas. Convém começar depois do merge do PR #13, que mexe nos mesmos arquivos.
- **Depois dela:** TBX-743 (Beat Alignment); TBX-501 (MIDI learn) aciona o Tap; TBX-504 (Modo palco) pode mostrar o BPM.
- **Aceite:**
  - [x] ADR-012 aprovado, com as respostas do usuário às decisões em aberto
  - [x] BPM por Tap e digitado, na barra superior, no app e no plugin; entrada inválida não muda o andamento
  - [x] Global e Preset como no ADR; mudar de modo ou de fonte não muda o BPM que está soando
  - [x] prioridade da DAW, com valor ausente, inválido, que some e que muda; a interface diz quem está no comando
  - [x] Sync e figura no Delay, Dual Delay, Tremolo, Chorus, Flanger, Phaser e Rotary; com Sync desligado o som é idêntico ao de hoje. Wah automático fora, com o motivo no ADR
  - [x] mudar BPM, figura, preset ou cena não estala, e a cauda termina no tempo antigo
  - [x] toda figura no tempo exato de 20 a 999 BPM, sem redução; Delay e Dual Delay com 12 s
  - [x] presets e sessões existentes abrem com o mesmo som, em cada caso da tabela do ADR-012 §7, com dois ou mais Dual Delays e nos dois modos; IDs e ordem dos parâmetros atuais não mudam
  - [x] teste do BPM do host de volta (saiu na TBX-412), sem alocação nem trava no áudio, com ThreadSanitizer
  - [ ] conferido numa DAW (AU e VST3) e aprovado de ouvido pelo usuário: fica como limitação
- **Limitação:** o teste manual em DAW ainda não foi feito (decisão do usuário, 2026-12-28: não segura a conclusão). Um defeito encontrado depois vira tarefa de correção. O teste tocando também não foi feito; o Sync do Rotary era o que mais pedia ouvido.
- **Evidências (2026-12-28):**
  - **Som antigo:** 24 casos de presets até a versão 5, gravados antes da mudança (`Tests/tempo-v5.json`), idênticos nos modos Preset e Global. Exceções aceitas no ADR-012 §7.
  - **Testes:** `TimbrexTests --tempo` (BPM, Tap, modos, prioridade da DAW, valor inválido, sessão, cauda, figuras) e galeria (barra em 960, 1100 e 1280 px, painel, tecla B, Sync nos cinco efeitos). Suíte completa verde.
  - **ThreadSanitizer:** tempo, cenas e caminhos paralelos sem avisos.
  - **Revisão independente:** nenhum bloqueador; cinco defeitos achados, reproduzidos com teste e corrigidos (B dentro do campo, sessão antiga em Global, cauda informada do Delay, desfazer do Tap, dica do BPM recusado).

---

## M6: Distribuição

- [ ] **TBX-601: Ícone e identidade visual** (DESIGN.md §9). Sonnet (designer-ui).
- [ ] **TBX-602: Assinatura e notarização no macOS** (precisa de conta Apple Developer, que é paga: por último de tudo, decisão do usuário em 2026-12-24). Haiku.
- [ ] **TBX-603: Instalador para Windows** (Inno Setup). Haiku.
- [ ] **TBX-604: Release automática no GitHub ao criar tag** (publicar exige autorização; detalhada abaixo). Haiku.
- [ ] **TBX-605: README com GIF, prints e guia de uso.** Haiku.
- [ ] **TBX-606: (Opcional) Baixar capturas do TONE3000 dentro do app** (verificar API e termos; ADR antes). Opus.

### TBX-604: Release automática
- **Papel:** devops-engineer · **Relacionado a:** TBX-733 (Test Downloads), TBX-736 (Update Check), TBX-602 (Assinatura e notarização), TBX-603 (Instalador para Windows)
- **Solução (2026-12-26):** uma tag `vX.Y.Z` roda os mesmos testes da `main`, gera os pacotes e deixa a versão em **rascunho** no GitHub. Publicar é à mão, depois de testar os pacotes. Passo a passo no README, "Publicar uma versão".
- **Conferências antes de compilar:** a tag tem o formato certo, é a versão do CMake, tem notas no `CHANGELOG.md` (em inglês) e está na `main`.
- **Pacotes:** `timbrex-X.Y.Z-macOS-universal.zip` (Apple Silicon e Intel) e `timbrex-X.Y.Z-Windows-x64.zip`. A pré-release `testing` continua só com Apple Silicon, para o CI não dobrar de tempo.
- **Versão publicada não muda:** o fluxo recusa refazer uma já publicada. *Immutable releases* fica desligado; se for ligado, conferir antes o efeito na `testing`.
- **Aceite:**
  - [x] tag errada, fora da `main` ou sem notas para antes de compilar
  - [x] pacote do Mac universal, com os testes passando também na parte Intel (Rosetta)
  - [x] primeira tag de verdade: rascunho com as notas e os dois pacotes (0.2.0, 2026-12-28)
  - [ ] pacotes do rascunho testados no Mac e no Windows antes de publicar
  - [ ] o README passa a apontar para a versão publicada
- **Decisão do usuário (2026-12-28):** a primeira versão é a 0.2.0, com o Harmonizer; fica em rascunho até ele testar. Motivo do número: porque as builds de teste já saíram como 0.1.0 e não seriam avisadas de uma 0.1.0.
- **Evidências:** `actionlint` e `shellcheck` sem avisos; a conferência da tag foi testada com tags certas e erradas. O fluxo no GitHub só roda de verdade com a primeira tag.

---

## Fase 2: depois dos marcos

Tarefas criadas durante o uso do app. O número só identifica a tarefa; a ordem está na seção 2, no topo. Nos novos efeitos, manter os critérios de teste do M4, medir CPU e latência e documentar resultados antes de escolher bibliotecas ou aprovar dependências.

### TBX-701: Estudar o orçamento de processamento em tempo real
- **Aprovado pelo usuário (2026-12-21)** para começar antes do TBX-719 (Big Fuzz).
- **Papel:** software-architect + dsp-engineer
- **Base:** reutilizar o medidor de TBX-106, o benchmark de TBX-107 e os testes de estresse de TBX-203.
- **Estudo:** avaliar o tempo de processamento em relação ao prazo de cada callback (`amostras do bloco ÷ taxa de amostragem`). Comparar carga observada, picos, atrasos e estabilidade das medições com diferentes buffers, taxas, hosts e máquinas. Considerar custo de captura NAM, IR, parâmetros, canais, processos concorrentes do host e transições entre cadeias. Tratar memória e latência como métricas próprias quando forem relevantes.
- **Aceite:**
  - [x] comparar medição da cadeia real com estimativa do custo por bloco, inclusive para cadeias com mais de um amp. Propor como estimar o impacto antes da inserção e como recalibrar ao mudar a configuração de áudio
  - [x] propor margem de segurança e regras para avisar, confirmar ou impedir uma nova edição. Justificar os critérios com benchmarks e registrar hipóteses, limitações e resultados em um ADR para revisão
  - [x] definir onde medir e publicar telemetria com custo baixo, sem alocação, lock bloqueante ou I/O na thread de áudio
- **Evidências (2026-12-22):** estudo e proposta no **ADR-008** (`docs/decisions/ADR-008-orcamento-de-processamento.md`, aceito pelo usuário em 2026-12-23). `TimbrexTests --bench [seções] [captura.nam]` (`benchBudget`, fora do ctest) mede o `processBlock` inteiro nos 27 tipos, em 24 configurações (32 a 1024 amostras, 44,1 a 192 kHz), cadeias reais, troca de cadeia, memória e o callback real do CoreAudio. Máquina: Apple M5, 24 GB, macOS 26.6.1.
  - **Custo a 48 kHz/128 (prazo 2667 µs):** Amp NAM 87 a 160 µs (3 a 6%); Yellow 105 µs; ODC 72; Cruncher 68; Green, BB, Centauro e Rato 43 a 55; Cloud 51; os demais até 26 µs. Depois de um efeito estéreo, os pedais custam até 1,9×. A % do prazo não muda com o buffer e dobra com a taxa. Pitch, Harmonizer e Octaver processam em saltos (o Octaver sozinho, a 192 kHz/32, tem p99 de 130% do prazo).
  - **O teto atual de 2 por tipo não protege a CPU:** o pool inteiro ocupa 89% do prazo a 48 kHz/128, 171% a 96 kHz e 330% a 192 kHz. Memória do pool: 54 MB a 48 kHz e 208 MB a 192 kHz (2/3 são os dois Cloud).
  - **Estimativa:** soma por bloco acompanhando onde a cadeia fica estéreo erra de −10 a +3 pontos do prazo; cadeia medida + diferença da tabela, −6 a +4%. Os estouros começam com o p99 real em ~97% do prazo.
  - **Proposta:** medir cada bloco no callback real (dois relógios por bloco, atômicos) e usar a tabela do bench para os tipos que ainda não rodaram; regras sobre o pico estimado: abaixo de 70% faz, 70 a 85% faz e avisa, 85 a 100% pede confirmação, a partir de 100% recusa e mantém a cadeia em execução; automação, cena, preset, sessão e mudança de taxa/buffer nunca são bloqueados (só avisam). TBX-702: parâmetros de N instâncias por tipo declarados de antemão e cada bloco criado só quando entra na cadeia pela primeira vez.
  - **Decidido pelo usuário (2026-12-22):** 4 instâncias por tipo; blocos desligados contam na estimativa; faixas de 70/85/100% só avisam e perguntam, sem recusar, com trava opcional desligada. Detalhes no TBX-702.
  - Limites do estudo: só esta máquina, sem host de plugin; o callback real só a 48 kHz nos alto-falantes internos.
- **Situação (2026-12-22):** limite, regras e medidor aprovados pelo usuário no app. O Logic funcionou bem no uso dele, em outra máquina. **Aceite final do ADR-008 dado pelo usuário em 2026-12-23;** **os três testes abaixo no Logic foram feitos pelo usuário** (relatado em 2026-12-23). Era uma versão recente (com o medidor e o Cruncher no seletor). Roteiro no Logic:
  1. tocar uma cadeia pesada sem falhas, com o medidor à vista;
  2. gravar e tocar automação de um knob (ex.: Drive do Cruncher) e de um bloco da instância 3 ou 4;
  3. salvar, fechar e reabrir o projeto: a mesma cadeia, os mesmos valores e a automação no mesmo controle.

### TBX-702: Remover o teto fixo por tipo e exibir medidor de recursos
- **Aprovado pelo usuário (2026-12-21)**, inclusive a mudança de arquitetura (tirar o teto fixo de instâncias por tipo); o ADR é escrito junto com a implementação.
- **Papel:** software-architect + developer + designer-ui · **Depende de:** TBX-701 (Orçamento de CPU) e revisão do ADR-004
- **Objetivo:** permitir repetir blocos conforme o orçamento medido na máquina do usuário. Reutilizar a barra de status e tornar visível a folga disponível para a cadeia.
- **Aceite:**
  - [x] adicionar mais de duas instâncias de um mesmo tipo quando houver folga, incluindo amps e efeitos. Atualizar o medidor ao adicionar, remover, desligar ou alterar um bloco que afete a carga
  - [x] sinalizar quando a cadeia se aproxima do orçamento seguro. Aplicar a regra aprovada para operações que o ultrapassem e preservar a cadeia em execução se uma alteração for recusada
  - [x] revisar como o limite vigente sustenta os slots de automação do VST3/AU, a identidade dos blocos e os presets. Validar compatibilidade de sessões, automações e presets existentes, com migração quando necessária
  - [x] validar adição, remoção, presets e estabilidade em tempo real no standalone e no AU, com o Logic (usuário, 2026-12-23). O VST3 num host com interface não foi testado
- **Evidências (2026-12-22):**
  - **4 instâncias por tipo** (`kPoolSize` 112). O bloco nasce quando entra na cadeia pela primeira vez, preparado fora da thread de áudio. Memória do processor preparado: 54,2 → 3,3 MB (48k/128).
  - **Medição por bloco no callback real** (`ChainRunner::addLoad`, só atômicos; 13 ns por bloco) e estimativa do pico em `Source/chain/Budget.*`. Tipo novo precisa de uma linha na tabela de lá.
  - **Regra sobre o pico estimado** ao acrescentar, trocar de modelo e carregar captura ou IR: 70% avisa e 85% pede confirmação (a primeira versão recusava a partir de 100%; ver abaixo). Presets, sessão do host, automação, reordenar e desfazer só avisam.
  - **Tela:** medidor na barra de status; seletor com "1 of 4 in use" e os avisos de CPU; confirmação em faixa dentro da janela.
  - **Compatibilidade:** 335 → 665 parâmetros; os 335 ficam nos mesmos índices, as instâncias 3 e 4 entram no fim. Formato de preset e ids iguais.
  - **Testes:** `testPoolOnDemand`, `testLoadTelemetry`, `testBudgetRules`, `testBudgetUi`; 90 blocos criados com o áudio rodando, sem alocação no `processBlock`. `ctest` 7/7.
  - **Aprovado (usuário, 2026-12-22):** 4 instâncias por tipo.
  - **Revisão de código (2026-12-22), corrigida e com testes novos:** soltar uma captura no cartão fechava a pergunta de confirmação na hora; a pergunta valia mesmo depois de a cadeia mudar; "Load Anyway" não dizia o erro; o pico da tabela era inflado em taxa alta; trocar por uma captura do mesmo peso podia ser recusado; faltava mensagem no limite de 4.
  - **Regras de CPU aprovadas (usuário, 2026-12-22) e implementadas:** acima de 100 % o app pergunta com mais força, mas não recusa; trava opcional em Settings, desligada por padrão, que nunca barra preset, sessão, automação nem desfazer; blocos desligados contam na estimativa. Depois de um "sim", pergunta de novo se a carga subir mais de 5 pontos ou passar de 100 %.
  - **Medidor aprovado e implementado** (`Source/ui/panels/CpuMeter.*`, maquete em `docs/design/cpu-meter.html`): barra compacta e painel de detalhes, com Dropouts ou Late blocks, Reset e sugestão de buffer. Conferido em 960×600 a 75, 100, 150 e 200 %.
  - **Segunda revisão de código (2026-12-22), corrigida e com testes:** Tab não chegava a "Add Anyway", ao Reset nem aos controles do Block Selector (este desde o TBX-722); Espaço no medidor ligava ou desligava o bloco; a oscilação da medida repetia a pergunta; o "sim" valia para o outro lado do A/B.
  - **Trava sem contorno (pedido do usuário, 2026-12-22):** capturas cada vez um pouco mais pesadas passavam uma a uma, por uma folga de 20% no tempo medido. Agora cada rede NAM tem um custo fixo (por arquitetura, tamanho, taxa declarada, taxa do host e buffer) e a folga acabou. O custo passou a incluir a reamostragem, que faltava (`testCaptureCost`). Testes de regressão para isso e para o A/B, os dois conferidos falhando sem a proteção.
  - **Aprovado pelo usuário (2026-12-22):** medidor, painel de detalhes e avisos, no uso.
  - **Logic:** testado pelo usuário em outra máquina, funcionando bem no uso dele (2026-12-22). Era uma versão recente: mostrava o medidor e o Cruncher no seletor. A máquina não foi informada; cadeia pesada, automação e salvar e reabrir feitos pelo usuário (relatado em 2026-12-23, sem detalhes).
  - **Fechada pelo usuário em 2026-12-23. Não validado:** GarageBand, Reaper e VST3; dropouts do dispositivo com hardware; VoiceOver; Mac Intel, Windows e Linux. O AU passou no `auval`. Lista completa em ADR-008, "Validação".
  - **Limites conhecidos:** a 192 kHz a tabela superestima os reverbs em cerca de 2 vezes até serem medidos; numa máquina mais lenta, a primeira estimativa pode sair baixa.

### TBX-703: Delay duplo estéreo com divisões rítmicas independentes
- **Papel:** dsp-engineer + designer-ui · **Relacionado a:** TBX-407 (Delay completo)
- **Aceite:**
  - [x] configurar uma figura rítmica para cada lado com o mesmo BPM, incluindo divisões comuns, pontuadas e tercinas. Oferecer modos dual estéreo e ping-pong
  - [x] verificar com impulsos o tempo das repetições de cada lado, a alternância do ping-pong e a resposta a mudanças de BPM
  - [x] testar mudança de BPM e de divisão tocando, entradas mono e estéreo, presets, automação e sync com o host; medir CPU; conferir a interface na janela mínima (usuário, 2026-12-22)
  - [x] aprovado de ouvido pelo usuário (2026-12-23)
- **Aprovado pelo usuário (2026-12-22):** bloco independente **Dual Delay** (`dualdelay`), com o Delay do TBX-407 (Delay completo) intacto. Definições:
  - **Referências:** [manual da Timeline, RevH, p. 7 e 9](https://www.strymon.net/manuals/TimeLine_UserManual_RevH.pdf); [manual do DIG v2, p. 10 e 11](https://www.strymon.net/manuals/DIG_v2_UserManual_RevC.pdf), porque o Dual da Timeline não tem ping-pong; [qdelay](https://github.com/tiagolr/qdelay) (commit 3130de7), GPL-3.0, compatível com a nossa AGPL-3.0 (seção 13 das duas). Só ideias; nenhum código copiado.
  - **Compartilhados:** Sync, Tempo (40 a 240 BPM, com Tap), Mode (Dual, Ping-Pong), Feedback, Mix, High Cut e Low Cut. **Independentes:** Division L e Division R, cada uma com 1/1 e com 1/2, 1/4, 1/8 e 1/16 nas formas comum, pontuada e tercina.
  - **Dual:** L entra na linha L e R na linha R; ecos em n·TL e n·TR. Guitarra mono chega igual nos dois lados.
  - **Ping-Pong:** a entrada é a média (L+R)/2 e entra só na linha L. O tempo de cada lado conta a partir do eco anterior: com L em 375 ms e R em 500 ms, L em 375, R em 875, L em 1250, R em 1750. O que estiver em fase oposta entre L e R some dos ecos; o som original continua estéreo.
  - **Feedback em zero:** um eco por lado nos dois modos. No Ping-Pong a passagem de L para R é sempre inteira, e o Feedback age só na volta de R para L; assim R também soa em zero e os dois lados têm o mesmo nível.
  - **Compensação do Feedback:** o knob `f` é o ganho por repetição do lado mais **curto**. O mais longo usa `f^(Tlongo/Tcurto)`, e a volta do Ping-Pong usa `f^((TL+TR)/Tcurto)`. Todos caem o mesmo tanto de dB por segundo. Nenhum ganho passa de `f` (máximo 0,9, como no Delay), então o laço é estável em qualquer divisão. A referência no lado longo foi descartada: em 1/1 contra 1/16T o curto iria a 0,996 e acumularia nível.
  - **Filtros:** High Cut e Low Cut agem em cada passagem pelo laço; o primeiro eco sai limpo.
  - **Saída mono:** só os ecos são somados. **Dual:** (L+R)/2. Com divisões iguais, o nível é o do Delay; com diferentes, cada eco sai 6 dB abaixo do estéreo e o total 3 dB abaixo do Delay. **Ping-Pong:** L+R, porque os ecos nunca coincidem: cada eco no nível do Delay e o total até 3 dB acima dele (dois ecos por ciclo). Sons em fase oposta entre L e R se cancelam nos ecos.
  - **BPM:** com Sync ligado (padrão), o do host; sem nenhum BPM válido recebido (e no standalone), o Tempo do bloco. Se o host parar de informar, fica o último recebido até ele voltar ou o Sync ser desligado. O painel diz qual vale: `Host`, `Host (last received)` ou `Manual`. Com o host no comando, Tap e Tempo ficam desativados, com o motivo na dica.
  - **Tempo máximo:** 6 s por lado (1/1 a 40 BPM). Só um host abaixo de 40 BPM pode passar disso; aí o tempo é dividido por 2 até caber, e o painel mostra o real.
  - **Mudança de tempo:** crossfade entre a leitura velha e a nova, sem deslizar a afinação (40 ms). O que já está gravado não some: volta no tempo novo. Mudança durante o crossfade espera o fim dele e usa o valor mais novo.
- **Evidências (2026-12-22):**
  - **Implementado:** `Source/dsp/DualDelay.*`, bloco `dualdelay` (4 instâncias, 40 parâmetros), `BlockContext::hostBpm` e `monoOutput`, painel com a origem do BPM e o tempo real dos ecos. Change Model entre Delay e Dual Delay leva Mix, Feedback e filtros. Com o bloco na cadeia, a cauda informada ao host sobe de 4 para 60 s: o primeiro eco pode sair em 6 s (12 s em R, no Ping-Pong).
  - **Impulso, 120 BPM, L 1/8 pontuada e R 1/4:** Dual L 375/750/1125/1500 ms e R 500/1000/1500; Ping-Pong L 375/1250 e R 875/1750. As 13 figuras no tempo exato a 40, 97,3, 120 e 240 BPM; o Ping-Pong alterna nas 169 combinações.
  - **Feedback:** mesma queda em dB por segundo nos dois lados e nos dois modos, nas 169 combinações. No máximo (0,9), 20 s de onda quadrada a 0 dBFS: pico 8,65 (limite teórico 10, ou +20 dB, como no Delay). Sem entrada a cauda sempre some, em cerca de 66 repetições do lado curto até −60 dB; em 1/1 a 40 BPM isso passa de 6 minutos.
  - **Mudanças tocando:** BPM, figuras, modo e automação contínua sem estalo (maior passo até 1,6x o do regime). Nível durante a troca, com ruído: −1,3 a +0,4 dB. Numa troca de 500 para 507 ms, 100 Hz fica entre 99,8 e 113,7 Hz; no Delay a mesma troca desce a 85,9 Hz.
  - **Saída mono, contra o Delay:** Dual −0,01 dB (1/4 + 1/4) e −3,1 dB (1/8 pontuada + 1/4); Ping-Pong +1,9 dB com Feedback 0,5.
  - **Host:** VST3 e AU compilados, num host mínimo: 375/500 ms a 120 BPM, 750/1000 a 60, 375/875 no Ping-Pong. No VST3, sem BPM fica o último. Um host pode informar 120 por conta própria quando não tem andamento (o AU do JUCE faz isso), e o Timbrex não tem como distinguir.
  - **Compatibilidade:** os 665 parâmetros antigos com o mesmo ID, nome, padrão e ordem no VST3 e no AU, comparados com o build anterior; os 40 novos no fim. No VST3, o Bypass do próprio invólucro do JUCE continua o último da lista (índice 665 -> 705), com o mesmo ID. Formato do preset sem mudança.
  - **Limitação a validar num host:** automação ou controlador que endereçasse o Bypass geral do VST3 pela posição, e não pelo ID, passaria a apontar para `Dual Delay 1: Bypass`. O padrão VST3 usa o ID, e o AU não expõe esse parâmetro. Não há VST3 do Timbrex instalado no Mac do usuário (2026-12-22).
  - **Memória das linhas:** 2,12 MB a 44,1 kHz, 2,30 a 48, 4,61 a 96 e 9,22 a 192 kHz, por bloco. O `reset` não zera a linha na thread de áudio.
  - **CPU:** média por callback, na cadeia real (Apple M5, laço contínuo, carga 2 a 4): 1,3 µs a 48k/128 (0,05 % do prazo; o Delay, 6,7 µs na mesma rodada), 0,4 a 48k/32, 0,7 a 96k/64 e 0,4 a 192k/32 (0,24 %). Em crossfade contínuo o custo não muda de forma mensurável. Nenhum callback acima do prazo.
  - **Interface:** conferida na galeria a 1280×800 e a 960×600 (host, manual e último recebido).
  - **Revisão independente:** sem defeito no DSP nem na thread de áudio; o teste de automação não chegava ao bloco e foi corrigido.
  - **Filtros no Ping-Pong:** com High Cut ou Low Cut, no Ping-Pong o primeiro eco de R já sai filtrado uma vez, porque é a segunda passagem.
  - **Falta:** Logic e outras DAWs; Windows e Linux. Leitor de tela validado pelo usuário em 2026-12-30.

### TBX-704: Reverb ambiente Cloud (concluído dentro do TBX-415)
- **Concluído em 2026-12-21:** o bloco Cloud existe (Mix, Decay, Pre-Delay e Diffusion, sobre o CloudSeedCore), com cauda e estabilidade testadas no `TimbrexEffectsTestsC`. A aprovação de ouvido segue no aceite do TBX-415.
- **Absorvido pelo TBX-415** (decisão do usuário, 2026-12-17): Cloud vira um tipo do reverb, sobre o CloudSeedCore, com Diffusion como controle próprio. O aceite abaixo passou para o TBX-415. Não precisa ser autoral (usuário, 2026-12-17): usa o CloudSeedCore, escolhido ouvindo.
- **Papel:** dsp-engineer + designer-ui · **Relacionado a:** TBX-408 (Reverb com tipos)
- **Objetivo:** criar um reverb estéreo autoral de cauda longa, difusa e modulada, com o [Cloud do Strymon BigSky](https://www.strymon.net/manuals/BigSky_Plugin_UserManual_RevA.pdf#page=23) como referência sonora.
- **Aceite:**
  - [x] controlar mix, decaimento, pré-delay e difusão. Verificar a cauda com impulso e a estabilidade em configurações de decaimento longo
- **Evidências:** ver o TBX-415 (bloco `cloud` em `Source/chain/BlockTypes.cpp`, testes em `Tests/EffectsTestsC.cpp`).

### TBX-705: Oitavador polifônico com mistura de vozes
- **Papel:** dsp-engineer + designer-ui · **Relacionado a:** TBX-409 (Pitch, Harmonizer e Octaver)
- **Objetivo:** tocar acordes e misturar sinal original, oitava abaixo e oitava acima, com comportamento musical inspirado no POG.
- **Aceite:**
  - [ ] controlar o nível de cada voz separadamente. Validar notas isoladas e acordes, medindo latência e registrando a avaliação de rastreamento e artefatos
- **Evidências:**

### TBX-706: Pitch bend por pedal de expressão ou acionamento momentâneo
- **Papel:** dsp-engineer + developer · **Relacionado a:** TBX-409 (Pitch, Harmonizer e Octaver) · **Depende de:** TBX-502 (Pedal de expressão) para expressão por MIDI
- **Objetivo:** criar um efeito de varredura de afinação inspirado no Whammy.
- **Aceite:**
  - [ ] escolher subida ou descida de uma oitava e controlar a passagem até o intervalo-alvo com pedal de expressão
  - [ ] no modo momentâneo, pressionar aciona a transposição e soltar volta à afinação original. Suavizar as duas transições e validar acionamento, retorno e mapeamento MIDI
- **Evidências:**

### TBX-707: Transposição polifônica da afinação da guitarra
- **Papel:** dsp-engineer + designer-ui · **Relacionado a:** TBX-409 (Pitch, Harmonizer e Octaver)
- **Aceite:**
  - [ ] transpor continuamente o sinal completo por semitons para cima ou para baixo, com todas as cordas deslocadas pelo mesmo intervalo. Permitir ajustar a transposição antes dos amps e demais efeitos
  - [ ] medir latência, precisão em notas e acordes e qualidade dos ataques em afinações diferentes. Verificar se o bypass devolve a afinação original
- **Evidências:**

### TBX-708: Cadeia livre com caminhos paralelos
- **Papel:** software-architect + dsp-engineer + designer-ui · **Depende de:** política de recursos definida em TBX-701 (Orçamento de CPU) e integração com o medidor de TBX-702 (Medidor de recursos)
- **Primeira entrega:** uma entrada de guitarra pode se dividir em dois caminhos, com blocos independentes e união regulável antes da saída. Exemplos: delay em um lado e reverb no outro, ou um amp diferente de cada lado.
- **Aceite:**
  - [x] criar, editar, misturar e salvar os dois caminhos e reabrir presets lineares existentes. Definir ganho, panorama e comportamento mono/estéreo na união
  - [x] alinhar os caminhos quando os blocos introduzirem atrasos diferentes e reportar a latência ao host. Integrar o custo dos dois caminhos ao orçamento de recursos, sem descontar carga por simples existência de caminhos paralelos
  - [x] decidir em ADR como representar e validar o grafo, preparar mudanças fora do callback e publicar a nova cadeia sem bloquear. Validar presets, níveis, compensação de latência e troca de topologia com áudio em execução
- **Situação: concluída.** Testada no app e aprovada pelo usuário em 2026-12-27.
- **Decidido pelo usuário (2026-12-27):** uma divisão por cadeia, com o preset pronto para várias; sem Mix, A vai para L e B para R; mover Split e Mix pergunta quando o som pode mudar ou algo se perde; o arquivo diz a versões antigas o que se perde. O Mix também tem Delay A e Delay B independentes (0,0 a 40,0 ms, passo 0,1 ms), com interpolação Lagrange, crossfade de 20 ms e sem compensação automática de fase ou latência da DAW.
- **Etapa 1 (som):** no código, revisada e testada. O caso de referência do usuário (amp e cab em cada caminho, abertos no estéreo, com um Hall depois) já passa.
- **Em resumo:** uma divisão por cadeia, com dois caminhos e um bloco Mix na união (Level, Pan e Delay de cada caminho, Invert B), cujos ajustes são da cena. O caminho B começa como cópia, para o som não mudar ao criar. Alinhamento automático da latência. Formato versão 5, com o caminho B fora de `chain`.
- **Etapas, depois de aprovado:** (1) protótipo do som, com o que o ADR manda provar; (2) dados, formato, cenas e desfazer; (3) interface.
- **Medido:** dois amps com cab, captura do Twin: 4,8 % do prazo em 48k/128 e 7,5 % em 96k/64 (Apple M5). Pedais atrasam 6 amostras; o Amp com captura de 48 kHz, 138 amostras a 96 kHz.
- **Evidências (2026-12-27):** `ctest` 7/7; AddressSanitizer e ThreadSanitizer sem erro de memória nem corrida de dados; medidas do som, do atraso, da saída mono e do custo no ADR-011.
  - **Aprovado pelo usuário, tocando:** ao girar o Delay com som há um estalinho e uma leve desafinação, que ele considera normais; ao trocar de cena, não.
  - **Não verificado:** uma sessão longa numa DAW. VoiceOver nos novos pontos (Split, Mix, L e R) validado pelo usuário em 2026-12-30.

### TBX-709: Avaliar o acoplamento da UI ao `TimbrexProcessor`
- **Papel:** software-architect + code-reviewer · **Quando:** depois do roadmap (pós-M6)
- **Origem:** análise do grafo de dependências (graphify, 2026-12-15). O `TimbrexProcessor` liga 24 comunidades: o grosso é esperado num plugin JUCE (estado e `apvts` 79 ligações, API da cadeia 32, testes 15), mas há um leque largo e raso de acessos diretos pela UI (`TimbrexEditor`, `BlockPanel`, `ChainView`, `TopBar`, `PresetSession`, afinador), 1 a 12 ligações cada. Cada mudança na API do processor tende a tocar vários painéis (ex.: o TBX-312 ligou o `outputGain` direto na `ChainView`).
- **Aceite:**
  - [ ] levantar como cada painel acessa o processor e apontar duplicações (mesma consulta ou ação feita de jeitos diferentes)
  - [ ] decidir, com prós e contras, se vale uma fachada/serviço para a UI ou se o acesso direto continua (KISS); se a mudança for estrutural, ADR antes
- **Evidências:**

### TBX-710: Trazer de volta o ping-pong do delay
> **Descartada (decisão do usuário, 2026-12-27):** o modo Ping-Pong do Dual Delay (TBX-703) ocupa o lugar dele. O texto abaixo fica como histórico.
- **Papel:** dsp-engineer · **Depende de:** TBX-412 (Delay: figura rítmica)
- **Origem:** o ping-pong saiu no TBX-412 porque, no app, ligado ele soava alto demais e estourava, embora os testes automáticos mostrassem L e R equilibrados (pares L/R do mesmo nível).
- **Hipótese, ainda não confirmada (2026-12-21):** o fone P3 (TRRS) na saída P2 (TRS) da interface, achado no TBX-415. Com o terra trocado o fone toca a diferença entre L e R, então um sinal que alterna entre os lados (o ping-pong) fica bem mais alto que o resto. Testar de novo com o fone certo antes de mexer no DSP: o ping-pong pode só precisar voltar.
- **Aceite:**
  - [ ] reproduzir o problema no app com guitarra (entrada mono, cadeia do usuário, Mix e Feedback usados) e achar a causa antes de mudar o DSP
  - [ ] ping-pong com volume igual ao do delay normal e alternância L/R clara de ouvido, validado pelo usuário
- **Evidências:**

### TBX-711: Harmonizador diatônico (tonalidade e escala)
> **Descartada (decisão do usuário, 2026-12-28):** o Harmonizer sai do app (TBX-744). O texto abaixo fica como histórico.
- **Papel:** dsp-engineer + designer-ui · **Relacionado a:** TBX-409 (Pitch, Harmonizer e Octaver)
- **Origem:** pedido do usuário ao concluir o TBX-409 (2026-12-17). Ele prefere escolher a tonalidade (Key) e deixar o harmonizador resolver o intervalo, em vez de intervalos fixos em semitons.
- **Base:** o Harmonizer (PSOLA) do TBX-409 já detecta a nota com o YIN a cada 5 ms. Falta mapear a nota tocada para o grau da escala e escolher o intervalo diatônico (ex.: terça acima vira maior ou menor conforme o grau).
- **Aceite:**
  - [ ] Key (12 notas) e escala (no mínimo maior e menor natural); as vozes passam a ser graus (terça, quinta, sexta...) acima ou abaixo
  - [ ] a voz segue a escala na troca de nota, sem salto de nível nem estalo; nota fora da escala tem regra definida (ex.: usa o intervalo do grau mais próximo)
  - [ ] presets e sessões do Harmonizer cromático (TBX-409) carregam sem mudar de som
- **Evidências:**

### TBX-712: Estudar drives clássicos (TS9, Bluesbreaker, Klon e OCD)
> **Corrigido no TBX-728 (Drive Review):** o Centauro e o BB Drive tinham erros de circuito, e o ODC misturava versões do OCD. As evidências abaixo descrevem o som antigo.
- **Papel:** dsp-engineer · **Relacionado a:** TBX-401 (Drive) e TBX-415 (motores de referência, ADR-007)
- **Origem:** pedido do usuário (2026-12-18). Ter "clones" de quatro overdrives conhecidos, cada um com o comportamento do circuito original, e não só um modo do Drive genérico.
- **Estudo (antes de implementar):**
  - Os quatro têm esquema público e análise de circuito por estágio (ElectroSmash tem Tube Screamer, Klon Centaur, Fulltone OCD e Marshall Bluesbreaker). Levantar, para cada um: filtro de entrada, estágio de ganho, clipagem (diodos no laço de realimentação ou para o terra, simétrica ou não), tone stack e faixa útil dos knobs.
  - O que distingue cada um: TS9 com corte de graves antes da clipagem (o "mid hump" em ~720 Hz) e clipagem suave no laço; Bluesbreaker com clipagem simétrica mais aberta e pouca compressão; Klon com a soma do sinal limpo com o clipado (o Gain mexe nos dois ao mesmo tempo) e diodos de germânio; OCD com clipagem para o terra (mais dura) e chave HP/LP.
  - Procurar implementações abertas antes de escrever do zero (ex.: o ChowCentaur e os drives do BYOD, que já usamos na Spring) e conferir licença. Comparar com modelagem por equações do circuito (WDF/nodal) e com waveshaper + filtros calibrados; escolher ouvindo, como no TBX-415.
- **Decisões do usuário (2026-12-18):**
  - Nomes próprios, sem as marcas: TS9 = **Green Drive**, Klon = **Centauro**, OCD = **ODC**, Bluesbreaker = **BB Drive**.
  - O Drive genérico (boost, overdrive, fuzz) continua e ganha nome próprio: **Ember** (sugestão; brasa, do morno ao fuzz). Só muda o nome exibido; o id `drive` fica, para presets e automação não quebrarem.
    - **Substituído (usuário, 2026-12-21):** o Drive genérico vai ser excluído (TBX-715); o "Ember" não acontece.
  - Um bloco por pedal, como os reverbs (variantes em blocos separados, e não um seletor de tipo).
- **Aceite:**
  - [x] para cada pedal, resposta em frequência e curva de clipagem medidas com seno e varredura, conferidas contra o esquema ou a análise de referência (ex.: pico em ~720 Hz no TS9)
  - [x] knobs com o mesmo papel e a mesma faixa do pedal original; latência e CPU medidas, sem alocação na thread de áudio
  - [x] instâncias cabem no pool de parâmetros (`kPoolSize`) e presets antigos do Drive carregam (o som muda: ver o TBX-715, que tirou o Drive)
  - [x] aprovação de ouvido do usuário com guitarra, pedal por pedal
- **Evidências:**
  - **Green Drive (TS9), 2026-12-20:** `Source/dsp/GreenDrive.*`, bloco `greendrive` (Drive, Tone, Level de 0 a 1, como no pedal). Modelado do circuito a partir do artigo do R.G. Keen ("The Technology of the Tube Screamer") e do esquema e BOM do kit TS808/TS9 da Pedal Parts:
    - acoplamentos da entrada (graves abaixo de ~16 Hz);
    - clipping a 4x: Zi = 4,7k + 47 nF (720 Hz), Zf = (51k + Drive 500k A) || 51 pF || 2x 1N4148, resolvido por amostra (trapézio + Newton);
    - tone: função de transferência exata do esquema (1k/0,22 µF/10k, pot 20k do + ao -, 220 Ω + 0,22 µF no cursor, realimentação 1k);
    - level: pot B de 100k.
  - Testes (`TimbrexEffectsTestsA`, `testGreenDrive`): pequeno sinal igual à fórmula do esquema (5 ajustes x 7 frequências, erro máx. 0,04 dB); 1 kHz 11,9 dB acima de 100 Hz no drive máximo (mid hump); drive 0 -> 1 = +19,1 dB em 2 kHz (ganho 12 -> 107 do Keen); clipping simétrico (2º harmônico desprezível, 3º em -14,7 dB); THD sobe com o drive; level linear; sem NaN com 10 V na entrada; sem estalo ao girar drive e tone; CPU 2,8% do bloco de 128 a 48 kHz quando L = R (o normal antes do amp; ~6% com L e R diferentes, depois de um efeito estéreo); L e R diferentes saem iguais a processar cada um sozinho; aliasing desprezível. Revisão de código: sem bloqueador; corrigidos NaN na entrada e a rampa dos knobs ao carregar preset. `ctest` 7/7.
  - Aprovado de ouvido pelo usuário (2026-12-21: "ficou bom"). O pool está cheio (40 de 40 instâncias): BB Drive, Centauro e ODC vão pedir para aumentar o `kPoolSize`.
  - **BB Drive, Centauro e ODC, 2026-12-21:** blocos `bbdrive` (Gain, Tone, Volume), `centauro` (Gain, Treble, Output) e `odc` (Drive, Tone, Volume e a chave HP/LP do original), modelados do circuito no padrão do Green Drive; peças comuns em `Source/dsp/PedalBase.h` (função de transferência bilinear, oversampling, rampas). `kPoolSize` 40 → 46.
    - **Fontes:** Centauro pela análise do ElectroSmash e pelos valores e topologia do ChowCentaur (BSD-3, sem copiar código; o tone dele tem erro de sinal e foi derivado de novo). BB Drive por BOMs de clones (GGG, Aion Cerulean), sem esquema oficial: tone e capacitores do estágio 1 são inferência, marcada no código. ODC pelo esquema e pelas curvas simuladas de analogisnotdead.com.
    - **Calibração (não vem do esquema):** diodos de germânio do Centauro (Is 300 nA, n 1,3) e o MOSFET do ODC (Vth 0,9 V, calibrado pela curva simulada; o 2N7000 de datasheet seria 2,1 V, mais duro e assimétrico); pots A de 500k no ODC, como nos clones; limites dos op-amps estimados.
    - **Testes** (`TimbrexEffectsTestsA`): pequeno sinal igual à fórmula do esquema (erro máx. 0,03 / 0,05 / 0,38 dB) também a 44,1, 96 e 192 kHz; BB sem graves no estágio 1 e simétrico; Centauro somando limpo e clipado (sinal 4× maior: o clipado cresce 1,29× e o limpo 4×); ODC com pico em 700 Hz, HP 6,3 dB acima de LP em 1 kHz e clipe assimétrico; sem NaN/Inf a 10 V; sem estalo nos knobs e na chave; L e R independentes; 0 alocações. `ctest` 7/7.
    - **Oversampling por medida:** BB 4×, Centauro 4×, ODC 4× (o ODC começou a 2× e passou a 4× na revisão). Latência 6 amostras nos três. CPU a 48 kHz com L = R: 2,5% / 2,0% / 2,8%; pior caso (L ≠ R, knobs em rampa) 4,6% / 4,3% / 5,5%; a 192 kHz, pior caso 17 a 21%.
    - **Revisão (code-reviewer):** sem bloqueador. Corrigido:
      - ODC a 2× perdia agudos (até 3 dB em 16 kHz contra a fórmula): passou a 4× (erro máx. 0,72 dB em 10/16 kHz; aliasing −71 dB a 1,23 kHz). Os testes de pequeno sinal agora vão até 16 kHz nas quatro taxas.
      - Transitório ao mexer nos knobs: o filtro comum (`PedalBase.h`) passou de forma direta II transposta para forma direta I, como no `AmpEq` do TBX-417. O estalo do Centauro voltou à tolerância padrão (salto 0,0062 → 0,0039, igual ao regime); teste novo compara com a resposta quase estática do circuito.
      - versionHint 3 nos parâmetros dos três pedais; Newton do BB limitado; saída não finita zera o estado e recupera; testes de NaN/Inf, de latência real e de 5 a 20 Hz.
    - **Aprovado pelo usuário, tocando (2026-12-22)):** Green Drive, BB Drive, Centauro e ODC, estes três já com as correções do TBX-728.
- **Depois:** chave 808 / TS9 no TBX-714.

### TBX-713: Estudar a viabilidade de amps modelados (Fender, Vox e Dumble)
- **Papel:** software-architect + dsp-engineer · **Relacionado a:** amp NAM (M1), TBX-712 (Drives clássicos)
- **Origem:** pedido do usuário (2026-12-18). Ter amps com knobs que se comportam como os do amp real, como os da UAD: **Fender** Deluxe Reverb (referência: Dream '65), **Vox** AC30 Top Boost (Ruby '63) e **Dumble** Overdrive Special (Enigmatic '82). Hoje o amp é uma captura NAM: um único ajuste de knobs congelado.
- **Estudo (2026-12-18):** pesquisa na web das referências da UAD, dos circuitos e das formas de implementar. Os manuais da UAD bloquearam o acesso: os controles abaixo vêm de resumos e reviews e precisam ser conferidos antes de virar especificação.
  - **Referências e circuitos:**
    - **Fender (Dream '65):** Volume, Treble, Bass, Reverb, Speed/Intensity (vibrato), Bright e boosts. O AB763 tem pré em 12AX7, tone stack TMB passivo (Yeh e Smith servem direto, trocando os valores), reverb de mola a válvula, tremolo óptico, inversor long-tail, 2x 6V6 em push-pull com realimentação negativa e retificadora GZ34 (sag). A potência comprime quando o ganho sobe.
    - **Vox (Ruby '63):** canais Normal, Brilliant (Top Boost) e Vib-Trem; Volume, Treble, Bass, Cut e boost. O Top Boost tem um estágio 12AX7 a mais com seguidor de catodo e um stack de graves e agudos herdado do Gibson GA-70, com o pot de graves aterrado (muito interativo e não é o TMB sem médios). 4x EL84 com bias catódico, sem realimentação negativa; o Cut fica depois do inversor. Não há função de transferência publicada: é preciso derivar do esquema.
    - **Dumble (Enigmatic '82, lançado em maio de 2026):** Volume, Overdrive, Bass, Mid, Treble, Presence, Bright, Deep, Rock/Jazz e o mod HRM. A UAD modelou "mais de quatro" amps de épocas diferentes. Não há esquema oficial, só engenharia reversa e clones. Tone stack de tipo Fender antes do ganho e canal OD com 2 estágios 12AX7 em cascata; os valores variam por versão. A referência mais próxima de netlist é uma simulação aberta do #124 (Qucs).
  - **Caminhos:**
    1. **Só capturas NAM:** há packs bons e gratuitos do Deluxe Reverb e do Dumble (Tone3000, que absorveu o ToneHunt). São poucos ajustes por pack (ex.: volume em 3, 5 e 10), e o app já carrega isso hoje. Não podemos embutir capturas no app sem a licença certa (CC0 ou CC BY) e a permissão do criador; os termos do Tone3000 proíbem embutir o catálogo. Não traz knobs de verdade.
    2. **NAM + tone stack em DSP: descartado.** A captura do amp inteiro já tem o tone stack dentro; um EQ por cima seria um segundo EQ, não o circuito. Só funcionaria com captura do pré sem o stack, o que exige o amp físico.
    3. **Rede condicionada nos knobs:** o NAM paramétrico só existe como protótipo de pedal (ParametricOD, 2024). O GuitarML grava cada knob em 5 posições (25 combinações para 2 knobs, cresce rápido). Exige o amp físico e um pipeline de treino.
    4. **Modelagem do circuito:** fiel aos knobs e sem precisar do amp. O custo varia muito: WDF é barato, o método nodal pode ser caro. O `chowdsp_wdf` (BSD-3) não traz triodo pronto.
  - **Recomendação de 2026-12-18: modelo "caixa cinza" por amp, calibrado com capturas NAM do amp real.** (O papel das capturas mudou em 2026-12-22: ver "Plano aprovado".)
    - Cada parte do circuito vira um bloco de DSP simples:
      - estágios de válvula como não-linearidade com filtros de acoplamento e de catodo (o `chowdsp_waveshapers`, que já temos, tem antialiasing);
      - tone stack exato pela fórmula do circuito (Yeh e Smith no Fender e no Dumble; Top Boost derivado do esquema);
      - inversor e potência push-pull com sag pela envoltória da fonte, realimentação negativa e presença;
      - transformador como filtro;
      - o gabinete continua sendo o bloco de IR que já existe.
    - É o caminho 4 sem simular componente por componente.
    - As capturas NAM do amp real viram o **gabarito**: no mesmo ajuste de knobs (ex.: Deluxe com volume 3, 5 e 10), o modelo tem que bater em resposta de frequência, harmônicos e compressão. Isso dá um critério objetivo, além do ouvido.
    - **Ordem:** Fender primeiro (circuito mais documentado e stack com fórmula pronta; dá para reaproveitar a Spring do TBX-415 e o tremolo), depois o Vox (derivar o Top Boost) e por último o Dumble (sem esquema oficial; escolher uma versão, ex. #124 ou um clone, e calibrar pelas capturas).
    - **Sem dependência nova:** a fórmula do tone stack é matemática e as não-linearidades são código nosso. O `chowdsp_wdf` só entra se o protótipo pedir.
    - **Esforço estimado (incerto até o protótipo):** algumas semanas para o primeiro amp e menos para os seguintes, que reaproveitam válvula, potência e sag.
- **Decisões do usuário (2026-12-18; a régua e o plano foram revistos em 2026-12-22, abaixo):**
  - Caixa cinza aprovada, com o Fender como protótipo.
  - Nomes: Fender = **Dreamer**, Vox = **Vocare**, Dumble = **Albus**.
  - Cada amp é um **amp completo com gabinete próprio**, mas sem efeitos: sem reverb, tremolo ou vibrato dentro (esses vêm dos blocos que já existem, como a Spring e o Tremolo).
    - A definir: de onde vem o gabinete de cada amp. Opções: IRs gratuitos com licença que permita embutir, ou um modelo de alto-falante feito em DSP. Também a definir se dá para desligar o gabinete interno e usar o bloco de IR.
  - Não tem os amps físicos. ~~Gabarito: capturas NAM dos amps reais no Tone3000~~ (substituído em 2026-12-22: a captura é só referência externa; preferência do usuário: sem precisar ligar a pedaleira nem tocar).
    - A calibração é offline: o mesmo sinal de teste passa pela captura (no `NamAmp` que já temos) e pelo nosso modelo, no mesmo ajuste de knobs, e compara resposta, harmônicos e compressão. Os parâmetros do modelo podem ser ajustados automaticamente para chegar perto. Não é treinar uma rede neural: a captura é só a régua.
    - Preferir capturas só do amp (sem gabinete), com o ajuste de knobs na descrição, e vários ajustes por amp (ex.: volume em 3, 5 e 10). O usuário baixa os arquivos; a captura é usada só para medir, não vai junto com o app. Preferir licença CC0 ou CC BY.
    - Plano B: os modelos do Hotone Ampero II Stomp dele, medidos com sinal de teste pela USB (sem tocar). Mas são modelos de outro fabricante, não o amp real.
    - O ouvido do usuário decide no fim.
- **Plano aprovado (usuário, 2026-12-22; substitui o de 2026-12-18), amp por amp: Dreamer, depois Vocare, depois Albus:**
  - **Base:** esquema e simulação (ngspice, como no TBX-719, Big Fuzz). A captura NAM é só referência externa de comparação: não entra no processamento, no app nem no ajuste automático do modelo. Se divergir, investigar o circuito, e não forçar o modelo a imitá-la.
  - **Etapas:**
    1. **Circuito de referência:** escolher a revisão do esquema e confirmar os controles do amp original. O usuário aprova antes do código.
    2. **Estágios:** modelar cada um (pré, equalização, inversor, potência, transformador, fonte) e comparar com a simulação: resposta, ganho, harmônicos e compressão.
    3. **Primeira versão completa:** medir CPU e latência; primeira comparação com captura, nos mesmos knobs, e primeira audição do usuário.
    4. **Ajustes:** repetir a comparação e a audição depois de cada mudança importante.
    5. **Final:** comparação completa e aprovação de ouvido.
  - **CPU:** nenhuma estimativa vale antes do protótipo do Dreamer. Medir em 48k/32, 48k/128, 96k/64 e 192k/32 e só então projetar os outros.
  - **Arquitetura:** cada amp é um bloco novo, como os pedais; o bloco Amp (capturas) não muda.
- **Vale para todos os amps modelados (pedido do usuário, 2026-12-29):**
  - **O Dreamer valida a abordagem** antes do Brit 800 (TBX-746) e do Brit 2000 (TBX-747): só depois dele, com a CPU medida, a solução é repetida.
  - **O que cada fonte prova:**

    | Validado por esquema e simulação (ngspice) | Comparado com capturas e referências sonoras |
    |---|---|
    | tensões de repouso de cada válvula, contra as do esquema quando ele as traz | equilíbrio geral de graves, médios e agudos |
    | ganho e resposta de cada estágio, com cada knob em 0, 0,5 e 1 | quanto distorce e comprime em cada posição do ganho |
    | interação do EQ, curva dos potenciômetros, efeito de cada chave | ataque e sustentação das notas |
    | harmônicos e corte assimétrico com sinal forte; realimentação e presença | a audição do usuário, com guitarra real, que decide |

    Captura diferente do modelo leva a investigar o circuito, nunca a ajustar o modelo para imitá-la. Toda captura usada fica registrada com amp, ajustes, microfone e licença.
  - **CPU:** callback real, em 48k/32, 48k/128, 96k/64 e 192k/32, com média, p99 e pior caso, e com os knobs mexendo. Referência: o Amp por captura custa de 87 a 160 µs em 48k/128 (ADR-008).
  - **Cenas (código lido em 2026-12-29): servem sem mudar o formato do preset.**
    - Cada cena guarda todos os parâmetros do bloco. Canal, chaves e knobs dos dois canais viram parâmetros, e uma cena pode usar cada canal com o seu ajuste. Trocar de canal não apaga os knobs do outro.
    - O EQ comum aos canais, como no original, pode ser diferente em cada cena: basta o parâmetro.
    - Diferente do Amp por captura, cujo arquivo é o mesmo nas quatro cenas, o amp modelado muda inteiro por cena.
    - **A resolver no protótipo:** trocar de canal muda o circuito, e uma rampa de knob não basta. Alternativas: rampa dos componentes, como as chaves dos pedais (50 ms), ou os dois canais juntos por 10 ms, o tempo das cenas (ADR-010 §7), com CPU dobrada nesse instante. Decidir por estalo e CPU medidos. A latência tem de ser a mesma em todos os canais e modos, para a cena não mexer na compensação da DAW.
- **Dreamer, aprovado pelo usuário (2026-12-29):**
  - **Revisão:** Deluxe Reverb **AB763**, folha de fábrica com tensões (±20 %, segundo a própria folha) e retificadora GZ34. A AB868, posterior, troca a retificadora por 5U4GB, com mais sag; fica fora.
  - **Canal:** o Vibrato, sem o reverb nem o tremolo, que são blocos separados do Timbrex. O Normal fica para a TBX-750 (Dreamer Normal).
  - **Controles:** Volume, Treble e Bass. O Middle do original é fixo (6,8 kΩ).
  - **Output:** nível final do bloco, pedido pelo usuário. É um recurso do Timbrex, não do amp: o painel o separa com uma linha e a legenda "Timbrex", e a dica e o leitor de tela dizem isso.
  - **O que os efeitos integrados deixam no som direto** (medido no ngspice, Volume no meio):

    | Componente | Efeito | No modelo |
    |---|---|---|
    | Intensity (50 kΩ), mesmo com o tremolo parado | −5 dB no estágio extra | sim |
    | Canal Normal parado, na mistura | −5,4 dB, e devolve um pouco do sinal pelo catodo comum | sim |
    | 470 kΩ do Reverb, que em 0 vai ao terra | −3 dB | sim |
    | Estágio extra: 3,3 MΩ com 10 pF | +10 dB a 16 kHz | sim |
    | 47 pF no Volume | +11 dB a 16 kHz | sim |
    | Entrada do circuito de reverb (500 pF + 1 MΩ) | −0,3 dB | sim |
    | Corrente de grade da válvula do reverb, com sinal forte | até 0,1 ponto de THD | não |
    | Capacitância dessa válvula; célula do tremolo no escuro | não medidas, estimadas desprezíveis | não |
- **Vocare, aprovado pelo usuário (2026-12-30):** canal Brilliant/Top Boost, com Volume, Treble, Bass, Cut e o Output do Timbrex; gabinete em bloco separado; canais Normal e Vib-Trem fora desta versão.
  - **É uma reconstrução, não a cópia de um exemplar.** Não há folha de fábrica do AC30 com Top Boost integrado de 1964.

    | Parte | Fonte |
    |---|---|
    | entrada, 1º estágio, inversor, Cut, potência e fonte | JMI [OS/065](https://www.voxac30.org.uk/images/schematics/closeups/large_os_065.jpg), AC30/6 Normal, issue 4, 11-9-1964 |
    | estágio Top Boost, Treble e Bass | JMI [OS/010](https://www.voxac30.org.uk/images/schematics/thumbs3/top_boost_circuit.jpg), issue 3, fev/1965; entra cortando a ligação do Volume ao R9 |
    | choke (450 Ω) | E.M.E., 1968; a OS/065 só diz 10 a 20 H |

  - **Os 320 V:** estão nas duas folhas. A OS/065 de 1964 já os traz. Na OS/010 aparecem no **issue 3** (fev/1965); as cópias conhecidas do issue 2 (1963) trazem 230 V, embora o quadro do issue 3 atribua as tensões ao issue 2 ([histórico](https://www.voxac30.org.uk/vox_ac30_top_boost_circuit.html)). A revisão é alguns meses posterior ao alvo, mas concorda com a base de 1964 em 320 e 290 V.
  - **Os 50 Ω:** a OS/065 registra a troca de 80 para 50 Ω; o [site que estuda os originais](https://www.voxac30.org.uk/vox_ac30_copper_panel_top_boost_early.html) a data de 14-6-1963.
  - **Chave Mode, Bright ou Dark (pedido do usuário, 2026-12-30):** as folhas discordam sobre onde vai o capacitor de 100 pF do Volume. O usuário prefere Bright, que é o padrão, e quis os dois no bloco. É um recurso do Timbrex: o amp original não tem a chave, e a dica no painel diz isso.

    | Modo | O capacitor vai do cursor do Volume a | Folhas |
    |---|---|---|
    | **Bright** | ponta do sinal: os agudos passam por fora do Volume | VSL [OS/013](https://www.voxac30.org.uk/images/schematics/closeups/vsl_os013.jpg) (1969), Dallas [SC/V/1313](https://www.voxac30.org.uk/images/schematics/closeups/large_dallas_1974.jpg) (1974) |
    | **Dark** | ponta do terra: os agudos vão ao terra | JMI [OS/010](https://www.voxac30.org.uk/images/schematics/thumbs3/top_boost_circuit.jpg), issue 3 (1965), a folha-base do Top Boost; [E.M.E.](https://www.voxac30.org.uk/images/schematics/closeups/eme_ac30.jpg) (1968); [VSL](https://www.voxac30.org.uk/images/schematics/closeups/vsl_top_boost_1971.jpg) (1971) |

    - Com o Volume no meio, Dark tem 3,5 dB a menos em 5 kHz e 6 dB em 8 kHz; no máximo, até 2 dB.
    - **Nenhum dos dois é "o" AC30 de 1964.** Bright segue folhas posteriores ao alvo; Dark, a folha mais próxima dele. Não há folha do Top Boost integrado daquele ano que decida. O resto do circuito, com as aproximações abaixo, é igual nos dois.
    - O modo fica no preset e em cada cena, e a DAW pode automatizá-lo. Trocar move o capacitor em 50 ms.
  - **Cut:** 0 = aberto, e girar para a direita corta mais, como o nome diz. O amp que o Zollner mediu gira ao contrário, com a mesma curva. Começa em 3: no meio já corta uns 8 dB em 3 kHz.
- **Albus, circuito e controles aprovados pelo usuário (2026-12-30):** decisões, medidas e limites em [ADR-013](decisions/ADR-013-albus.md).
  - **Circuito:** o nº 124 na versão de 1988, sem HRM, com os valores originais. A folha publicada foi modernizada por um construtor em 2025, e as mudanças dele ficam de fora.
  - **Controles:** Volume, Treble, Middle, Bass; Voice (Rock / Jazz / PAB), Deep, Bright; Overdrive com liga/desliga, Overdrive e Ratio; Master, Presence; e o Output do Timbrex.
  - **Conferido no ngspice:** com a fonte ajustada para os 440 V medidos na placa das 6L6, as outras tensões anotadas no amp real saem a até 4 %.
  - **Knob Overdrive:** curva linear.
  - **Maquete** (`docs/design/albus.html`): layout por grupo, escolhido pelo usuário (2026-12-30). A cópia com som fica em `~/Documents/Timbrex/Escuta/albus-2026-12-30/index.html`: guitarra real pelo circuito no ngspice, em todas as combinações de chaves.
  - **Aprovado de ouvido pelo usuário, tocando (2026-12-31).** Falta comparar com captura.
- **Referências levantadas em 2026-12-22** (confirmar ao começar cada amp):

  | Amp | Esquema | Outras referências | Controles a confirmar |
  |---|---|---|---|
  | Dreamer | [Fender AB763, de fábrica, com tensões](https://www.thetubestore.com/lib/thetubestore/schematics/Fender/Fender-Deluxe-Reverb-AB763-Schematic.pdf) | [transformador Fender medido, Paiva 2011](https://link.springer.com/article/10.1155/2011/347645) | Volume, Treble, Bass; o original não tem Master nem Presence |
  | Vocare | [JMI OS/065](https://www.voxac30.org.uk/images/schematics/closeups/large_os_065.jpg) (1964) e [OS/010, Top Boost](https://www.voxac30.org.uk/images/schematics/thumbs3/top_boost_circuit.jpg) (1965) | [potência do AC30 medida, Zollner](https://www.gitec-forum-eng.de/wp-content/uploads/2019/02/poteg-10-05-12-vox-marshall-fender.pdf) | Volume, Treble, Bass, Cut; sem Master nem Presence |
  | Albus | [nº 124, engenharia reversa](https://github.com/mathgeek2/dumble_124_simulation), versão de 1988, sem licença declarada | [tensões medidas, Amp Garage](https://ampgarage.com/forum/viewtopic.php?t=5719) | confirmados na folha; ver o estudo do Albus acima |

  - **Revisão a decidir:** no Albus não há esquema de 1982, e cada unidade é diferente. O ADR-013 escolheu a de 1988.
- **Aproximações a identificar e documentar em cada amp:**
  - **Transformador de saída:** há medida de peças parecidas, não das originais.
  - **Fonte e sag:** a resistência dos enrolamentos originais não foi encontrada.
  - **Alto-falante:** a impedância muda com a frequência e reage com a potência; não foi achada curva publicada.
  - **Potência saturada:** os modelos de válvula divergem na corrente de grade e nas válvulas de potência.
  - **Interação entre estágios:** onde a carga de um estágio no outro foi simplificada, e quanto isso muda contra a simulação completa.
- **Pendências antes de usar material de terceiros:** licença dos modelos SPICE de válvula; confirmar com o Tone3000 ou com o autor o uso de capturas como referência de medida. Achadas poucas capturas sem gabinete e com knobs descritos.
- **Aceite:**
  - [x] referências, circuitos e caminhos levantados, com licenças (estudo acima)
  - [x] Dreamer: circuito e controles aprovados pelo usuário (2026-12-29)
  - [x] Dreamer: cada estágio comparado com a simulação; CPU e latência medidas; aproximações documentadas
  - [ ] Dreamer: amp completo comparado com captura de um Deluxe Reverb (até agora, só com amps parecidos)
  - [x] Dreamer: gabinete de referência, na TBX-751 (Dreamer Cab), aprovado pelo usuário
  - [x] Dreamer: aprovado de ouvido pelo usuário, tocando (2026-12-29)
  - [x] ADR com a solução e o custo medido, cobrindo o Dreamer e o Vocare: [ADR-014](decisions/ADR-014-amps-modelados.md), escrito em 2026-12-31
  - [x] texto do ADR-014 aprovado pelo usuário (2026-12-31)
  - [x] Vocare: circuito e controles aprovados pelo usuário (2026-12-30)
  - [x] Vocare: cada estágio comparado com a simulação; potência comparada com um AC30 medido; CPU e latência; aproximações documentadas
  - [x] Vocare: aprovado de ouvido pelo usuário, tocando, em Bright (2026-12-30)
  - [x] Vocare: chave Bright / Dark no preset, nas cenas e na automação, sem estalo nem salto de volume
  - [x] Vocare: chave testada pelo usuário, tocando (2026-12-30)
  - [x] Albus: circuito estudado e conferido na simulação (2026-12-30)
  - [x] Albus: circuito e controles aprovados pelo usuário (ADR-013, 2026-12-30)
  - [x] Albus: layout do painel escolhido na maquete (2026-12-30)
  - [x] Albus: cada estágio comparado com a simulação; CPU e latência medidas; aproximações documentadas (2026-12-30)
  - [x] Albus: bloco e painel no app, com preset, cenas, automação e desfazer (2026-12-31)
  - [x] Albus: aprovado de ouvido pelo usuário, tocando (2026-12-31)
  - [ ] Albus: comparado com captura
- **Evidências, primeira versão do Dreamer (2026-12-29):**
  - **Solução:** quatro redes lineares ligadas às válvulas por poucas portas não lineares (`Source/dsp/TubeCircuit.h`, método K), resolvidas por Newton a cada amostra. Inversor, potência, transformador, alto-falante e realimentação formam uma rede só, sem atraso no laço. A peça comum serve aos próximos amps. Sem dependência nova.
  - **Peças, com fonte** (`Tests/spice/amps.py`): válvulas ajustadas às curvas da RCA (grade da 12AX7: medida por Dempwolf e Zoelzer, DAFx-11); [Hammond 1750H](https://www.hammfg.com/files/parts/pdf/1750H.pdf), substituta direta do transformador original; impedância do [Jensen C12K-2](https://www.jensentone.com/specification-sheet/481), medida pelo fabricante; GZ34 pela folha da Philips.
  - **Contra o esquema:** as 14 tensões de repouso anotadas saem entre −6 % e +12 %, sem nenhum ajuste.
  - **Contra o ngspice:**

    | Medida | Pior caso |
    |---|---|
    | tensões de repouso | 0,3 % |
    | pequeno sinal em cinco pontos do circuito, 40 Hz a 12 kHz, 10 posições dos knobs | 0,2 dB |
    | nível de 0,1 a 37 W; THD; queda da fonte (de 409 a 361 V) | 0,03 dB; 0,3 ponto; 0,1 V |
    | forma de onda de uma nota, com a potência saturando | −53 dB |

    Prova que o DSP resolve o circuito, com as mesmas equações de válvula. Não prova que soa como um amp físico.
  - **CPU** (Apple M5; o Amp por captura, 160 µs na mesma rodada):

    | Situação, 48k/128 | Média | % do prazo |
    |---|---|---|
    | guitarra gravada, Volume 30 a 80 % | 180 a 200 µs | 7 % |
    | sinal de teste forte e agudo, no app | ~250 µs | 9,5 % |

    A % é a mesma a 96 e 192 kHz, porque o circuito roda perto de 192 kHz em qualquer host (4x, 2x e direto). O pré, com três válvulas, é um quarto do custo; a potência e a fonte, o resto.
  - **Latência:** 6 amostras a 48 kHz (0,125 ms), 4 a 96 kHz e 0 a 192 kHz. Memória: 11 KB por bloco, mais ~200 KB comuns.
  - **Aliasing** (0,25 V a 1,23 / 2,21 / 3,31 kHz): −97 / −67 / −53 dB com o Volume no meio; −51 / −42 / −34 dB no máximo.
  - **Com guitarra real:** com a IR "OH 112 DLXVRB V30", o equilíbrio por faixa fica a até 3 dB da captura do Super Reverb do usuário de 120 Hz a 4 kHz, e até 5 dB acima dela abaixo de 120 Hz. São amps, alto-falantes e microfones diferentes: mostra parentesco, não fidelidade.
  - **Achado no caminho:** o Newton divergia com agudos fortes. Causas: a tela da 6V6 com uma amostra de atraso e a curva da placa negativa. Corrigidas, e o teste cobre até 3 V de entrada em quatro taxas.
  - **Revisão independente:** nenhum defeito bloqueante. A leitura do esquema foi refeita, componente a componente, e conferiu; os oito pedais que dividem código com o amp saem bit a bit iguais. Corrigido: amostras absurdas de um bloco com defeito travavam a saída.
  - **Testes:** `TimbrexAmpTests` (novo) e a suíte completa. Sem tocar, sem DAW e sem Windows por enquanto.
  - **Aproximações:**
    - transformador e alto-falante de reposição, não os originais; sem saturação do núcleo (a Hammond dá menos de 1 % a 70 Hz);
    - ressonância do alto-falante medida ao ar livre: dentro do combo ela é mais baixa e larga, então o grave perto de 80 Hz deve estar forte demais;
    - capacitância do enrolamento e choke estimados; sem zumbido da rede;
    - 12AT7 com a corrente de grade da 12AX7;
    - Miller fixo entre as redes.
  - **Para comparar com o amp certo:** ["Fender Deluxe Reverb 67 All Straight"](https://www.tone3000.com/tones/fender-deluxe-reverb-67-all-straight-70554), circuito AB763, só o amp, com um modelo do canal Vibrato. A licença T3K permite usar, não redistribuir. A página não diz os knobs nem o nível de entrada. O download é da conta do usuário.
  - **Escuta:** `~/Documents/Timbrex/Escuta/dreamer-2026-12-29/index.html`, com as gravações do usuário.
- **Evidências, primeira versão do Vocare (2026-12-30):**
  - **Solução:** a do Dreamer, com três redes em vez de quatro (`Source/dsp/Vocare.*`). O pentodo, o passo do Newton e a previsão passaram do Dreamer para `TubeCircuit.h`; o som do Dreamer não mudou (−187 dB de diferença, arredondamento).
  - **Contra as folhas:** 10 das 13 tensões anotadas saem a até 5 %; as duas do catodo do inversor, a 10 %, e a do catodo do Top Boost, a 16 %.
  - **Contra o ngspice:**

    | Medida | Pior caso |
    |---|---|
    | 14 tensões de repouso | 0,1 % |
    | pequeno sinal em cinco pontos, 40 Hz a 12 kHz, 11 posições dos knobs | 0,3 dB |
    | nível até 38 W; THD; queda da fonte (de 320 a 287 V) | 0,01 dB; 0,05 ponto; 0,1 V |
    | forma de onda de uma nota, com a potência saturando | −48 dB |

  - **Contra um AC30 físico do começo dos anos 60**, medido em bancada por [Zollner](https://www.gitec-forum-eng.de/wp-content/uploads/2019/02/poteg-10-05-12-vox-marshall-fender.pdf) (só a potência; `amps.py --physical`):

    | | Medido | Modelo |
    |---|---|---|
    | 3º harmônico a 5 / 15 / 30 W, 8 Ω | −44 / −36 / −26 dB | −45 / −33 / −23 dB |
    | 3º harmônico a 9 / 21 / 30 W, 16 Ω | −39 / −24,5 / −15,5 dB | −37 / −20 / −12 dB |
    | potência máxima, 8 / 16 Ω | 42 / 34 W | 39 / 30 W |
    | agudos com o Cut aberto, 2 / 5 / 10 kHz | +4,5 / +8,3 / +11 dB | +3,6 / +6,5 / +8,9 dB |
    | agudos com o Cut fechado, 2 / 5 / 10 kHz | −7,2 / −11,7 / −14,4 dB | −7,4 / −12,2 / −15,8 dB |

    Ainda distorce um pouco mais e tem um pouco menos de agudo que esse exemplar. Os graves não são prova independente: a indutância do transformador foi escolhida por eles.
  - **Hipótese corrigida:** a primeira EL84 usava a forma da 6V6 e dava 5 a 8 dB de 3º harmônico a mais que o amp medido. As folhas da Mullard e da Philips mostram que a placa age pela mesma lei da grade, ~415 vezes mais fraca. Refeita assim, a diferença caiu para até 3 dB em 8 Ω e 5 dB em 16 Ω.
  - **Contra captura** (não é o amp físico: "Vox AC 30.nam", da pasta do usuário, com gabinete, sem dizer canal, knobs nem origem): com o Dreamer Cab, Volume 5 e Cut 3, o equilíbrio fica a até 3 dB dela de 120 Hz a 4 kHz, no dedilhado. Abaixo de 120 Hz o Vocare tem 8 dB a mais. Mostra parentesco, não fidelidade.
  - **CPU** (Apple M5, média; entre parênteses, com os knobs girando): 6 % do prazo em 48k/32, 48k/128, 96k/64 e 192k/32 (11 %). No callback do app, com sinal forte: 265 µs em 48k/128 (10 %; o Dreamer, 253).
  - **Latência:** 6 amostras a 48 kHz, 4 a 96 kHz e 0 a 192 kHz, como no Dreamer.
  - **Aliasing** (0,25 V a 1,23 / 2,21 / 3,31 kHz): −80 / −50 / −49 dB com o Volume no meio; −37 / −37 / −30 dB no máximo. Pior que o do Dreamer.
  - **Revisão independente:** nenhum bloqueante; a leitura do esquema foi refeita peça a peça e conferiu.
  - **Aproximações:**
    - transformador: Hammond 1750V, substituto do original; indutância com corrente de trabalho estimada (30 H; 6,3 H a 1 V no catálogo); sem saturação do núcleo;
    - fonte: a resistência do enrolamento não é conhecida; o pico foi calibrado para dar os 320 V da folha. Com os 280 V do enrolamento lidos como tensão sem carga, sairiam só 270 a 316 V;
    - alto-falante: Celestion Blue de 8 Ω medido sem gabinete, no lugar dos dois de 16 Ω em paralelo;
    - sem o zumbido de 100 Hz da fonte, que Zollner mostra modulando o som saturado do original;
    - consumo dos canais que ficam ligados (4,8 mA) estimado; grade da EL84 com a curva da 6V6.
  - **Chave Mode:** cada modo comparado com o ngspice (0,3 dB em 14 posições). Tocando, o maior salto na troca é igual ao do som normal, e o volume não sai do intervalo entre os dois modos (0,01 dB). Bright é idêntico, bit a bit, ao Vocare de antes da chave (revisão independente, sem bloqueante).
  - **Suíte completa, com as falhas:**

    | Execução | Resultado |
    |---|---|
    | 1ª, 2026-12-30 | **reprovada:** 8 de 9. Troca do Volume de 0 a 10 a 1,44x: a régua não servia para um amp cuja fonte cede; o teste passou a comparar com a mesma nota no Volume 10 |
    | 2ª | **reprovada:** 8 de 9. p99 do Big Fuzz a 192 kHz; ao repetir só esse teste, passou. Ver "Medições intermitentes" |
    | 3ª, com a chave Mode e o código final | aprovada: 9 de 9. Antes dela, a galeria sozinha falhou em 1 de 4 execuções; ver "Medições intermitentes" |
  - **Antes do commit `5d0e65a` (2026-12-30):** build atualizado e nova suíte completa aprovada, 9/9 em 752,56 s. O comando invólucro falhou depois dos testes ao tentar atribuir à variável reservada `status` do zsh; os logs confirmam o build e os nove testes aprovados. As falhas anteriores continuam registradas acima.
  - **Não testado:** DAW e Windows.
  - **Escuta:** `~/Documents/Timbrex/Escuta/vocare-2026-12-30/index.html`, com a comparação do capacitor de 100 pF.

- **Evidências, Albus (2026-12-30 e 31):**
  - **Solução:** a do Dreamer e do Vocare, com três redes (`Source/dsp/Albus.*`). Com o canal limpo, a rede do overdrive não é calculada.
  - **Contra o amp medido:** as sete tensões anotadas no nº 124 saem a até 4 %; só os 440 V da placa foram usados para calibrar. A potência saturada dá uns 100 W, o que o amp declara.
  - **6L6GC, nova:** ajustada às curvas da GE de 1959, com corrente de grade própria. O push-pull nominal da folha, que não entrou no ajuste, dá 57 W a 2,2 % no modelo e 55 W a 1,8 % na folha. Nos outros dois pontos, com 270 V de tela, o modelo dá 14 a 19 % menos potência: o Albus não trabalha ali.
  - **Contra o ngspice:**

    | Medida | Pior caso |
    |---|---|
    | 14 tensões de repouso | 0,14 % |
    | pequeno sinal em cinco pontos, 40 Hz a 12 kHz, 23 posições dos knobs e chaves | 0,3 dB |
    | nível até 100 W; THD; queda da fonte (de 442 a 388 V) | 0,14 dB; 1,5 ponto; 0,1 V |
    | forma de onda de uma nota: limpo saturando a potência / overdrive | −63 / −48 dB |

  - **CPU, 48k/128, guitarra gravada:** 150 a 176 µs limpo e 204 a 227 com overdrive (o Dreamer, 195 a 204). Girando knobs sem parar, 12 % do prazo. Memória: 31 KB por instância.
  - **Latência:** 6 amostras a 48 kHz, 4 a 96 e 0 a 192, igual nos dois canais.
  - **Trocas tocando:** 18 trocas de knob, chave e canal, a 48 e 192 kHz, até 1,14x o regime. Nenhuma alocação.
  - **Aliasing** (0,25 V a 1,23 / 2,21 / 3,31 kHz): −91 / −87 / −86 dB no limpo; −59 / −45 / −39 com overdrive; −35 / −34 / −34 com tudo no máximo.
  - **Achados no caminho:** a carga do overdrive sobre o pré girava a fase dos graves e deixava a nota a −25 dB; entrou na rede. O capacitor do Jazz, encolhido aos poucos, saltava 1,9x a 192 kHz; agora quem abre é o contato.
  - **Valores iniciais dos knobs:** com tudo no meio, o limpo sai uns 15 dB abaixo do Dreamer, e o overdrive, uns 20 acima do limpo. Começam em Volume 60, Treble 50, Middle 60, Bass 45, Overdrive 60, Ratio 12, Master 70 e Presence 40 %: o limpo fica a uns 3 dB do Dreamer, e o overdrive, de 3 a 6 dB acima do limpo.
  - **Bloco:** 14 parâmetros por instância, 56 no total, no fim da lista; os 821 anteriores não mudam de lugar. No callback do app, em 44,1k/128, 226 µs no limpo (o Dreamer, 252).
  - **Revisão independente do circuito:** nenhum bloqueante; a leitura do esquema foi refeita peça a peça e conferiu. Corrigidos: ligar o overdrive 100 ms depois de tocar forte dava um baque de 3,4 V no alto-falante, hoje de 0,4 V; e o teste de girar knobs, que só media estalo, agora confere que o som chega ao ajuste novo.
  - **Revisão independente dos blocos (2026-12-31):** nenhum bloqueante para commit. Trocar de propósito dois parâmetros de lugar passava nos testes; agora o bloco é comparado com o circuito nos mesmos ajustes, e o teste pega. O botão direito deixou de trocar o falante no cartão do Albus Cab.

### TBX-714: Chave 808 / TS9 no Green Drive
- **Papel:** dsp-engineer · **Depende de:** TBX-712 (Green Drive)
- **Origem:** pedido do usuário (2026-12-21): uma chave no Green Drive para mudar o voicing entre o TS808 e o TS9, se for possível.
- **Contexto:** Segundo o Keen, os dois circuitos são iguais, menos o op-amp e os 2 resistores do buffer de saída (808: 100 Ω e 10k; TS9: 470 Ω e 100k). A diferença de nível é desprezível (0,5%). O que muda de verdade é como o seguidor de emissor da saída empurra a entrada do amp: no 808 a impedância na descida cai pela metade (~5k).
- **Estudo antes de implementar:**
  - modelar o seguidor de emissor assimétrico (subida com impedância baixa, descida pela carga) contra a entrada de uma válvula, e medir se dá diferença acima de ~0,5 dB ou em harmônicos;
  - o op-amp (JRC4558 e outros), que o Keen aponta como a maior fonte de diferença, pela recuperação nos cantos do clipping; ver se existe dado medido para modelar;
  - se a diferença medida for pequena demais para ouvir, perguntar ao usuário antes de colocar uma chave que quase não muda o som. Também vale considerar como alternativa as mods clássicas (mais graves: 0,1 µF no lugar dos 47 nF; clipping assimétrico).
- **Aceite:**
  - [x] diferença entre 808 e TS9 medida (resposta, harmônicos, nível) e registrada; decisão do usuário se a chave entra
  - [x] se entrar: chave no bloco Green Drive, sem estalo ao trocar; presets antigos do Green Drive carregam como TS9 (o som de hoje)
  - [x] aprovação de ouvido do usuário
- **Evidências (2026-12-21):**
  - **Fontes:** R.G. Keen, "The Technology of the Tube Screamer": TS808, TS9 e TS9 reissue são a mesma placa; só mudam o op-amp e os dois resistores de saída (808: 100 Ω e 10k; TS9: 470 Ω e 100k), e os originais usavam o mesmo JRC4558. O próprio Keen calcula a diferença de amplitude como inaudível.
  - **Implementado:** parâmetro `greendrive<n>.mode` {TS9, TS808}, padrão TS9, versionHint 3; um ganho com rampa de 50 ms junto do Level. TS9 sai bit a bit igual a antes (hash da saída inteira idêntico); preset sem `mode` carrega como TS9.
  - **Medido:** o TS808 sai **−0,046 dB** em relação ao TS9, plano de 40 Hz a 10 kHz, com os mesmos harmônicos e o mesmo clipping. Troca sem estalo, 0 alocações, latência igual (6 amostras). `ctest` 7/7.
  - **Fora do modelo (inaudível ou sem medida):** o corte do acoplamento de saída (0,03 dB em 20 Hz), a impedância de descida do seguidor (sem efeito numa captura NAM) e o corte do seguidor do 808, que só aparece com mais de ~1,7 V na entrada (pode importar com um Boost forte na frente).
  - **Aprovado pelo usuário, tocando (2026-12-22)):** a chave fica como está. Ele percebeu pouca diferença entre os modos, o que bate com a medida (0,046 dB).

### TBX-715: Excluir o Drive genérico
- **Papel:** developer + dsp-engineer · **Depende de:** nada além do Green Drive, que já existe
- **Decisão do usuário (2026-12-21):** o substituto do Drive genérico é o **Green Drive**. Presets e sessões com o bloco `drive` migram para o `greendrive` (em todos os modos do Drive), em vez de manter o Drive como legado oculto; a tarefa não espera mais o Big Fuzz nem o Boost.
- **Origem:** pedido do usuário (2026-12-21): o Drive genérico (TBX-401; boost, overdrive e fuzz por waveshaper) sai do Timbrex quando os pedais modelados o cobrirem. Substitui a decisão do TBX-712 de renomeá-lo para "Ember".
- **O que pesa:**
  - Três presets de fábrica usam o bloco `drive`: `crunch`, `highgain` (2 vezes) e `solo`.
  - Presets do usuário e sessões de DAW com o Drive também precisam abrir.
  - Ao sair, libera 2 instâncias do pool (`kPoolSize`), que está cheio.
- **Avaliar antes de decidir:** manter o Drive como **bloco legado, oculto do catálogo** (some do menu de blocos, mas presets e sessões antigos continuam abrindo com o som de hoje), contra migrar o preset para o pedal novo (versão nova do formato, como no TBX-415). O legado preserva o som e a automação sem migração; a migração tira o código, mas muda o som dos presets antigos.
- **Aceite:**
  - [x] substitutos prontos e aprovados para cada modo relevante do Drive, inclusive o Boost (TBX-720)
  - [x] decisão do usuário entre legado oculto e migração, com os prós e contras medidos (quanto cada preset antigo muda de som na migração)
  - [x] compatibilidade: presets de fábrica, presets do usuário e sessões de DAW antigos com o Drive abrem sem erro e com o comportamento decidido, coberto por teste
  - [x] presets de fábrica regravados com os pedais novos e aprovados de ouvido
  - [x] se legado: o Drive não aparece no catálogo nem no menu de adicionar, mas carrega de presets e sessões; se migração: bloco, parâmetros, DSP (`Source/dsp/Drive.*`, se nada mais usar) e testes do Drive removidos; `ctest` verde nos dois casos
- **Evidências (2026-12-22):**
  - **Formato v3** (`migrateV2toV3`, ADR-005): `driveN` vira `greendriveN` (TS9) na mesma posição, com o mesmo bypass; vale para arquivo, sessão do host e estado XML antigo. Mapeamento medido por modo com guitarra sintética: Drive (gain − 20)/16 em boost e overdrive e (gain − 18)/12 em fuzz; Tone pela energia de 2,5 a 10 kHz; Level pelo RMS do Drive antigo.
  - **Boost de compensação (decisão além do pedido, a confirmar):** em ganho alto o Green Drive sai até 16 dB mais baixo que o Drive antigo; quando falta 1 dB ou mais, a migração põe um **Boost** logo depois, com o mesmo bypass. Nível final a ±2 dB com um drive (até 5,7 dB com entrada muito fraca ou muito forte).
  - **Presets de fábrica regravados,** um Boost a mais em cada (2,3 / 3,2 / 7,9 dB): saída a +0,39 dB (Crunch), +0,19 dB (High Gain) e +0,46 dB (Solo) da antiga. Timbre: menos grave (−3,6 a −6 dB em 80–250 Hz), mais médio (+1 a +2,5 dB) e, no High Gain, menos agudo (−4 dB). Ajustados pela medida da cadeia inteira, não são a saída literal da migração: ela daria Boost de 3,9 dB no Crunch e 8,8 dB no Solo, e o `makeup` do compressor do Solo subiu de 4 para 5,4 dB. Uma cópia v2 do Crunch salva pelo usuário abre, portanto, com ~1,6 dB a mais de Boost que o de fábrica. Alternativa sem o Boost: Crunch ~2,8 dB mais baixo na entrada do amp, High Gain ~2 dB, Solo ~8 dB antes do compressor.
  - **Removido:** `Source/dsp/Drive.*`, bloco e parâmetros `drive`, testes e entradas do CMake. `kPoolSize` 58 → 56, 28 tipos, 335 parâmetros. Print do README e `docs/ARCHITECTURE.md` atualizados.
  - **Deixa de funcionar:** automação e mapeamentos do host em `drive1.*`/`drive2.*` (só o valor salvo migra). Preset antigo com 2 drives e já com Green Drive ou Boost perde blocos, com aviso, por causa do limite de 2 por tipo (o TBX-702 tira esse limite).
  - **Testes:** `testDriveMigration` (3 modos, com e sem bypass, dois drives, id ocupado, sem instância livre, sessão v2, XML antigo, presets de fábrica sem aviso). `ctest` 7/7.
  - **Revisão de código (2026-12-22), corrigida:** drive sem vaga deixava o Boost de compensação órfão na cadeia; com uma vaga para dois drives, ficava o segundo em vez do primeiro; `nan` no estado XML antigo estragava os knobs. Os três com teste que falhava antes. Testes novos também para v1 com drive, parâmetros ausentes e fora da faixa, e a contagem dos 5 presets de fábrica. `ctest`: 6/7 na suíte completa com a máquina sobrecarregada (dois limites de tempo de CPU do Big Fuzz); o `TimbrexEffectsTestsA` passou ao rodar sozinho.
  - **Não coberto por teste:** nível da migração com gain abaixo de 14, tone abaixo de 3 kHz ou `level` positivo (o Drive antigo já saiu do código).
  - **Retirada confirmada pelo usuário (2026-12-22):** os blocos atuais atendem ao que ele precisa. O bloco, o DSP e os parâmetros já tinham saído (commit 550d4d4); reconferido em 2026-12-22.
  - **Presets de fábrica Crunch, High Gain e Solo:** ouvidos e aprovados pelo usuário (2026-12-22), com os Boosts.

Comum aos pedais novos (TBX-716 a TBX-720): pedido do usuário (2026-12-21). Cada um vira um bloco próprio, modelado do circuito como o Green Drive (`Source/dsp/GreenDrive.*`), com 1,0 = 1 V, knobs de 0 a 1, `linearResponse` do esquema para os testes e aprovação de ouvido. **Estudo de viabilidade e ordem aprovados pelo usuário em 2026-12-21.**
- **Variantes (decisão do usuário, 2026-12-21):** um bloco por variante continua sendo a preferência. Exceção: chave interna quando as variantes compartilham a mesma arquitetura de DSP e a escolha agrega valor sem complexidade desnecessária (Yellow Distortion, Rato, Cruncher e Big Fuzz).
- **Oversampling por pedal:** avaliado em cada um (fidelidade, aliasing e CPU); 4× não é obrigatório. Cada tarefa registra o fator escolhido, com a medida de aliasing e de CPU que o justifica.
- **Chaves de modo:** trocar o modo não estala (rampa ou crossfade) e os testes cobrem cada modo.
- **Reaproveitamento:** Rato, Yellow Distortion e Cruncher clipam com diodos ao terra (com R em série e capacitor), e não na realimentação como o Green Drive. O resolvedor desse nó (trapézio + Newton, com o tipo de diodo como parâmetro: 1N914/4148, LED, BAT41) vira código comum no segundo pedal que o usar, não antes. O Big Fuzz tem outro tipo de estágio (transistor com realimentação) e não reaproveita o resolvedor.
- **Limite de instâncias:** cada tipo tem `maxInstances` (2) instâncias criadas no pool desde a abertura do app, com os parâmetros sempre expostos ao host. Todas são preparadas no `prepareToPlay`. O `kPoolSize` (`Source/chain/Chain.h`) é o tamanho da cadeia e precisa ser ≥ a soma das instâncias. Hoje (2026-12-22): 28 tipos, 56 de 56.
  - Até o TBX-715: cada tarefa que cria um tipo sobe o `kPoolSize` em 2 e atualiza a contagem de parâmetros do `testParameters`. O teste confere que a soma das instâncias cabe no `kPoolSize`.
  - Conta (2026-12-22): hoje 27 tipos e 54 instâncias (o Rotary, TBX-414, entrou fora da conta original). Com o Big Fuzz e o Boost, 29 tipos e 58 instâncias; com o TBX-715 tirando o Drive genérico, 28 tipos e 56. O TBX-702 tira o teto fixo por tipo.
  - Custo real de cada tipo: ~2 × (3 a 6) parâmetros a mais no host, a memória de 2 instâncias e o tempo do `prepare`. Cada tarefa mede a memória por instância.
  - TBX-702 (feito): 4 instâncias por tipo, criadas sob demanda; `kPoolSize` = tipos × 4.
- **Licenças:** ChowDSP BYOD é GPL-3 (compatível com AGPL-3) e serve de comparação; o Big-Bubble-Muff (MIT) serve de referência para o Big Fuzz. Do ElectroSmash usam-se só valores de componentes (dados), não o texto.

### TBX-716: Yellow Distortion (Boss DS-1 e DS-1W)
> **Corrigido no TBX-728 (Drive Review):** o booster estava 3 a 4 dB baixo nos graves (βF 70 → 200; o coletor repousa em 4,6 V, não 5,8 V). O resto das evidências vale.
- **Papel:** dsp-engineer · **Relacionado a:** TBX-712 (Drives clássicos). Ver o parágrafo comum acima do TBX-716 (Yellow Distortion).
- **Referências:** ElectroSmash, análise do DS-1 (revisão pós-1994); esquema do DS-1W traçado no freestompboxes (dylan159, fonte única, amador); Yeh, Abel e Smith, DAFx-07 (modelo do DS-1).
- **Circuito (DS-1):** buffer → booster a transistor (~35 dB, satura de forma assimétrica) → op-amp com o Distortion (0 a 27 dB) → 2 × 1N4148 ao Vref com 2,2k e 10 nF → tone (passa-baixas 6,8k/0,1 µF e passa-altas 22 nF/6,8k, pot de 20k; vale de médios perto de 500 Hz) → Level.
- **DS-1W (esquema traçado):** Standard com 1 par de diodos; Custom com 2 pares em série e 470 Ω (limiar ~2×, o que bate com os +6 dB que a Boss cita), tone com 33 nF/68 nF (vale mais raso) e Level com carga de 47k. Alguns valores da realimentação do Custom estão ilegíveis ou suspeitos.
- **Controles:** Distortion, Tone e Level (lineares, como no esquema) e a chave Standard/Custom.
- **DSP:** 3 não linearidades (booster e trilho do op-amp sem memória; nó dos diodos com Newton). Complexidade média (Standard) e média-alta (Custom). CPU estimada em 1,3 a 1,8× o Green Drive (a medir).
- **Riscos:** o Custom depende de um único esquema traçado; o vale do tone diverge entre as fontes (−20 dB x −14,5 dB); trocar de modo sem estalo.
- **Decisão do usuário:** a chave Standard/Custom fica. Se o Custom não puder ser validado por inteiro contra o esquema, a tarefa documenta quais características dele são aproximações sonoras (e de onde vêm), sem apresentá-las como modelo do circuito.
- **Aceite:**
  - [x] pequeno sinal igual à fórmula do esquema (Distortion e Tone em 0, 0,5 e 1; 100 Hz a 8 kHz; ±0,5 dB); 72 Hz com Distortion máximo (corrigido: no mínimo o corte é ~3 Hz); vale de médios perto de 500 Hz
  - [x] clipping simétrico; Custom com pico ~2× o do Standard; troca de modo sem estalo
  - [x] Custom: cada estágio marcado como "conferido no esquema" ou "aproximação sonora", com a fonte; as aproximações registradas nas Evidências
  - [x] oversampling escolhido por medida (aliasing abaixo de −60 dB com ganho alto, CPU); sem NaN/Inf; nenhuma alocação na thread de áudio; CPU e latência medidas
  - [x] presets, automação e desfazer; aprovação de ouvido do usuário
- **Evidências (2026-12-22):**
  - **Implementado:** `Source/dsp/YellowDist.*`, bloco `yellowdist` (Distortion, Tone, Level e Mode Standard/Custom, padrão Standard, versionHint 3). `kPoolSize` 48 → 50. Código comum: `solveDiodeChain` (diodos em série com resistor) e `solveOpAmp` (saiu do Rato) em `PedalBase.h`.
  - **Fontes:** ElectroSmash, análise do DS-1 (revisão DS1-A; espelho electrosmash.mas-effects.com); esquema do DS-1W traçado por dylan159 no freestompboxes (lido pelo Wayback, mais a simulação de tone e o "DS-R" do mesmo autor); folha do NJM2904.
  - **DS-1 (Standard):** booster por Ebers-Moll completo, calibrado (βF 70, Is 1e-14) para reproduzir as duas medidas do ElectroSmash (coletor em 5,73 V, ganho de 34,9 dB). Op-amp NJM2904 (GBW 0,6 MHz, slew 0,5 V/µs), ganho de 0 a 26,9 dB, um par de 1N4148 ao Vref, tone e Level do esquema. A realimentação do op-amp entra como rede física com os estados dos capacitores (como filtro de coeficientes, mexer no Distortion estalava).
  - **Divergências resolvidas pela fórmula do esquema:** o vale do tone fica em 680 Hz e −14,8 dB (bate com a simulação do dylan159 e com os −14,5 dB, não com −20 dB nem com os 500 Hz do texto do ElectroSmash); o corte de 72 Hz é com o Distortion no **máximo** (no mínimo, ~3 Hz).
  - **Custom, estágio por estágio:** conferidos no esquema o booster e os buffers, a realimentação (R39, R40, R43), o clipe (2 pares em série com 470 Ω, a chave pondo em curto no Standard), o tone (33 nF/68 nF) e o Level (carga de 47k). **Aproximações sonoras:** capacitores SMD sem valor no traçado (C2, C8, C11, C33 com os do DS-1; C30 = 2,7 nF, do "DS-R" do mesmo autor), o op-amp discreto do DS-1W modelado como o NJM2904, diodos genéricos como 1N4148. **Não modelado:** R36/C26 (o próprio autor desconfia do valor e os omite), R4 de 1 M e C28 de 1 µF (só abaixo de ~5 Hz ou iguais nos dois modos).
  - **Custom x Standard, medido:** pico no nó dos diodos 2,81× (saída 2,25×); com Distortion no máximo o Custom concentra o ganho abaixo de ~400 Hz (−9 a −12 dB de 1 a 5 kHz) e o vale do tone fica raso. Mais grave, menos "fizzy" e mais alto.
  - **Testes:** pequeno sinal igual à fórmula nos dois modos (erro até 0,04 dB até 6 kHz e 0,48 dB em 10/16 kHz), nas quatro taxas; clipe simétrico no Standard; troca de modo sem estalo; NaN, estéreo, 0 alocações; preset sem `mode` carrega Standard. `ctest` 7/7.
  - **Oversampling 4×**, com o aliasing abaixo do alvo: −43,6 / −35,5 / −30,5 dB a 1,23 / 2,21 / 3,31 kHz no Standard (nas notas graves, −53 a −75 dB). A borda do clipe (limitada pelo slew) passa dos 96 kHz do 4×. O 8× dá −57,7 dB, mas custaria 55% do bloco no pior caso a 192 kHz. CPU a 4×: 4,5% (L = R) e 8,6% (L ≠ R) a 48 kHz.
  - **Revisão (code-reviewer) e correções, 2026-12-22:**
    - **R40 compartilhado no Custom:** o esquema mostra saída → R35 → nó A → R40 → nó F, com o ramo R43 + C30 e o R44 até o clipe saindo de F. Agora modelado assim: a corrente do clipe cai no R40 antes da realimentação. Custom − Standard com Distortion no máximo passou a ter mais agudo (−10,4 dB em 2 kHz, antes −11,8); o pico quase não muda (2,79×). O aliasing do Custom piorou ~6 dB (−42,6 dB a 1,23 kHz), um efeito físico do modelo.
    - **Newton que não convergia (achado pelos contadores do commit abb2399):** o do op-amp (Rato e Yellow) ciclava com a tanh saturada; agora é Newton com salvaguarda (bisseção quando o passo não reduz o erro pela metade), com 0 esgotadas nas quatro taxas. O do booster parava contra limites que não eram do circuito (a base vai a −20 V com 10 V na entrada); agora usa o limite de junção do SPICE (`pnjlim`), com 0 esgotadas até 100 V de ruído e CPU 8 a 15% menor.
    - Textos: o Standard é o DS-1 (DS1-A) e o Custom é o DS-1 com as mudanças da posição Custom do DS-1W, com as aproximações listadas. C28 de 1 µF não modelado: o corte com Distortion no máximo iria de 72 Hz a 34 Hz (+2,1 dB em 72 Hz). NaN recupera para o estado de repouso do pedal (antes ficava um estouro de ~0,09 V). Latência medida pela fase: 6,000 amostras, igual à informada. C7 = 0 sem modo parasita.
  - **Aprovado pelo usuário, tocando (2026-12-22)):** Standard e Custom, com pouca diferença percebida entre eles. O aliasing fica acima do alvo de −60 dB (ver acima) e foi aceito assim. O Custom continua sem referência independente.

### TBX-717: Rato (Pro Co RAT e RAT 2)
- **Papel:** dsp-engineer · **Relacionado a:** TBX-712 (Drives clássicos). Ver o parágrafo comum acima do TBX-716 (Yellow Distortion).
- **Referências:** ElectroSmash, análise do RAT; histórico das revisões (paulreno.com); simulação LTSpice do RAT 2 (GitHub, JoshFalejczyk); Mouse Drive do ChowDSP BYOD (GPL-3), só para comparação.
- **Circuito:** entrada (22 nF/1M) → LM308 não inversor, ganho 1 + Distortion/Zi (dois RC ao terra: 560 Ω + 4,7 µF e 47 Ω + 2,2 µF; até ~45 dB nos médios e ~67 dB acima de 1,5 kHz), limitado pelo GBW (~1 MHz) e pelo slew (~0,3 V/µs) → 1k e 2 × 1N914 ao terra → Filter (1,5k + pot 100k com 3,3 nF: ~32 kHz a ~475 Hz, horário escurece) → seguidor JFET → Volume.
- **Versões:** o RAT 2 (1988) é o circuito de 1981 mais o LED; o LM308 virou OP07 por volta de 1996 a 2005. A diferença sonora é pequena e só aparece em relatos.
- **Decisão do usuário:** chave com dois modos, na mesma arquitetura de DSP, trocando só os parâmetros de cada revisão:
  - **Vintage:** versões clássicas com LM308 (com o capacitor de compensação de 30 pF).
  - **Modern:** versões recentes com OP07.
  - Modelar as diferenças reais (resposta em frequência pelo GBW, slew rate, saturação e excursão do op-amp, comportamento dinâmico) a partir dos dados de cada componente e revisão. Não exagerar as diferenças para justificar a chave: se a medida mostrar diferença pequena, ela fica pequena.
- **Controles:** Distortion, Filter e Volume (pots A, como no esquema) e a chave Vintage/Modern.
- **DSP:** estágio linear com o GBW na função de transferência (bilinear, em double), excursão e slew limitados, nó dos diodos com Newton e o Filter como carga. Complexidade média. CPU estimada em 1,1 a 1,4× o Green Drive (a medir).
- **Riscos:** GBW, slew e excursão do LM308 têm ±30% de dispersão entre as fontes; taper do Filter incerto; calibrar ouvindo.
- **Aceite:**
  - [x] pequeno sinal igual à fórmula do esquema com o GBW; ganho de ~45 dB entre 60 Hz e 1,5 kHz no máximo; Filter em ~475 Hz e ~32 kHz (−3 dB)
  - [x] pico depois dos diodos em ~±0,6 V; slew nunca acima do do op-amp de cada modo; THD crescente com o Distortion
  - [x] Vintage e Modern: GBW, slew e excursão de cada op-amp com a fonte registrada; resposta, harmônicos e envelope medidos nos dois modos e a diferença registrada como saiu, sem ajuste para aumentá-la; troca de modo sem estalo
  - [x] oversampling escolhido por medida (aliasing e CPU); sem NaN/Inf; nenhuma alocação na thread de áudio; CPU e latência medidas
  - [x] presets, automação e desfazer; aprovação de ouvido do usuário, nos dois modos
- **Evidências (2026-12-22):**
  - **Implementado:** `Source/dsp/Rato.*` sobre o `PedalBase`, bloco `rato` (Distortion, Filter, Volume e Mode Vintage/Modern, padrão Vintage, versionHint 3). `kPoolSize` 46 → 48. O resolvedor do nó dos diodos ao terra saiu do Centauro para `PedalBase.h` (`solveDiodeNode`), com o som do Centauro bit a bit igual (hash da saída idêntico antes e depois).
  - **Fontes:** esquema do RAT 2 (simulação LTSpice de JoshFalejczyk, todos os R e C), datasheets do LM308 (TI SNOSBS5A, tabela do LM108) e do OP07 (TI SLOS099H), documentação do GuitarPedal (Torvalds). A página do ElectroSmash está fora do ar.
  - **Op-amp modelado:** integrador de polo dominante com entrada em tanh e saída presa nos trilhos, resolvido por amostra. LM308: GBW 1 MHz, slew 0,25 V/µs, trilhos ±3,5 V. OP07: 0,6 MHz, 0,3 V/µs, ±2,5 V.
  - **Calibração (não vem do esquema):** ganho do seguidor JFET (0,972), taper A do Filter (as fontes divergem), polarização de entrada de 1 M (só muda abaixo de 7 Hz). A assimetria de trilhos medida de um OP07 (rat.md) ficou de fora: a fonte não diz a alimentação e ela sozinha seria a maior diferença entre os modos.
  - **Vintage x Modern, medido sem ajuste:** a diferença está no agudo com Distortion alto (Modern −4 a −5 dB acima de 1,5 kHz); saturado, quase igual (−0,27 dB, harmônicos iguais a 0,1 dB), porque o diodo manda. Slew medido igual ao do componente.
  - **Medidas:** pequeno sinal igual à fórmula nos dois modos (erro até 0,06 dB até 6 kHz e 0,41 dB em 10/16 kHz), nas quatro taxas. O Filter tem −3 dB em 542 Hz e 18,5 kHz com os diodos parados (o roteiro de 475 Hz e 32 kHz ignora o R6 e a carga do JFET). Patamar do clipe em ±0,61 V (Vintage) e ±0,59 V (Modern).
  - **Oversampling 4×** (2× reprova; aliasing a 4× de −52 a −57 dB a 1,23/2,21 kHz). Latência 6 amostras. CPU 2,5% (L = R) e 5,2% (pior caso) a 48 kHz. Troca de modo sem estalo; 0 alocações. `ctest` 7/7.
  - **Aprovado pelo usuário, tocando (2026-12-22)):** Vintage e Modern, com pouca diferença percebida entre eles, como na medida.

### TBX-718: Cruncher (MI Audio Crunch Box, JHS Angry Charlie e JHS AT/AT+)
> **Corrigido no TBX-728 (Drive Review):** o Drive agora age nos dois estágios, como no esquema (o estágio 2 não é fixo em 100). As evidências abaixo descrevem o som antigo.
- **Papel:** dsp-engineer · **Relacionado a:** TBX-712 (Drives clássicos) e TBX-715 (Excluir o Drive). Ver o parágrafo comum acima do TBX-716 (Yellow Distortion).
- **Referências:** Madbean Turnabout (BOM; descrito como variação do JHS AT, "praticamente um clone do Crunch Box"); análise do Turnabout (prentisseffects); comparação Crunch Box x Angry Charlie (effectslayouts, madbean); páginas do fabricante e de lojas para o AT/AT+. Os esquemas traçados (freestompboxes, PedalPCB) não puderam ser lidos (acesso bloqueado). Não há esquema público do AT nem do AT+.
- **Circuito (Crunch Box, linhagem do Guv'nor):** op-amp não inversor (ganho ~2 a ~101 com o Drive) → inversor com ganho 100 → 470 Ω e clipper → tone e presence (dois passa-baixas). O Angry Charlie V1/V2 é o mesmo circuito com +100 nF no presence (mais grave); o V3 troca o tone por um Baxandall de 3 bandas.
- **AT (manual):** Volume, Drive, EQ, Air e a chave Headroom (25 W / 50 W / 100 W), que coincide com a chave de clipping do Turnabout (BAT41 / LED / sem diodos). O AT+ soma um boost independente, "levemente sujo", sem valores publicados.
- **Decisão do usuário:** controles Volume, Drive, EQ e Air, com a chave Headroom (25 W, 50 W e 100 W). O som do Crunch Box é o ponto de partida, mas a prioridade é o comportamento e a versatilidade da versão Andy Timmons (AT). O boost do AT+ não entra aqui: vira o bloco Boost (TBX-720).
- **DSP:** dois estágios de ganho (o segundo satura: limite do op-amp), clipper com 3 variantes pelo mesmo Newton, EQ e Air como filtros de 1ª ordem. Complexidade média. CPU estimada em 1,2 a 1,5× o Green Drive (a medir).
- **Riscos:** sem esquema do AT, a fidelidade vem do Crunch Box mais o ajuste de ouvido; fontes divergem sobre o EQ e o Air; ganho total de até 80 dB pede atenção ao aliasing e ao ruído.
- **Aceite:**
  - [x] pequeno sinal igual à fórmula do esquema por Drive, EQ e Air; ganhos dos dois estágios conferidos
  - [x] Headroom: picos do clipper distintos e na ordem esperada (BAT41 < LED < sem diodos); troca sem estalo
  - [x] o que vem do esquema do Crunch Box e o que é calibração de ouvido para chegar ao AT, registrado nas Evidências
  - [x] oversampling escolhido por medida (aliasing e CPU); sem NaN/Inf com Drive no máximo e 2 V na entrada; nenhuma alocação na thread de áudio; CPU e latência medidas
  - [x] presets, automação e desfazer; aprovação de ouvido do usuário
- **Evidências (2026-12-22):**
  - **Implementado:** `Source/dsp/Cruncher.*`, bloco `cruncher` (Volume, Drive, EQ, Air e Headroom 25W/50W/100W, padrão 50W, versionHint 3). `kPoolSize` 50 → 52. Diodos novos no código comum: BAT41 (0,40 V a 1 mA, folha Vishay) e LED vermelho (1,70 V a 1 mA; calibração, sem folha do componente). O chute inicial do `solveOpAmp` comum passou a ser a raiz com a tanh linearizada: 2 a 3 iterações em vez de 6 a 9, com Rato e Yellow iguais a 1e-10 V (testes inalterados) e o Yellow mais barato.
  - **Fontes:** esquema do Madbean Turnabout ("baseado no JHS Andy Timmons / Angry Charlie"), lido da imagem do post do prentisseffects, com a análise e as diferenças para o JHS; layouts do Crunch Box V2 (tagboardeffects) e do Angry Charlie (effectslayouts); folha do LM833.
  - **Do esquema do Turnabout (conferido):** estágio 1 não inversor com ganho de 2 a 102 acima de 723 Hz (R4 1k + Drive 100k ‖ 100 pF; R5 1k + C4 220 nF); estágio 2 inversor com ganho 100 que sempre satura (pico de 39,2 dB em 500 Hz); 470 Ω e o clipe ao terra; EQ e Air como passa-baixas (EQ mínimo em 408 Hz, Air mínimo em 362 Hz, contando a carga do Volume); Volume. Divergências: C4 é 220 nF (não 47 nF); o "723 Hz" é o canto do ganho, não um filtro; o EQ é passa-baixas.
  - **Atribuído ao AT, sem confirmação no próprio AT (não há esquema público):** C7 de 2,2 µF (texto do Prentiss e layout do Angry Charlie) e o Headroom 25W = BAT41, 50W = LED, 100W = sem diodos (texto do Prentiss sobre o Turnabout; o manual do AT só diz que a chave existe).
  - **Escolhas e calibração (registradas no código):** curva C no EQ (três fontes contra uma), curva A no Volume (o esquema marca B), trilhos do LM833 a 9 V estimados (±2,85 V; GBW e slew são os típicos da folha a ±15 V, sem dado a 9 V, com efeito desprezível no som), parâmetros dos diodos. Não modelado: o 100 nF em paralelo no Air do Angry Charlie V1/V2 (é o primeiro ajuste a tentar se o Air mínimo do AT real for mais escuro).
  - **Headroom medido** (Drive no máximo, 0,25 V): pico no nó do clipe 0,46 / 1,77 / 2,78 V (na saída, depois de EQ, Air e Volume no máximo: 0,44 / 1,75 / 2,85 V); o 25W sai ~12 dB abaixo do 50W e o 100W ~4 dB acima; simétrico; o 3º harmônico quase igual (com Drive alto vira onda quase quadrada).
  - **Testes:** pequeno sinal igual à fórmula (0,09 dB até 6 kHz, 0,72 dB em 10/16 kHz) nas quatro taxas; ganhos dos estágios; ordem dos picos do Headroom; 6 transições da chave sem estalo e terminando iguais ao modo fixo; sem NaN/Inf com 2 V e 10 V; 0 alocações; Newton com 0 esgotadas; preset sem o parâmetro carrega 50W, desfazer/refazer e automação. `ctest` 7/7.
  - **Oversampling 4×**, com o aliasing acima do alvo nas notas agudas (−39 a −42 dB a 1,23 kHz; nas notas graves −51 dB a 440 Hz e −55 a −76 dB a 110–220 Hz), como no Yellow. O 8× (−58 a −63 dB) dobra a CPU e passaria de 50% do bloco a 192 kHz. CPU a 4× e 48 kHz: 2,2 a 4,1% (L = R) e 7,9% no pior caso. Latência 6 amostras, medida pela fase.
  - **Revisão (code-reviewer), 2026-12-22:** sem bloqueador; o chute novo do `solveOpAmp` foi conferido (mesma raiz, salvaguarda intacta). Corrigidos no roadmap: atribuições ao AT e os picos (nó x saída). Ajustes de teste feitos depois: limites de aliasing por frequência e posição do Headroom (medido + 2 dB); o teste de slew agora prova que o slew do LM833 não limita a 4×; o Newton do nó dos diodos usa no máximo 21 iterações (limite subiu de 24 para 32, vale também para Rato e Centauro).
  - **Aprovado pelo usuário, tocando (2026-12-22)):** o Cruncher definitivo é o Revised (TBX-728). As diferenças entre as posições do Headroom ficaram claras para ele. O aliasing nas notas agudas foi aceito assim.

### TBX-719: Big Fuzz (Electro-Harmonix Big Muff Pi)
- **Papel:** dsp-engineer (Opus para a modelagem dos transistores) · **Relacionado a:** TBX-701 (orçamento de CPU) e TBX-715 (Excluir o Drive). Ver o parágrafo comum acima do TBX-716 (Yellow Distortion).
- **Referências:** ElectroSmash, análise do Big Muff (V3, 1976-77); estudo de engenharia reversa (guitarscience.net); Kit Rae (histórico e tabelas por versão); General Guitar Gadgets (BOM por versão); Big-Bubble-Muff-VST3 (MIT; modelo nodal do circuito inteiro validado contra ngspice).
- **Circuito:** quatro estágios a transistor: entrada (~17 dB) → dois estágios de clipping (realimentação 470k || 470 pF com 2 × 1N914; ~23 e ~25 dB, saída em ~±0,6 V) → tone passivo (passa-baixas 39k/10 nF e passa-altas 4 nF/22k misturados; vale perto de 1 kHz) → recuperação (~+13 dB) → Volume. O Sustain é um divisor entre estágios.
- **Versões:** Triangle, Ram's Head e Russian têm a mesma topologia e trocam só alguns R e C (tone, Miller, acoplamento) e os transistores. Uma chave de versão pode usar o mesmo DSP com uma tabela de componentes. As fontes divergem em alguns valores.
- **Decisão do usuário:** chave com as variantes Triangle, Ram's Head e Russian, sobre o mesmo DSP, com uma tabela de componentes por variante tirada de revisões documentadas (ex.: tabelas do Kit Rae e BOMs da General Guitar Gadgets). Onde as fontes divergem, a tarefa escolhe uma revisão e registra qual.
- **Controles:** Sustain, Tone e Volume (lineares, a confirmar no esquema) e a chave Triangle / Ram's Head / Russian.
- **DSP:** o mais difícil dos quatro. Os estágios a transistor carregam uns aos outros, então pede modelo nodal dos três estágios juntos (Newton numa matriz de ~6 incógnitas), com a versão estágio a estágio como alternativa mais barata e menos fiel. Talvez 8× de oversampling. CPU estimada entre 3 e 30× o Green Drive (a medir; pode exigir otimização).
- **Riscos:** convergência do Newton com sinal grande, polarização sensível aos transistores, valores divergentes entre fontes. Precisa de referência de ouro (ngspice ou o Big-Bubble-Muff) antes de comparar de ouvido.
- **Segurança numérica (decisão do usuário):** na thread de áudio o Newton tem limite fixo de iterações e passo limitado (como o `pnjlim` do ngspice). Se não convergir, usa a melhor estimativa da amostra, sem travar nem gerar NaN. Se o estado ficar não finito, zera e segue (como no `AmpEq`). Um contador de falhas fica disponível aos testes.
- **Aceite:**
  - [x] pequeno sinal de cada estágio e do tone igual à fórmula do esquema; polarização de cada transistor dentro da tolerância; vale do tone perto de 1 kHz
  - [x] picos dos clippers em ~±0,6 V; sem NaN/Inf com degrau, silêncio e entrada alta
  - [x] Newton: limite de iterações respeitado sempre; taxa de não convergência medida em sinais de guitarra e de teste extremos (alvo: zero em uso normal); falha numérica forçada no teste volta ao normal sem NaN, travamento nem estalo longo
  - [x] Triangle, Ram's Head e Russian: componentes de cada variante conforme a revisão documentada escolhida (fonte registrada); diferenças de scoop, graves e ganho medidas; troca sem estalo
  - [x] oversampling escolhido por medida (aliasing e CPU; comparar 2×, 4× e 8×); CPU medida e dentro do orçamento do TBX-701; nenhuma alocação na thread de áudio
  - [x] presets, automação e desfazer; aprovação de ouvido do usuário
- **Evidências (2026-12-22):**
  - **Implementado:** `Source/dsp/BigFuzz.*`, bloco `bigfuzz` (Sustain, Tone, Volume e Version Triangle/Ram's Head/Russian, versionHint 3; padrão **Russian**, a única validada contra o ngspice e com duas fontes concordando). `kPoolSize` 54 → 56. `solveComplex` saiu do Yellow para o `PedalBase.h` (segundo usuário).
  - **Fontes:** valores por versão dos esquemas traçados do Kit Rae (Triangle "V1 72#2", Ram's Head "V2 Violet 1st 1973 #4", Russian "V7C/V8 Bubble Font") e das BOMs da GGG; netlist, modelos SPICE do BC547C e do 1N914 e 31 pontos de referência do ngspice do Big-Bubble-Muff-VST3 (MIT, embutidos no teste com atribuição; nenhum código copiado). ElectroSmash só para conferir números (é o V3, que não foi modelado).
  - **Escolhas registradas:** Ram's Head "Violet 1st" (a V2 mais comum segundo o Kit Rae); R4 de 2,7k no Russian (Kit Rae, não os 2k da GGG); o Triangle original é PNP, modelado como NPN espelhado; o mesmo transistor (BC547C) e diodo (1N914) nas três versões; pots lineares (os três esquemas do Kit Rae). Desvio deliberado: a cada passo de rampa do Tone ou da chave, as cargas dos capacitores são rebalanceadas para o novo repouso (sem isso, ~1 V de tranco com a guitarra parada; com isso, 3 mV).
  - **Método:** o circuito inteiro numa rede só (14 incógnitas), Newton com eliminação por blocos, junções limitadas pelo `pnjlim`, 40 iterações no máximo. O nodal foi escolhido porque, medido durante o desenvolvimento, bateu melhor com o ngspice que o estágio a estágio com a mesma CPU (o número do estágio a estágio não é reproduzido por teste).
  - **Contra o ngspice (Russian):** ponto de repouso com erro de 0,0037 mV, resposta AC com 0,0003 dB, forma de onda de −44 a −100 dB.
  - **Medidas:** pequeno sinal igual à fórmula (até 0,11 dB até 6 kHz a 48 kHz; 0,8 dB em 10/16 kHz) nas quatro taxas; os quatro transistores na região ativa nas três versões; vale do tone no meio do knob em 824 Hz (Triangle), 948 Hz (Ram's Head) e 1,42 kHz (Russian, igual ao ngspice; o "~1 kHz" do estudo vem do V3); picos dos clippers 0,44 a 0,54 V, simétricos (o C6/C7 em série limita a corrente, por isso abaixo de ~0,6 V). Ganho a 1 kHz com Sustain no máximo: 59,4 / 62,9 / 49,1 dB. Troca de versão sem estalo (6 transições).
  - **Segurança numérica:** 0 esgotadas nas quatro taxas com guitarra, 10 V, ruído, impulso e a chave em movimento (máximo de 25 iterações de 40); com ruído de 100 V, 1 a 5 amostras esgotadas por taxa, saída finita. NaN forçado no estado e Newton limitado a 1 iteração voltam ao normal sem NaN nem estalo (esse teste achou e corrigiu um NaN que ficava preso no primeiro transistor).
  - **Oversampling 4×** (2× reprova; aliasing de −52 a −75 dB nas notas agudas, −72 dB ou melhor nas graves). CPU a 48 kHz: 5,6% (L = R) e 10,6% (L ≠ R); pior bloco a 192 kHz/32 com L ≠ R e knobs mexendo: p99 31%, pior 40% do prazo. No bench do ADR-008: 100 µs a 48 kHz/128, parecido com o Yellow. Latência 6 amostras. `ctest` 7/7.
  - **Revisão (code-reviewer), 2026-12-22:** sem bloqueador; a álgebra do Newton, o `pnjlim`, o rebalanceamento, a recuperação de NaN e o `solveComplex` movido foram conferidos. **Corrigido depois (som igual, medidas idênticas):** a assimetria do Triangle é real (reconferida no esquema "KITS V1 72-2" do Kit Rae e na BOM da GGG); a forma de onda contra o ngspice agora está em teste (`Tests/BigBubbleMuffSpice.h`, transitórios do ngspice-47 do próprio Big-Bubble-Muff: −64,9 / −59,1 / −44,1 dB a 1 kHz e −100 dB a 100 Hz); a tabela de repouso é calculada uma vez por processo (prepare de 0,10 para 0,01 ms; instância de 30 KB para 2 KB); resíduo de Kirchhoff da tabela testado (3,7e-18 A); aviso e texto da MIT do Big-Bubble-Muff no teste e nos créditos do README; valores da GGG fora dos comentários. Lista original da revisão: no Triangle, R18/R21 diferem de R11/R10 (único caso de estágios de clipe diferentes entre si; reconferir no esquema do Kit Rae); a comparação de forma de onda com o ngspice que justificou o método não está em teste (embutir um trecho); a tabela de repouso é recalculada em todo `prepare` (fazer uma vez só); o cálculo offline do repouso não avisa se não convergir; aviso completo da licença MIT do Big-Bubble-Muff; citar as divergências da GGG sem listar os valores. CPU: "dentro do orçamento" só vale depois da aprovação do ADR-008; a 192 kHz/32, duas instâncias estéreo ou uma mais o amp podem passar do prazo no callback real (o ADR mede o callback 1,2 a 2× o laço do bench).
  - **Aprovado pelo usuário, tocando (2026-12-22)):** Triangle, Ram's Head e Russian, com as diferenças bem percebidas.

### TBX-720: Boost
- **Papel:** dsp-engineer · **Relacionado a:** TBX-718 (Cruncher) e TBX-715 (Excluir o Drive). Ver o parágrafo comum acima do TBX-716 (Yellow Distortion).
- **Origem:** decisão do usuário (2026-12-21): um bloco Boost reutilizável, que o usuário põe antes ou depois de qualquer pedal ou amp. Substitui o modo boost do Drive genérico, então **precisa estar pronto antes do TBX-715**.
- **Estudo antes de implementar:** levantar boosts de referência com esquema público e escolher o comportamento: limpo (ganho linear com headroom) ou levemente sujo. O boost do JHS AT+ é uma das referências, mas não tem esquema público nem valores publicados (só "levemente sujo", segundo o fabricante). Comparar com o modo boost do Drive genérico (0 a 40 dB), para os presets que o usam.
- **Aceite:**
  - [x] referências e escolha do circuito registradas; controles definidos com o usuário (no mínimo o nível do boost)
  - [x] em posição neutra/baixa, saída sem coloração inesperada; ganho medido igual ao do controle; headroom e saturação, se houver, conforme o circuito escolhido
  - [x] funciona antes e depois de qualquer bloco (pedal, amp, gabinete) sem estalo ao ligar, desligar e girar
  - [x] ~~cobre o modo boost do Drive genérico nos presets de fábrica~~ (deixou de valer com o TBX-715)
  - [x] oversampling só se medido como necessário; sem NaN/Inf; nenhuma alocação na thread de áudio; CPU e latência medidas
  - [x] presets, automação e desfazer; aprovação de ouvido do usuário
- **Evidências (2026-12-22):**
  - **Estudo e escolha:** MXR Micro Amp (análise do ElectroSmash com todos os valores; conferido no barbarach.com): TL061 não inversor de 0 a 26 dB, sem diodos nem tone, limpo com folga e saturando no trilho quando empurrado. Rejeitados: EHX LPB-1 (ganho fixo ~25, valores incompletos nas fontes) e Xotic EP Booster (sem valores publicados). O boost do JHS AT+ não tem esquema nem valores públicos: não modelado.
  - **Implementado:** `Source/dsp/Boost.*`, bloco `boost` ("Clean boost", categoria Drive), um parâmetro só: Gain em dB, 0 a +26, padrão +6, versionHint 3. `kPoolSize` 56 → 58. Sem chave interna (os circuitos estudados não compartilham o DSP).
  - **Do esquema:** todos os componentes e a fórmula do ganho. **Aproximação:** GBW (1 MHz) e slew (3,5 V/µs) do TL061 de memória da folha (o PDF não deu para ler). **Calibração:** trilhos de ±3,0 V a 9 V. **Desvios decididos:** o knob é o ganho em dB e vai a 0 dB (o pedal real não desce de +0,5 dB); saída sem carga.
  - **Medidas:** pequeno sinal igual à fórmula (0,01 dB até 6 kHz, 0,24 dB em 10/16 kHz); ganho a 1 kHz igual ao knob (erro máx. 0,004 dB em 14 posições); em 0 dB, plano de 40 Hz a 16 kHz (−0,03 dB). Limpo até a saída chegar a ~2,9 V; daí o clipe é duro, de op-amp no trilho (THD 1% com entrada de 1,49 V em +6 dB e de 0,15 V em +26 dB).
  - **Oversampling 4×** (passou de 2× na revisão; aliasing a 26 dB de −74,8 / −66,3 / −63,0 dB a 1,23 / 2,21 / 3,31 kHz; abaixo de ~20 dB o circuito é linear). CPU 1,0 a 1,4% do bloco a 48 kHz (L ≠ R 2,4%); pior bloco a 192 kHz/32: 15% do prazo. Latência 6 amostras. Antes e depois do Green Drive, ligando, desligando e girando, sem estalo. Newton com 0 esgotadas. `ctest` 7/7.
  - O aceite "cobre o modo boost do Drive genérico nos presets de fábrica" deixou de valer: pelo TBX-715 o Drive genérico vira Green Drive em todos os modos.
  - **Revisão (code-reviewer), 2026-12-22, corrigida:** sem bloqueador de tempo real. O divisor de saída (R9 em série com R10, −0,40 dB) confere com a fórmula do ElectroSmash; o corte de saída passou a usar R9 + R10 (1,01 Hz). Oversampling 2× → 4×. GBW e slew do TL061 marcados como valores típicos a ±15 V (conferidos na página do produto da TI, não na folha). Testes: NaN no knob, cauda comparada com uma corrida sem NaN, 53 textos com `_u`.
  - **Decisão do usuário (medido):** o Boost é um estágio de 9 V e corta em ±2,87 V. Em 0 dB depois do Centauro no máximo com 0,5 V na entrada chegam 2,55 V (não corta); depois do Yellow no máximo, 0,3 V. Só um pedal mais quente que isso o faria cortar em 0 dB.
  - **Aprovado pelo usuário, tocando (2026-12-22)).**

### TBX-721: Block Context Menu
- **Papel:** designer-ui · **Relacionado a:** TBX-722 (Block Selector) e TBX-723 (UI Language)
- **Origem:** pedido do usuário (2026-12-21): simplificar o menu do clique direito no cartão do bloco, que hoje só tem "Remover bloco" (`Source/ui/panels/ChainView.cpp`).
- **Decisão do usuário (2026-12-21):** ícone de lixeira acompanhado do texto `Delete` (a interface passa a ser toda em inglês, regra do `AGENTS.md`).
- **Como:** desenhar a lixeira em `Source/ui/Icons.h`, no traço dos ícones atuais; o item do `PopupMenu` leva o ícone ao lado do texto, desenhado pelo `drawPopupMenuItem` do `LookAndFeel`, sem desalinhar os outros menus. Sem atalho ao lado: o texto "Delete" já é o nome da tecla que exclui o bloco selecionado (`docs/DESIGN.md` §5), e repeti-lo ficaria redundante. A mensagem de status passa a ser "Block deleted: <nome>".
- **Aceite:**
  - [x] item "Delete" com ícone de lixeira, no estilo dos menus atuais
  - [x] excluir com desfazer, como hoje; nome acessível do item = "Delete"
  - [x] conferido na galeria; `docs/DESIGN.md` §5 atualizado
- **Evidências (2026-12-21):**
  - `Icons::Id::trash` (traço de 2 px na caixa de 16, como os outros ícones de interface; a primeira versão, com duas linhas internas, ficava parecendo preenchida e foi simplificada). `ChainView::buildBlockMenu` monta o menu, usado pelo clique direito.
  - `TimbrexUiGallery`: o menu tem um item só, "Delete", com ícone e ação; acionar exclui o bloco ("Block deleted: Delay") e desfazer devolve a cadeia. A lixeira aparece na fila de ícones e na amostra de menu do `lookandfeel.png`.
  - Teste do usuário no app (2026-12-21): o menu saía desalinhado, ancorado no componente do cartão (12 px maior que o cartão visível, pela folga da sombra). Corrigido: o menu abre no ponto do clique, como todo menu de contexto.
- **Aprovado pelo usuário (2026-12-22):** o menu e a opção Delete.

### TBX-722: Block Selector
- **Papel:** designer-ui + software-architect + developer · **Depende de:** TBX-724 (Compact Chain) para a janela mínima · **Relacionado a:** TBX-721 (Block Context Menu), TBX-723 (UI Language) e TBX-702 (medidor de recursos)
- **Origem:** pedido do usuário (2026-12-21): o ＋ abre um menu único com 9 categorias e todos os modelos (`ChainView::buildAddMenu`). São 20 tipos hoje e 28 com os pedais planejados; a lista fica longa demais.
- **Decisão do usuário (2026-12-21):** abordagem C + D + F (seletor em dois níveis, busca global e troca de modelo pelo painel), mantendo a arquitetura dos blocos (sem bloco genérico por categoria), o formato do preset e a estrutura visual atual (cadeia em cima, painel embaixo). **Implementação só depois da validação final do usuário desta proposta de UX e arquitetura.**
- **Apresentação (preferência do usuário, 2026-12-21, depois do primeiro mockup):** o seletor ocupa a **área do painel inferior**, no lugar dos controles do bloco (e da biblioteca de capturas/IRs, quando o bloco é Amp ou Cab). A cadeia em cima continua visível e intocada; os knobs ficam escondidos enquanto o seletor está aberto e voltam ao fechar. Nada flutua por cima de nada.
- **Componente (um só, nos dois fluxos):** cabeçalho com a operação (`Add Block`, ou o próprio cabeçalho do bloco no `Change Model`) e o botão de fechar; busca no topo (`Search effects...`); categorias à esquerda, com o ícone (`Icons::forCategory`) e a categoria selecionada em destaque; modelos à direita em grade de cartões (com a faixa da cor da categoria, como os cartões da cadeia), com o subtítulo do `BlockStyle`, as instâncias em uso ("1 of 2 in use") e o modelo atual marcado (`Current`) no fluxo de troca; rolagem independente nas duas colunas. Categorias e modelos derivados de `blockTypes()` + `blockStyle()` + `categoryName()`, sem lista própria.
- **Fluxo Add Block:** ＋ → o seletor abre na área do painel → categoria (navega sem fechar) ou busca → modelo → o bloco entra no fim da cadeia (o ＋ só existe no fim hoje), o seletor fecha e, no mesmo lugar, aparecem os controles do bloco novo, já selecionado. A última categoria usada fica lembrada durante a sessão do editor, para adicionar vários seguidos com 2 cliques.
- **Fluxo Change Model:** o nome do bloco no cabeçalho do painel ganha um chevron e vira o botão que abre o seletor (ícone da categoria à esquerda, subtítulo embaixo e o liga/desliga à direita continuam). O cabeçalho do bloco fica, com o chevron virado e a busca ao lado; os knobs dão lugar às categorias e aos modelos. Abre com a categoria do bloco selecionada e o modelo atual marcado; dá para ir a outras categorias e buscar. Escolher outro modelo substitui o bloco **na mesma posição**: nome, ícone, subtítulo, cor, controles e DSP mudam juntos, e o seletor fecha. Ex.: Green Drive → Cruncher direto pelo painel.
- **Variantes:** as chaves internas (Yellow Distortion Standard/Custom, Rato Vintage/Modern, Cruncher Headroom, Big Fuzz Triangle/Ram's Head/Russian) continuam no painel do próprio modelo. O seletor troca o efeito inteiro.
- **Busca global:** filtra enquanto digita, sem diferenciar maiúsculas, em todas as categorias; cada resultado mostra a categoria; busca também pelo nome da categoria e pelo subtítulo (ex.: "verb" acha os cinco reverbs), sem lista de sinônimos; Enter ou clique escolhe; limpar volta às categorias; sem resultado mostra `No matching effects`.
- **Validação de UX (mockup aprovado pelo usuário em 2026-12-21: `docs/design/block-selector.html`, sobre as telas reais):** versão 2, no painel, com a cadeia compacta a 960×600. A versão 1 (seletor flutuante, ancorado) foi recusada e não ficou no repositório.
  - 1280×800: a área tem 1248×444 px; a grade mostra 4 colunas e todos os 9 drives sem rolar.
  - 960×600, com a cadeia compacta do TBX-724 (Compact Chain), pedida pelo usuário (2026-12-21): a caixa do seletor sobe para 928×380 px (o mockup estimou 414 sem a margem de 16 px do painel), e cabem 3 linhas de cartões (os 9 drives) sem rolar, nos dois fluxos.
  - Cliques: adicionar = 3 (2 com a última categoria lembrada); trocar = 2.
- **Apresentação (alternativas avaliadas):**
  - **Na área do painel (escolhida pelo usuário):** sem sobreposição, com mais largura, e sem ancorar, virar para cima ou rolar a cadeia até o ＋. Fecha com ✕, Escape ou clique num bloco da cadeia (que então fica selecionado).
  - `juce::CallOutBox` ancorado (versão 1): fecha com Escape e ao clicar fora e escolhe o lado sozinho (conferido no código do JUCE), mas cobre a cadeia ou o painel e fica apertado a 960×600. Recusado pelo usuário.
  - Diálogo centralizado: perde a ligação com o que abriu. Descartado.
- **Reaproveitamento:** visual da busca e das linhas do `LibraryBrowser` (campo `bg.sunken`, linha com hover `bg.hover`); `ListBox` do JUCE para a navegação por teclado; `Icons::forCategory`, `categoryColour`, `blockStyle`; `ChainView::addBlock` para o fluxo de adição; o cabeçalho do `BlockPanel` ganha o chevron e a área clicável. O seletor é um componente irmão do `BlockPanel`, com os mesmos limites, mostrado no lugar dele.
- **Arquitetura da troca:** `TimbrexProcessor::replaceBlock (instanceId, typeId)` novo, composto do que `removeBlock` e `addBlock` já fazem, numa ação só de `performUndoable` e numa publicação só da cadeia.
  - DSP: as instâncias de todos os tipos já estão preparadas desde o `prepareToPlay`; a publicação faz o fade de 10 ms, troca, dá `reset()` em quem entra e volta. Nada aloca na thread de áudio; a latência informada ao host se atualiza como hoje.
  - Parâmetros: passa só o que tem o mesmo papel **e** a mesma unidade, marcado por tipo no catálogo (ex.: o estado ligado/desligado sempre; Mix em % entre reverbs e entre delays). Nome igual não basta: o Tone do Green Drive e o Filter do Rato giram para lados opostos, e o Level de um drive não soa igual ao Volume de outro. O resto do modelo novo começa no padrão. Os parâmetros do modelo antigo ficam na instância dele, e o desfazer os devolve.
  - Arquivo: trocar Amp ou Cab não leva a captura ou a IR para o modelo novo; o desfazer devolve.
  - Limite de instâncias: modelo no limite aparece apagado com "2 of 2 in use" e a dica de excluir um para liberar; escolher o mesmo modelo só fecha.
  - Presets e sessões: o formato não muda (a troca gera uma cadeia comum). Automação do host: as faixas do bloco antigo não passam para o novo (ids diferentes); registrar no manual.
- **Problemas previstos e soluções:**
  - Pouca altura a 960×600: a grade e as categorias rolam cada uma; os cartões têm altura fixa.
  - Clicar num bloco da cadeia com o seletor aberto: fecha o seletor e seleciona o bloco.
  - Catálogo crescendo: as colunas rolam; só aparecem categorias com modelos.
  - Foco e teclado: Tab vai da busca às categorias e aos modelos; as setas andam nas listas; Enter escolhe; Escape fecha e devolve o foco a quem abriu.
  - Duplo clique: o seletor fecha na primeira escolha.
  - Idioma: o componente já nasce em inglês. Os subtítulos do `BlockStyle` mudam no TBX-723 (UI Language).
- **Testes:**
  - Processor (`TimbrexTests`): `replaceBlock` na mesma posição, um desfazer e um refazer (tipo, parâmetros, ligado/desligado e arquivo de volta), parâmetros com papel e unidade iguais preservados e os outros no padrão, limite de instâncias com recusa limpa, nenhuma alocação na thread de áudio e sem estalo na troca.
  - Catálogo: categorias e modelos do seletor iguais aos de `blockTypes()`, sem lista própria.
  - Busca: maiúsculas, nome da categoria e subtítulo, `No matching effects`, limpar volta.
  - Galeria (`TimbrexUiGallery`): os dois modos a 1280 e a 960, dentro da área do painel; teclado; Escape, ✕ e clique num bloco da cadeia fecham; escolher fecha e mostra os controles do bloco; nomes acessíveis.
- **Aceite:**
  - [x] validação final do usuário desta proposta de UX e arquitetura (mockup e este texto), em 2026-12-21
  - [x] o mesmo componente nos dois fluxos, com cabeçalho, busca, categorias com ícone e modelos, derivados do catálogo
  - [x] adicionar e trocar com o número de cliques acima; o seletor ocupa só a área do painel, fecha depois de escolher, com ✕, Escape e clique na cadeia, e nunca cobre a cadeia, muda o layout de forma permanente ou abre janela nova
  - [x] troca na mesma posição, num só desfazer, com a regra de parâmetros acima, sem estalo e sem alocação na thread de áudio
  - [x] presets, sessões e automação antigos sem mudança; formato do preset igual
  - [x] conferido rodando a 1280×800 e a 960×600, com teclado e leitor de tela, contra o `docs/DESIGN.md` (atualizado no §5): visto na galeria nas duas resoluções e no app rodando a 1280; teclado e leitor de tela conferidos pelo usuário (2026-12-30)
- **Evidências (2026-12-21):**
  - **Processor:** `TimbrexProcessor::replaceBlock` (uma ação de `performUndoable`, uma publicação da cadeia; o modelo antigo larga o arquivo como no `removeBlock` e o desfazer devolve) e `carriedParameters` (ligado/desligado sempre; Mix entre os reverbs). `TimbrexTests` (`testReplaceBlock`, 19 checagens): Room → Hall na mesma posição com Mix e desligado passando e o Decay no padrão; um desfazer devolve tudo e refazer troca de novo; Green Drive → Drive sem passar o Level; Amp → Green Drive larga a captura e o desfazer a devolve; mesmo modelo não faz nada; modelo no limite e ids desconhecidos recusam sem mudar nada. O `testProcessorStress` passou a fazer trocas de modelo junto com as outras operações, com o áudio rodando: 210 trocas, nenhuma alocação na thread de áudio, saída sempre finita.
  - **Interface:** `Source/ui/panels/BlockSelector.*` (categorias, cartões, busca, "1 of 2 in use", "✓ Current", `No matching effects`), o botão "Change Model" no nome do bloco (`BlockPanel`), o ＋ chamando o seletor (`ChainView::onAddRequested`), e o editor abrindo o seletor no lugar do painel (destruído depois do clique que o fechou). O menu antigo do ＋ saiu.
  - `TimbrexUiGallery` (`testBlockSelector`, 23 checagens): catálogo = `blockTypes()`; o ＋ abre o seletor na caixa do painel sem mudar a cadeia; a busca abre com o foco e "Search effects..."; categorias, busca por nome da categoria e sem diferenciar maiúsculas, sem resultado, limpar; limite de instâncias desabilita e libera; escolher adiciona no fim e mostra os controles; a última categoria fica lembrada; Escape, ✕ e clique na cadeia fecham; Change Model abre na categoria do bloco com o atual marcado e troca na mesma posição; cabe a 960×600 (380 px). Quadros `seletor-add-1280/960.png` e `seletor-change-1280/960.png`.
  - Ajustes em testes antigos: a ordem de Tab do painel começa agora no nome do bloco (Change Model), depois o liga/desliga, como no cabeçalho, da esquerda para a direita.
  - Os nomes das categorias e os subtítulos agora estão em inglês (TBX-723, UI Language).
  - **Revisão (code-reviewer), 2026-12-21:** nada bloqueante em tempo real (`replaceBlock` sem trava em chamadas ao host, uma publicação, arquivo que sai e volta certo). Corrigido:
    - teclas vazavam para os atalhos do editor com o seletor aberto (setas trocavam o preset, Delete excluía o bloco escondido, T abria o afinador): o seletor e o editor param as teclas sem Cmd/Ctrl enquanto ele está aberto;
    - setas não andavam nas listas: ↑/↓ nas categorias, ←/→/↑/↓ nos cartões;
    - fechar sem escolher não devolvia o foco a quem abriu: devolve;
    - Enter com a busca vazia adicionava o primeiro modelo: agora só escolhe nos resultados da busca;
    - modelo no limite saía do Tab e, na busca, não dizia por quê: fica alcançável, mostra "2 of 2 in use" e diz "Delete one to free a slot";
    - a mensagem de troca recusada dizia sempre "limite": agora diz se o bloco saiu da cadeia;
    - a última categoria era global do processo: fica no editor; o seletor fechado vai para uma lista (não um slot único);
    - leitor de tela: a categoria é anunciada como selecionada e o "Change Model" diz o bloco.
  - Testes novos: teclas presas no seletor, Enter vazio, setas, Escape pela busca e foco devolvido (galeria); troca Room → Hall com o som passando sem estalo (maior passo 0,0131 contra 0,0149 do regime) e desfazer/refazer de trocas no teste de estresse com o áudio rodando (só conta troca de verdade).
  - Fica como está: depois de desfazer uma troca, a seleção vai ao bloco padrão (como no desfazer de uma remoção); a tabela de `carriedParameters` só tem os reverbs (marcada como `shortcut:`).
- **Aprovado pelo usuário (2026-12-22):** o seletor e as funções. Leitor de tela (VoiceOver) validado pelo usuário em 2026-12-30.

### TBX-723: UI Language
- **Papel:** developer + designer-ui · **Relacionado a:** TBX-721 (Block Context Menu) e TBX-722 (Block Selector)
- **Origem:** decisão do usuário (2026-12-21): toda a interface em inglês (regra nova do `AGENTS.md`). Documentação, tarefas e a conversa seguem em português.
- **Mapeamento (2026-12-21, por busca no código; o número é aproximado):** ~150 textos em português em 18 arquivos.
  - Onboarding (~18), `BlockStyle` (categorias e subtítulos, ~16), navegador de presets (~14), cadeia (~13), processor (mensagens, ~12), painel do bloco (~11), biblioteca (~10), formato de preset (avisos e erros, ~10), editor e menu de configurações (~10), barra superior (~9), erros do NAM (~9), barra de status (~5), afinador (~3) e sessão de preset (~5).
  - Também: o nome padrão "Untitled", os nomes dos presets de fábrica, os nomes acessíveis e as dicas de ferramenta.
  - Testes que conferem esses textos (ex.: o erro de arquitetura do NAM em `TimbrexTests`, a galeria) mudam junto.
- **Fora do escopo:** não mexe nas tarefas em andamento; o texto novo dos TBX-721 (Block Context Menu) e TBX-722 (Block Selector) já nasce em inglês.
- **Aceite:**
  - [x] nenhum texto visível da interface em português (busca no código: sobram só comentários)
  - [x] categorias, subtítulos, menus, botões, dicas, mensagens, nomes acessíveis e erros em inglês, curtos e claros (`docs/DESIGN.md`)
  - [x] nomes de preset de fábrica e "Untitled" decididos com o usuário; ids e arquivos dos presets não mudam
  - [x] ponto decimal ("-80.0 dB", "5.0 ms") na interface; a entrada com vírgula continua aceita nos knobs
  - [x] testes atualizados; `ctest` verde (7/7); telas conferidas na galeria a 1280 e a 960 e no app a 1280
- **Evidências (2026-12-21):**
  - Feito pelo designer-ui com glossário fixo (categorias Dynamics, Drive, Amp, Cab, EQ & Filters, Modulation, Delay, Reverb, Pitch; subtítulos como "Mid-hump overdrive", "NAM capture", "Impulse response"). ~40 arquivos em `Source/ui`, `PluginEditor`, `PluginProcessor`, `PresetFormat`, `NamAmp`, `BlockTypes`, mais os testes que conferem os textos e o `docs/DESIGN.md` onde ele cita texto da tela.
  - Decisão do usuário (2026-12-21): os presets de fábrica são **Bright Clean**, **British Crunch**, **Modern High Gain**, **Ambient** e **Lyrical Solo**. Só muda o campo `name` de `Resources/presets/*.timbrex`; ids, arquivos e o som não mudam. O padrão é **Untitled** (`PresetSession.h`, `TopBar.cpp`).
  - Decisão do usuário (2026-12-21): a interface mostra ponto decimal. `decimalPoint` não altera o texto do processor; os `valueFromTextFunction` ainda trocam vírgula por ponto, então digitar `300,5 ms` segue funcionando. `LibraryIndex` também mostra kHz com ponto.
  - Textos escolhidos sem referência: footswitch "Turn on/off <bloco>" (dica "Turn on/off (Space)"), cartão ", on"/", off"/", selected", dica do Tap "Tap the rhythm to set the time (the beat)", status "Undone"/"Redone"; inglês americano. Conferir no uso.
- **Aprovado pelo usuário (2026-12-22):** a interface em inglês.

### TBX-724: Compact Chain
- **Papel:** designer-ui + developer · **Relacionado a:** TBX-722 (Block Selector), TBX-310 (escala e redimensionamento) e TBX-417 (Amp com 6 knobs, que hoje rola a 960×600)
- **Origem:** pedido do usuário (2026-12-21): "quando a tela for pequena, diminui o tamanho da cadeia de sinal", para sobrar altura no painel de baixo.
- **Proposta (aprovada pelo usuário em 2026-12-21; mockup: `docs/design/block-selector.html`, quadros de 960×600):**
  - Com a janela baixa (limite a definir, ex.: abaixo de 700 px de altura), a cadeia entra no modo compacto. Os cartões passam de ~176 para ~64 px de altura: ícone e nome em cima, o valor embaixo, o liga/desliga à direita, e a faixa de cor da categoria no topo continua. O ＋, o Volume e os medidores também encolhem.
  - A 960×600 o painel de baixo sobe de ~244 para ~414 px. Vale para o seletor (TBX-722) e para os controles de qualquer bloco: o Amp com 6 knobs deve deixar de rolar.
  - Acima do limite, nada muda: a cadeia de hoje continua a padrão.
- **Aceite:**
  - [x] limite de altura confirmado pelo usuário (em uso: 700 px de altura lógica, a sugestão do mockup); o modo entra e sai ao redimensionar e não treme perto do limite, porque mudar o modo não muda o tamanho da janela
  - [x] no cartão compacto continuam valendo selecionar, liga/desliga, arrastar para reordenar, clique direito (TBX-721), teclado (Tab, Espaço, Alt+setas) e leitor de tela (o cartão é o mesmo componente; só o desenho e a posição do footswitch mudam)
  - [x] nome e valor cortam com reticências, sem sobrepor o liga/desliga; o cartão selecionado continua destacado
  - [x] a 960×600: o painel de baixo com 412 px; o Amp sem rolagem nos knobs (o EQ, com 17 knobs, também deixou de rolar); o seletor (TBX-722) ganha a mesma área
  - [x] galeria (`TimbrexUiGallery`) a 1280×800 (cadeia padrão) e a 960×600 (compacta); `docs/DESIGN.md` §2 atualizado
- **Evidências (2026-12-21):**
  - `Theme::Size::cardHeightCompact` (64), `BlockCard::setCompact`, `ChainView::setCompact` (cartões e medidores de 56 px) e o editor escolhendo 104 ou 240 px para a cadeia em `resized()` (`compactBelowHeight` = 700).
  - `TimbrexUiGallery` (`testCompactChain`): cartões com 176 px a 1280×800 e 64 px a 960×600, voltando a 176 ao aumentar; painel com 412 px (eram 276); os 6 knobs do Amp sem rolar; footswitch dentro do cartão, liga e desliga o bloco; clique seleciona. Quadro `editor-compacto-960x600.png`.
  - Ajuste em teste antigo: "reduzir a janela esconde o link do TONE3000" supunha que a 960×600 não sobrava lugar; agora sobra. A checagem passou a conferir o que importava (o link não fica no lugar do layout antigo).
  - A decisão do TBX-417 de manter a rolagem do Amp a 960×600 deixa de ser necessária: não rola mais.
  - Visto na galeria (offscreen); o redimensionamento à mão no app ainda não foi conferido.
- **Aprovado pelo usuário (2026-12-22):** a apresentação da cadeia, com o limite de 700 px em uso.

### TBX-725: New Preset
- **Papel:** designer-ui + developer · **Relacionado a:** TBX-726 (Delete Presets), TBX-722 (Block Selector)
- **Origem:** pedido do usuário (2026-12-22): um botão de novo preset, que comece com a cadeia de sinal limpa, para montar o próprio preset do zero.
- **Proposta:** botão `New` na barra de presets (ao lado do nome e do Save) e no navegador de presets. Ele começa um preset `Untitled` com a **cadeia vazia** (hoje o app abre com Gate, Amp, Cab, Delay e Room; `defaultChain` em `Source/PluginProcessor.cpp`), mantendo o ganho de entrada, o volume de saída e as preferências do app. O editor já suporta cadeia vazia (mensagem e ＋).
  - Com mudanças não salvas, pede confirmação antes, como ao trocar de preset.
  - É uma operação só de desfazer, e o áudio passa limpo com a cadeia vazia (sem estalo ao trocar).
  - **Escolha:** só cadeia vazia, que é o pedido original. Modelos prontos ficam para se o usuário pedir.
- **Aceite:**
  - [x] `New` na barra e no navegador, com atalho e nome acessível; cadeia vazia, nome `Untitled`, sem ponto de modificado
  - [x] confirmação quando há mudanças não salvas; cancelar mantém tudo
  - [x] ganho de entrada, volume de saída, limitador e afinador não mudam; desfazer volta ao preset anterior
  - [x] salvar o preset novo cria o arquivo na pasta do usuário (o `Save` abre o "Save as")
  - [x] testes de sessão e de galeria; conferido rodando a 1280×800 e a 960×600
- **Evidências (2026-12-22):**
  - **Implementado:** `TimbrexProcessor::newPreset` (uma ação de desfazer, reusa o `applyPreset`), `PresetSession::newPreset` (desfazer devolve também o preset atual, o ponto e o A/B), `New` na barra e no navegador e Cmd/Ctrl+N. Com mudanças não salvas, pergunta na `ConfirmBanner`.
  - **Diferente de carregar um preset:** o histórico de desfazer de antes continua valendo.
  - **Barra a 960 px:** a caixa do nome cede largura para o botão caber.
  - **Testes:** `testNewPreset` no `TimbrexTests` (valores, captura, marca de versão mais nova, som limpo, sem estalo) e no `TimbrexUiGallery` (botões, atalho, confirmar e cancelar, desfazer e refazer, Save as, 960×600). `ctest` 7/7.
  - **Aprovado pelo usuário (2026-12-22):** testado no app.

### TBX-726: Delete Presets
- **Papel:** designer-ui + developer · **Relacionado a:** TBX-725 (New Preset)
- **Origem:** pedido do usuário (2026-12-22): os presets de fábrica têm de poder ser excluídos.
- **Hoje:** não dá para excluir preset nenhum pela interface, nem os do usuário. Os de fábrica são embutidos no app (`BinaryData`, `PresetSession::factoryResources`), então não são arquivos que se possa apagar.
- **Proposta:** `Delete` (com ícone de lixeira, como no TBX-721) no navegador de presets, para os dois tipos:
  - **Do usuário:** move o arquivo para a Lixeira do sistema (não apaga de vez), com confirmação.
  - **De fábrica:** some da lista e da navegação ←/→, e a escolha fica guardada nas preferências do app. Um item "Restore factory presets" traz todos de volta. Uma atualização do app não traz de volta o que foi excluído.
  - Excluir o preset aberto não muda o som: ele vira `Untitled`, com a cadeia como está.
- **Aceite:**
  - [x] excluir presets do usuário (para a Lixeira) e de fábrica (escondidos), com confirmação; atalho e nome acessível
  - [x] os excluídos não aparecem no navegador, na busca, na barra ←/→ nem no onboarding, também depois de reabrir o app
  - [x] "Restore factory presets" devolve todos os de fábrica
  - [x] excluir o preset aberto mantém o som e vira `Untitled`; sessões de DAW com esse preset continuam abrindo (o estado do host é próprio)
  - [x] testes de sessão, preferências e galeria
  - [x] conferido rodando pelo usuário (2026-12-23)
- **Evidências (2026-12-22):**
  - **Implementado:** `PresetSession::remove` e `restoreFactory`, lixeira na linha selecionada do navegador, Delete/Backspace, clique direito e a linha "Restore factory presets". A pergunta usa a `ConfirmBanner`.
  - **De fábrica:** guardados em `hiddenFactoryPresets` por uma chave fixa do recurso, não pelo nome nem pela posição.
  - **Do usuário:** se a Lixeira falhar, nada é apagado e a mensagem aparece.
  - **Preset aberto:** vira `Untitled`, com o mesmo som, histórico e A/B; desfazer um New não traz de volta a referência ao arquivo excluído.
  - **Mudança de comportamento:** com o navegador aberto, Delete não remove mais o bloco que está por baixo.
  - **Testes:** `testDeletePresets` no `TimbrexTests` e no `TimbrexUiGallery`, com uma Lixeira falsa. `ctest` 7/7 junto com o TBX-703 (Dual Delay).
  - **Testes em paralelo:** preferências e biblioteca de teste ganharam nome próprio por execução; com nome fixo, duas execuções juntas chegaram a cair na biblioteca padrão do usuário.

### TBX-727: Local Block Transition
- **Papel:** software-architect + dsp-engineer · **Relacionado a:** TBX-702 (Medidor de CPU), TBX-722 (Block Selector), ADR-004 §4, ADR-008 (Revisão §3)
- **Origem:** pedido do usuário (2026-12-22). Posição aprovada: depois do TBX-726 (Delete Presets), sem interromper tarefa prioritária ou em andamento.
- **Hoje:** acrescentar, remover ou trocar um bloco derruba a saída inteira por ~18 ms (~11 ms abaixo de −6 dB, até 1 ms de silêncio; com buffer de 1024, 29 ms e 11 ms de silêncio), inclusive a cauda de delay e reverb.
- **Objetivo:** estudar e implementar uma transição só no bloco que muda, sem a queda da cadeia inteira. A solução só se define depois das validações.
- **Ponto de partida:** a rampa `wet` de 10 ms que já liga e desliga blocos. Na troca, o bloco velho sai enquanto o novo entra.
- **Validar antes de decidir:**
  - [x] **custo temporário:** os dois blocos rodando juntos, com o pior callback medido em 48k/32, 48k/128, 96k/64 e 192k/32, e somado à estimativa do ADR-008
  - [x] **latência:** bloco que entra ou sai com latência própria (captura reamostrada, Pitch); alinhamento do seco e aviso ao host
  - [x] **caudas:** remover ou trocar Delay e reverbs corta a cauda, deixa terminar ou faz fade; medir o custo de cada opção
  - [x] **estalos:** nenhum salto acima do regime, com seno, acorde e sinal quente, inclusive com trocas seguidas mais rápidas que a rampa
  - [x] **mono e estéreo:** trocar um bloco mono por um estéreo antes de outros blocos
- **Aceite:**
  - [x] ADR com a solução escolhida e os casos em que a transição local **não** é adequada (candidatos: preset inteiro, reordenar, mudança de latência)
  - [x] a saída fora do bloco trocado não cai mais que 1 dB durante a troca, medido em teste
  - [x] nenhuma alocação nem trava na thread de áudio; `ctest` verde
  - [x] aprovado de ouvido pelo usuário, com nota sustentada e com cauda de reverb
- **Evidências (integrado em 2026-12-23; ADR-009 aceito, transição e caudas aprovadas pelo usuário):**
  - **Solução:** na posição do bloco que muda, o velho e o novo recebem o mesmo sinal. O novo roda 10 ms sem se ouvir, com a entrada em rampa, e a saída passa de um ao outro em 10 ms. A rampa `wet` em série foi descartada: estala com pedais, pela latência deles.
  - **Estalos:** 0 de 66 casos acima de 1,2x o regime (o fade atual: 47, pior 24,6x). Trocas seguidas a cada 2,7 a 27 ms: pior 0,95x.
  - **Queda do resto da cadeia:** até 0,74 dB; antes, silêncio.
  - **Custo, máquina livre, pior par (amp com amp):** 15 % do prazo em 48k/32, 13 % em 48k/128, 27 % em 96k/64 e 63 % em 192k/32. Só trocar um bloco por outro soma os dois, por cerca de 20 ms. Se a estimativa chega a 85 %, usa o fade atual.
  - **Latência:** muda sem estalo. O som muda primeiro e o host é avisado em até 100 ms, como hoje; até ele compensar, a faixa fica deslocada pela diferença (6 amostras num pedal, 0,125 ms a 48 kHz). **Validação em DAW pendente.** Durante a passagem há um filtro pente por menos de 10 ms.
  - **Caudas naturais (estratégia aprovada em 2026-12-22; ADR-009 §6):** ao remover ou trocar Delay, Dual Delay ou reverb, a cauda segue na mesma posição da cadeia, com os ajustes de antes. Até 60 s (fade nos últimos 5) e 4 ao mesmo tempo; passando disso, ou de 85 % do prazo, a mais antiga some em 0,2 s.
    - **Medido:** a saída é o som direto mais a cauda que o bloco faria sozinho, sem erro mensurável (Cloud: comparado pelo nível, porque é aleatório). Volume nos 300 ms depois de remover um Delay com Mix de 30 a 100 %: −0,5 a +0,4 dB. A posição da cauda foi conferida em 12 edições.
    - **Fim da cauda:** abaixo de −100 dBFS (a proposta dizia −80; um amp de muito ganho pode vir depois). O bloco é apagado depois.
    - **Sem cauda:** preset, New, A/B e sessão (fade atual), troca de taxa ou de buffer, troca que não cabe no prazo, bloco desligado ou com Mix em 0. Desligar sem remover continua cortando em 10 ms.
    - **Verificado:** `ctest` 7/7; ThreadSanitizer e AddressSanitizer sem avisos no `TimbrexTests`, com 600 edições ao acaso e o áudio rodando. Revisão independente: um defeito de posição da cauda e três de carga e publicação, corrigidos.
    - **Preset:** a cauda na troca de preset ficou para a TBX-730 (Preset Tails).
  - **Continua com o fade atual:** preset, New, estado do host, reordenar e mais de um bloco de uma vez.
  - **TBX-729 (Delay Echo Click):** resolvido só na mudança de um bloco; ao carregar preset continua igual.
  - **Revisão independente:** sem bloqueante. Corrigidos a conta do prazo em trocas seguidas, um preset seguido de edição e os testes dessas regras, que falham quando a lógica é quebrada de propósito.
  - **Testes:** `ctest` 7/7 com as três tarefas juntas; ThreadSanitizer sem corridas; nenhuma alocação na thread de áudio.
  - **Falta:** DAW (inclusive a compensação de latência) e estalos a 96 e 192 kHz.

### TBX-728: Drive Review
- **Papel:** dsp-engineer · **Relacionado a:** TBX-712 (Drives clássicos), TBX-716 (Yellow Distortion), TBX-718 (Cruncher), TBX-725 (New Preset; esta tarefa veio antes)
- **Origem:** pedido do usuário (2026-12-22): conferir todos os drives contra os pedais de referência. Percebia pouca distorção no Yellow e no ODC e perda de agudos no Centauro.
- **Decisões do usuário (2026-12-22):** corrigir Centauro, ODC (referência: OCD **v1.4**), BB Drive e o booster do Yellow. O Cruncher foi comparado tocando, num bloco separado: o usuário escolheu o **Revised** como o Cruncher definitivo.
- **Causa comum:** os testes comparavam o DSP com uma fórmula escrita da mesma leitura do esquema. Agora a referência é o ngspice, com netlists escritos dos esquemas (`Tests/spice/`, 123 pontos).
- **Aceite:**
  - [x] teste contra o ngspice escrito antes das correções, falhando no Centauro, ODC, BB Drive e Yellow e passando nos demais
  - [x] Centauro, ODC, BB Drive e Yellow iguais à simulação, com os desvios conhecidos registrados
  - [x] Cruncher Revised comparado tocando com o antigo e escolhido (usuário, 2026-12-22)
  - [x] Cruncher Revised no lugar do Cruncher, com o mesmo id, os mesmos parâmetros e o nome "Cruncher"; bloco duplicado removido depois da migração testada
  - [x] aprovação de ouvido dos drives corrigidos (usuário, 2026-12-22)
  - [x] presets antigos com o Centauro, o ODC, o BB Drive e o Yellow: sem conversão (decisão do usuário, 2026-12-22)
- **Evidências (2026-12-22):**
  - **Centauro:** R17 e C12 + R18 levam o sinal limpo à soma (o código os punha no terra) e o op-amp recebe o sinal depois do divisor do Gain. Os dois erros vieram do DSP do ChowCentaur; o SPICE dele está certo. Gain e Output passam a lineares. A rede dos diodos e do FF2 é resolvida junta. Erro contra o ngspice: de 28 dB para 0,7 dB.
  - **ODC (v1.4):** Drive 1 M A (era 500 k), 68 nF no ganho (era 100 nF), 1 nF no clipe (era 10 nF), 1 k em série com o Tone, 1 µF na saída e o clipe pelos diodos do corpo dos 2N7000, um deles em série com o 1N34A. Corte seco no op-amp, para o 2º harmônico bater. HP e LP conferidos contra o ngspice: nível a 0,06 dB, resposta a 0,6 dB, THD a 2,3 pontos.
  - **ODC, Volume:** 500 k A. PCB Guitar Mania, Tone Start e Alberto Dessì dizem logarítmico; a Aion diz linear. Sem medida publicada de uma unidade.
  - **BB Drive:** capacitores do 1º estágio em escada e o Tone como pot entre o sinal e o capacitor. Erro de 20 dB para 0,2 dB.
  - **Yellow:** booster com βF 200: até 1,0 dB do modelo de Yeh et al. (era 3,8). Muda os dois modos. O Custom segue sem referência independente.
  - **Cruncher:** o Drive também muda a entrada do estágio 2 (ganho 9 a 100). Igual ao ngspice (0,05 dB) nas três posições e bit a bit igual ao Revised testado pelo usuário (30 ajustes). C7 de 2,2 µF, os diodos por posição e o Volume A continuam atribuições ao AT, sem esquema público.
  - **Cruncher, compatibilidade:** id `cruncher`, 665 parâmetros nos mesmos índices, 4 instâncias. Preset ou sessão com `cruncherrev` abre como `cruncher`. Preset do Cruncher antigo abre com o circuito novo nas mesmas posições: igual no Drive 100 % e mais limpo e baixo quanto menor o Drive (50W, pico 0,25 V: −0,7 dB em 50 %, −4,2 dB em 10 %, −12,7 dB em 0 %). Não é convertido: nenhum foi encontrado. O som antigo está no commit a4a8de2.
  - **Sem mudança:** Green Drive (0,7 dB em 5 kHz só no Drive máximo: op-amp ideal), Rato, Big Fuzz e Boost.
  - **Desvio conhecido:** Centauro com Gain no máximo e 0,8 V na entrada: 1,8 dB e 5 pontos de THD (o op-amp satura fora do laço).
  - **Nível na mesma posição, novo − antigo** (guitarra sintética, pico 0,25 V, ganho de 0 a 1): Centauro com Output 0,5, +11 a +19 dB (0,25: +17 a +25; 1: −3 a +5); ODC, +0,5 a +2,7 dB; BB Drive, −2,6 a −7,6 dB; Yellow, +0,1 a +1,4 dB.
  - **Aliasing a 4×:** ODC −60 / −48 / −43 dB a 1,23 / 2,21 / 3,31 kHz (abaixo de −75 dB até 440 Hz); Yellow 0 a 3 dB pior que antes.
  - **Presets:** nenhum de fábrica usa os quatro. Nenhum arquivo `.timbrex` encontrado no Mac do usuário e na biblioteca dele também. O AU instalado é de 2026-12-15, sem esses blocos, e não há VST3 instalado: nenhum projeto de DAW tem automação deles. Nada é convertido ao abrir.
- **Estratégia de presets (escolhida a 1 pelo usuário, 2026-12-22):**
  1. **Não converter:** nada a manter. Converter agora também erraria nos presets salvos nas compilações de teste, que já têm o som novo e a mesma versão 3. Um preset antigo com o Centauro abriria 11 a 25 dB mais alto.
  2. **Converter o knob de nível ao abrir (formato v4, ADR-005):** nível parecido, timbre novo. Custa uma migração e a tabela dela para sempre; no fim do curso o nível não fecha.
  3. **Blocos legados ocultos com o DSP antigo:** som idêntico. Quatro DSPs a mais para manter, com os erros de circuito.

### TBX-729: Delay Echo Click
- **Papel:** dsp-engineer · **Relacionado a:** TBX-727 (Local Block Transition), que pode resolver isto junto
- **Origem:** achado nos testes do TBX-725 (New Preset); mapeado a pedido do usuário (2026-12-22) para fazer depois.
- **Defeito:** com uma captura no Amp e um Delay de Mix alto depois dele, carregar um preset deixa um estalo que o eco repete. Já existia antes do TBX-725. Aparece também ao desfazer um preset novo.
- **Medido** (48 kHz, blocos de 128, seno de 220 Hz a 0,1, Delay de 380 ms com Mix 0,7), maior salto entre amostras, regime x ao carregar: `wavenet_a1_standard.nam` 0,089 x 0,156; `A2.nam` 0,019 x 0,039 (0,11 ao desfazer). Os picos se repetem a cada 380 ms. Sem Delay não há salto.
- **Causa suposta na origem (incompleta, ver Evidências):** o fade da troca (`swapGain`, `Source/chain/Chain.cpp`) age só na saída da cadeia. O transitório com que a captura entra fica escondido pelo fade, mas é gravado na linha do Delay e volta no eco. O `applyPreset` também publica a cadeia antes de carregar os arquivos.
- **Aceite:**
  - [x] causa confirmada por medida
  - [x] teste que falha antes: com o Delay a 0,7, carregar um preset e desfazer não passam de 1,2x o regime, inclusive nos ecos
  - [x] nenhuma alocação nem trava na thread de áudio; `ctest` verde
  - [x] aprovado de ouvido pelo usuário
- **Causa medida (2026-12-23), dois defeitos:**
  - O fade da troca só escondia a saída: Delay, reverbs, Pitch e afins **gravavam** o degrau da troca e o devolviam depois. Não depende de captura; o pior caso, sem nenhuma, dava 21x o regime no primeiro eco.
  - O arquivo do preset entrava depois da troca, com o bloco tocando. Com a mesma cadeia nos dois presets nem fade havia.
- **Correção (ADR-009 §7):** a entrada de quem guarda som segue o fade; depois da troca há 10 ms de silêncio em que os blocos novos se assentam; captura e IR carregam antes, num bloco novo que entra pronto, e o antigo é apagado depois.
- **Evidências:**
  - `testPresetEchoClick`: 28 trocas, 9 delas com o áudio rodando enquanto o arquivo carrega. No código antigo, 17 das 24 primeiras falhavam; agora todas ficam até 1,2x.
  - Cab: entra igual a abrir o preset do início (diferença 0). A primeira versão da correção o deixava soar sem IR por um instante (7x o nível); achado pela revisão independente.
  - **Preço:** o vazio na troca de preset e ao reordenar aumenta (10 ms a mais em silêncio, e o fade fica mais fundo com delay e reverb na cadeia). Aprovado pelo usuário no app (2026-12-23).
  - **Verificado:** 5 rodadas do `TimbrexTests` e os demais programas de teste sem falha; ThreadSanitizer e AddressSanitizer sem avisos.
  - **Não coberto:** carregar uma captura direto no Amp, sem trocar de preset, ainda estala (o mesmo caminho media 2,3x na hora e 6,3x no eco).

### TBX-730: Preset Tails
- **Papel:** dsp-engineer + software-architect · **Depende de:** TBX-727 (Local Block Transition) · **Relacionado a:** TBX-729 (Delay Echo Click)
- **Origem:** segunda etapa das caudas naturais, aprovada pelo usuário (2026-12-22). Hoje trocar de preset usa o fade da cadeia inteira e corta as caudas.
- **Proposta (ADR-009 §6):** a cauda passa para o preset novo só quando depois do bloco há apenas delays e reverbs, que vão juntos; é somada na saída, fora do fade. Com amp, drive, EQ ou outro bloco depois, continua o fade.
- **Posição (usuário, 2026-12-23):** logo depois da TBX-729 (Delay Echo Click), porque as duas mexem na troca de preset.
- **Aceite:**
  - [x] a cauda continua ao trocar entre presets que terminam em delays e reverbs, sem estalo nem salto de nível; nos outros casos, o comportamento de hoje
  - [x] A/B e abertura de sessão continuam sem cauda; limites de 60 s, 4 caudas e 85 % respeitados
  - [x] nenhuma alocação nem trava na thread de áudio; aprovado de ouvido pelo usuário
- **Solução:** ADR-009 §8. Vale também para o New Preset.
- **Evidências (2026-12-24):**
  - `testPresetTails`: a saída é a troca de antes mais a cauda que os efeitos fariam sozinhos (maior erro: 2e-6) em Delay, Dual Delay, Hall, Plate, Spring, Room e Delay → Hall. O Cloud não entra na comparação, porque é aleatório.
  - Sem estalo com uma segunda troca de preset ou A/B em cada fase da primeira: maior salto 1,04x o regime.
  - Volume de saída diferente entre os presets: a cauda não muda de nível.
  - `ctest` 7/7. 60 sequências de 600 edições ao acaso com o áudio rodando, sem falha. AddressSanitizer sem avisos; ThreadSanitizer com um aviso em código anterior a esta tarefa (`setLatencySamples` no timer e no `prepareToPlay`).
  - Revisão independente: três defeitos confirmados e corrigidos, com testes que falhavam antes (Chorus ou Phaser desligado depois do Delay religava na troca; salto de volume da cauda de um preset anterior; corte com A/B e uma edição seguidos).
- **Aprovado pelo usuário (2026-12-24)** antes de ouvir; **testado e validado por ele em 2026-12-28.**
- **Presets com a mesma cadeia e os mesmos arquivos:** sem troca nem queda no som. Desde a etapa 1 da TBX-503 (Preset Scenes), o eco de antes termina com os ajustes dele, em vez de acompanhar os novos.

### TBX-731: Linux de volta ao CI
- **Papel:** devops-engineer + dsp-engineer · **Relacionado a:** TBX-102 (CI no GitHub Actions), TBX-415 (reverbs de referência)
- **Origem:** o CI do Linux nunca passou. Saiu da matriz por decisão do usuário (2026-12-23), para o macOS e o Windows voltarem a gerar artefatos.
- **Já resolvido:** a galeria caía (BadAtom) por falta de gerenciador de janelas; com o openbox ela roda. Os passos continuam no `ci.yml`.
- **Falta** (run 51349610002, GCC 15):
  - **Spring com saída NaN**, só no `TimbrexTests`; no `TimbrexEffectsTestsC`, com o mesmo motor, passa. Pode ser defeito real para quem compilar no Linux. Um NaN parecido foi contornado no commit 79164b0, sem causa conhecida. No Mac não se reproduz, nem com toda a memória nova preenchida com NaN, então não parece memória não inicializada.
  - 3 checagens de foco do teclado na galeria.
  - `callbacks acima do prazo são contados`: 349 de 400, porque o relógio do Linux conta em µs e um callback vazio dá 0.
- **Aceite:**
  - [ ] causa do NaN encontrada e corrigida, com teste
  - [ ] Linux na matriz, verde e com artefatos
- **Evidências:**

### TBX-732: Capture Swap Click
- **Papel:** dsp-engineer · **Relacionado a:** TBX-729 (Delay Echo Click), TBX-727 (Local Block Transition), ADR-009
- **Origem:** achado na TBX-729 (2026-12-23). Carregar ou trocar a captura direto no Amp, sem trocar de preset, troca o modelo com o som tocando, sem fade, e o Delay repete o estalo.
- **Medido no mesmo caminho** (A2 para A1, antes da TBX-729): 2,3x o salto do regime na hora e 6,3x no eco.
- **Proposta:** montar um bloco novo com o arquivo, como o `loadFreshBlocks`, e entrar pela transição local (ADR-009 §1): os dois amps se cruzam, sem vazio. Vale também para remover o arquivo, desfazer e a IR do Cab.
- **Posição (usuário, 2026-12-23):** antes da TBX-730 (Preset Tails).
- **Aceite:**
  - [x] teste que falha antes: trocar, remover e desfazer a captura com um Delay depois não passam de 1,2x o regime, inclusive nos ecos
  - [x] a navegação com ↑ ↓ na biblioteca continua ágil
  - [x] nenhuma alocação nem trava na thread de áudio; aprovado de ouvido pelo usuário
- **Evidências (2026-12-23):**
  - **Implementado:** `applyBlockFile` monta um bloco novo já com o arquivo e o põe no lugar do antigo pela transição local. Vale para Amp e Cab: carregar, remover, desfazer e localizar arquivo.
  - **Medido:** 16 casos, metade com o áudio rodando durante a carga. Antes, 12 falhavam: remover a IR do Cab dava 43x o salto do regime; remover a captura, 3,4x; carregar no Amp vazio, 2,4x; trocar, 1,9x. Agora todos ficam até 1,2x, também a 44,1 e 96 kHz com captura reamostrada.
  - **Sem vazio:** recarregando a mesma captura com um Hall depois, a queda máxima é de 0,9 dB.
  - **Tempo:** carregar leva ~7 ms (captura WaveNet padrão, Apple M5), como antes.
  - **Defeito da TBX-729 corrigido aqui:** com o Normalize desligado, a captura entrava 8 a 14 dB mais alta por um instante, por preset e no Amp. Achado pela revisão independente.
  - **Aprovado de ouvido pelo usuário (2026-12-23).**

### TBX-733: Test Downloads
- **Papel:** devops-engineer · **Relacionado a:** TBX-102 (CI no GitHub Actions), TBX-602 (Assinatura e notarização), TBX-604 (Release automática)
- **Origem:** pedido do usuário (2026-12-23): baixar o Timbrex por um clique no README.
- **Solução:** a cada merge na `main` com o CI verde, o job `publish` troca os arquivos da pré-release `testing`, com links fixos no README. Os artefatos do Actions pedem login no GitHub e expiram.
- **Achado nos artefatos:** a assinatura do Mac saía inválida ("está danificado"), o app exigia macOS 26 e o do Windows dependia do runtime do Visual C++. Agora: assinatura ad hoc, macOS 11 em diante e runtime embutido.
- **Aceite:**
  - [x] CI verde, com `timbrex-macOS.zip` e `timbrex-Windows.zip`
  - [x] depois do merge, os dois links do README baixam sem login
  - [x] o app baixado abre no Mac seguindo o README
  - [x] o app baixado abre no Windows seguindo o README
- **Falta:** Mac com Intel, Linux (TBX-731), notarização (TBX-602).
- **Evidências (2026-12-23):** merge `3bca326`, CI 51438423950 verde e pré-release `testing` publicada. Os dois links respondem sem login: `timbrex-macOS.zip` (11,6 MB, assinatura válida depois de baixar) e `timbrex-Windows.zip` (9,7 MB). No macOS 26.6.1, o pacote do CI do PR abriu depois de liberado em Privacidade e Segurança. No Windows, testado e aprovado pelo usuário em 2026-12-24.

### TBX-734: Toggle Only
- **Papel:** designer-ui + developer · **Depende de:** nada · **Relacionado a:** TBX-724 (Compact Chain), TBX-722 (Block Selector)
- **Origem:** pedido do usuário (2026-12-24): a chave de um bloco na cadeia deve só ligar ou desligar, sem selecionar o bloco nem trocar o painel.
- **Causa:** o `BlockCard` escuta o mouse dos filhos, para o hover, e o `mouseUp` dele chama `onSelect` também quando o clique foi na chave. O clique ainda leva o foco do teclado ao cartão. A galeria não pegou porque aciona a chave por `triggerClick`, sem mouse.
- **Solução (aprovada pelo usuário em 2026-12-24):** o `mouseUp` do cartão ignora o que começou na chave, e a chave deixa de levar o foco ao ser clicada. Com isso, Espaço, Delete e Alt+setas continuam no bloco selecionado.
- **Aceite:**
  - [x] clicar na chave muda só o ligado/desligado; seleção, painel e foco do teclado ficam como estavam, nos cartões padrão e compacto
  - [x] clicar no resto do cartão seleciona, como hoje; arrastar e clique direito também não mudam
  - [x] com o seletor de blocos aberto, a chave não o fecha
  - [x] teclado igual: Enter seleciona, Espaço liga/desliga; no leitor de tela, a chave não seleciona
  - [x] um clique na chave = um desfazer, que também não muda a seleção; LED, opacidade e descrição acompanham, inclusive por automação
  - [x] teste na galeria com eventos de mouse de verdade; `docs/DESIGN.md` §4 e §5 atualizados
- **Evidências (2026-12-24):** `testToggleOnly` na galeria, com cliques que passam pela janela: 5 falhas por tamanho antes da correção, nenhuma depois. `ctest` 7 de 7.
- **Aprovado pelo usuário (2026-12-24):** testado no app.

### TBX-735: Stereo Indicator
- **Papel:** designer-ui + dsp-engineer · **Depende de:** TBX-734 (Toggle Only), que mexe no mesmo clique do cartão · **Relacionado a:** TBX-708 (caminhos paralelos), que terá de definir o formato na união
- **Origem:** pedido do usuário (2026-12-24): ver no cartão se o sinal entra e sai mono ou estéreo.
- **Roteamento real** (código lido e saída medida em 2026-12-24, com sinal igual nos dois lados, só em L, só em R e invertido):

| Grupo | Blocos | Com entrada mono | Com entrada estéreo |
|---|---|---|---|
| Soma em mono | Gate, Amp, Cab | mono | mono |
| Mantém os lados | Delay, Compressor, EQ, Tremolo, Wah, Boost e os 8 drives | mono | estéreo, L e R separados |
| Cria estéreo | Chorus, Phaser, Cloud, Room, Hall, Dual Delay em Dual | estéreo | estéreo; L e R entram separados (Room e Hall os misturam na cauda) |
| Soma e cria estéreo | Rotary, Plate, Dual Delay em Ping-Pong | estéreo | o efeito parte da soma mono; o seco segue estéreo |
| Efeito mono | Spring, Pitch, Harmonizer, Octaver | mono | seco estéreo + efeito mono; sem o seco, sai mono |

  - A cadeia sempre começa mono: o app usa só o canal 1 da entrada, mesmo com entrada estéreo.
  - Dual Delay em Dual com Division L = R e entrada mono: a saída é mono.
  - Com saída mono no host, só o lado esquerdo é ouvido; o Dual Delay é o único que soma os ecos.
- **Solução (aprovada pelo usuário em 2026-12-24; maquete: `docs/design/stereo-indicator.html`):** o indicador mostra o sinal real naquele ponto da cadeia, não o que o bloco saberia fazer. Desligado ou com Mix em 0%, o sinal passa como chegou. Linhas de entrada que se juntam na seta indicam soma em mono.
- **Como:** o grupo de cada tipo em `BlockTypeInfo` e uma função pura que percorre a cadeia, na thread da interface. Não muda a thread de áudio, os parâmetros nem o formato de preset.
- **Dicas:** o editor nunca criou um `TooltipWindow`, então nenhuma dica do app aparece hoje. Criar um faz aparecerem também as que já estão escritas.
- **Aceite:**
  - [x] o indicador certo nos 29 tipos, e atualizado ao mudar modo, Mix, liga/desliga, ordem, preset ou formato de saída
  - [x] dica em inglês com o formato e, quando houver soma em mono, a explicação; a descrição acessível do cartão diz o mesmo
  - [x] legível em 1280×800 e 960×600, sem encostar no nome, no valor ou na chave; não depende de cor
  - [x] clicar no indicador seleciona o bloco; as dicas antigas conferidas na tela
  - [x] teste que mede a saída de cada tipo e compara com o grupo declarado, para um bloco novo não entrar errado
  - [x] galeria nos dois tamanhos e `docs/DESIGN.md` §4 atualizado
- **Evidências (2026-12-24):**
  - `StereoRole` em `BlockTypeInfo`, `signalFlow()` em `BlockTypes`, `SignalBadge` no cartão e `TooltipWindow` no editor. `ctest` 7 de 7.
  - `testSignalFlow` mede os 29 tipos e o Dual Delay nos seus modos; `testSignalFlowInChain` confere ordem, liga/desliga, Mix e saída mono.
  - `testStereoIndicator` na galeria, a 1280×800 e 960×600: posição, clique, atualização e as 24 dicas do editor com Amp e com Dual Delay, todas dentro da janela e sem cobrir o mouse. A caixa da dica ganhou estilo próprio, porque a do JUCE destoava.
  - Limite conhecido: dos knobs, só Mix, Dry e as divisões do Dual Delay contam. Um Chorus com Depth 0 ainda aparece como estéreo.
- **Aprovado pelo usuário (2026-12-24):** testado no app.

### TBX-736: Update Check
- **Situação:** aprovada pelo usuário (2026-12-24) e implementada em 2026-12-26, na `main` desde o mesmo dia (PR #10). À espera da aprovação do usuário depois de testar.
- **Papel:** developer + designer-ui · **Depende de:** TBX-604 (Release automática) · **Relacionado a:** TBX-733 (Test Downloads), TBX-731 (Linux de volta ao CI), TBX-737 (Update Install)
- **Origem:** pedido do usuário (2026-12-24): descobrir pelo próprio app que há uma versão nova no GitHub.
- **Plataformas:** macOS e Windows. Linux quando voltar ao CI (TBX-731); lá o HTTPS do JUCE exige `JUCE_USE_CURL=1`, hoje 0.
- **Como é hoje (verificado em 2026-12-24):**
  - A versão vem do `project(Timbrex VERSION 0.1.0)` do CMake e chega ao app como `JucePlugin_VersionString`. A interface não a mostra e ela nunca mudou.
  - O GitHub só tem a pré-release `testing`, trocada a cada merge na `main`. Não há versão numerada, e `releases/latest` responde 404. Duas builds de teste têm o mesmo número, então não dá para saber qual é mais nova.
  - Pacotes: `timbrex-macOS.zip` (app, VST3 e AU, só Apple Silicon) e `timbrex-Windows.zip` (app e VST3), instalados à mão e sem assinatura da Apple nem da Microsoft.
  - A API pública responde sem login: 60 consultas por hora por endereço IP. A resposta 304 também gasta uma, então o ETag não ajuda.
- **Alternativas:**

  | | Benefício | Risco e limite | Complexidade |
  |---|---|---|---|
  | 1. Avisar e abrir a release | funciona já, sem assinatura e sem dependência nova | o usuário baixa e instala à mão | baixa |
  | 2. Baixar pelo app, instalar à mão | poupa escolher o arquivo | quase o mesmo trabalho para o usuário; o app passa a responder por integridade, disco e download interrompido | média |
  | 3. Baixar e instalar pelo app | um clique | exige chave de assinatura própria, instalador, recuperação e uma solução por sistema | alta |

- **Recomendação:** alternativa 1 aqui; alternativa 3 na TBX-737 (Update Install). A 2 não compensa como etapa própria.
- **Proposta:**
  - **Onde:** menu Settings, com a versão instalada e "Check for updates…", no app e nos plugins. O resultado abre num painel no estilo do app.
  - **Painel:** versão instalada, versão disponível, notas em texto simples, "View on GitHub" e "Close". O app não baixa nada.
  - **Consulta automática:** só no app standalone, no máximo uma vez por dia, alguns segundos depois de a janela abrir. Se houver versão nova, só um ponto discreto no botão Settings: nada abre sozinho. Falha automática é silenciosa. Pode ser desligada em "Check for updates automatically". Nos plugins, só a pedido.
  - **Origem:** `GET /repos/victorcosta/timbrex/releases/latest`, que já ignora rascunhos e pré-releases. Uma futura opção de pré-releases usaria a lista `/releases`, sem a `testing`.
  - **Comparação:** números da tag `vX.Y.Z`, não texto (0.10.0 é maior que 0.9.0). Tag fora do formato conta como falha da consulta.
  - **Execução:** thread própria, com tempo limite e tamanho máximo de resposta; nada na thread de áudio nem na abertura. Fechar o editor ou o plugin cancela a consulta.
  - **Segurança:** só HTTPS; o botão só abre endereços de `https://github.com/victorcosta/timbrex/releases/`. O pedido não leva dado do usuário além do que toda conexão expõe (IP).
  - **Dependências:** nenhuma nova; `juce::URL` e `juce::JSON` bastam.
- **O que a TBX-604 (Release automática) precisa garantir:**
  - tag `vX.Y.Z` igual à versão do CMake, conferida no CI; release normal, não pré-release
  - notas de versão, com as principais mudanças primeiro
  - nome dos arquivos com sistema e arquitetura (ex.: `timbrex-0.2.0-macOS-arm64.zip`)
  - arquivos que não mudam depois de publicados. As *immutable releases* do GitHub fazem isso, mas, ligadas no repositório, valem para toda release nova; conferir antes o efeito na `testing`
- **Textos:** "You're up to date" · "Version X is available" · "No released version yet" (404) · "Couldn't check for updates. Check your internet connection." · "GitHub is limiting requests. Try again later." (403 ou 429)
- **Aceite:**
  - [x] a versão instalada aparece no app e nos plugins, e é a mesma do pacote
  - [x] cada situação acima mostra o texto certo; "View on GitHub" abre a release certa
  - [x] sem internet, com o GitHub fora do ar ou lento: a interface não trava e a consulta termina no tempo limite
  - [x] a automática roda no máximo uma vez por dia, também depois de falhar, nunca nos plugins e nunca se desligada
  - [ ] abrir o app leva o mesmo tempo com e sem rede, e nenhum callback de áudio passa do prazo por causa da consulta
  - [ ] teclado, leitor de tela, 1280×800 e 960×600 conforme `docs/DESIGN.md` (leitor de tela validado pelo usuário em 2026-12-30)
- **Testes:**
  - unitários, com respostas gravadas e sem rede: versão igual, maior, menor e 0.10 × 0.9; tag inválida; JSON quebrado, vazio ou cortado; 403, 404, 429 e 500; notas ausentes ou enormes; endereço de fora do repositório
  - servidor local que demora ou corta a conexão; fechar o editor no meio da consulta
  - galeria com cada estado do painel; à mão, sem Wi-Fi, no Mac e no Windows, no app e numa DAW
- **Riscos:** muitos usuários no mesmo IP (escola, empresa) dividem o limite de 60 por hora; quem está nas builds de teste, sem número próprio, só é avisado de versões numeradas maiores que a sua.
- **Decidido (proposta aceita em 2026-12-24):** consulta automática ligada de fábrica, só no app; notas de versão em inglês, como a interface.
- **Evidências (2026-12-26):** `testUpdateCheck` com servidor local (resposta certa, 404, conexão cortada, servidor mudo, em conta-gotas, resposta enorme ou hostil, sem conexão, janela fechada em qualquer ponto) e `testUpdatesUi` na galeria. Consulta real ao GitHub: "No released version yet", certo, porque ainda não há versão publicada. Faltam: o aviso com uma versão de verdade, o Windows, uma DAW e o VoiceOver.

### TBX-737: Update Install
- **Situação:** aprovada pelo usuário (2026-12-24), **antes** da assinatura do macOS e sem custo. Não iniciada. Exige ADR próprio aprovado, por causa da dependência nova e da segurança.
- **Papel:** software-architect + devops-engineer · **Risco:** alto (troca executáveis na máquina do usuário)
- **Depende de:** TBX-736 (Update Check), TBX-603 (Instalador para Windows; o Inno Setup é gratuito). **Não** depende da TBX-602 (Assinatura e notarização no macOS)
- **Objetivo:** baixar e instalar a versão nova pelo app standalone, com o consentimento do usuário.
- **Sem assinatura paga, o que muda:**
  - **Origem do arquivo:** garantida por uma chave própria e gratuita (EdDSA, do Sparkle e do WinSparkle). O app só instala o que foi assinado com ela, então release adulterada é recusada. A assinatura da Apple não é o que protege a atualização; ela evita os avisos do sistema.
  - **Primeira instalação:** continua à mão e com o aviso do macOS e do Windows, como hoje. As atualizações feitas pelo app não devem repetir o aviso (a confirmar).
  - **Microfone no Mac:** a assinatura ad hoc muda a cada build, e o macOS pode pedir a permissão de novo a cada atualização (a confirmar). Se pedir, avisar na tela de atualização.
  - **Sparkle com assinatura ad hoc:** a [documentação](https://sparkle-project.org/documentation/) trata a assinatura da Apple como recomendada, não obrigatória, mas avisa que o sistema pode não carregar o Sparkle num app ad hoc com *hardened runtime*. Primeiro passo da tarefa: um protótipo que atualize um app ad hoc de uma versão para outra. Se falhar, a tarefa volta para decisão do usuário.
  - **Quando a TBX-602 vier:** trocar de ad hoc para a assinatura da Apple não pode quebrar a atualização de quem já instalou; manter a mesma chave EdDSA nessa versão.
- **Standalone e plugins:**
  - só o standalone instala; o plugin consulta e abre a página, porque está carregado pela DAW
  - um instalador por sistema atualiza app e plugins juntos, para não ficarem em versões diferentes
  - com uma DAW aberta, o arquivo do plugin está em uso: avisar e deixar o usuário fechar a DAW. O Timbrex nunca a fecha. O plugin novo vale depois de reabrir a DAW
  - a instalação só começa por escolha do usuário, ao sair do app; nunca com o som tocando sem confirmação
- **Por sistema (licença e manutenção conferidas em 2026-12-24):**

  | Sistema | Candidata | Situação |
  |---|---|---|
  | macOS | [Sparkle](https://github.com/sparkle-project/Sparkle) 2.11.1, licença permissiva tipo MIT, ativa | assinatura EdDSA própria e instaladores `.pkg`. A série atual exige macOS 12; o Timbrex aceita o 11. A 2.9.6 aceita o 10.13 |
  | Windows | [WinSparkle](https://github.com/vslavik/winsparkle) 0.9.4, MIT, ativa | mesma assinatura e mesmo formato do Sparkle; executa o instalador da TBX-603 |
  | Linux | nenhuma por enquanto | sem pacote publicado (TBX-731); continua só o aviso da TBX-736. O [AppImageUpdate](https://github.com/AppImageCommunity/AppImageUpdate) só teria uso com AppImage |
  | Os três | [Velopack](https://github.com/velopack/velopack) 1.2.161, MIT, ativa | descartada por ora: troca só a pasta do app, sem cuidar de VST3 e AU, e não confere a assinatura do pacote no Mac ([issue 975](https://github.com/velopack/velopack/issues/975)) |

- **Assinatura no Windows:** o plano gratuito da [SignPath Foundation](https://signpath.org/terms.html) recusa componentes com licença comercial dupla, e o JUCE tem uma. Perguntar antes de contar com ele. A alternativa é paga e fica fora por enquanto: sem ela, o SmartScreen pode avisar na instalação.
- **Dados do usuário:** presets e biblioteca (`Documentos/Timbrex/Biblioteca`) e preferências (`Timbrex.ui.settings`) ficam fora do app. O instalador não pode tocá-los. Voltar a uma versão antiga pode perder campos de presets salvos na nova (ADR-005).
- **Recuperação:** baixar para uma pasta temporária, conferir a assinatura e só então trocar. Se algo falhar, a versão instalada continua funcionando, e a página da release serve de saída manual.
- **Aceite:**
  - [ ] atualiza app e plugins de uma versão publicada para a seguinte, no Mac e no Windows, com presets, biblioteca e preferências intactos
  - [ ] nada é baixado, instalado, fechado ou reaberto sem o usuário confirmar
  - [ ] nada exige conta ou serviço pago
  - [ ] arquivo corrompido, com assinatura errada ou de versão menor é recusado
  - [ ] rede caindo, disco cheio, sem permissão, senha recusada ou app encerrado no meio: a versão antiga continua abrindo e a mensagem diz o que fazer
  - [ ] com uma DAW usando o plugin, avisa e não troca o arquivo em uso
- **Testes:** duas versões de teste numa origem separada; cada falha do aceite provocada de propósito; Mac e Windows limpos, com e sem conta de administrador; Logic ou GarageBand e Reaper abertos durante a atualização.
- **Riscos:** perder a chave de assinatura impede novas atualizações, e vazá-la permite publicar versão falsa; guardar cópia fora do GitHub e definir no ADR quem assina.
- **Decisão do usuário, no ADR:** deixar de aceitar o macOS 11 ou usar a série antiga do Sparkle.
- **Evidências:**

### TBX-738: Percent Entry
- **Papel:** developer · **Estado:** concluída na `develop` em 2026-12-28 (`47e40cc`)
- **Defeito:** digitar "80%" ou "80" num knob de porcentagem (Mix, por exemplo) leva o valor a 100 %; só "0.8" funciona. Os parâmetros com `formatPct` (`Source/chain/BlockTypes.cpp`) não têm a conversão de texto para valor.
- **Aceite:**
  - [x] em todos os parâmetros, o texto mostrado, digitado de volta, dá o mesmo valor
- **Evidências:** um teste digita de volta o texto de todos os parâmetros, em seis posições. Além das porcentagens, não voltavam o Balance do Rotary ("Bass 60%"), o Pan ("L60") e o Off do Mix. "80%", "80" e "0.8" dão 80 %.

### TBX-739: Test Temp Files
- **Papel:** qa-engineer · **Estado:** concluída na `develop` em 2026-12-28
- **Defeito:** `makeTestIr` e outros testes usam arquivos temporários com nome fixo, e duas execuções do `TimbrexTests` ao mesmo tempo dão falhas falsas.
- **Aceite:**
  - [x] três execuções ao mesmo tempo passam
- **Solução:** cada execução tem a sua pasta temporária, apagada no fim. O teste de dividir o Cloud passou a fixar o sorteio do CloudSeed (`std::srand`), que o fazia falhar às vezes.
- **Como rodar várias juntas:** com `CI=1`. As medidas de CPU então só informam, porque três suítes disputam o processador; numa execução normal os limites valem.
- **Evidências:** antes, uma de três execuções perdeu um arquivo. Depois, nove de nove com `CI=1`, em três rodadas de três, e uma normal, sem falhas.

### TBX-740: Budget Test Flake
- **Papel:** qa-engineer · **Relacionado a:** TBX-732 (Capture Swap Click), ADR-008 · **Estado:** concluída, na `main` (PR #11, 2026-12-27)
- **Defeito:** o teste "acima do orçamento, sem confirmar: nada muda" falha às vezes. Falhou no CI do macOS da `main` e uma vez localmente, e passou no PR com o mesmo código.
- **Aceite:**
  - [x] causa provada com medições, e teste confiável sem relaxar o limite nem esconder regressão
- **Evidências:** o app comparava a carga medida de antes com a estimada de depois, e o teste supunha que a A2 é sempre a captura mais leve. Agora os dois lados são estimados, e o teste usa a que o app mediu como mais pesada. Com carga alta na máquina: de 270 falhas em 270 para 0 em 106. O CI da `main` passou depois do merge (run 52128853492).

### TBX-741: Latency Race
- **Papel:** dsp-engineer · **Estado:** concluída na `develop` em 2026-12-28 (`9548ce5`)
- **Defeito:** o ThreadSanitizer acusa `setLatencySamples` chamado em `timerCallback()` e em `prepareToPlay()`, em threads diferentes. É de antes da TBX-730, e nenhum efeito foi visto.
- **Aceite:**
  - [x] sem o aviso do ThreadSanitizer, com a latência informada certa ao mudar de captura e de taxa
- **Solução:** uma trava com prazo: o `prepareToPlay` espera até 100 ms, o timer não espera. Sem prazo, a DAW poderia travar, porque avisar a latência chama o host.
- **Limitação:** se o prazo passar, a latência só fica certa no timer seguinte (100 ms). O JUCE guarda o valor sem proteção; um host que o leia no meio da escrita está fora do nosso alcance.
- **Evidências:** `TimbrexTests --latency` no ThreadSanitizer: um aviso antes, nenhum em três execuções depois. Latência certa ao mudar de taxa e ao tirar a captura.

### TBX-742: Dual Input
- **Papel:** software-architect + dsp-engineer + designer-ui · **Depende de:** TBX-708 (caminhos paralelos), TBX-501 (MIDI learn) e TBX-502 (Pedal de expressão) · **Exige:** ADR próprio aprovado
- **Situação:** só registrada, para uma versão futura, depois do MIDI (pedido do usuário, 2026-12-27). Não antecipar código nem refatorar por causa dela.
- **Origem:** duas pessoas com duas guitarras na mesma interface, cada uma com o seu timbre (uma na base, com som limpo; outra no solo, com distorção).
- **O que o usuário quer fazer:**
  - usar as entradas 1 e 2 separadas, cada uma com a sua cadeia de amps, cabs e efeitos;
  - mandar cada cadeia para L ou R, sem precisar juntá-las;
  - juntar as duas em qualquer ponto: em estéreo, com uma guitarra em cada lado, ou em mono;
  - passar as duas por um mesmo efeito estéreo, dividir de novo, e usar vários Splits e Mixes, sem estrutura fixa A/B.
- **Limites:** duas entradas e duas saídas. Com uma guitarra só, o uso continua simples como hoje.
- **Avaliação preliminar (código lido em 2026-12-27): nenhuma decisão da TBX-708 bloqueia isto.**

| Parte | Hoje | O que a TBX-742 muda |
|---|---|---|
| Entradas | o plugin já aceita entrada estéreo, mas só o canal 1 é usado; o 2 é descartado | escolher uma ou duas guitarras; ganho de entrada, calibração e afinador por entrada |
| Duas cadeias até L e R | os caminhos A e B sem Mix já saem assim, com a mesma guitarra | um Split no começo que manda a entrada 1 para A e a 2 para B |
| Vários Splits em sequência | um só; o preset já usa a lista `splits` | os quatro trechos fixos do motor e da tela viram lista |
| Split dentro de um caminho, ligação livre | a lista `splits` não representa | formato novo, em grafo. Um preset com `splits` converte sem perda, porque é um caso simples de grafo |
| Ciclos e realimentação | impossíveis por construção | com ligação livre, precisam de validação |
| Quatro blocos por tipo | dá para dois rigs completos | pode faltar com muitos caminhos; subir o limite é seguro para presets e automação |
| Clipping na soma | cada caminho entra com metade, e há limitador na saída | a mesma regra em cada Mix |

- **Dificuldade maior:** o motor de áudio, as caudas, o alinhamento, a estimativa de CPU e a tela trabalham com quatro trechos (antes, A, B e depois). Generalizar é trabalho grande, mas concentrado (`Chain`, `ChainModel`, `PathEdit`, `ChainView`), e não muda parâmetros nem presets antigos.
- **Cuidados nas tarefas atuais (não custam nada agora):**
  - o MIDI deve apontar para o id do parâmetro (`amp2.gain`), e não para a posição na cadeia;
  - Gate, Amp e Cab juntam L e R: depois de juntar as guitarras em estéreo, eles misturam as duas. O indicador mono/estéreo já mostra isso.
- **A decidir no ADR:**
  - vários Splits em sequência bastam, ou é preciso ligação livre? O primeiro cobre todos os exemplos do usuário, menos um Split dentro de um caminho já dividido;
  - no plugin, duas guitarras exigem uma faixa estéreo com uma em cada canal; conferir no Logic, GarageBand e numa DAW com VST3;
  - cenas: valem para as duas guitarras juntas ou uma por guitarra.
- **Aceite (preliminar):**
  - [ ] duas guitarras com cadeias diferentes ao mesmo tempo, no app e na DAW, salvas no preset, nas cenas e no desfazer
  - [ ] cada guitarra só no seu lado, sem vazar, até onde o usuário juntar
  - [ ] presets de uma guitarra abrem e soam iguais; a tela não fica mais complexa para quem usa uma
  - [ ] latência alinhada entre os caminhos e CPU medida com dois rigs completos
- **Evidências:**

### TBX-743: Beat Alignment
- **Papel:** dsp-engineer + software-architect · **Depende de:** TBX-506 (Global Tempo / Tap Tempo) · **Situação:** concluída na `develop` em 2026-12-28
- **Objetivo:** o começo do ciclo do Tremolo (e de Chorus, Phaser e Rotary, se valer) cair na batida. Na TBX-506 o Sync acerta só a velocidade.
- **Decidido pelo usuário (2026-12-28):** Tremolo, Chorus/Flanger e Phaser; Tremolo no volume máximo na batida; todo toque do Tap é uma batida; cena e preset não mudam a origem. O Rotary fica fora. Regras no ADR-012 §4.
- **Aceite:**
  - [x] com a DAW tocando, o pulso cai na batida em qualquer ponto da música, e volta a cair depois de um salto ou de um loop, sem estalo
  - [x] sem posição informada, o comportamento da TBX-506
- **Limitação:** não testado à mão numa DAW nem de ouvido. O que mais pede ouvido é a afinação do Chorus nos 50 ms depois de um salto.
- **Evidências (2026-12-28):** `TimbrexTests --tempo`: cinco andamentos e figuras a partir de posições quaisquer, salto, loop, saltos seguidos, stop e play, cena, preset, Tap, e a saída sem posição igual, amostra a amostra. ThreadSanitizer sem avisos. A revisão independente achou o estalo em saltos seguidos, reproduzido com teste e corrigido.

### TBX-744: Remove Harmonizer
- **Situação (2026-12-28): concluída,** integrada na `develop`; entra na 0.3.0.
- **Papel:** dsp-engineer + devops-engineer · **Relacionado a:** TBX-409 (Pitch, Harmonizer e Octaver), TBX-711 (descartada)
- **Origem:** pedido do usuário (2026-12-28): não gosta do efeito, e o som ficou ruim.
- **O que sai:** `Source/dsp/Harmonizer.*`, o bloco, os 24 parâmetros (de 712 para 688), o custo no orçamento, os testes e a menção no changelog. Pitch e Octaver não mudam.
- **Versão:** 0.3.0 (usuário, 2026-12-28). A 0.2.0 sai com o Harmonizer, então pode haver presets e sessões com ele.
- **Compatibilidade:**
  - **Preset:** abre sem ele, com o aviso "The Harmonizer was removed from Timbrex, so it was skipped." O arquivo não muda; salvar por cima pergunta antes e oferece "Save a Copy".
  - **Sessão de DAW:** o resto abre igual, e a janela do plugin mostra o mesmo aviso ao abrir. Salvar a sessão na DAW grava sem ele: o plugin não tem como impedir.
  - **Automação:** os 24 parâmetros dele somem, e a automação fica sem destino. Os outros mantêm o ID, de onde sai o número no VST3 e no AU; a posição na lista muda.
- **Aceite:**
  - [x] nenhuma referência no app, além do aviso; suíte completa verde
  - [x] preset e sessão com ele abrem com aviso, e salvar por cima pergunta antes (testes automáticos)
  - [ ] sessão da 0.2.0 com ele e com automação, aberta numa DAW de verdade: fica como limitação
- **Limitação:** o teste manual em DAW ainda não foi feito (decisão do usuário, 2026-12-28: não segura a conclusão). Um defeito encontrado depois vira tarefa de correção.
- **Evidências (2026-12-28):** suíte completa verde (7 de 7). Os testes de perda silenciosa falharam antes da correção: a sessão não avisava, e o Save regravava o arquivo sem perguntar.

### TBX-745: Stale Preset List
- **Papel:** developer · **Origem:** achado na TBX-744, ao investigar uma queda da galeria (2026-12-28)
- **Problema:** com o navegador de presets aberto, a lista guarda a posição de cada preset. `stepPreset` (← e →) relê a pasta sem atualizar a lista; se um arquivo saiu do disco, a posição não existe mais, e desenhar a linha derruba o app. Precisa também de mudanças não salvas, senão o navegador fecha antes. Reproduzido no teste da galeria, pela tecla →.
- **Proposta:** reler a pasta pelo `PresetBrowser::refresh()` quando ele está aberto.
- **Aceite:**
  - [x] teste que reproduz a queda, e passa com a correção
- **Evidências:** concluída na `develop` em 2026-12-28 (`760f80c`). O teste caía com código 139 antes e passa depois. A 0.2.0 publicada tem o defeito.

### TBX-746: Brit 800
- **Papel:** dsp-engineer + designer-ui · **Depende de:** TBX-713 (amps modelados: a solução e o custo saem do Dreamer) · **Relacionado a:** TBX-747 (Brit 2000)
- **Origem:** pedido do usuário (2026-12-29). O nome Brit 800 é dele; a interface não usa a marca do original.
- **Objetivo:** amp modelado do Marshall JCM800 de um canal com master volume, com knobs que se comportam como os do amp real. Bloco novo, como os outros amps modelados; o bloco Amp (capturas) não muda.
- **Decidido pelo usuário (2026-12-29):** o **2203**, de 100 W, com master volume.
- **Revisão de referência (proposta, a aprovar ao começar):** folhas de fábrica de **24-4-1981, revisão 1**, do [pré](https://www.drtube.com/schematics/marshall/jcm800pr.gif) e da [potência](https://www.drtube.com/schematics/marshall/jcm800pw.gif). São as únicas que trazem as tensões de repouso de cada ponto, com coluna própria para o 100 W com master.
  - **Conferência:** as folhas de 1988 ([pré, revisão 4](https://www.drtube.com/schematics/marshall/2203prem.gif), e [potência, revisão 6](https://www.drtube.com/schematics/marshall/2203pwrm.gif)), mais legíveis. Diferenças vistas: em 1988 há 100 pF entre placa e catodo no 1º estágio, e os potenciômetros são 220k e 22k no lugar de 250k e 25k. A folha de 1981 é manuscrita: valor duvidoso se confirma na de 1988.
- **Circuito lido:** três estágios de ganho com ECC83, e o segundo com 10 kΩ sem capacitor no catodo, que corta de um lado só; seguidor de catodo; EQ passivo; Master; inversor; quatro EL34 a 468 V, polarizadas em −42 V; realimentação do terminal de 4 Ω, com o Presence dentro dela.
- **Controles:** Preamp Volume, Bass, Middle, Treble, Master e Presence, e a chave High/Low da entrada. A Low pula o primeiro estágio: é outro som, e não só menos volume.
- **O que preservar:** o capacitor de 1 nF no Preamp Volume (mais brilho com ele baixo), a interação dos três knobs do EQ e o Master antes do inversor: aberto, a potência também satura.
- **Limitações já conhecidas:** o transformador de saída (C2668) não tem curva publicada, e a impedância do alto-falante é aproximada.
- **Referências:** [lista da Dr. Tube](https://www.drtube.com/marshall-jcm800/); [análise da potência da 2204](https://www.ampbooks.com/mobile/classic-circuits/marshall-jcm800-2204-power-amp/), que é a de 50 W: serve para o método, não para os números.
- **Aceite:** o mesmo plano da TBX-713
  - [ ] circuito e controles aprovados pelo usuário
  - [ ] cada estágio comparado com a simulação, e o amp completo comparado com captura desde a primeira versão
  - [ ] CPU e latência medidas; aproximações documentadas
  - [ ] aprovado de ouvido pelo usuário, com guitarra real
- **Evidências:**

### TBX-747: Brit 2000
- **Papel:** dsp-engineer + designer-ui · **Depende de:** TBX-713 (amps modelados) · **Relacionado a:** TBX-746 (Brit 800); convém vir depois, porque o Lead 1 é descrito pela Marshall como um JCM800 2203 mais quente
- **Origem:** pedido do usuário (2026-12-29). O nome Brit 2000 é dele; a interface não usa a marca do original.
- **Objetivo:** amp modelado do Marshall JCM2000, com os canais e as chaves do original num bloco só.
- **Decidido pelo usuário (2026-12-29):** o **DSL100**, com os canais Classic Gain e Ultra Gain e os modos da revisão escolhida.
- **Revisão de referência (proposta, a aprovar ao começar):** o conjunto de **2001**, com as placas da mesma época: principal [JCM2-60-02, revisão 7](https://www.drtube.com/schematics/marshall/JCM2-60-02%20%282001%29%20iss7.pdf) (2-8-2001), canais e EQ [JCM2-61-00, revisão 5](https://www.drtube.com/schematics/marshall/JCM2-61-00%20%282001%29%20iss5.pdf) (29-5-2001), saída [JCM2-62-02, revisão 3](https://www.drtube.com/schematics/marshall/JCM2-62-02%20%282001%29%20iss3.pdf) (29-5-2001).
  - **O que muda entre revisões** (folhas comparadas em 2026-12-29):

    | Trecho | Antes | No conjunto de 2001 |
    |---|---|---|
    | Pré da placa principal | V1 e V2 iguais nas revisões 4, 5, 7 e 9; V3, na 5 e na 7 | sem mudança |
    | Resistor de grade das quatro EL34 | 220 kΩ nas revisões 4, 5 e 6 | 5,6 kΩ, da 7 em diante (o mesmo valor do 2203) |
    | Resistor em série com um dos Volumes | 10 kΩ na revisão 1 da placa de canais (1997) | 470 kΩ na revisão 5 |

    O resistor de grade deve mudar a potência saturada; medir na simulação antes de afirmar quanto. Um DSL100 de 1998 soa, portanto, um pouco diferente do modelo.
- **Circuito lido:** as válvulas e o EQ são os mesmos nos dois canais; relés trocam a rede de Gain e o Volume.
- **Controles** ([manual de 1998](https://www.drtube.com/schematics/marshall/DSL50-100%20manual%20%281998%29.pdf)):

  | Parte | Controles |
  |---|---|
  | Classic Gain | Gain, Volume, Clean/Crunch |
  | Ultra Gain | Gain, Volume, Lead 1/Lead 2 |
  | Comum | Channel, Treble, Middle, Bass, Presence, Tone Shift, Deep |

  Fora: os dois Reverbs, porque o Timbrex tem blocos próprios, e o loop de efeitos. Proposta: o painel mostra os dois canais, com o inativo apagado, mas ainda editável.
- **O que preservar:** cada modo troca componentes, não só o ganho; o Tone Shift reconfigura o EQ e depende do Middle; o Deep age na realimentação da potência, e não como um EQ na saída.
- **Limitações já conhecidas:**
  - As folhas avisam que servem para a lista de peças, e que a ligação está no desenho JCM2-68-02, não encontrado. A ligação lida precisa ser conferida pela simulação.
  - Elas não trazem tensões de repouso: a polarização vem da simulação e das instruções de ajuste da Marshall.
  - O transformador de saída (C3070) não tem curva publicada, e a impedância do alto-falante é aproximada.
- **Só para comparação:** [captura feita de uma simulação do DSL100](https://www.tone3000.com/tones/marshall-jcm2000-dsl100-livespice2nam-90676). É simulação contra simulação: não substitui a captura de um amp real. Licença a conferir.
- **Referências:** [lista da Dr. Tube](https://www.drtube.com/marshall-jcm2000-dsl/).
- **Aceite:** o mesmo plano da TBX-713
  - [ ] revisão do esquema e controles aprovados pelo usuário
  - [ ] cada estágio e cada modo comparados com a simulação, e o amp completo comparado com captura desde a primeira versão
  - [ ] trocar de canal ou de modo tocando, também por cena, não estala nem muda a latência; cada cena guarda canal, modos e knobs dos dois canais
  - [ ] CPU e latência medidas; aproximações documentadas
  - [ ] aprovado de ouvido pelo usuário, com guitarra real
- **Evidências:**

### TBX-748: Elation 101B
- **Papel:** dsp-engineer + designer-ui · **Depende de:** TBX-713 (amps modelados: a solução do Dreamer) · **Relacionado a:** TBX-746 (Brit 800) e TBX-749 (Meridian)
- **Situação:** só pesquisa e planejamento (usuário, 2026-12-29). O código espera a aprovação do circuito, dos controles e do nome.
- **Origem:** pedido do usuário (2026-12-29): Bogner Ecstasy 101B modelado do circuito, com controles que respondem como os dele, e não uma captura.
- **Nome:** **Elation 101B** (proposta). Alternativa: Triad, pelos três canais. Uso do nome por terceiros não pesquisado.
- **Revisão recomendada:** **101B com EL34, anterior a 2004**, em Class AB, potência cheia e Sound Style "New". É a única com o circuito inteiro desenhado e valores confirmados por mais de um dono. Depois de ~2004 o vermelho ganhou mais ganho (2,7 kΩ + 0,22 µF no 3º estágio, segundo relatos): dá para simular depois.
- **Fontes:** **não há esquema de fábrica público.** Existe engenharia reversa feita por terceiros:

  | Parte | Folha | Confiança |
  |---|---|---|
  | Pré | [redesenho de 15-7-2005](https://www.guitar-gear.ru/forum/topic/555-bogner-ecstasy/) | boa: coincide com o [traçado à mão](https://guitar-gear.ru/forum/topic/2890-bogner-ecstasy/) e com [valores que um dono conferiu](https://www.rig-talk.com/forum/threads/bogner-101b-modifications.210480/) |
  | Inversor, realimentação e Excursion | o mesmo traçado à mão | média |
  | Potência e fonte | [redesenho de segunda mão](https://music-electronics-forum.com/filedata/fetch?id=832913) | média, sem tensões |
  | Controles | [manual de 2012](https://s3.amazonaws.com/sonicc/uploads/ECSTASY-MANUAL-2012.pdf) | de fábrica |

  Nenhuma folha diz "101B": a dedução vem do Structure e do Plexi nos dois canais, que o manual atribui ao 101B.
- **Canais lidos no esquema:**

  | Canal | Estágios | O que tem de próprio |
  |---|---|---|
  | 1, limpo (verde) | 3, sem seguidor de catodo | tudo: EQ, Gain, Pre-EQ, Boost e Volume |
  | 2, crunch (azul) | D1, D2 e D4, mais seguidor de catodo | Gain, Pre-EQ e Volume |
  | 3, lead (vermelho) | os do azul mais o D3, de 10 kΩ sem capacitor no catodo, que corta de um lado | Gain, Pre-EQ e Volume |
  | Plexi, no 2 ou no 3 | D1 e D4 | pula o D2: Boost e Structure não agem, como o manual diz |

  Comuns ao 2 e ao 3: EQ, Boost e Structure. Comuns a todos: inversor, quatro EL34, realimentação e fonte.
- **Controles propostos:**

  | Parte | Controles |
  |---|---|
  | Channel | 1, 2 ou 3 |
  | Canal 1 | Gain, Bass, Middle, Treble, Volume, Pre-EQ (B1/N/B2), Boost |
  | Canais 2 e 3, cada um | Gain, Volume, Pre-EQ |
  | Comuns ao 2 e ao 3 | Bass, Middle, Treble, Boost, Structure (L/H), Plexi (Ch 2/Off/Ch 3) |
  | Potência | Presence, Excursion (T/M/L) |
  | Do Timbrex | Output |

  - **Um só par de Presence e Excursion.** O original tem dois (A e B) para cada canal usar o seu; aqui cada cena já guarda o dela.
  - **Fora da primeira versão:** Class A, meia potência e Sound Style "Old", que mudam a polarização. **Fora de vez:** loop, Line Out, impedância e standby. O Variac é do 100B.
- **Cenas:** uma por canal, com todos os ajustes de cada um, sem mudar o formato do preset. Um canal não apaga os knobs do outro. Só que os três canais têm troca diferente:
  - **limpo ↔ 2 ou 3:** cadeias independentes até o inversor. Rodar as duas por 10 ms, o tempo das cenas, custa pouco: o pré é a parte barata.
  - **2 ↔ 3, ou Plexi:** muda a entrada do D4. Passagem curta nesse ponto.
  - **Presence e Excursion:** agem dentro da realimentação da potência; a passagem só no pré não resolve. Rampa dos componentes, como nos knobs.
  - O canal parado precisa continuar com os capacitores carregados, para não estalar ao voltar.
  - Latência igual em todos os canais e modos.
- **Comparação e aproximações:**

  | Esquema e ngspice | Capturas e ouvido | Aproximado |
  |---|---|---|
  | ganho e resposta de cada estágio e chave; EQs; corte do D3; troca de canal | distorção geral, compressão e ataque; a audição do usuário | transformador, choke e alto-falante; tensões da potência, só relatadas |

  - **Em aberto, e decisivo:** de qual saída do transformador vem a realimentação, e o valor de um capacitor lido como "22 p" (provável 22 µF). Os dois definem o efeito de Excursion e Presence. Resolver com foto ou medida de um 101B antes da potência.
  - Também sem confirmação: Volume do limpo, divisor antes do D3 (cerca de 3,5 dB nos graves) e resistores de tela.
  - **Capturas:** [azul](https://www.tone3000.com/tones/bogner-ecstasy-101b-blue-channel--100) e [vermelho](https://www.tone3000.com/tones/bogner-ecstasy-101b-red-channel--998) de um 101B dos anos 90, só o amp, com os knobs ditos em parte (faltam as chaves). Licença T3K. Nenhuma do limpo com knobs descritos.
  - Há uma [simulação completa de terceiros](https://github.com/braedonsaunders/headroom), GPL-3.0, com erros conhecidos na realimentação: só para conferir.
- **Complexidade:** a maior dos amps planejados: três caminhos, muitas chaves e a pior documentação. **Reaproveita:** `TubeCircuit.h`, a potência com fonte do Brit 800 (EL34) e a solução de troca de canal do Brit 2000 (TBX-747). **Falta criar:** seguidor de catodo, que o Brit 800 já traz.
- **Custo, estimado; medir no protótipo:**

  | | 4x | 8x |
  |---|---|---|
  | CPU em 48k/128, vermelho no máximo | 280 a 340 µs (10 a 13 %) | 560 a 680 µs (21 a 26 %) |

  Conta: ~13 µs por válvula do pré e ~125 µs pela potência, medidos no Dreamer, com até 1,6x pela saturação. O 8x só entra se o aliasing pedir. Memória: até ~50 KB por bloco. Latência: 6 a 7 amostras a 48 kHz.
- **Preset e automação:** bloco novo, sem mudar o formato 6. São ~24 parâmetros por instância, ~96 no total de quatro, no fim da lista: os ids atuais não mudam. Versões antigas do app pulam o bloco, com aviso.
- **Decisões para o usuário, ao começar:** anterior ou posterior a 2004; um par ou dois de Presence e Excursion; o nome.
- **Aceite:**
  - [ ] circuito, controles e nome aprovados; as duas dúvidas da realimentação resolvidas ou registradas como aproximação sonora
  - [ ] cada estágio, canal e chave a até 0,5 dB do ngspice; forma de onda saturada abaixo de −40 dB
  - [ ] trocar de canal, modo e cena tocando: sem estalo (até 1,2x o regime) e com a mesma latência; cada cena guarda tudo
  - [ ] CPU, memória, latência e aliasing medidos; oversampling escolhido por medida
  - [ ] comparado com capturas; aproximações documentadas; aprovado de ouvido pelo usuário, com guitarra real
- **Testes:** os do Dreamer (`TimbrexAmpTests`), com cada canal e modo; todas as trocas entre canais com nota soando; 0 alocações; entradas extremas; preset, sessão, cenas, desfazer e automação.
- **Evidências:**

### TBX-749: Meridian 5150
- **Papel:** dsp-engineer + designer-ui · **Depende de:** TBX-713 (amps modelados: a solução do Dreamer) · **Relacionado a:** TBX-748 (Elation); convém vir antes, porque tem esquema de fábrica
- **Situação:** só pesquisa e planejamento (usuário, 2026-12-29). O código espera a aprovação do circuito, dos controles e do nome.
- **Origem:** pedido do usuário (2026-12-29): Peavey 5150 modelado do circuito. O nome Peavey 5150 só aparece aqui como referência; a captura com esse nome na maquete é exemplo.
- **Nome:** **Meridian 5150** (proposta; a cidade da fábrica). Alternativa: Ironblock. Uso do nome por terceiros não pesquisado.
- **Revisões comparadas:**

  | | 5150, 1992 | 5150 II, 2001 |
  |---|---|---|
  | Válvulas do pré | 5 | 6 |
  | Rhythm | os mesmos seis estágios do Lead; relés trocam a rede | caminho próprio, de três |
  | EQ, Presence e Resonance | um conjunto para os dois canais | um por canal |
  | Lead | mais grave | menos grave; corte extra de agudos |
  | Polarização da potência | fixa | ajustável |

  Relatado, sem esquema que prove: "block letter" e "signature" iguais; 6505 = 5150; 6505+ = 5150 II. O combo não é o cabeçote com metade da potência: muda valores.
- **Revisão recomendada:** **5150 cabeçote, desenho 81501510, de janeiro e fevereiro de 1992** ([folhas de fábrica](https://el34world.com/charts/Schematics/files/Peavey/5150_evh.pdf)). É completo, legível e o mais simples: um caminho e um EQ para os dois canais. A [lista de peças do 5150 II](https://el34world.com/charts/Schematics/files/Peavey/5150_2.pdf) confirma os valores comuns e as curvas dos potenciômetros. **Contra:** não traz tensões; as do [combo](https://el34world.com/charts/Schematics/files/Peavey/Peavey_6505_212.pdf) servem de referência secundária.
- **Circuito lido:** seis estágios 12AX7 em série, com catodo de 39 kΩ sem capacitor no 3º (corta de um lado); atenuações fortes antes do 5º e do EQ; seguidor de catodo; um estágio de recuperação; inversor; quatro 6L6GC. A realimentação sai sempre do terminal de 8 Ω, com Resonance e Presence dentro dela.
- **Canais e modos:** o Rhythm em repouso soma 22 µF no catodo do 2º estágio e carrega o 3º; o Lead solta os dois. Crunch e Bright mudam só a entrada do Rhythm.
- **Controles propostos** ([manual](https://www.synthxl.com/wp-content/uploads/2025/08/Peavey_5150_owners_manual.pdf)):

  | Parte | Controles |
  |---|---|
  | Channel | Rhythm ou Lead |
  | Rhythm | Pre Gain, Post Gain, Bright, Crunch |
  | Lead | Pre Gain, Post Gain |
  | Comuns | Low, Mid, High, Resonance, Presence |
  | Do Timbrex | Output |

  Fora: entrada Normal (só atenua 6 dB), loop, Preamp Out, impedância e standby. As válvulas do loop ficam: uma delas dá ganho e agudos.
- **Cenas:** guardam canal, chaves e knobs dos dois canais, sem mudar o formato. Os comuns podem ser diferentes em cada cena. Como o caminho é o mesmo, trocar de canal é trocar componentes no meio da cadeia: testar rampa contra passagem de 10 ms com dois prés.
- **Comparação e aproximações:**

  | Esquema e ngspice | Capturas e ouvido | Aproximado |
  |---|---|---|
  | ganho e resposta de cada estágio, canal e chave; corte do 3º estágio; bloqueio de grade; EQ; Resonance e Presence | distorção geral, compressão e ataque; a audição do usuário | transformador (sem dado publicado) e alto-falante, que pesam no Resonance; polarização real, relatada entre −50 e −55 V; 6L6GC saturada |

  - **Capturas:** [101 de um "6505 1992 Original"](https://www.tone3000.com/tones/peavey-6505-1992-original-115dbu-6013), com todos os knobs no nome, o nível de entrada (11,5 dBu) e carga reativa. É a melhor régua achada entre todos os amps, mas é a reedição, com outro transformador, segundo a página. Licença T3K.
  - Simulações abertas do mesmo desenho, para conferir a leitura: [Solder](https://github.com/guidefreitas/Solder) (Apache-2.0) e [LiveWDF](https://github.com/Yahiake/LiveWDF) (AGPL-3.0).
- **Complexidade:** alta no DSP, moderada na leitura. Cinco estágios cortam em cascata no Lead, com mais de 100 dB de ganho (estimativa, a refazer no ngspice): é o amp que mais pede oversampling. **Reaproveita:** `TubeCircuit.h`, potência e fonte (com 6L6GC) e o seguidor de catodo do Brit 800.
- **Custo, estimado; medir no protótipo:**

  | | 4x | 8x |
  |---|---|---|
  | CPU em 48k/128, Lead no máximo | 320 a 400 µs (12 a 15 %) | 650 a 800 µs (24 a 30 %) |

  Mesma conta da TBX-748 (Elation), com oito válvulas no pré. Se precisar de 8x, avaliar só no pré, que é a parte barata. Memória: até ~50 KB por bloco. Latência: 6 a 7 amostras a 48 kHz.
- **Preset e automação:** bloco novo, sem mudar o formato 6. São ~14 parâmetros por instância, ~56 no total de quatro, no fim da lista.
- **Aceite:**
  - [ ] revisão, controles e nome aprovados
  - [ ] cada estágio, canal e chave a até 0,5 dB do ngspice; forma de onda saturada abaixo de −40 dB
  - [ ] trocar de canal, chave e cena tocando: sem estalo (até 1,2x o regime) e com a mesma latência; cada cena guarda tudo
  - [ ] oversampling escolhido por medida de aliasing e CPU, com o Lead no máximo; memória e latência medidas
  - [ ] comparado com capturas em várias posições do Pre Gain; aproximações documentadas; aprovado de ouvido pelo usuário, com guitarra real
- **Testes:** os da TBX-748 (Elation), mais o ruído e o silêncio com o ganho no máximo e a recuperação depois de uma nota muito forte.
- **Evidências:**

### TBX-750: Dreamer Normal
- **Papel:** dsp-engineer · **Depende de:** TBX-713 (Dreamer aprovado)
- **Situação:** possibilidade futura, só registrada (usuário, 2026-12-29).
- **Objetivo:** o canal Normal do Deluxe Reverb AB763, sem o estágio extra nem o capacitor de brilho, no mesmo bloco.
- **A decidir:** uma chave Channel, com os knobs de cada canal, ou só o modo. O padrão tem de ser o Vibrato, para os presets do Dreamer não mudarem.
- **Aceite:**
  - [ ] o canal comparado com o ngspice como o Vibrato; trocar de canal tocando não estala; presets do Dreamer iguais
- **Evidências:**

### TBX-751: Dreamer Cab
- **Papel:** dsp-engineer + designer-ui · **Depende de:** TBX-713 (Dreamer aprovado) · **Relacionado a:** TBX-417 (cortes e Volume do Cab)
- **Situação (2026-12-29):** interface aprovada pelo usuário e bloco implementado no app. Testado tocando pelo usuário e aprovado de ouvido ("ficou muito bom o som"). Sem commit.
- **Pedido do usuário:** um gabinete baseado no do amp de referência, como bloco independente, que sirva a qualquer amp. Escolha visual de microfone, posição e distância, sem ver arquivos de IR. O Dreamer continua podendo usar o Cab comum.
- **Bloco:** "Dreamer Cab", na categoria Cab, até quatro por cadeia, como os outros.
- **O que está incorporado:** 28 IRs criadas pelo usuário com a sua pedaleira, e só elas aparecem. O PCM foi preservado em relação às fontes licenciadas; os contêineres foram regravados.

  | Microfone | Posições incorporadas |
  |---|---|
  | SM57, i5, MD421, SM7B, SM94, C414 e R121 | Cap, Cap Edge, Cone e Cone Edge |

  **Não confirmado:** a distância das posições de perto (o painel diz só "Close mic"); o power amp usado na medição original.
- **Interface proposta** (maquete em `docs/design/dreamer-cab.html`): lista de microfones; falante centralizado, de frente, com os quatro pontos; Low Cut, High Cut e Volume, iguais aos do Cab. Sem vista lateral. O cabeçalho diz o que está soando ("SM57 · Cap Edge").
  - Todos os microfones têm as mesmas quatro posições. Trocar o microfone mantém a posição. É uma edição só, e um só desfazer.
  - Os pontos funcionam por clique e teclado; o leitor de tela lê microfone e posição.
- **Da escolha à IR:** uma tabela fixa de 28 linhas, cada uma com microfone, posição e arquivo (`DreamerCab::setups`). Sem interpolação e sem aproximação.
- **Presets, cenas e automação:**
  - Microfone e posição são **um parâmetro só**, com as 28 combinações: nem a DAW consegue pedir uma que não existe. Mais Bypass, Low Cut, High Cut e Volume: 5 por bloco, 20 no total, no fim da lista. Formato do preset sem mudança.
  - Cada cena guarda todos, e a troca cai no mesmo instante que o resto da cena.
  - Na automação, o parâmetro anda em degraus pela ordem da tabela. Essa ordem não pode mudar; medidas novas no futuro deslocariam a automação já gravada, então iriam para outro parâmetro.
- **Posição contínua (só a estudar):** interpolando posições medidas de outro gabinete, o erro foi de 1,6 dB em média, contra 2,4 dB de usar a vizinha; na distância, 0,9 contra 1,2 dB. Se entrar um dia, o painel terá de dizer que é estimativa.
- **Dinâmica do falante (só a estudar):** um [estudo](https://home.mit.bme.hu/~bank/publist/dafx08cab.pdf) mediu, num 1x12 a 30 W, 35 % de distorção a 70 Hz, 6 % a 100 Hz e cerca de 1 % acima de 200 Hz. Pesa só no grave forte. A reação da impedância com a potência já está no Dreamer.
- **Licença e permissão:**
  - As 28 IRs são CC BY 4.0. O titular autorizou por escrito incluir, distribuir, adaptar e publicar os arquivos, e dispensou expressamente nome e link.
  - A autorização e a pasta de origem são privadas e ficam fora do repositório. O projeto publica apenas o resumo da permissão, a licença e as adaptações.
  - `Resources/cabs/deluxe-reverb-1966-c12q/LICENSE.md` registra a licença e as adaptações, sem citar nome, link ou pacote de origem.
- **Adaptações:** corte de 500 para 85 ms (erro de até 0,6 dB, em 49 Hz) e nível igualado pelo volume percebido (variava 8,9 dB; sobra 0,3 dB entre músicas). Taxa, bits, polaridade e tempo da primeira amostra sem mudança.
- **Motor** (`Source/dsp/DreamerCab.*`): convolução própria, porque a do JUCE carrega a IR em segundo plano e a troca não cairia no instante da cena. As IRs são preparadas fora da thread de áudio, uma vez por taxa, e divididas por todos os blocos.

  | Medida (Apple M5) | Resultado |
  |---|---|
  | CPU em 48k/128, parado / trocando sem parar | 2,6 / 4,9 µs (0,1 / 0,2 %) |
  | CPU em 192k/32, parado / trocando | 1,2 / 2,4 % |
  | Latência | nenhuma |
  | Memória das IRs, uma vez só: 48 / 96 / 192 kHz | 1,4 / 2,8 / 5,5 MB |
  | Tamanho no app | ~0,5 MB |
  | Contra a conta direta | −125 dB ou melhor, blocos de 1 a 1024 |
  | 60 trocas ao acaso com som | sem estalo; exata depois de 20 ms |

- **Limitações:** power amp da medição **desconhecido**. Se foi valvulado, a IR já traz parte do pico de impedância do falante, e com o Dreamer o grave perto de 80 Hz pode dobrar. O C12Q pode não ser o falante original. O Dreamer usa a impedância de um Jensen C12K-2. Sem mistura de dois microfones: dá para fazer com dois caminhos paralelos.
- **Escuta:** `~/Documents/Timbrex/Escuta/dreamer-cab-2026-12-29/index.html`, a maquete com guitarra do usuário pelo Dreamer e pelas 28 IRs.
- **Aceite:**
  - [x] permissão escrita do titular; licença e adaptações registradas
  - [x] 28 IRs conferidas e preparadas; motor testado contra a conta direta, sem estalo e sem alocação
  - [x] interface validada pelo usuário
  - [x] bloco no app: qualquer amp com ele, e o Dreamer com o Cab comum
  - [x] microfone e posição por preset, cena, desfazer e automação, com teste das 28 combinações
  - [x] painel conferido a 1280×800 e 960×600, com teclado e o que o leitor de tela recebe (VoiceOver de verdade não testado)
  - [x] CPU no callback real e na tabela do orçamento
  - [x] licença das IRs nos pacotes (TBX-752)
  - [x] aprovado de ouvido pelo usuário, tocando (2026-12-29)
- **Evidências (2026-12-29):**
  - **Implementado:** bloco `dreamercab` (`DreamerCabBlock`, em `BlockTypes.cpp`), painel `CabView`, IRs embutidas no app pelo `CMakeLists.txt` (o build para se não achar as 28). Parâmetros `setup` (as 28 combinações, na ordem congelada), `lowcut`, `highcut` e `gain`, com versionHint 7, no fim da lista: os 749 anteriores não mudam de lugar. `kPoolSize` 116 → 120.
  - **Ordem estável:** um teste compara a lista de 28 com uma cópia escrita à mão e avisa para não atualizá-la. Medidas novas, se vierem, vão para outro parâmetro, com "Off" de padrão, que ligado substitui este: presets e automações antigos continuam no mesmo som.
  - **Testes:** `TimbrexCabTests` (convolução contra a conta direta, trocas sem estalo, alocação, CPU); `TimbrexTests` (as 28 com som diferente e idas e voltas por preset e sessão, automação pelo id, cortes e Volume, cenas, Change Model para o Cab, desfazer); galeria (só as posições medidas por microfone, clique real, setas e Espaço sem mexer no preset nem no liga/desliga, papel e estado para o leitor de tela, dicas das dúvidas). Suíte completa: 9 de 9.
  - **CPU na cadeia real,** Apple M5: 5,1 µs em 48k/128 (0,2 %; o Cab com IR curta custa 11,7) e 1,6 µs em 48k/32.
  - **Escuta:** a maquete em `~/Documents/Timbrex/Escuta/dreamer-cab-2026-12-29/` toca a guitarra do usuário pelas 28 IRs.

### TBX-752: Third-Party Notices
- **Papel:** devops-engineer · **Relacionado a:** TBX-604 (Release automática), TBX-603 (Instalador para Windows), TBX-751 (Dreamer Cab)
- **Problema:** os pacotes do Mac e do Windows só levam o `LICENSE` da AGPL. As licenças das bibliotecas embutidas pedem que o aviso delas acompanhe as cópias. A 0.2.0 já foi publicada assim.
- **Proposta (2026-12-29):** um arquivo único, `THIRD_PARTY_NOTICES.txt`, na raiz, em inglês e mantido à mão, copiado ao lado do `LICENSE` nos dois pacotes. As versões são fixas no `CMakeLists.txt`, então a lista só muda quando uma dependência muda; gerar no CI exigiria um script preso aos caminhos internos do JUCE.
- **Dependências no app:** apuradas pelos arquivos que o compilador leu (`ninja -t deps`) e, nas bibliotecas do JUCE, também pelos símbolos dos binários.

  | Origem | Biblioteca e licença |
  |---|---|
  | JUCE | JUCE 8.0.15 (AGPL-3); VST3 SDK (MIT); AudioUnitSDK, só no Mac, e SheenBidi (Apache-2.0); FLAC e Ogg Vorbis (BSD-3); libjpeg 9f (IJG); libpng 1.6.37 (libpng v2); zlib 1.3.1 (zlib); HarfBuzz 10.1.0 (Old MIT) |
  | NAM | NAM Core 0.6.2 (MIT); Eigen 5.0.1 (MPL-2.0, com trechos BSD e Apache-2.0); nlohmann/json 3.12.0 (MIT, com trecho Apache-2.0) |
  | Pitch | Signalsmith Stretch 1.4.0 e Linear 0.6.4 (MIT) |
  | Reverbs | Freeverb3 (GPL-2 ou posterior); Dragonfly (GPL-3); Plateau (GPL-3 ou posterior); BYOD (GPL-3); CloudSeedCore (MIT); chowdsp_utils (GPL-3 e BSD-3 por módulo) |
  | Dentro do chowdsp_utils | xsimd 10.0.0 (BSD-3); GCE-Math 1.15.0 (Apache-2.0); ReaderWriterQueue e ConcurrentQueue (BSD-2, com trecho zlib); span-lite 0.10.3 (BSL-1.0); types_list e short_alloc (MIT) |
  | Fonte | Inter (OFL-1.1) |

- **Fora do app, conferido:** ASIO, AAX, LV2, Oboe, CHOC/QuickJS, Box2D e GLEW (vêm no JUCE, mas não são compilados); spdlog e outros módulos do chowdsp_utils; Big-Bubble-Muff, só nos testes.
- **Dreamer Cab (atualizado em 2026-12-29):** as 28 IRs do Dreamer Cab (CC BY 4.0) agora vão dentro do app, pela TBX-751. O arquivo traz a licença, as adaptações e a dispensa de atribuição, sem nome, link ou pacote de origem. O texto completo está em `Resources/cabs/deluxe-reverb-1966-c12q/LICENSE.md`.
- **Termos de uso com aceite (ideia do usuário, 2026-12-29):** não recomendado. As licenças pedem o aviso junto, não o aceite, e a GPL-3 e a AGPL-3 dispensam aceite para receber e rodar o programa (§9). O instalador da TBX-603 pode mostrar este arquivo como informação.
- **Limitações:** o `chowdsp_utils` declara BSD-3 nos módulos, mas não traz o texto nem a linha de copyright; o arquivo usa o texto padrão, com o nome do autor. No Windows a lista foi conferida pelo código, não por uma compilação. Não é parecer jurídico.
- **Aceite:**
  - [x] cada dependência compilada no app e a licença dela conferidas
  - [x] rascunho do arquivo, com os textos copiados das fontes
  - [ ] arquivo e mudança no workflow aprovados pelo usuário
  - [ ] arquivo nos pacotes do Mac e do Windows, conferido nos zips do CI
  - [x] o aviso das IRs do Dreamer Cab incluído, com licença e adaptações
  - **Albus Cab:** a licença dos IRs (CC BY-SA 4.0, de terceiro) exige o crédito, e cada push na `main` publica os pacotes de teste. Desde 2026-12-31 o CI copia o aviso para os dois pacotes, como `LICENSE-Albus-Cab-IRs.md` (aprovado pelo usuário). Quando o `THIRD_PARTY_NOTICES.txt` entrar, pode passar para ele.
  - **Vocare Cab:** sem crédito nos pacotes, por decisão do usuário (2026-12-30), que é o titular das IRs. A licença e o crédito pedido a terceiros continuam em `Resources/cabs/vocare-blue-ac-2x12/LICENSE.md`.
  - [ ] README (Créditos) apontando para o arquivo e regra de dependência nova no `AGENTS.md` §4
  - [ ] decidido o que fazer com a 0.2.0 já publicada
- **Evidências (2026-12-29):** os textos de licença do arquivo foram comparados com 19 originais, ignorando espaços e quebras de linha; todos batem.

### TBX-753: Vocare Cab
- **Papel:** dsp-engineer + designer-ui · **Relacionado a:** TBX-713 (Vocare), TBX-751 (Dreamer Cab), TBX-752 (Third-Party Notices)
- **Estado:** integrado em 2026-12-30, depois de o usuário confirmar que gravou os IRs. As maquetes de escuta e interface foram aprovadas antes da integração. Sem push ou publicação autorizados.
- **Material fonte, fora do Git:** `~/Documents/Timbrex/Licencas/JV-Blue-AC-2x12-IRs/`. O inventário conferido tem 44 WAVs mono, 24-bit e 500 ms, nas taxas de 44,1 e 48 kHz. A integração usa os 22 arquivos de 48 kHz: 11 captações, cada uma nas versões Regular e EQ. O `prepare.py` verifica formato e hash conjunto antes de gerar o banco embutido.
- **Captações:** cinco microfones individuais (121, 160, 57, SR25 e TF51) e seis misturas prontas. As misturas não são somas reproduzíveis dos arquivos individuais, portanto cada uma permanece uma IR própria. Não inventar posições no falante nem distâncias que os arquivos não documentam.
- **Bloco:** `Vocare Cab`, independente e na categoria Cab, com seleção entre as 11 captações, chave Regular/EQ, Low Cut, High Cut e Volume. A ordem das opções e dos parâmetros está congelada por teste para preservar presets e automações.
- **DSP:** reutiliza o motor de convolução e a troca suave de 20 ms da TBX-751 (Dreamer Cab), sem segunda arquitetura. O preparo reproduzível corta os originais de 500 ms para 4.096 amostras (85 ms), com fade no último quarto; o erro de energia medido fica abaixo de −40 dB nas 22 IRs. A maquete aprovada já usava esses mesmos arquivos preparados. O build confere a presença dos 22 WAVs e os embute no binário.
- **Estado e interação:** salvar a captação, Regular/EQ, cortes e Volume em preset, sessão e cada cena; expor todos à automação; trocar IR durante o áudio sem estalo, silêncio ou salto de volume perceptível.
- **Interface:** preparar primeiro uma maquete de escuta e uma maquete visual, como na TBX-751 (Dreamer Cab). A interface mostra somente escolhas sustentadas pelos arquivos, com teclado e leitor de tela, seguindo `docs/DESIGN.md`. Pedidos do usuário (2026-12-30): microfones e misturas em duas colunas ("Microphone" e "Blend"), sem aviso sobre a posição, e nenhum texto do painel, dica ou leitor de tela diz que o som vem de captura ou gravação; o EQ é descrito só pelo som ("EQ is brighter and more polished.").
- **Validação planejada:** convolução contra referência direta; distinção das 22 opções; troca durante sinal; estado, cenas, undo/redo e automação; ausência de alocação na thread de áudio; CPU na cadeia real e orçamento; suíte completa; aprovação visual e de ouvido pelo usuário com guitarra real.
- **Licença:** CC BY 4.0, escolhida pelo usuário em 2026-12-30: uso, modificação e redistribuição livres, inclusive comercialmente, com crédito a João Victor Dias, link para a licença e indicação de alterações. Na integração, incluir a licença, o crédito e as adaptações em `Resources/cabs/.../LICENSE.md`; nos pacotes não entra (decisão do usuário, 2026-12-30). Não atribuir propriedade ao Timbrex e não criar arquivo separado de autoria.
- **Aceite:**
  - [x] inventário e plano registrados
  - [x] licença pública das IRs escolhida pelo usuário: CC BY 4.0, crédito a João Victor Dias (2026-12-30)
  - [x] maquete de escuta aprovada (2026-12-30)
  - [x] interface aprovada antes da implementação final (2026-12-30)
  - [x] origem das IRs confirmada
  - [x] DSP, parâmetros, estado e automação implementados
  - [x] testes, CPU e orçamento aprovados
  - [x] aprovado de ouvido pelo usuário: Vocare com o Vocare Cab, e Dreamer com o Dreamer Cab (2026-12-30)
- **Evidências (2026-12-30):**
  - **IRs:** 22 WAVs preparados e embutidos, mono/24-bit/48 kHz/4.096 amostras; fonte verificada por hash. Licença e adaptações em `Resources/cabs/vocare-blue-ac-2x12/LICENSE.md`.
  - **DSP:** convolução contra a conta direta em 44,1/48/96/192 kHz, erro abaixo de −125 dB; resposta entre taxas até 0,15 dB de 60 Hz a 8 kHz; 22 IRs distintas; troca em 20 ms sem estalo; nenhuma alocação ao tocar, trocar ou reiniciar.
  - **CPU:** 48 kHz/128, média 2,6 µs fixa e 4,9 µs trocando sem parar; 192 kHz/32, média 2,2 µs fixa e 4,2 µs trocando. Banco compartilhado: 1,1 MB a 48 kHz.
  - **Estado:** ordem congelada; preset, sessão do host, cenas, desfazer, automação e Change Model testados. Pool, orçamento e lista de parâmetros cresceram apenas no fim.
  - **Interface:** galeria completa verde, com nome, papel e estado de cada opção para o leitor de tela; layout conferido nas imagens da galeria em 1280×800 e 960×600, e não por captura do app aberto. Abaixo de 1160 px de largura, Regular/EQ ficam acima dos knobs, conforme ajuste pedido pelo usuário.
  - **Revisão independente:** nenhum bloqueador na thread de áudio. Achou o Voicing espremido entre 980 e 1030 px; corrigido, com teste em seis larguras.
  - **Nível (decisão do usuário, 2026-12-30: não igualar ao Dreamer Cab):** com as guitarras gravadas, o Vocare Cab soa em média 5 LU mais alto que o Dreamer Cab (−34,1 e −39,4 LUFS) e varia 3,9 LU entre as captações. Aprovado de ouvido assim; calibrar depois mudaria o volume de presets salvos.

### TBX-754: Albus Cab
- **Papel:** dsp-engineer + designer-ui · **Depende de:** TBX-713 (Albus) para a audição · **Relacionado a:** TBX-751 (Dreamer Cab), TBX-753 (Vocare Cab), TBX-752 (Third-Party Notices)
- **Situação (2026-12-31):** no app e aprovado pelo usuário, tocando.
- **Escolha do usuário (2026-12-30):** o padrão é o **G12-65**. O que ele mais gostou foi o **EVM12L com os dois microfones**. Ficam os quatro.
- **Pedido do usuário:** o gabinete usado no nº 124; se não houver registro, o de John Mayer ou o do Enigmatic da UAD. Quer um som com essa cara.
- **Pesquisa:**

  | Referência | Gabinete e falante | Fonte |
  |---|---|---|
  | Nº 124 | **sem registro** do gabinete dele | [anúncio de venda do amp](https://lavintagegear.com/product/dumble-overdrive-special-124-the-holy-grail/) |
  | Nº 125, o vizinho | 1x12 da Dumble com EVM12L | [anúncio](https://www.chicagomusicexchange.com/products/dumble-overdrive-special-head-w-matching-1x12-ev-2328727), lido só pelo resumo da busca |
  | Dumble, em geral | gabinetes próprios semifechados, com aberturas ovais; o falante preferido era o EV EVM12 | [Guitar World](https://www.guitarworld.com/features/alexander-dumble-amps-legacy) |
  | Robben Ford | 2x12 da Dumble com dois Celestion G12-65 | [Premier Guitar](https://www.premierguitar.com/rig-rundown-robben-ford) |
  | John Mayer | 2x12 Alessandro com Celestion, com o Steel String Singer | [Premier Guitar, 2010](https://www.premierguitar.com/gear/rig-rundown-john-mayer); o modelo G12-65 vem do [Equipboard](https://equipboard.com/pros/john-mayer?gear=amplifiers) |
  | UAD Enigmatic '82 | nove gabinetes; três com EVM12L (dois deles 2x12 da Dumble) e um 2x12 com falantes de 65 W, sem dizer o modelo | [Sound on Sound](https://www.soundonsound.com/reviews/universal-audio-uafx-enigmatic-82) |

- **Conclusão:** dois falantes cobrem as três referências. O **G12-65** é o de Mayer e de Ford; o **EVM12L** é o da própria Dumble. A UAD tem o EVM12L e, pela potência, provavelmente o G12-65.
- **Proposta:** um bloco com a escolha do falante e do microfone, no motor do Dreamer Cab.
- **IRs:** [TL806 e 1960B, de Zach Weeks](https://zachweeks.gumroad.com/l/tl806cabir), gratuitos, quatro WAVs mono de 24 bits a 96 kHz. Baixados pelo usuário; cópia em `~/Documents/Timbrex/Licencas/tl806-1960b-zach-weeks/`, fora do Git.

  | Falante | Caixa | Captação |
  |---|---|---|
  | EVM12L | 1x12 "Thiele" dos anos 80 | SM57, fita N22 e os dois somados |
  | G12-65 | Marshall 4x12 de 1982 | e906 |

  - **Limite:** o G12-65 está num 4x12, e não num 2x12: o grave deve ser diferente do gabinete de Mayer.
  - **Licença:** CC BY-SA 4.0. Permite embutir, com crédito e com os IRs adaptados na mesma licença. É mais exigente que a CC BY dos outros dois gabinetes. **Só a página da loja a declara**, e não o README do pacote; a página está guardada junto dos arquivos.
  - **Corte de agudos:** o autor recomenda 10 kHz no SM57 e no e906, e 8 kHz na fita e na soma. Já vai dentro de cada IR: o High Cut do bloco começa em Off e soa como na escuta aprovada.
  - **Medido:** entre 130 e 250 Hz, o G12-65 tem uns 5 dB a mais que em 800 Hz. O EVM12L cai rápido abaixo de 100 Hz e tem menos agudo: de 9 a 12 dB a menos em 3,2 kHz.
  - **Alternativa:** IRs gravados pelo usuário, como nos outros gabinetes.
- **Descartado:** o pacote G12-65 da Overdriven, porque a página não diz se permite redistribuir.
- **Aceite:**
  - [x] falantes das três referências pesquisados
  - [x] IRs escolhidos de ouvido pelo usuário, com o circuito do Albus no simulador (2026-12-30); licença lida na página da loja
  - [x] interface aprovada antes do código (maquete `docs/design/albus-cab.html`, 2026-12-31)
  - [x] bloco no app, com preset, cenas, automação, CPU e troca sem estalo, como na TBX-753 (Vocare Cab)
  - [x] CI copia o crédito e a licença dos IRs para os dois pacotes (2026-12-31)
  - [ ] aviso conferido nos zips do CI
  - [x] aprovado de ouvido pelo usuário, tocando (2026-12-31)
- **Evidências:** (2026-12-31)
  - **IRs:** quatro WAVs de 48 kHz e 24 bits, 49 KB no app. O corte em 85 ms muda até 1,5 dB abaixo de 80 Hz no G12-65 e até 0,3 dB acima de 100 Hz em todos. Os quatro têm o volume percebido do Dreamer Cab, medido com guitarra gravada pelo Albus.
  - **Motor:** o do Dreamer Cab, num banco novo. Contra a conta direta, −127 dB ou melhor; 60 trocas ao acaso sem estalo; nenhuma alocação; 2,6 µs em 48k/128.
  - **Atraso do microfone:** o som chega 0,7 ms depois do início do IR, e os outros gabinetes não têm isso. Cortar tiraria grave de baixo nível; ficou como o usuário ouviu.
  - **Código comum:** o bloco do Dreamer Cab virou a base dos dois, e o botão de opção do Vocare Cab saiu para `OptionButton`, que a chave Voice do Albus também usa.
  - **Escuta:** `~/Documents/Timbrex/Escuta/albus-cab-2026-12-31/index.html`, com o Albus do app.
  - **Não testado:** DAW, Windows e VoiceOver de verdade.
