#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include <array>

#include "chain/Budget.h"
#include "chain/Chain.h"
#include "chain/ChainModel.h"
#include "chain/PathEdit.h"
#include "chain/Scenes.h"
#include "dsp/OutputLimiter.h"
#include "dsp/TapTempo.h"
#include "dsp/Tuner.h"
#include "presets/PresetFormat.h"
#include "presets/PresetManager.h"

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

/** Parâmetros globais, fora da cadeia. Os dos blocos são "<instância>.<parâmetro>" (ADR-004 §1), ex.: "delay1.time". */
namespace ParamIDs
{
    inline constexpr auto inputGain  = "inputGain";
    inline constexpr auto outputGain = "outputGain";
    inline constexpr auto tunerMute  = "tunerMute";   // silenciar a saída com o afinador aberto
    // Limitador da saída (OutputLimiter): ajuste do app, fora do preset, como o tunerMute
    inline constexpr auto limiter     = "limiter";
    inline constexpr auto limiterMode = "limiterMode";   // 0 = com antecipação, 1 = sem latência
    inline constexpr auto tempo       = "tempo";         // o BPM do Timbrex (ADR-012)
}

/**
    entrada -> ganho -> [mono para estéreo] -> cadeia de blocos (ChainRunner) -> volume de saída -> limitador

    Os parâmetros de todas as instâncias de blockTypes() existem desde o construtor; o bloco é criado quando entra na cadeia
    pela primeira vez e fica no pool até o fim da sessão (ADR-008 §4), menos o delay ou reverb que vira cauda ao sair (ADR-009 §6)
    e o amp ou cab que troca de arquivo com o áudio rodando (ADR-009 §7). A cadeia padrão é gate1, amp1, cab1, delay1, room1 (ADR-004; o reverb virou um bloco por tipo no TBX-415).
*/
class TimbrexProcessor final : public juce::AudioProcessor,
                                 private juce::Timer
{
public:
    TimbrexProcessor();
    ~TimbrexProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return tailSeconds.load(); }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // --- Cadeia (thread da interface; o host pode chamar o estado de outra thread) ---------
    juce::StringArray getChain() const;
    /** Acrescenta a instância livre de menor número do tipo ("delay") em `index` (-1 = no fim),
        com os parâmetros no padrão. Devolve o id ("delay2"), ou vazio se o tipo não existe ou não há vaga. */
    /** `segment` (ChainModel::Segment): em qual trecho, quando `index` cai no limite entre dois; -1 = o do bloco que está ali. */
    juce::String addBlock (const juce::String& typeId, int index = -1, int segment = -1);
    // --- Caminhos paralelos (TBX-708, ADR-011) ---
    /** A ordem e os caminhos. */
    ChainModel getModel() const;
    /** Cadeia, cenas e arquivos de agora, para planejar uma ação (namespace path). */
    ChainLayout getLayout() const;
    /** Preenche a estimativa de CPU do plano. */
    PathEdit withCpu (PathEdit) const;
    /** Faz o que foi planejado, num passo de desfazer. false = nada mudou, ou a cadeia já é outra. */
    bool perform (const PathEdit&);
    static constexpr auto mixId = path::mixId;

    /** Tira da cadeia e limpa o arquivo do bloco. */
    bool removeBlock (const juce::String& instanceId);
    /** Troca o bloco pelo modelo `typeId` na mesma posição, numa publicação só da cadeia e num passo só de desfazer (TBX-722).
        O modelo novo entra no padrão, com os parâmetros de `carriedParameters`; o antigo sai e larga o arquivo, como no removeBlock.
        Devolve o id novo; o mesmo id se o modelo é o mesmo (nada muda); vazio se o bloco ou o modelo não existem ou não há vaga. */
    juce::String replaceBlock (const juce::String& instanceId, const juce::String& typeId);
    bool moveBlock (const juce::String& instanceId, int newIndex);
    /** Liga/desliga pelo parâmetro "<id>.bypass" (rampa de 10 ms, automatizável). */
    void setBlockEnabled (const juce::String& instanceId, bool enabled);

    // --- Cenas (TBX-503, ADR-010). 0 = A. Thread da interface --------------------------------
    // Uma edição feita na interface (um gesto de parâmetro) vai para a cena atual; a automação do host só muda o que soa.
    int getScene() const;
    /** Troca de cena. Não é um passo de desfazer. */
    void selectScene (int scene);
    /** B, C ou D nunca editada: soa como a A e muda com ela. */
    bool sceneFollowsA (int scene) const;
    /** Os ajustes guardados das duas são diferentes (o Copy por cima perderia alguma coisa). */
    bool scenesDiffer (int a, int b) const;
    /** As cenas `to` ficam com os ajustes de `from`, independentes da A. Um passo só de desfazer; a cena atual não muda. */
    void copyScene (int from, const std::vector<int>& to);
    /** B, C ou D volta a seguir a A. Desfazível; a cena atual não muda. */
    void resetScene (int scene);

    /** Os parâmetros e o liga/desliga de todos os blocos da cadeia, como soam agora (com automação). */
    SceneValues getSceneValues() const;
    /** Muda tudo de uma vez, no começo de um callback, sem fade e sem estalo. O delay ou reverb que muda segue soando com os ajustes de antes, como cauda.
        Só estes parâmetros mudam; não entra no desfazer. Thread da interface. */
    void switchTo (const SceneValues&);

    // --- Arquivos dos blocos (amp: .nam; gabinete: IR) -------------------------------------
    /** Carrega o arquivo no bloco (desfazível). Vazio = ok, senão a mensagem de erro (o arquivo anterior fica).
        Com `gate`, aplica a regra do orçamento: em `confirm` e `over` nada muda e a mensagem não é vazia. */
    juce::String loadBlockFile (const juce::String& instanceId, const juce::File& file, budget::Check* gate = nullptr);
    void clearBlockFile (const juce::String& instanceId);   // desfazível; tira também a marca "arquivo não encontrado"
    /** Arquivo carregado no bloco; File() sem arquivo ou com o arquivo ausente (ver getMissingFile). */
    juce::File getBlockFile (const juce::String& instanceId) const;
    /** "Arquivo não encontrado" (ADR-005 §9): o arquivo que o preset aponta e não existe mais; File() se o bloco não está nesse estado.
        A referência original é mantida (e salva de novo) até o usuário localizar ou trocar o arquivo. */
    juce::File getMissingFile (const juce::String& instanceId) const;
    /** "Localizar…": carrega `file` no bloco que está com o arquivo ausente. Mesmo retorno de loadBlockFile. */
    juce::String locateMissingFile (const juce::String& instanceId, const juce::File& file);

    // --- Orçamento de processamento (ADR-008). Thread da interface --------------------------
    // Só respondem: quem edita (a interface) aplica a regra. addBlock, replaceBlock, desfazer, presets, estado do host e
    // automação nunca são barrados aqui. Bloco desligado conta como ligado, então ligar não passa pela regra.
    /** Pico estimado da cadeia montada, em fração do prazo; 0 sem áudio. */
    float getEstimatedPeak() const;
    /** O mesmo, com o nível e a sugestão de buffer. */
    budget::Check getEstimate() const;
    /** Algum bloco ligado ainda não foi medido: a estimativa dele vem da tabela (até 0,5 s de áudio). */
    bool isCalibrating() const;
    budget::Check checkAdd (const juce::String& typeId) const;                                       // no fim da cadeia
    budget::Check checkReplace (const juce::String& instanceId, const juce::String& typeId) const;

    // --- Presets .timbrex (TBX-206, ADR-005). Thread da interface ---------------------------
    /** Nome do preset carregado/salvo (barra superior); vazio = sem título. */
    juce::String getPresetName() const;
    void setPresetName (const juce::String& name);
    /** O preset de agora como texto do arquivo .timbrex (o mesmo do estado do host). */
    juce::String getPresetJson() const;
    /** O mesmo, sempre na cena A: para comparar presets, porque só trocar de cena não modifica nada. */
    juce::String getPresetJsonInSceneA() const;
    /** O preset de agora veio de uma versão mais nova do formato: salvar por cima perde o que esta versão não entendeu (ADR-005 §3).
        A UI avisa antes de salvar. Também em preset::LoadResult::newerVersion. Volta a false depois de salvar. */
    bool isPresetFromNewerVersion() const;
    /** O que o preset ou a sessão tinha na cadeia e ficou de fora (tipo que saiu do app, falta de instância), pronto para mostrar; vazio = nada.
        Salvar por cima apaga isso do arquivo: a UI avisa antes. Some depois de salvar. */
    juce::String getSkippedBlocks() const;
    /** Carrega um preset. Falha (ok = false) sem mudar nada com JSON inválido; o resto vira `warnings`.
        `presetFolder`: onde procurar o arquivo de captura em último caso. Limpa o histórico de desfazer.
        `keepTails`: os delays e reverbs do fim da cadeia terminam de soar (TBX-730); false ao abrir sessão. */
    preset::LoadResult loadPresetJson (const juce::String& json, const juce::File& presetFolder = {}, bool keepTails = true);
    preset::LoadResult loadPreset (const juce::File& file);
    /** Preset novo: cadeia vazia e sem nome; o ganho de entrada e o volume de saída ficam. Uma ação só de desfazer, e o histórico de antes continua.
        `onSwitch` roda depois de aplicar, na hora e a cada desfazer (false) e refazer (true). */
    void newPreset (std::function<void (bool isNew)> onSwitch = {});
    /** Grava o preset (nome = nome do arquivo). Vazio = ok, senão a mensagem de erro. */
    juce::String savePreset (const juce::File& file);

    /** Pasta de biblioteca de capturas e IRs (preferência "libraryFolder" em ui::Preferences; padrão ~/Documents/Timbrex/Biblioteca). */
    juce::File getLibraryFolder() { return presetManager.getLibraryFolder(); }
    void setLibraryFolder (const juce::File& folder) { presetManager.setLibraryFolder (folder); }

    // --- Desfazer e refazer (TBX-207). Thread da interface ----------------------------------
    /** Um gesto = uma ação: arrastar um knob, ligar/desligar, adicionar, remover, mover, trocar arquivo. Carregar preset limpa o histórico.
        É um ChangeBroadcaster: addChangeListener para habilitar os botões (a notificação chega de forma assíncrona). */
    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    bool canUndo() const { return undoManager.canUndo(); }
    bool canRedo() const { return undoManager.canRedo(); }
    bool undo();   // no meio de um arraste, desfaz o próprio arraste
    bool redo();

    double getCurrentSampleRate() const { return currentSampleRate.load(); }

    /** O andamento que os efeitos com Sync seguem, e de onde ele vem (ADR-012 §2). Só a thread da interface muda. */
    struct Tempo
    {
        enum class Source { preset, global, host, hostLast };   // hostLast: a DAW parou de informar, e vale o último valor
        double bpm;
        Source source;
        bool isHost() const noexcept { return source == Source::host || source == Source::hostLast; }
    };
    static constexpr double minTempo = 40.0, maxTempo = 240.0;   // o que se digita ou toca; da DAW valem de preset::minBpm a maxBpm
    Tempo getTempo() const;
    /** Falso, sem mudar nada, se o valor não vale ou se é a DAW que manda. O do preset aberto vale mesmo fora da faixa manual. Um passo de desfazer. */
    bool setTempo (double bpm);
    /** Um toque do Tap, no relógio monotônico em ms (o botão, a tecla e, na TBX-501, o MIDI). Uma série é um passo de desfazer. */
    void tapTempo (double nowMs);
    /** Global: o BPM fica ao trocar de preset. Senão, vem de cada preset. Mudar não altera o BPM que está soando. */
    void setTempoGlobal (bool);
    bool isTempoGlobal() const noexcept { return tempoGlobal.load(); }
    /** No plugin: seguir a DAW, se ela informa. Ao desligar, fica o BPM que soava. */
    void setFollowHost (bool);
    bool isFollowingHost() const noexcept { return followHost.load(); }
    /** A DAW está mandando um valor que não vale (zero, negativo, abaixo de 20 ou acima de 999). */
    bool isHostTempoRefused() const noexcept { return hostRefused.load(); }
    double getRefusedHostTempo() const noexcept { return hostRefusedBpm.load(); }
    static constexpr juce::uint32 hostLostMs = 500;   // só depois disso sem valor a fonte vira hostLast, para a tela não piscar
    /** O BPM salvo no preset aberto. */
    std::optional<double> getPresetBpm() const;

    // --- Medidores (lidos pela interface) ----------------------------------
    float getInputPeak() noexcept  { return inputPeak.exchange (0.0f); }
    float getOutputPeak() noexcept { return outputPeak.exchange (0.0f); }

    // --- Afinador (a tela vem depois do M3; hoje o editor provisório só mostra a leitura) ---
    Tuner& getTuner() noexcept { return tuner; }

    // --- Estado para a barra de status -------------------------------------
    int getBlockSize() const noexcept { return blockSize.load(); }
    /** Carga de CPU do processBlock (0..1), média móvel de ~1 s. */
    float getCpuLoad() const noexcept { return cpuLoad.load(); }
    /** O callback mais pesado do último segundo (0..1; passa de 1 num estouro). */
    float getCpuPeak() const noexcept { return cpuPeakHeld.load(); }
    /** Callbacks do Timbrex que passaram do prazo desde o último resetLateBlocks(); mudar a taxa ou o buffer não zera. Não conta no
        bounce offline, que não tem prazo. */
    int getLateBlocks() const noexcept { return lateBlocks.load(); }
    void resetLateBlocks() noexcept { lateBlocks.store (0); }

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void timerCallback() override;

    Block* findBlock (const juce::String& instanceId) const;   // nullptr se ainda não foi criado
    Block* obtainBlock (const juce::String& instanceId);       // com chainMutex; cria e prepara na primeira vez
    void publishChain (Transition = Transition::single);   // com chainMutex

    // --- Caudas (ADR-009 §6), com chainMutex ---
    /** Um delay ou reverb que saiu da cadeia e ainda soa. O bloco deixou o pool: o id dele está livre. */
    struct Tail
    {
        std::unique_ptr<Block> block;
        int before;        // quantos blocos vivos vêm antes dela
        uint64_t serial;   // ordem em que saiu da cadeia
        uint64_t group = 0;      // cauda de preset (TBX-730): o grupo dela, fora da cadeia (`before` não vale); 0 = na cadeia
        bool series = false;     // no grupo, passa adiante o som dos blocos anteriores
        int segment = 0;         // o trecho em que está (ChainModel::Segment)
        std::shared_ptr<PathTail> paths {};   // cauda de preset com caminhos: a união deles, a mesma no grupo inteiro
    };
    std::vector<Tail> tails;                                     // na ordem do sinal
    uint64_t tailSerial = 0;
    struct RetiredTail { std::unique_ptr<Block> block; uint64_t generation = 0; std::shared_ptr<PathTail> paths {}; };
    std::vector<RetiredTail> retiredTails;                       // à espera de a cadeia sem elas ser adotada, para apagar
    uint64_t orderSince = 0;                                     // geração mais antiga com a ordem publicada
    juce::StringArray publishedOrder;                            // model.order da última publishChain
    /** Atualiza as caudas para a cadeia que vai ser publicada; devolve as que ficam de fora. */
    std::vector<RetiredTail> updateTails (Transition);
    /** Caudas demais, ou cadeia e caudas acima de 85 % do prazo: as mais antigas terminam em 0,2 s. */
    void limitTails();
    /** Troca de preset, antes de mudar parâmetros e cadeia: congela os delays e reverbs do fim, para soarem com os ajustes de antes.
        Só passam adiante os que têm depois deles apenas outros iguais, ou blocos por onde o som passa sem mudar nem atrasar. */
    void carryPresetTails();
    /** Esse fim da cadeia publicada. Com caminhos, só entra neles se tudo depois da união também fica; aí cada um tem o seu fim. */
    struct PresetEnd
    {
        static constexpr int none = 1 << 20;
        std::array<int, 4> start { none, none, none, none };   // por ChainModel::Segment, em posições de publishedOrder
        std::vector<Block*> leaving, passing;                  // os que têm cauda, e os que deixam o som passar
        bool contains (const Tail& t) const { return t.group == 0 && t.before >= start[(size_t) t.segment]; }
    };
    PresetEnd presetEnd() const;
    /** Troca de preset: a união de agora fica como está para o som que sai, e a próxima cadeia ganha outra. */
    std::shared_ptr<PathTail> replaceMix();
    /** Põe `next` no lugar da cadeia de agora, com blocos novos para os ids que entram. `params`: os valores de quem entra e da união. */
    bool applyLayout (const ChainLayout& next, const std::map<juce::String, juce::String>& copies, Transition, const SceneValues& params);
    std::map<juce::String, juce::String> pendingCopies;          // com chainMutex: para a próxima publishChain (Chain::copyOf)
    bool hasPresetTails() const;                                 // alguma ainda soa
    std::atomic<uint64_t> newVolumeAt { 0 };                     // geração da cadeia que traz o volume do preset novo: até ela, vale o anterior
    void releaseTails();                                         // timer e prepareToPlay: publica sem as que terminaram e apaga as já trocadas
    static constexpr float shortTailFade = 0.2f;
    /** Como trocar um bloco por outro: os dois rodam juntos por ~20 ms se couberem no prazo com folga (pico estimado < 85 %, e < 100 % com as caudas); senão, o fade da cadeia inteira, sem caudas.
        Em trocas seguidas o áudio pode ainda estar numa cadeia anterior: conta o mais pesado dos blocos que ele pode estar tocando.
        Com chainMutex, antes de mudar o modelo. */
    Transition replaceTransition (const juce::String& oldId, const juce::String& newId, budget::Item entering);
    /** A estimativa de um bloco que vai entrar em `id` com um arquivo desta carga. */
    budget::Item enteringItem (const juce::String& id, float fileLoad) const;
    /** A cadeia montada com os custos medidos, e o fator da máquina (ADR-008 §1). */
    std::vector<budget::Item> budgetItems() const;
    budget::Item budgetItem (const juce::String& instanceId) const;
    static budget::Item budgetItem (const Block&, bool isOn);
    float peakOf (const std::vector<budget::Item>& chain, const std::vector<budget::Item>& running) const;
    budget::Check checkEdit (float before, const std::vector<budget::Item>& edited, const std::vector<budget::Item>& running) const;
    budget::Item newBudgetItem (const juce::String& typeId, const std::vector<budget::Item>& running) const;
    BlockFile getBlockFileState (const juce::String& instanceId) const;
    /** Põe o bloco no estado de arquivo `s`, sem desfazer. Vazio = ok, senão o erro do carregamento (nada muda). */
    juce::String applyBlockFile (const juce::String& instanceId, const BlockFile& s, const Block::AcceptLoad& accept = {});
    /** Como applyBlockFile; se o arquivo não carrega mais, o bloco fica "arquivo não encontrado". */
    void restoreBlockFile (const juce::String& instanceId, const BlockFile& s);
    /** Tira o arquivo do estado já e do bloco só depois que a cadeia publicada agora foi adotada (sem estalo). */
    void clearBlockFileAfterSwap (const juce::String& instanceId);
    /** Limpa o arquivo dos blocos pendentes: só os de `onlyId` (vazio = todos); `onlyAdopted`: só os cuja cadeia já foi adotada. */
    void flushPendingClears (const juce::String& onlyId, bool onlyAdopted);
    /** Esquece a limpeza pendente do bloco sem limpar (o arquivo novo que vai entrar já substitui o antigo, sem estalo).
        Se havia alguma, devolve o arquivo que o bloco ainda tem. */
    std::optional<juce::File> dropPendingClears (const juce::String& instanceId);
    int chainLatency() const;

    preset::Preset capturePreset (std::optional<int> inScene = {}) const;   // vazio = a cena atual
    /** Põe as cenas `next`, com `nextScene` como a atual, e leva ao som só o que muda nele. `knob`: se for só ele, muda como quem mexe no controle. */
    bool applyScenes (const Scenes& next, int nextScene, const juce::String& knob = {});   // false = a cadeia não é mais a delas
    /** Muda as cenas num passo de desfazer que não troca a cena atual. */
    void editScenes (const std::function<void (Scenes&)>& change);
    Scenes copyScenes() const;
    Scenes scenes;           // com chainMutex
    int currentScene = 0;    // com chainMutex
    std::atomic<int> hostStates { 0 };   // estados que o host aplicou por outra thread
    /** Os parâmetros de um bloco, com os valores de `values` (os que faltam, no padrão). Fora da trava: avisa o host. */
    void writeBlock (const juce::String& instanceId, const SceneValues& values);
    std::vector<juce::RangedAudioParameter*> parametersOf (const juce::String& instanceId) const;
    preset::LoadResult applyPreset (const preset::Preset&, const juce::File& presetFolder, bool keepTails, bool clearHistory = true);
    using WantedFiles = std::vector<std::pair<juce::String, preset::FileRef>>;   // id -> referência; vazia = sem arquivo
    /** Um bloco novo, já com o arquivo do preset, para entrar no lugar do que está tocando com outro arquivo. */
    struct FreshBlock { std::unique_ptr<Block> block; BlockFile file; };
    /** Com o áudio rodando, trocar o arquivo de um bloco que toca estalaria, e o eco repetiria (TBX-729): em vez disso, monta aqui os blocos
        novos, que entram com a cadeia (swapIn). Os que não mudam de arquivo ficam. Thread da interface, sem trava: carregar demora. */
    std::vector<FreshBlock> loadFreshBlocks (const WantedFiles& wanted, const juce::File& presetFolder);
    /** Com chainMutex e os parâmetros do preset já aplicados, antes da publishChain (whole): o prepare instala a captura ou a IR e parte dos
        valores deles, sem rampa. Os blocos que saem são apagados depois da troca, como as caudas. */
    bool swapIn (std::vector<FreshBlock>&&);   // false = nada entrou
    std::vector<std::shared_ptr<PathTail>> replacedPaths; // idem, com a união dos presets que saíram
    std::vector<std::unique_ptr<Block>> replacedBlocks;   // com chainMutex: saíram no swapIn e esperam a próxima publishChain
    /** Arquivos do preset nos blocos que já existem; roda na thread da interface. Devolve os avisos. */
    juce::StringArray applyPresetFiles (const WantedFiles& wanted, const juce::File& presetFolder);
    /** Uma ação desfazível numa transação própria. */
    bool performUndoable (std::function<bool()> doIt, std::function<bool()> undoIt, bool alreadyDone = false);

    std::array<std::unique_ptr<Block>, kPoolSize> pool;   // com chainMutex; vazio até a instância entrar na cadeia, ou depois de ela virar cauda. Quem aponta para um bloco fora da trava é só a thread da interface, a única que os tira daqui
    ChainModel model;
    std::optional<ChainModel::Split> publishedSplit;   // model.split da última publishChain
    std::unique_ptr<PathMix> mix;                      // a união da cadeia montada
    ChainRunner runner;
    mutable std::recursive_mutex chainMutex;    // model, runner (lado da interface) e apvts.state; nunca no áudio. Recursiva: o host pode reentrar ao ser avisado de parâmetro
    juce::AudioBuffer<float> scratch;           // seco para as rampas da cadeia

    struct PendingClear { juce::String id; uint64_t generation; juce::File file; };
    std::vector<PendingClear> pendingClears;    // com chainMutex
    juce::StringArray excludedFromChain;        // com chainMutex; blocos que a última publishChain deixou de fora (limpeza pendente)
    std::map<juce::String, BlockFile> blockFiles;   // com chainMutex; só blocos com arquivo ou com arquivo ausente
    juce::String presetName;                    // com chainMutex
    bool newerVersion = false;                  // com chainMutex
    juce::String skippedBlocks;                 // com chainMutex
    PresetManager presetManager;
    juce::UndoManager undoManager;
    class GestureTracker;                       // um gesto de parâmetro (arrastar, clicar) vira uma ação desfazível
    std::unique_ptr<GestureTracker> gestureTracker;

    Tuner tuner;
    juce::AudioProcessLoadMeasurer loadMeasurer;
    juce::dsp::Gain<float> inGain, outGain;
    OutputLimiter limiter;   // depois do volume de saída

    std::atomic<uint64_t> blocksProcessed { 0 };   // o timer vê se o áudio está rodando (processBlock é chamado)
    uint64_t lastBlocksProcessed = 0;              // só o timer
    int idleTicks = 1;                             // só o timer: leituras seguidas sem callback
    std::atomic<bool> audioRunning { false };
    std::atomic<double> currentSampleRate { 0.0 };
    std::atomic<double> hostBpm { 0.0 };       // o último BPM válido da DAW; 0 = nunca informou
    std::atomic<bool> tempoGlobal { false }, followHost { true };
    std::atomic<float>* pTempo = nullptr;
    double ownBpm = 120.0;                     // com chainMutex: o BPM que o usuário ou o preset pôs (a automação muda só o parâmetro)
    std::optional<double> presetBpm;           // com chainMutex: o do preset aberto
    TapTempo tap;                              // só a interface, como os dois abaixo
    double lastTapMs = -1.0e9;
    std::atomic<juce::uint32> beatRestarts { 0 };   // toques do Tap: cada um é uma batida, e os ciclos com Sync recomeçam nela (TBX-743)
    juce::uint32 seenRestarts = 0;                  // os dois só na thread de áudio
    double ownBeat = 0.0;                           // semínimas desde o último toque
    std::shared_ptr<double> tapStep;           // para onde vai o passo de desfazer da série de toques em andamento
    double activeHostBpm() const noexcept { return followHost.load() ? hostBpm.load() : 0.0; }
    void applyTempo (double bpm);
    void updateTailSeconds();
    void keepOldTempo (preset::Preset&, juce::StringArray& warnings) const;
    std::atomic<double> tailSeconds { 4.0 };   // publishChain escreve; o host pode ler de qualquer thread
    std::atomic<bool> hostBpmLive { false };
    std::atomic<juce::uint32> hostBpmAt { 0 };   // quando a DAW informou pela última vez (ms)
    std::atomic<bool> hostRefused { false };     // ela informa um valor fora da faixa aceita
    std::atomic<double> hostRefusedBpm { 0.0 };
    std::atomic<int> blockSize { 0 };
    std::atomic<float> cpuLoad { 0.0f };
    std::atomic<float> cpuPeak { 0.0f };       // o callback guarda o maior; o timer lê e zera
    std::atomic<float> cpuPeakHeld { 0.0f };
    std::atomic<int> lateBlocks { 0 };
    std::atomic<float> budgetPrior { budget::defaultScale };   // fator da máquina medido na configuração de áudio anterior
    std::atomic<bool> resetCpu { false };  // prepareToPlay pede, o timer zera o histórico (só ele mexe nele)
    std::array<float, 10> cpuHistory {}, cpuPeakHistory {};   // uma leitura a cada 100 ms (timer): 10 = 1 s
    size_t cpuHistoryPos = 0;
    std::atomic<float> inputPeak { 0.0f }, outputPeak { 0.0f };

    // Ponteiros para os parâmetros globais (leitura rápida na thread de áudio)
    std::atomic<float>* pInputGain = nullptr;
    std::atomic<float>* pOutputGain = nullptr;
    std::atomic<float>* pTunerMute = nullptr;
    std::atomic<float>* pLimiter = nullptr;
    std::atomic<float>* pLimiterMode = nullptr;

    /** Latência da cadeia + a do limitador (pelos parâmetros; o limitador em si é da thread de áudio). */
    int totalLatency() const;
    /** Informa a latência ao host, no prepareToPlay (a thread que o host quiser) e no timer. A espera tem prazo: setLatencySamples chama o host, que
        pode estar parado à espera da outra thread. Se o prazo passar, o próximo timer (100 ms) confere. */
    void reportLatency (int waitMs);
    std::recursive_timed_mutex latencyMutex;   // recursiva: ao ser avisado, o host pode chamar o prepareToPlay de volta
    juce::String limiterPrefValue() const;
    juce::String savedLimiter;   // só o timer

    friend struct TimbrexProcessorTestAccess;   // Tests/TestMain.cpp

    JUCE_DECLARE_WEAK_REFERENCEABLE (TimbrexProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TimbrexProcessor)
};
