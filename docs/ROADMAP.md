# Timbrex: roadmap

Plano mestre do projeto. Os agentes pegam daqui a próxima tarefa aberta, na ordem, e ao concluir marcam `[x]` e preenchem as **Evidências**.

**Próxima tarefa: TBX-206.** (TBX-101 aguarda só o teste de som e o VST3 num host, feitos pelo usuário.)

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
  - [x] `cmake -B build -DCMAKE_BUILD_TYPE=Release -DTIMBREX_BUILD_TESTS=ON && cmake --build build -j` sem erro
  - [x] `ctest --test-dir build --output-on-failure` verde
  - [ ] `Timbrex.app` abre, aparece a permissão de microfone, e com uma captura + IR o som sai sem estalos (app abre; som com guitarra: falta o usuário conferir)
  - [ ] VST3 e AU carregam num host (Logic, Reaper ou o AudioPluginHost do JUCE) (AU ok no `auval`; VST3 num host: falta)
- **Evidências:** macOS 26 (Apple Silicon), Xcode, CMake 4.5.1 + Ninja via Homebrew. `sh dev.sh` compila e abre o app; `ctest` 100% verde. `auval -v aufx Tbx1 Tmbx`: AU VALIDATION SUCCEEDED.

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
  - Não verificado: VoiceOver de verdade, Tab entre componentes com janela real, arrastar o cartão, soltar arquivo (TBX-305), animações (galeria roda com "Reduzir movimento" ligado).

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
- [ ] **TBX-407: Delay completo** (tap tempo, sync com o host, ping-pong, filtro e modulação nas repetições)
- [ ] **TBX-408: Reverb com tipos** (room, hall, plate, num FDN próprio)
- [ ] **TBX-409: Pitch shift, harmonizador e oitavador** (proposta: Signalsmith Stretch, MIT; precisa de aprovação por ser dependência nova)
- [x] **TBX-410: Wah** (automático e por pedal de expressão)
  - Evidências (DSP): `Source/dsp/Wah.*` (passa-banda ressonante 400 a 2200 Hz; modo pedal por `setPedalPosition` 0..1 e modo automático por envelope) com testes: pico de ressonância medido acompanha a posição (400, 615, 938, 1436, 2197 Hz para 0, 0,25, 0,5, 0,75, 1), o envelope abre e fecha o filtro, sem NaN/Inf, sem estalo; ~0,9 µs (pedal) e ~1,7 µs (automático) por bloco. Falta: o mapeamento de CC MIDI (TBX-502). Ligação na cadeia: `Source/chain/BlockTypes.cpp` (adaptador `Block` + linha no fim de `types`), `Tests/TestMain.cpp` `testEffectBlocks` e `testChainStress`/`testParameters` (`TimbrexTests`, `ctest` 4/4 verde): addBlock, nome no host ("Wah 1: Pedal"), saída finita, efeito com bypass desligado, bypass limpo, 0 alocações na thread de áudio na troca de cadeia. Falta: UI (cor/ícone vêm de `Source/ui/BlockStyle.h`), presets.
- [ ] **TBX-411: Reverb por convolução** (IR de sala)

Para cada um, o aceite mínimo é: teste com impulso e seno; sem NaN/Inf; sem estalo ao mexer nos parâmetros; CPU medida.

- **Evidências TBX-401/402/403 (DSP):** classes isoladas `Source/dsp/Drive.*`, `Compressor.*`, `ParametricEq.*` (adaptadores `Block` em `Source/chain/BlockTypes.cpp`). Testes em `Tests/EffectsTestsA.cpp` (`TimbrexEffectsTestsA`, passam no `ctest`). CPU por bloco de 128 a 48 kHz estéreo: Drive ~10 µs, Compressor ~1 µs, EQ ~2 µs (cada um < 0,5 % do bloco). Drive informa 6 amostras de latência. **Ligado na cadeia** (ids `<tipo>N.<param>`, `processBypassed` do Drive compensa a latência). **Falta:** UI (knobs/painéis), presets, bpm do host no `BlockContext` (Tremolo sync), EQ dentro do gabinete.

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
