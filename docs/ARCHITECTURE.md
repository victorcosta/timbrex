# Timbrex: arquitetura

## 1. Visão geral

```
            thread de áudio (tempo real)                              thread da interface
┌─────────────────────────────────────────────────────────┐      ┌──────────────────────────────┐
│ entrada → ganho → mono→estéreo → ChainRunner → saída    │      │ Editor (JUCE Components)     │
│            (cadeia padrão: gate1 → amp1 → cab1          │◀────▶│ ChainModel (ordem dos ids),  │
│             → delay1 → reverb1, montável pelo usuário)  │      │ carrega .nam / IR, estado    │
└─────────────────────────────────────────────────────────┘      └──────────────────────────────┘
          ▲  parâmetros: std::atomic (APVTS)                        │ Chain nova (lista de ponteiros
          └──── troca sem trava: std::atomic<Chain*> + geração ◀────┘ para o pool) e modelos NAM
```

Desde o M2 a cadeia é uma lista de blocos (ADR-004). Os parâmetros de todas as instâncias (4 por tipo) existem desde o construtor; o bloco é criado quando entra na cadeia pela primeira vez, num pool que vive até o fim (ADR-008), e a cadeia só aponta para ele. `inputGain` e `outputGain` são globais, antes e depois da cadeia.

## 2. Estrutura de pastas

Atual:

```
Source/
  PluginProcessor.*   parâmetros, pool de blocos, API da cadeia, estado
  PluginEditor.*      interface provisória (será substituída no M3)
  Text.h              literal "..."_u para texto com acento
  chain/Block.h       interface Block e BlockContext
  chain/Chain.*       Chain (lista imutável) e ChainRunner (roda e troca sem trava)
  chain/Budget.*      orçamento de CPU: tabela de custos, pico estimado e regras (ADR-008)
  chain/ChainModel.h  ordem dos ids montada pelo usuário (fonte do estado salvo)
  presets/PresetFormat.*   formato .timbrex (JSON): ler, escrever, estado XML antigo
  presets/PresetManager.*  pasta de biblioteca (preferência) e caminhos de arquivo
  chain/BlockTypes.*  tabela de tipos (parâmetros, criação) e os blocos gate, amp, cab, delay, reverb
  dsp/NamAmp.*        captura NAM com troca sem trava
  dsp/Resampler.h     reamostrador da captura
  dsp/TubeCircuit.h   peças dos amps modelados: rede linear, válvulas em tabela e o Newton das portas (TBX-713)
  dsp/Dreamer.*       amp modelado (Deluxe Reverb AB763, canal Vibrato), sobre o PedalBase
  dsp/Vocare.*        amp modelado (AC30/6 Top Boost da JMI, 1964, reconstrução), idem
  dsp/Albus.*         amp modelado (Dumble Overdrive Special nº 124, 1988, engenharia reversa; ADR-013), idem
  dsp/Delay.*         delay estéreo
  dsp/DualDelay.*     delay duplo (Dual e Ping-Pong), uma figura por lado (TBX-703)
  dsp/Tuner.*         afinador (YIN numa thread própria)
  ui/                 tema, LookAndFeel e componentes (M3)
Tests/TestMain.cpp    testes de linha de comando (ctest); --bench mede CPU
Tests/AmpTests.cpp    amps modelados contra o ngspice (Tests/AmpSpice.h, gerado por Tests/spice/amps.py)
Tests/UiGallery.cpp   galeria da interface (ctest)
```

Alvo (criar conforme as tarefas chegarem, não antes):

```
Source/
  app/            Processor, Editor
  dsp/            blocos de áudio (um par .h/.cpp por bloco)
  chain/          Block (interface), Chain, ChainModel, BlockTypes
  presets/        PresetManager, formato .timbrex
  library/        índice de capturas e IRs (busca, favoritos, metadados)
  ui/
    Theme.h       tokens do DESIGN.md
    LookAndFeel.* 
    components/   Knob, Footswitch, Meter, BlockCard, ...
    panels/       TopBar, ChainView, BlockPanel, StatusBar, Tuner
Resources/        fontes (Inter), ícones SVG, presets de fábrica
```

## 3. Regras da thread de áudio

Dentro de `processBlock` e de qualquer `process()` de bloco:

- **Proibido:** `new`/`delete`, `std::vector::push_back`/`resize`, `std::string`, `juce::String`, lock que bloqueia (`std::mutex`, `ScopedLock`), I/O de arquivo, log, `throw`, `MessageManager`.
- **Permitido:** `std::atomic` (inclusive `exchange` de ponteiro para receber objeto pronto), buffers alocados em `prepare`, `juce::SmoothedValue`. Trava só entre threads que não são a de áudio (ex.: `NamAmp::configLock`, `chainMutex` do processor).
- Todo parâmetro que muda o som de forma contínua passa por `SmoothedValue` (sem "zipper noise").
- `juce::ScopedNoDenormals` no início do `processBlock`.
- Objeto pesado (rede NAM, IR, cadeia nova) é montado na thread da interface e entregue pronto por ponteiro atômico. O antigo volta para a interface para ser liberado. `NamAmp`: `pending` → `active` → `retired` (atomics; `releaseRetiredModels()` no timer). `ChainRunner`: `pending` + geração ativa; a interface apaga as cadeias de geração menor (`collectGarbage()`).
- Teste: `TimbrexTests` conta `new`/`delete` na thread de áudio simulada (operator new instrumentado) durante 1.000 trocas de cadeia; tem de dar 0. Há uma variante pelo `TimbrexProcessor` de verdade (`addBlock`/`removeBlock`/`moveBlock`, `chainMutex`, timer chamado à mão e `processBlock` numa thread), também com 0.

## 4. Captura NAM

- `nam::get_dsp(path)` lê o `.nam` (A1 e A2). `Reset(sampleRate, maxBlock)` prepara e faz o prewarm.
- Mono: 1 entrada e 1 saída. Capturas com mais canais são recusadas com mensagem clara.
- `NAM_SAMPLE_FLOAT` está definido: o NAM processa em `float`, como o JUCE.
- **Taxa de amostragem:** a maioria das capturas é de 48 kHz. Se a taxa da captura difere da do host, `NamAmp` reamostra (entrada → taxa da captura → NAM → taxa do host) com `Resampler` (sinc Kaiser polifásico, sem dependência externa). Sem taxa na captura, ou com taxas iguais, não reamostra e a latência é 0. A captura, os reamostradores e os buffers formam um `Model` montado fora da thread de áudio e trocado junto (`pending` → `active`).
- **Latência:** com reamostragem o atraso extra (~1,6 ms em 44,1 kHz) é publicado em `NamAmp::getLatencySamples()` (atomic, escrito na troca de captura) e o timer do processor repassa ao host com `setLatencySamples` (soma dos blocos da cadeia), que nunca é chamado da thread de áudio. Com o amp desligado o seco sai atrasado na mesma quantidade (`processBypassed`, como o `processBlockBypassed` do JUCE), então a latência informada não muda ao ligar/desligar. Desligado, o `process()` não roda, então o `processBypassed` chama `NamAmp::adoptPending()` (só adota o modelo pendente ou o clear, sem alocar nem liberar): a captura carregada com o amp desligado já informa a latência e alinha o seco antes de ligar. Ao religar, `reset()` zera a FIFO e os reamostradores (sem amostras velhas).
- **Troca de captura:** `loadModel` monta e faz o prewarm fora de trava e entrega por `std::atomic`; a thread de áudio nunca trava (o antigo `SpinLock` com try-lock deixava o sinal passar sem amp durante o prewarm). Uma `std::mutex` só serializa `loadModel`/`clearModel` com `prepare`; se a taxa mudou durante o prewarm, o modelo é refeito antes de entrar.
- **Volume:** com "Normalize" ligado (padrão) e metadado de loudness na captura (`GetLoudness()`), o ganho leva a saída a -18 dB (limite ±24 dB), com rampa de 50 ms. Sem metadado, não ajusta.
- `nam_core` é biblioteca OBJECT (ADR-002). Se for STATIC, nenhuma captura carrega.

## 5. Cadeia modular (M2, ADR-004)

Contratos em `Source/chain/`:

```cpp
class Block   // Block.h
{
public:
    Block (juce::String instanceId, std::atomic<float>* bypassParam);
    virtual void prepare (const juce::dsp::ProcessSpec&) = 0;                       // pode alocar; sempre 2 canais
    virtual void process (juce::dsp::ProcessContextReplacing<float>&, const BlockContext&) noexcept = 0;
    virtual void processBypassed (juce::dsp::ProcessContextReplacing<float>&) noexcept {}   // só com latência
    virtual void reset() noexcept = 0;                                              // thread de áudio
    virtual bool isMono() const noexcept;               // runner entrega só o canal 0 (média L/R) e copia para o 1
    virtual int getLatencySamples() const noexcept;
    virtual bool acceptsFile() const;  virtual juce::String loadFile (const juce::File&);
    virtual void clearFile();          virtual void releaseRetired();
    const juce::String id;                              // "delay1"
};

struct BlockTypeInfo { BlockType type; const char* id; const char* displayName; int maxInstances;
                       void (*addParameters) (juce::AudioProcessorParameterGroup&, const juce::String& idPrefix, const juce::String& namePrefix);
                       std::unique_ptr<Block> (*create) (juce::AudioProcessorValueTreeState&, const juce::String& idPrefix);
                       StereoRole stereo; };   // o que faz com L e R; signalFlow() percorre a cadeia para o indicador do cartão (TBX-735)
std::span<const BlockTypeInfo> blockTypes();   // BlockTypes.cpp: gate, amp, cab, delay, reverb (o M4 acrescenta no fim)
```

- **Instâncias e parâmetros:** 4 por tipo (`kPoolSize` = 124). Os parâmetros são declarados no construtor (as instâncias 3 e 4 no fim da lista, `ParameterID` versão 3; os tipos depois dos 28 primeiros entram com as 4 instâncias no fim de tudo, com versão maior que a dos anteriores: o Dual Delay é 4, e os amps modelados, 7, depois do tempo global); o bloco é criado e preparado por `obtainBlock` na primeira vez que entra na cadeia, com o `chainMutex`, antes de publicar. Só é apagado durante a sessão ao virar cauda (ADR-009 §6) ou quando um amp ou cab troca de arquivo com o áudio rodando (`swapIn`, ADR-009 §7), sempre depois de o áudio largar a cadeia que o usa. Id da instância `<tipo><n>` (`delay1`), id do parâmetro `<instância>.<parâmetro>` (`delay1.time`, `ParameterID` versão 2), nome "Delay 1: Time", uma pasta por instância. `<instância>.bypass` ("Delay 1: Bypass") é criado pelo processor para todos os tipos. Bloco lê seus parâmetros por `std::atomic<float>*` pegos no `create`.
- **Troca da cadeia (ADR-004 §3, ADR-009):** a interface muda o `ChainModel` (ids em ordem, sob `chainMutex`), monta uma `Chain` (lista de ponteiros para o pool) e publica no `ChainRunner` (`std::atomic<Chain*>`). No começo do `process`, a thread de áudio compara a cadeia nova com a ativa:
  - **Um bloco entra, sai ou dá lugar a outro:** transição local. Na posição dele, os dois caminhos recebem o mesmo sinal. Quem entra recebe `reset()` e roda 10 ms sem se ouvir, com a entrada em rampa; depois a saída passa de um ao outro em 10 ms. O resto da cadeia não muda.
  - **Preset, reordenar, mais de um bloco, ou troca em que os dois juntos passariam de 85 % do prazo** (`replaceTransition`): fade-out de 10 ms da saída inteira, troca, `reset()` em quem entrou, 10 ms de silêncio com a entrada deles em rampa e fade-in de 10 ms. A entrada de quem guarda som (`Block::keepsSound`) segue o mesmo fade, senão o degrau voltaria no eco (ADR-009 §7).
  - **Caudas (ADR-009 §6):** um delay ou reverb ligado e com Mix acima de 0 que sai da cadeia vira cauda. `updateTails` tira o bloco do pool (o id fica livre), fixa os parâmetros (`Block::freeze`) e o põe na cadeia nova com `Chain::tail`. A entrada dele vai a zero em 10 ms e a saída continua somada na mesma posição. Até 4 inteiras e 60 s cada; passando disso, ou de 85 % do prazo com a cadeia, as mais antigas terminam em 0,2 s. Terminada, o timer publica a cadeia sem ela e apaga o bloco depois da troca (`releaseTails`). `prepareToPlay`, estado do host e fade por falta de prazo não têm cauda.
  - **Caudas de preset (ADR-009 §8):** antes de mudar os parâmetros, `carryPresetTails` congela os delays e reverbs do fim da cadeia, e a troca sai como `Transition::preset`. No fade, a rampa vai para a entrada deles; depois eles são um grupo no fim da `Chain` (`presetTails`), que toca em série e é somado fora do fade. `newVolumeAt` segura o volume de saída anterior até a cadeia nova entrar, e `Chain::volume` traz o novo.
  - A geração ativa só avança quando a cadeia anterior parou de tocar. O `prepareToPlay` adota direto e encerra uma transição no meio. A interface apaga as cadeias com geração menor que a ativa.
  - **Troca de cena (ADR-010 §7):** `switchTo (valores)` muda parâmetros e liga/desliga de vários blocos juntos, sem fade; também serve a presets de mesma cadeia e mesmos arquivos. Os blocos leem uma cópia dos parâmetros (`BlockParam`), que o áudio atualiza no começo do callback para a cadeia inteira. Entre `beginParams` e `endParams`, e enquanto a cena espera, valem os de antes. Cada delay ou reverb que muda é um bloco novo, com o anterior logo depois dele como cauda, e a entrada passa de um ao outro em 10 ms. Se o novo abaixa o som direto (Mix acima de 50 %), antes ele processa, fora do áudio, os últimos segundos do que entrou no bloco (`InputHistory`, `hearHistory`), e os ecos já existem na troca. Sem vaga entre as `kTailSlots`, o bloco muda no lugar.
  - **Caminhos paralelos (ADR-011):** a cadeia continua uma lista só, em quatro trechos: antes, A, B e depois (`ChainModel::Split` no modelo, `splitAt`/`middle`/`joinAt` na `Chain`). O `ChainRunner` roda cada trecho com `runSegment`. O B parte de uma cópia do sinal da divisão, `PathAlign` atrasa o caminho mais curto e `PathMix` faz a união. `PathMix` é um `Block` só pelos parâmetros (`mix1.*`), que assim chegam junto com os da cadeia. `Transition::fork` põe o B no meio do som: a cópia ouve o passado (`InputHistory`) ou copia o estado (`copyStateFrom`). Na troca de preset, `replaceMix` congela a união que sai, e as caudas de cada caminho seguem com ela e com os atrasos (`PathTail`). A latência informada é a do trecho de antes, mais o maior dos caminhos, mais a do trecho de depois. Índice na cadeia no limite entre dois trechos é ambíguo: use sempre o trecho junto. As ações (dividir, mover ponto ou cartão, pôr e tirar o Mix) são planejadas em `chain/PathEdit`, só com dados: o plano traz a cadeia de antes e de depois, o que perguntar e o que avisar. `TimbrexProcessor::perform` confere se a cadeia ainda é a do plano e o executa num passo de desfazer (`applyLayout`). Tipo de bloco novo: se não entrar nas listas de `PathEdit.cpp`, mover um ponto por cima dele pergunta.
- **Orçamento de CPU (ADR-008):** o `ChainRunner` cronometra cada bloco no callback e publica média e excesso de pico em atomics do `Block`; `budget::peak` soma a cadeia (tabela × fator para o que não foi medido; desligado conta). A interface consulta `checkAdd`, `checkReplace` e o `gate` do `loadBlockFile`: < 70 % faz, 70–85 % avisa, ≥ 85 % pergunta (`budget::needsConfirm`), sempre com a opção de seguir. A trava opcional das preferências (`blockOverload`, desligada) recusa essas edições acima de 100 %; preset, sessão, automação e desfazer nunca são barrados. Tipo novo precisa de uma linha em `Budget.cpp` (`--bench 1`).
- **Ligar/desligar:** rampa `wet` de 10 ms por bloco (mistura seco/molhado com o `scratch` de 2 × bloco). Desligado e parado, o bloco não roda (só `processBypassed`). Religar dá `reset()` antes da rampa.
- **Latência:** soma dos blocos da cadeia, ligados ou não; repassada ao host pelo timer.
- **Remoção diferida do arquivo:** `removeBlock` (e o estado carregado sem arquivo para um bloco) guarda `{id, geração publicada}`; o timer limpa o bloco quando `getActiveGeneration() >= geração`. Sem áudio a geração não avança, então `addBlock` (daquele id), `loadBlockFile` (daquele id) e `prepareToPlay` (todos) limpam o que ficou pendente. `clearBlockFile` (botão da interface, bloco que continua na cadeia) segue imediato.
- **Andamento (ADR-012):** o `processBlock` lê o BPM do host (sem alocar), guarda o último válido (20 a 999) e passa em `BlockContext::hostBpm`; 0 = vale o BPM do Timbrex, o parâmetro `tempo`. `BlockTempo` (em `BlockTypes.cpp`) escolhe entre os dois para cada bloco com Sync e congela o valor na cauda. A interface lê `getTempo()` (BPM e origem) e muda com `setTempo`, `tapTempo`, `setTempoGlobal` e `setFollowHost`; mudar de modo ou de fonte nunca altera o BPM que soa. As figuras das modulações estão em `dsp/Rhythm.h`. Modo e fonte não são parâmetros do host: ficam na `session` do estado, e no app também nas preferências. `BlockContext::monoOutput` avisa que só o canal 0 é ouvido, para o bloco que põe coisas diferentes em L e R somar os lados.
- **API do processor (thread da interface):** `getChain()`, `addBlock (typeId, index = -1)` (instância livre de menor número, parâmetros no padrão; vazio sem vaga), `removeBlock (id)` (tira o arquivo do estado já; o `clearFile()` do bloco fica pendente até a cadeia sem ele ser adotada, para o fim do arquivo não entrar antes do fade-out e estalar), `moveBlock (id, newIndex)`, `setBlockEnabled (id, bool)`, `loadBlockFile/clearBlockFile/getBlockFile (id, ...)`.
- **Cenas (ADR-010 §1 a §4):** `Scenes` (`chain/Scenes.h`, sob o `chainMutex`) guarda os ajustes das quatro cenas; B, C ou D sem ajustes próprios segue a A. O APVTS é o que soa, e `Scenes` o que se salva: só gesto da interface muda a cena atual, automação não. **Controle novo que mude um parâmetro de bloco tem de usar gesto**, senão o ajuste não é salvo. `selectScene` e o desfazer passam por `applyScenes`, que chama `switchTo`.
- **Estado:** o JSON do preset (§6), com `global` e `name`. `setStateInformation` reconhece o estado antigo em XML (cabeçalho do `copyXmlToBinary`: versão 0 do M0/M1 ou o provisório do M2 com `chain` e `file_<id>`) e converte. Os valores finais de todos os parâmetros são calculados antes e gravados uma vez cada (o áudio não vê valor intermediário; o que o preset não traz volta ao padrão, exceto `tunerMute`); estrutura igual não troca a cadeia (sem o vazio de 20 ms). Os arquivos carregam na thread da interface (`callAsync` se o host chamou de outra). O estado de arquivo de cada bloco (`blockFiles`: carregado ou "ausente") fica no processor, não no APVTS.
- **Readição rápida:** remover e readicionar o mesmo id antes da troca ser adotada não pode limpar a captura na hora (o bloco ainda toca na cadeia ativa). Com o áudio rodando, `publishChain` deixa o bloco readicionado fora da cadeia enquanto houver limpeza pendente ainda não adotada; `flushPendingClears` (timer) limpa e republica a cadeia com o bloco. Sem áudio, a limpeza é imediata. Carregar arquivo num bloco com limpeza pendente descarta a pendência (o modelo novo substitui o antigo sem estalo); se for o mesmo arquivo (desfazer uma remoção), ele não é recarregado.
- **Desfazer/refazer:** `juce::UndoManager` do processor (ver TBX-207). Ações estruturais são `UndoableAction` de duas funções (`performUndoable`), uma transação cada; parâmetros por gesto (`GestureTracker`). Só a thread da interface mexe no histórico; carregar preset ou estado do host o limpa.
- **Novo tipo de bloco (M4):** classe de DSP isolada em `Source/dsp/`, um adaptador `Block` em `BlockTypes.cpp` (como `DelayBlock`), uma linha na tabela `types`, no fim, e uma em `Budget.cpp`; os parâmetros são `BlockParam` criados com `param (*this, ...)`, e um delay ou reverb diz quanto do passado ouve (`getFillSeconds`); o `versionHint` dos parâmetros sobe. Nomes de parâmetro com acento usam `"..."_u`.

- **Versão nova (TBX-736):** `update::Checker` (`Source/app/UpdateCheck.*`) pergunta ao GitHub Releases numa thread própria, com tempo limite, tamanho máximo e cancelamento ao fechar a janela. Só avisa. O endereço aberto é montado pelo app, a partir do número da versão, e não vem da resposta. O pedido se identifica só como "Timbrex". Consulta automática só no app, no máximo uma por dia (preferências `updateChecks`, `lastUpdateCheck` e `updateFound`).

## 6. Presets `.timbrex` (TBX-206, ADR-005)

Arquivo de texto UTF-8, JSON, caminhos sempre com `/`. Escrito e lido por `Source/presets/PresetFormat.*` (`juce::JSON`, sem dependência nova); o mesmo JSON é o estado do host (`getStateInformation`). Versão atual: **5** (2: um bloco por tipo de reverb; 3: o Drive genérico virou Green Drive, ADR-005; 4: cenas, ADR-010 §6; 5: caminhos paralelos, ADR-011 §7). Sem caminhos, o arquivo é gravado como 4.

| Campo | Tipo | Obrigatório | Significado |
|---|---|---|---|
| `format` | string | sim | sempre `"timbrex"` |
| `version` | inteiro | sim | versão do formato |
| `name` | string | não | nome do preset |
| `global` | objeto | não | `inputGain`, `outputGain` em dB (cada preset traz o seu ganho e volume) |
| `chain` | lista | sim | blocos na ordem do sinal, com os ajustes da cena atual |
| `splits` | lista | não | caminhos paralelos: `at` e `a` (onde o caminho A começa em `chain` e quantos blocos tem), `joined` (há Mix), `b` (os blocos do caminho B) e `mix`; hoje, uma divisão |
| `downgrade` | string | não | o que um Timbrex mais antigo que o arquivo deve dizer que se perdeu |
| `scene` | string | não | cena em que o preset foi salvo, `"A"` a `"D"` |
| `scenes` | objeto | não | `{ "A": { "delay1": { "bypass", "params" } } }`; cena ausente segue a A; sem `scenes`, as quatro são o `chain` |

Bloco: `id` (`delay1`), `type` (`delay`), `bypass` (bool, padrão `false`), `params` (`{ "time": 380.0 }`, unidades reais), `file` (`library`: relativo à biblioteca; `absolute`: reserva; um dos dois basta). Exemplo completo no ADR-005.

- **Leitura:** JSON inválido ou `format` diferente = falha inteira (nada muda, mensagem em português). `version` maior que a atual carrega o que entende e avisa; menor passa pelas migrações em sequência sobre o `Preset` lido (`fromJson`), cada uma com teste. Tipo desconhecido é pulado; id inválido ou repetido usa a instância livre de menor número do tipo (sem vaga, pula); parâmetro desconhecido é ignorado, ausente fica no padrão, fora da faixa é limitado; instâncias fora de `chain` voltam ao padrão. Tudo vira `LoadResult::warnings`.
- **Arquivo:** procura biblioteca + `library`, depois `absolute`, depois a pasta do `.timbrex` + nome do arquivo. Não achou, ou achou e não carrega: o bloco entra na cadeia com os parâmetros, marcado "arquivo não encontrado" (`getMissingFile(id)`), sem captura; a referência original é salva de novo até o usuário localizar (`locateMissingFile`) ou trocar o arquivo.
- **Escrita:** `library` só quando o arquivo está dentro da pasta de biblioteca; `absolute` sempre. Só blocos da cadeia, com todos os parâmetros (também os padrão), em ordem fixa.
- **Biblioteca:** pasta na preferência `libraryFolder` (`PresetManager` sobre `ui::Preferences`, arquivo `Timbrex.ui.settings`; não o `Timbrex.settings` do wrapper standalone, que o JUCE reescreve inteiro ao fechar), padrão `~/Documents/Timbrex/Biblioteca`. O TBX-306 acrescenta o índice por cima.
- **Presets de fábrica excluídos (TBX-726):** são embutidos no app, então `ui::PresetSession` só os esconde, pela preferência `hiddenFactoryPresets`: chaves separadas por espaço, uma por recurso (`factoryResources`). A chave de um preset publicado não muda nem é reaproveitada; chave desconhecida é ignorada e preservada; preset de fábrica novo aparece normalmente.
- **Versão 0:** o XML do M0/M1 (ids antigos, cadeia fixa, `namPath`/`irPath`) e o provisório do M2 são lidos por `fromLegacyXml` e entram como preset normal; ao salvar, gravam JSON na versão atual.
- **API (thread da interface):** `getPresetName/setPresetName`, `getPresetJson`, `loadPresetJson (json, presetFolder)`, `loadPreset (file)`, `savePreset (file)`, `getMissingFile`, `locateMissingFile`, `get/setLibraryFolder`. Carregar preset não é desfazível e limpa o histórico.

## 7. Testes

- `Tests/TestMain.cpp` roda sem interface e sem dispositivo de áudio (`ctest`).
- Todo bloco novo: sinal entra, sai finito, faz o esperado (ex.: delay ecoa no tempo certo).
- O NAM é testado com as capturas de exemplo do próprio NAM Core (`example_models/`).
- Drives: comparados com o ngspice a partir dos esquemas (`Tests/spice/`, dados em `Tests/DriveSpice.h`). A fórmula do próprio pedal não basta como referência.
