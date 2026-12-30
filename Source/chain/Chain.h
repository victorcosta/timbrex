#pragma once

#include "Block.h"
#include "ChainModel.h"
#include "PathMix.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

/** Máximo de blocos numa cadeia; precisa ser >= a soma de maxInstances de blockTypes() (testParameters confere). */
inline constexpr int kPoolSize = 128;   // 32 tipos x 4 instâncias

/** Caudas guardadas ao mesmo tempo, contando as que já estão no fade final (as que soam inteiras são até maxTails). */
inline constexpr int kTailSlots = 16;
inline constexpr int maxTails = 4;

/** Até onde a troca para uma cadeia pode ser local, só no bloco que muda (ADR-009 §1). Mais de um bloco diferente é sempre `whole`. */
enum class Transition
{
    whole,     // fade da saída inteira, sem caudas
    preset,    // o mesmo fade, mas os delays e reverbs do fim da cadeia terminam de soar fora dele (TBX-730)
    single,    // local se um bloco entra ou sai
    fork,      // um trecho ganhou um caminho B, que é cópia dele: entra sem corte (ADR-011 §5)
    points,    // o Split, o Mix ou um bloco mudou de trecho: fade da saída, e as caudas ficam onde estavam (ADR-011 §4b)
    scene,     // mesma ordem, outros ajustes: tudo entra no começo de um callback, e os delays e reverbs que mudam dão lugar a blocos novos (ADR-010 §7)
    overlap    // local também se um bloco dá lugar a outro: os dois rodam juntos por ~20 ms, então precisam caber no prazo
};

/** O atraso de um caminho, para os dois chegarem juntos à união (ADR-011 §3). */
struct PathAlign
{
    static constexpr int size = 4096;             // potência de 2, > latência de um caminho
    juce::AudioBuffer<float> ring { 2, size };
    int write = 0, now = 0, next = 0;             // atraso em uso, e o que entra em 10 ms
    int age = -1;                                 // da passagem de um ao outro; -1 = parado

    PathAlign() { ring.clear(); }
    /** Vazio e já no atraso certo. */
    void restart (int delay) noexcept { ring.clear(); write = 0; now = delay; age = -1; }
    /** Atrasa `signal` no valor em uso. */
    void shift (juce::dsp::AudioBlock<float> signal) noexcept;
};

/** A união de um preset que saiu, para as caudas dos dois caminhos soarem como soavam: nível, pan e atraso daquele instante. */
struct PathTail
{
    std::unique_ptr<PathMix> mix;
    std::array<PathAlign, 2> aligns;
    bool taken = false;                           // os atrasos já vieram da cadeia que saiu (só a thread de áudio)
};

/** Ordem do sinal publicada para a thread de áudio. Imutável depois de publicada; aponta para o pool. */
struct Chain
{
    std::array<Block*, kPoolSize + kTailSlots> blocks {};
    std::array<bool, kPoolSize + kTailSlots> tail {};   // o bloco já saiu: não recebe mais entrada, e a cauda dele é somada nesta posição
    int size = 0;

    // Caminhos paralelos (ADR-011): [splitAt, middle) é o caminho A e [middle, joinAt) o B. Sem `mix` a cadeia é uma fila só.
    int splitAt = 0, middle = 0, joinAt = 0;
    PathMix* mix = nullptr;
    bool joined = true;        // com Mix; sem ele, A sai em L e B em R, e não há o trecho de depois
    std::array<Block*, kPoolSize + kTailSlots> copyOf {};   // bloco novo que entra como cópia deste: continua o estado dele (mover o Split, ADR-011 §4b)
    using Segment = ChainModel::Segment;
    static constexpr auto before = ChainModel::before, pathA = ChainModel::pathA, pathB = ChainModel::pathB, after = ChainModel::after;
    /** Onde começa e onde acaba cada trecho, em posições de `blocks`. Sem divisão, tudo é `before`. */
    int segmentStart (int s) const noexcept { return s == before ? 0 : mix == nullptr ? liveEnd() : s == pathA ? splitAt : s == pathB ? middle : joinAt; }
    int segmentEnd (int s) const noexcept   { return s == after || mix == nullptr ? liveEnd() : segmentStart (s + 1); }
    int segmentOf (int i) const noexcept    { return mix == nullptr || i < splitAt ? before : i < middle ? pathA : i < joinAt ? pathB : after; }

    // Caudas de preset (ADR-009 §8): os últimos `presetTails` blocos, em grupos. Cada grupo é o fim da cadeia de um preset que saiu e toca
    // em separado, somado depois do fade. Dentro dele, os blocos `series` passam o som adiante; os outros só somam a cauda deles.
    int presetTails = 0;
    std::array<bool, kPoolSize + kTailSlots> series {}, groupStart {};
    std::array<Segment, kPoolSize + kTailSlots> tailSegment {};     // no grupo: pathA e pathB antes da união, `after` depois dela ou sem divisão
    std::array<PathTail*, kPoolSize + kTailSlots> paths {};         // no primeiro bloco do grupo; nullptr = sem caminhos
    int liveEnd() const noexcept { return size - presetTails; }
    float volume = -1.0f;      // o volume de saída (ganho linear) entra junto com esta cadeia, no silêncio da troca; < 0 = segue o parâmetro

    uint64_t generation = 0;
    Transition transition = Transition::single;
    uint64_t orderSince = 0;   // geração mais antiga com os mesmos ids nesta ordem (quem publica preenche)
    uint64_t lastScene = 0;    // geração da última cadeia `scene` até aqui: se o áudio não a pegou, os valores do APVTS ainda não valem para o que toca
    uint64_t lastWhole = 0;    // geração da última cadeia `whole` ou `preset` publicada até aqui: se o áudio não a pegou, a troca segue sendo inteira
};

/**
    Roda a cadeia e troca a cadeia sem trava (ADR-004 §3, ADR-009).

    - A interface publica uma Chain nova num ponteiro atômico. No começo do process(), a thread de áudio vê o pendente.
      Um bloco só de diferença: transição local. Na posição dele, o que sai (ou a passagem direta) e o que entra recebem o
      mesmo sinal e a saída passa de um ao outro em 10 ms; o resto da cadeia não muda. Antes disso, quem entra roda 10 ms sem se ouvir.
      Nos outros casos: fade-out de 10 ms da saída inteira, troca, 10 ms em silêncio, em que a entrada dos blocos novos sobe em rampa, e fade-in de 10 ms.
      A entrada de quem guarda som (Block::keepsSound) segue o mesmo fade.
      Quem entra recebe reset(). Uma publicação durante a transição espera o fim dela; se vierem várias, vale a última.
    - Um delay ou reverb que sai entra na cadeia nova como cauda (Chain::tail): a entrada dele vai a zero em 10 ms e a saída segue somada
      na posição em que ele estava, para os blocos seguintes processarem. Virar cauda não conta como diferença entre as cadeias.
      A cauda termina em silêncio, em 60 s ou por Block::endTail(); aí Block::isTailDone() e a interface publica a cadeia sem ela.
    - Preset (Transition::preset): no fade, os delays e reverbs do fim da cadeia têm a entrada levada a zero em vez da saída. Na troca eles
      viram um grupo de caudas (Chain::presetTails) e seguem de onde estavam.
    - Cena (Transition::scene): entra no começo de um callback, sem fade. Cada delay ou reverb que mudou é um bloco novo, com o de antes logo depois
      dele, como cauda: em 10 ms a entrada passa de um ao outro. Quem ouviu o passado (Block::hearHistory) recebe o som inteiro e entra pela saída.
    - Parâmetros: no começo do process(), os blocos vivos recebem juntos os valores do APVTS. Entre beginParams() e endParams(), e enquanto uma cena
      espera, seguem com os de antes. Nada depois regrava um parâmetro: a automação que chegar vale.
    - activeGeneration só avança quando a cadeia anterior parou de tocar (no fim da transição local): é ela que libera o GC
      e a limpeza do arquivo do bloco que saiu.
    - A thread de áudio nunca aloca nem libera: as cadeias são criadas e apagadas pela interface,
      que só apaga as de geração menor que a ativa (collectGarbage).
    - publish() e collectGarbage() não são thread-safe entre si: o processor chama os dois com a mesma trava.
*/
class ChainRunner
{
public:
    // Thread da interface
    void publish (std::unique_ptr<Chain>);
    void collectGarbage();
    /** A interface vai mudar parâmetros que têm de valer juntos, e publicar a cena antes do endParams(). */
    void beginParams() noexcept { paramWrites.fetch_add (1); }
    void endParams() noexcept   { paramWrites.fetch_add (1); }

    // prepareToPlay (nunca roda junto com process): adota o pendente direto, sem fade
    void prepare (const juce::dsp::ProcessSpec&);

    // Thread de áudio. scratch: 2 canais; buffers maiores que ele são processados em pedaços.
    // Devolve o volume de saída da cadeia que entrou agora (Chain::volume), ou < 0.
    float process (juce::AudioBuffer<float>&, juce::AudioBuffer<float>& scratch, const BlockContext&) noexcept;

    // Diagnóstico e testes (thread da interface)
    size_t getNumHeldChains() const noexcept { return owned.size(); }
    uint64_t getActiveGeneration() const noexcept { return activeGeneration.load(); }
    uint64_t getLastPublishedGeneration() const noexcept { return nextGeneration - 1; }   // thread da interface
    /** As cadeias que a thread de áudio ainda pode estar tocando (depois de collectGarbage). */
    const std::vector<std::unique_ptr<Chain>>& getHeldChains() const noexcept { return owned; }
    int getLastPublishedSize() const noexcept { return owned.empty() ? 0 : owned.back()->size; }   // thread da interface

private:
    friend struct TimbrexProcessorTestAccess;   // Tests/: a cadeia que está tocando
    bool adopt (const BlockContext&) noexcept;   // false = ficou para o próximo process()
    bool fetchParams (const Chain&, uint32_t writes) noexcept;   // lê os valores sem aplicar; false = a interface está no meio de uma mudança, ou fez uma desde `writes`
    static void commitParams (const Chain&) noexcept;
    bool startScene (const BlockContext&, int numSamples) noexcept;   // true = pegou a cena, ou ela fica para o próximo process()
    /** Os blocos que esperam com os ecos prontos ouvem o que tocou desde então, aos poucos para não pesar num callback só. true = em dia. */
    bool catchUp (const Chain& next, int numSamples, const BlockContext&) noexcept;
    void runScenePair (Block& entering, juce::dsp::AudioBlock<float> main, juce::dsp::AudioBlock<float> dry, const BlockContext&) noexcept;
    bool losesTails (const Chain& next) const noexcept;    // alguma cauda de preset que ainda soa não está em `next`
    int firstCarried (const Chain& next) const noexcept;   // onde começam, em `active`, os blocos que `next` tem como cauda de preset; -1 = nenhum
    void runPresetTails (juce::dsp::AudioBlock<float> main, juce::dsp::AudioBlock<float> dry, const BlockContext&) noexcept;
    void followTail (Block&, juce::dsp::AudioBlock<float> sound, bool mayEnd) noexcept;   // silêncio, idade e fade do fim
    bool startLocal() noexcept;   // true = pegou o pendente numa transição local
    void enter (Block&) noexcept;
    int rampSamples() const noexcept;
    void startTails (const Chain& before, float feed) noexcept;   // os blocos de `active` que viraram cauda agora
    void runTail (Block&, juce::dsp::AudioBlock<float> main, juce::dsp::AudioBlock<float> dry, const BlockContext&) noexcept;
    bool startFork (const BlockContext&, int numSamples) noexcept;   // true = o caminho B entrou, ou espera
    void runSegment (int segment, juce::dsp::AudioBlock<float> signal, juce::dsp::AudioBlock<float> dry, const BlockContext&) noexcept;
    /** Atrasa o caminho mais curto, para os dois chegarem juntos à união. */
    void align (int path, juce::dsp::AudioBlock<float> signal) noexcept;
    int pathLatency (int segment) const noexcept;
    void findCarried (const Chain& next) noexcept;    // carryAt, carryPaths e carryPathAt
    void runChange (juce::dsp::AudioBlock<float> main, juce::dsp::AudioBlock<float> dry, const BlockContext&) noexcept;
    void runBlock (Block&, juce::dsp::AudioBlock<float> main, juce::dsp::AudioBlock<float> dry,
                   const BlockContext&) noexcept;
    void addLoad (Block&, juce::int64 ticks, int numSamples) noexcept;   // telemetria por bloco (ADR-008 §1)

    std::atomic<Chain*> pending { nullptr };
    std::atomic<uint64_t> activeGeneration { 0 };
    Chain* active = nullptr;                          // só a thread de áudio
    std::vector<std::unique_ptr<Chain>> owned;        // só a interface; dona de todas as cadeias
    uint64_t nextGeneration = 1, lastWhole = 0;       // só a interface
    juce::SmoothedValue<float> swapGain { 1.0f };     // fade de troca, 10 ms
    int swapHold = 0;                                 // amostras de silêncio que faltam depois de adotar
    std::vector<float> swapCurve, easeCurve;          // por amostra do pedaço em processamento: o ganho do fade e a rampa de quem entra
    bool swapping = false;                            // as curvas valem
    int carryAt = -1;                                 // no fade: daqui em diante os blocos de `active` viram cauda de preset; -1 = nenhum
    bool fadeInputs = true;                           // keepsSound segue o fade; não dentro das caudas de preset
    juce::SmoothedValue<float> tailGain { 1.0f };     // só desce se a cadeia que chega não leva as caudas de preset
    std::vector<float> tailCurve;
    juce::AudioBuffer<float> group;                   // o som de um grupo de caudas

    // Transição local (só a thread de áudio, e o prepare). Em andamento enquanto `leaving` ou `entering` existir; `active` já é a cadeia nova.
    Block* leaving = nullptr;                         // não está em `active`; toca na posição changeAt
    Block* entering = nullptr;                        // active->blocks[changeAt]
    int changeAt = 0;                                 // posição
    int changeIn = 0;                                 // e o trecho: no limite entre dois caminhos a posição é a mesma
    int ageAtChunk = 0;                               // changeAge no começo do pedaço
    int changeLead = 0, changeAge = 0;                // amostras de preparo do que entra (10 ms, ou 0) e desde o começo
    juce::AudioBuffer<float> other;                   // o caminho do que entra, e a entrada das caudas
    double sampleRate = 48000.0;

    // Caminhos paralelos
    std::array<PathAlign, 2> aligns;
    void restartAligns() noexcept;
    bool carryPaths = false;                          // no fade: caudas de dentro dos caminhos também ficam
    std::array<int, 2> carryPathAt { 0, 0 };          // e onde o som de cada caminho sai: no primeiro bloco que fica, ou no fim
    juce::AudioBuffer<float> pathBuffer;              // o caminho B
    std::vector<float> forkCurve;                     // por amostra: quanto da união já se ouve
    bool forkWhole = false;                           // o caminho B recebe o som inteiro desde o começo: ele continua de onde o A está
    int forkAge = -1;                                 // divisão entrando: 10 ms de preparo e 10 ms de passagem; -1 = pronta

    // Cena
    std::atomic<uint32_t> paramWrites { 0 };          // ímpar = a interface está no meio de uma mudança
    uint64_t lastScene = 0;                           // só a interface
    int sceneLeft = 0;                                // amostras que faltam da passagem de 10 ms
    std::vector<float> entryCurve;                    // por amostra do pedaço: quanto do bloco novo já se ouve
};
