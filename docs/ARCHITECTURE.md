# Timbrex: arquitetura

## 1. Visão geral

```
            thread de áudio (tempo real)                         thread da interface
┌──────────────────────────────────────────────────┐      ┌──────────────────────────────┐
│ entrada → ganho → gate → Amp(NAM) → Gabinete(IR) │      │ Editor (JUCE Components)     │
│        → mono→estéreo → delay → reverb → saída   │◀────▶│ carrega .nam / IR, presets   │
└──────────────────────────────────────────────────┘      └──────────────────────────────┘
          ▲  parâmetros: std::atomic (APVTS)                  │ objetos novos montados aqui
          └──────────── troca sem bloquear (SpinLock try) ◀───┘ e entregues prontos
```

Hoje (M0) a cadeia é fixa e fica toda dentro de `TimbrexProcessor::processBlock`. O alvo (M2) é uma cadeia de blocos que pode ser reordenada.

## 2. Estrutura de pastas

Atual:

```
Source/
  PluginProcessor.*   parâmetros, cadeia fixa, estado/presets
  PluginEditor.*      interface provisória (será substituída no M3)
  Text.h              literal "..."_u para texto com acento
  dsp/NamAmp.*        captura NAM com troca sem bloquear
  dsp/Delay.*         delay estéreo
Tests/TestMain.cpp    testes de linha de comando (ctest)
```

Alvo (criar conforme as tarefas chegarem, não antes):

```
Source/
  app/            Processor, Editor
  dsp/            blocos de áudio (um par .h/.cpp por bloco)
  chain/          Block (interface), Chain, BlockFactory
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
- **Permitido:** `std::atomic`, `juce::SpinLock::ScopedTryLockType` (se não pegar, segue sem trocar), buffers alocados em `prepare`, `juce::SmoothedValue`.
- Todo parâmetro que muda o som de forma contínua passa por `SmoothedValue` (sem "zipper noise").
- `juce::ScopedNoDenormals` no início do `processBlock`.
- Objeto pesado (rede NAM, IR, cadeia nova) é montado na thread da interface e entregue pronto. O antigo volta para a interface para ser liberado. O modelo está em `NamAmp`: `pending` → `active` → `retired`, com `releaseRetiredModels()` chamado por timer.

## 4. Captura NAM

- `nam::get_dsp(path)` lê o `.nam` (A1 e A2). `Reset(sampleRate, maxBlock)` prepara e faz o prewarm.
- Mono: 1 entrada e 1 saída. Capturas com mais canais são recusadas com mensagem clara.
- `NAM_SAMPLE_FLOAT` está definido: o NAM processa em `float`, como o JUCE.
- **Taxa de amostragem:** a maioria das capturas é de 48 kHz. Hoje só mostramos aviso. TBX-103 adiciona reamostragem (entrada → 48 kHz → NAM → taxa do host).
- `nam_core` é biblioteca OBJECT (ADR-002). Se for STATIC, nenhuma captura carrega.

## 5. Cadeia modular (alvo do M2)

Esboço, a ser fechado no ADR-004 (TBX-201):

```cpp
struct Block {
    virtual ~Block() = default;
    virtual void prepare (const juce::dsp::ProcessSpec&) = 0;
    virtual void process (juce::dsp::ProcessContextReplacing<float>&) noexcept = 0;
    virtual void reset() = 0;
    virtual juce::ValueTree getState() const = 0;
    virtual void setState (const juce::ValueTree&) = 0;
    virtual BlockType type() const = 0;
};
```

- A interface monta uma `Chain` nova (vetor de blocos já preparados) e troca de forma atômica. A thread de áudio nunca vê uma cadeia pela metade.
- Os parâmetros de cada instância têm id `"<blockId>.<param>"` para automação no host. Como o VST3 exige lista fixa de parâmetros, a decisão sobre slots fixos (ex.: 16 blocos × 8 parâmetros) fica no ADR-004.

## 6. Presets (alvo do TBX-206)

- Arquivo `.timbrex` em JSON: versão do formato, lista de blocos com tipo, estado e caminho dos arquivos (relativo à biblioteca quando possível, absoluto como reserva).
- Arquivo ausente ao carregar: o bloco fica marcado como "arquivo não encontrado", com opção de localizar. O preset nunca falha inteiro.
- O estado do plugin no host (`getStateInformation`) usa o mesmo formato.

## 7. Testes

- `Tests/TestMain.cpp` roda sem interface e sem dispositivo de áudio (`ctest`).
- Todo bloco novo: sinal entra, sai finito, faz o esperado (ex.: delay ecoa no tempo certo).
- O NAM é testado com as capturas de exemplo do próprio NAM Core (`example_models/`).
