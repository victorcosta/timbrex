# ADR-004: Modelo de blocos e troca da cadeia

- Status: accepted (aprovado pelo usuário em 2026-12-15)
- Data: 2026-12-15
- Aprovação: usuário, em 2026-12-15
- Alterado pelo ADR-008 (TBX-702, 2026-12-22): 4 instâncias por tipo em vez de 2, e o pool (C3) passa a criar cada bloco quando ele entra na cadeia pela primeira vez, na thread da interface, sob o `chainMutex` e antes de publicar a cadeia. O resto vale igual: o bloco nunca é apagado durante a sessão, os parâmetros de todas as instâncias existem desde o começo e a troca é sem trava. As notas "ADR-008" abaixo marcam os trechos afetados.

## Contexto

Hoje a cadeia é fixa dentro de `TimbrexProcessor::processBlock` (ganho → gate → amp → gabinete → delay → reverb → volume). O M2 pede uma cadeia que o usuário monta: adicionar, remover, reordenar e desligar blocos (TBX-202 a TBX-207). O M4 traz uns 11 tipos de efeito, o M5 traz MIDI learn, pedal de expressão, cenas e looper.

Restrições que decidem o desenho:

1. **Tempo real** (`docs/ARCHITECTURE.md` §3): a thread de áudio não aloca, não libera, não bloqueia. A troca da cadeia não pode passar por ela.
2. **Lista fixa de parâmetros:** VST3 e AU precisam de todos os parâmetros declarados na criação do plugin. Nome, faixa e quantidade não podem mudar com a cadeia.
3. **Automação estável:** "Delay 1: Tempo" tem de continuar mandando no mesmo delay depois de reordenar os blocos (TBX-204).
4. **Sem estalo** ao ligar/desligar bloco e ao trocar a cadeia; cenas (TBX-503) trocam "sem corte de som".
5. **Padrão existente:** `NamAmp` já troca o modelo com `pending → active → retired` e um `SpinLock` com try-lock na thread de áudio. Esse padrão tem um defeito que a cadeia não deve copiar: o try-lock fica preso durante todo o processamento da rede, e quando a interface segura a trava a thread de áudio pula o amp naquele bloco (sai o sinal seco por um buffer).

## Opções consideradas

### A. Parâmetros para o host

| Opção | Como é | Custo / risco |
|---|---|---|
| **A1. Slots genéricos** (ex.: 16 blocos × 8 parâmetros) | "Bloco 3: Parâmetro 2", valor 0–1; o nome e o texto mudam conforme o tipo que ocupa o slot | Nome dinâmico depende do host (Logic/AU guarda o nome antigo); faixas e unidades não aparecem certas no host; se o usuário troca o delay do slot 3 por um drive, a automação antiga passa a mexer no drive. Mais código (mapear 0–1 para cada tipo). |
| **A2. Parâmetros fixos por tipo × instância** | Cada tipo declara seus parâmetros uma vez por instância possível: `delay1.time`, `delay2.time`, ... com nome, faixa e unidade reais | Lista longa no host (~170 parâmetros com 2 instâncias por tipo). Limite de instâncias por tipo. Instâncias fora da cadeia existem mas não fazem nada. |
| **A3. Lista dinâmica** | Recriar parâmetros quando a cadeia muda | VST3/AU não suportam de forma confiável. Descartada. |

### B. Troca da cadeia

| Opção | Como é | Custo / risco |
|---|---|---|
| **B1. SpinLock com try-lock** (padrão do `NamAmp`) | `pending/active/retired` sob trava; timer libera o `retired` | Conhecido no projeto. Se a trava estiver ocupada a troca só atrasa (ok), mas o `retired` ocupado também atrasa trocas seguidas. |
| **B2. Ponteiro atômico + geração** | A interface publica a cadeia num `std::atomic<Chain*>`; a thread de áudio pega com `exchange` e anota a geração ativa; a interface libera o que for mais velho que a geração ativa | Sem trava nenhuma. Um contador a mais. A thread de áudio nunca é dona de memória. |
| **B3. Fila de comandos** (`juce::AbstractFifo`) | A interface manda "mover bloco 2 para 4"; a thread de áudio aplica na própria cadeia | Lógica de edição duplicada nas duas threads; mais difícil de testar; carregar preset vira dezenas de comandos. |

### C. Vida dos blocos

| Opção | Como é | Custo / risco |
|---|---|---|
| **C1. Cadeia dona dos blocos** | Cada cadeia nova cria os blocos | Reordenar recria o amp (recarrega o `.nam`) e perde a cauda do delay. Descartada. |
| **C2. Blocos criados sob demanda, cadeia só aponta** | Remover um bloco exige esperar a thread de áudio largar a cadeia antiga antes de liberar | Funciona, mas precisa de "cemitério" de blocos por geração. |
| **C3. Pool fixo de instâncias** | Todas as instâncias possíveis (as mesmas de A2) são criadas na construção do processor e vivem até o fim; a cadeia é só uma lista ordenada de ponteiros para o pool | Memória de todas as instâncias preparadas (estimativa: 10–20 MB a 96 kHz, quase tudo linhas de delay). Nenhum bloco é liberado durante a sessão. |

## Decisão

**A2 + B2 + C3.** As três se encaixam: o pool (C3) tem exatamente as instâncias que viram parâmetros (A2), e como os blocos nunca morrem, a única coisa trocada pela B2 é uma lista pequena de ponteiros.

### 1. Tipos e instâncias

Uma tabela em `Source/chain/BlockTypes.cpp` define cada tipo:

```cpp
enum class BlockType { gate, amp, cab, delay, reverb /* o M4 acrescenta no fim */ };

struct BlockTypeInfo
{
    BlockType type;
    const char* id;            // "delay": prefixo de id e "type" no preset
    const char* displayName;   // "Delay"
    int maxInstances;          // 2 por padrão
    void (*addParameters) (juce::AudioProcessorParameterGroup&, const juce::String& idPrefix, const juce::String& namePrefix);
    std::unique_ptr<Block> (*create) (juce::AudioProcessorValueTreeState&, const juce::String& idPrefix);
};

std::span<const BlockTypeInfo> blockTypes();
```

- **Id da instância:** `<tipo><n>`, com n a partir de 1: `amp1`, `delay2`. É a identidade do bloco no processor, no preset, na automação, no MIDI learn e nas cenas.
- **Id do parâmetro:** `<instância>.<parâmetro>`: `delay1.time`, `delay1.bypass`.
- **Nome no host:** `"<Tipo> <n>: <Parâmetro>"`: "Delay 1: Tempo", "Delay 1: Desligado". Cada instância é um `AudioProcessorParameterGroup` ("Delay 1"), e os hosts que suportam mostram em pastas.
- **Globais fora da cadeia:** `inputGain` e `outputGain` continuam com o mesmo id e ficam antes e depois da cadeia, como hoje. O looper (TBX-505) também é um estágio fixo depois da cadeia, não um bloco.
- **Instâncias:** 2 por tipo no começo (4 desde o ADR-008; as 3 e 4 entram no fim da lista, com `ParameterID { id, 3 }`). Subir depois é seguro (acrescenta parâmetros); baixar quebra automação e presets, então não se baixa.
- **Versão do parâmetro:** os parâmetros criados neste ADR usam `ParameterID { id, 2 }`; quem chegar numa versão futura usa o próximo número (o AU usa isso para manter a ordem).
- **Adicionar bloco:** usa a instância livre de menor número daquele tipo. Sem instância livre, a interface desabilita a opção ("máximo de 2 delays"). Ao adicionar, os parâmetros da instância voltam ao padrão.
- **Reordenar:** muda só a ordem. Os ids não mudam, então a automação, o MIDI learn e as cenas seguem o mesmo bloco.
- **Remover:** tira da ordem e limpa o arquivo carregado (`clearFile()`). Se depois o usuário adicionar outro delay, ele herda o id `delay1` e as faixas de automação de "Delay 1" passam a valer para ele. Isso fica documentado na ajuda.

### 2. Interface `Block`

`Source/chain/Block.h`:

```cpp
struct BlockContext { double bpm = 120.0; };   // TBX-406/407 (sync); cresce só quando um bloco precisar

class Block
{
public:
    Block (juce::String instanceId, std::atomic<float>* bypassParam);
    virtual ~Block() = default;

    // Thread da interface ou prepareToPlay. Pode alocar. Spec sempre com 2 canais.
    virtual void prepare (const juce::dsp::ProcessSpec&) = 0;

    // Thread de áudio: noexcept, sem alocação, sem trava bloqueante.
    virtual void process (juce::dsp::ProcessContextReplacing<float>&, const BlockContext&) noexcept = 0;
    virtual void processBypassed (juce::dsp::ProcessContextReplacing<float>&) noexcept {}  // só blocos com latência
    virtual void reset() noexcept = 0;                                                    // zera caudas
    virtual bool isMono() const noexcept { return false; }
    virtual int getLatencySamples() const noexcept { return 0; }

    // Arquivo do bloco (amp: .nam; gabinete e reverb IR: .wav/.aiff). Thread da interface.
    virtual bool acceptsFile() const { return false; }
    virtual juce::String loadFile (const juce::File&) { return {}; }   // vazio = ok, senão mensagem de erro
    virtual void clearFile() {}
    virtual void releaseRetired() {}                                    // chamado pelo timer (NamAmp)

    const juce::String id;   // "delay1"; não usar na thread de áudio

private:
    friend class ChainRunner;
    std::atomic<float>* bypass;
    juce::SmoothedValue<float> wet;   // 0 = desligado, 1 = ligado; rampa de 10 ms
};
```

- O bloco lê os próprios parâmetros por `std::atomic<float>*` pegos do APVTS no `create`, igual ao processor faz hoje. Estado do bloco = valores dos parâmetros + o arquivo. Não há `getState/setState` por bloco (o esboço do §5 fica simplificado).
- **Mono:** gate, amp e gabinete declaram `isMono()`. O `ChainRunner` soma L+R para o canal 0 antes de um bloco mono, processa só o canal 0 e copia para o canal 1. Com guitarra mono (hoje o canal 1 é cópia do 0), a soma não muda nada.
- `reset()` é chamado na thread de áudio, então precisa ser seguro em tempo real. No `NamAmp` ele pode não fazer nada.

### 3. `Chain` e a troca sem trava

`Source/chain/Chain.h`:

```cpp
struct Chain                                   // imutável depois de publicada
{
    std::array<Block*, kPoolSize> blocks {};   // ordem do sinal; aponta para o pool
    int size = 0;
    uint64_t generation = 0;
};

class ChainRunner
{
public:
    // Thread da interface
    void publish (std::unique_ptr<Chain>);
    void collectGarbage();                     // timer de 10 Hz que já existe

    // prepareToPlay (nunca roda junto com process): adota o pending direto
    void prepare (const juce::dsp::ProcessSpec&);

    // Thread de áudio
    void process (juce::AudioBuffer<float>&, juce::AudioBuffer<float>& scratch, const BlockContext&) noexcept;

private:
    std::atomic<Chain*> pending { nullptr };
    std::atomic<uint64_t> activeGeneration { 0 };
    Chain* active = nullptr;                          // só a thread de áudio
    std::vector<std::unique_ptr<Chain>> owned;        // só a interface; dona de todas as cadeias
    uint64_t nextGeneration = 1;                      // só a interface
    juce::SmoothedValue<float> swapGain;              // fade de troca, 10 ms
};
```

Fluxo:

1. **Interface:** o `ChainModel` (lista ordenada de ids, só na thread da interface) muda. Ela monta uma `Chain` nova com ponteiros do pool, `generation = nextGeneration++`, guarda em `owned` e faz `pending.exchange(nova)`.
2. **Áudio:** no começo do `process`, se `pending.load() != nullptr`, começa um fade-out de 10 ms na saída da cadeia. Quando o ganho chega a 0: `Chain* c = pending.exchange(nullptr)`, `active = c`, `activeGeneration.store(c->generation)`, chama `reset()` nos blocos que entraram (não estavam na cadeia anterior), põe a rampa `wet` deles direto no valor do bypass e faz fade-in de 10 ms. Se a interface publicou de novo durante o fade, o `exchange` já pega a mais nova.
3. **Liberação:** `collectGarbage()` (timer da interface) apaga de `owned` toda cadeia com `generation < activeGeneration.load()`. A thread de áudio não usa mais nenhuma delas: ela só troca no começo de um `process`, e as chamadas de `process` não se sobrepõem.
4. **Sem áudio rodando:** a cadeia publicada espera no `pending` e é adotada no próximo `prepare` ou `process`. O estado salvo vem do `ChainModel`, nunca da cadeia ativa, então `getStateInformation` sempre devolve o que o usuário montou.

Nada é alocado nem liberado na thread de áudio: a `Chain` é criada e apagada pela interface; os blocos nunca são apagados durante a sessão. Não há trava na cadeia. Sobra um `std::mutex` no `ChainModel` para `getStateInformation/setStateInformation`, que o host pode chamar fora da thread da interface; a thread de áudio nunca toca nele.

**O pool** (ADR-008: sob demanda, `kPoolSize` = 112, e o `prepareToPlay` prepara só os blocos já criados): o processor cria todas as instâncias no construtor (`kPoolSize` = soma de `maxInstances`, ~28 com 14 tipos × 2) e o `prepareToPlay` prepara todas. Blocos fora da cadeia não gastam CPU.

### 4. Ligar/desligar sem estalo

- O bypass é o parâmetro `<id>.bypass` (bool, automatizável). O `ChainRunner` cuida dele igual para todos os blocos, com a rampa `wet` do `Block` (10 ms).
- **Ligado e parado** (`wet == 1`): `process` normal.
- **Desligado e parado** (`wet == 0`): o bloco não roda (economiza CPU); só `processBypassed` se o bloco tiver latência.
- **Em rampa:** copia a entrada para o `scratch` (alocado no `prepareToPlay` do processor, 2 × bloco máximo), processa o bloco, mistura `seco·(1−wet) + molhado·wet`. Ao religar um bloco parado, chama `reset()` antes da rampa para não soltar cauda velha.
- **Latência:** a latência informada ao host é a soma de `getLatencySamples()` dos blocos da cadeia, ligados ou não, atualizada pela interface depois da troca. Um bloco com latência implementa `processBypassed` atrasando o seco na mesma quantidade (mesma convenção do `processBlockBypassed` do JUCE). Até o TBX-103/TBX-401, nenhum bloco tem latência.
- **Cenas** (TBX-503) mudam só valores de parâmetros e bypass, nunca a estrutura. Os valores passam pelos `SmoothedValue` de cada bloco e o bypass pela rampa, então trocar cena não tem corte. A troca de estrutura (reordenar, adicionar, remover, trocar preset) tem o fade de 10 ms + 10 ms: um vazio de ~20 ms, aceitável numa edição e na troca de preset.

### 5. Compatibilidade com o estado salvo hoje

O estado atual é o XML do APVTS (`<Timbrex>` com `PARAM` e as propriedades `namPath`/`irPath`). O novo estado é o JSON do ADR-005. O `setStateInformation` reconhece o XML antigo (cabeçalho binário do `copyXmlToBinary`) e converte uma vez:

| Antigo | Novo |
|---|---|
| `inputGain`, `outputGain` | iguais |
| `gateThreshold` | `gate1.threshold` |
| `ampBypass`, `cabBypass` | `amp1.bypass`, `cab1.bypass` |
| `delayTime`, `delayFeedback`, `delayMix` | `delay1.time`, `delay1.feedback`, `delay1.mix` |
| `reverbSize`, `reverbDamping`, `reverbMix` | `reverb1.size`, `reverb1.damping`, `reverb1.mix` |
| `namPath`, `irPath` | arquivo de `amp1` e de `cab1` (caminho absoluto) |
| (ordem fixa) | cadeia `gate1, amp1, cab1, delay1, reverb1` |

O som do projeto antigo fica igual. A automação gravada sobre os ids antigos (`delayMix` etc.) **não** é migrada: o Timbrex ainda não teve versão publicada, então não há projeto de usuário com essa automação.

## Consequências

- O host mostra uns 170 parâmetros (2 instâncias × ~14 tipos), em pastas por instância. Nomes, faixas e unidades certos em qualquer host, sem truque de renomear.
- No máximo 2 blocos de cada tipo na cadeia até alguém pedir mais (ADR-008: 4, e quem limita a CPU é o orçamento medido); subir o número é compatível.
- (ADR-008: memória só do que a sessão usa.) Memória fixa de todas as instâncias preparadas (estimativa de 10–20 MB a 96 kHz; medir no TBX-203).
- MIDI learn, pedal de expressão e cenas (M5) trabalham com ids de parâmetro estáveis; não precisam de nada novo da cadeia.
- Reordenar, adicionar ou remover dá um vazio de ~20 ms no som. Ligar/desligar e cenas não.
- Desfazer (TBX-207): as mudanças de estrutura são ações sobre o `ChainModel`; as de parâmetro já passam pelo APVTS.
- Contratos novos: `Source/chain/Block.h`, `Chain.h` (`Chain`, `ChainRunner`), `BlockTypes.*`, `ChainModel`. `NamAmp` vira o miolo do bloco `amp` sem mudar seu mecanismo de troca de modelo (o defeito do try-lock citado no Contexto fica para o TBX-202 avaliar).
- Atualizar `docs/ARCHITECTURE.md` §1 e §5 quando a implementação entrar (TBX-202/203).

## Plano de reversão

- **Antes da primeira versão publicada**, tudo é reversível: os ids de parâmetro ainda não estão em projetos de ninguém.
- **Depois de publicada**, o que custa reverter são os ids de parâmetro (quebra automação gravada). O formato de preset (ADR-005) guarda valores em unidades reais por id de instância, sem depender de como os parâmetros chegam ao host, então trocar A2 por slots genéricos (A1) não invalida presets.
- B2 e C3 são internos ao processor: dá para voltar ao SpinLock do `NamAmp` (B1) ou a blocos sob demanda (C2) sem mudar formato nem parâmetros.
