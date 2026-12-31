<p align="center"><img src="docs/images/logo.png" alt="Timbrex" width="640"></p>

# timbrex

**Pedaleira virtual open source para guitarra.** Simulação de amplificador com capturas [Neural Amp Modeler](https://www.neuralampmodeler.com/) (A1 e A2), IRs de gabinete e efeitos, como app standalone e plugin VST3/AU para macOS, Windows e Linux.

![Timbrex com o preset Crunch Britânico: cadeia de blocos e o painel do drive](docs/images/screenshot.png)

> 🚧 Em desenvolvimento. O que já existe e o que vem pela frente estão em [`docs/ROADMAP.md`](docs/ROADMAP.md).

## Baixar

**[Baixar a versão mais recente](https://github.com/victorcosta/timbrex/releases/latest)**: em *Assets*, escolha o arquivo do seu sistema.

| Sistema | Arquivo | O que vem |
|---|---|---|
| macOS 11 ou mais novo, Apple Silicon ou Intel | `timbrex-X.Y.Z-macOS-universal.zip` | app, VST3 e AU |
| Windows, 64 bits | `timbrex-X.Y.Z-Windows-x64.zip` | app e VST3 |

Quem quiser experimentar antes o que vem na próxima versão pode usar a [build de teste](https://github.com/victorcosta/timbrex/releases/tag/testing), gerada a cada mudança na `main` que passa nos testes (no Mac, só Apple Silicon). Para Linux, por enquanto, é preciso [compilar](#compilar).

**Na primeira vez que abrir**, o sistema avisa que não conhece o desenvolvedor, porque o Timbrex ainda não tem assinatura paga da Apple nem da Microsoft:

- **macOS:** tente abrir o app uma vez, feche o aviso e vá em *Ajustes do Sistema → Privacidade e Segurança → Abrir Mesmo Assim*. Se quiser os plugins, rode antes na pasta extraída: `xattr -dr com.apple.quarantine .`
- **Windows:** na tela azul do SmartScreen, clique em *Mais informações → Executar assim mesmo*.

**Para usar como plugin**, copie para a pasta do sistema e peça ao seu DAW para procurar plugins de novo:

| Plugin | Pasta |
|---|---|
| VST3 no macOS | `~/Library/Audio/Plug-Ins/VST3/` |
| AU no macOS | `~/Library/Audio/Plug-Ins/Components/` |
| VST3 no Windows | `C:\Program Files\Common Files\VST3\` |

## O que já funciona

- Capturas `.nam` (WaveNet, LSTM, A2/SlimmableContainer, inclusive do TONE3000), com reamostragem para a taxa da interface e volume equilibrado entre capturas
- IRs de gabinete (`.wav`/`.aiff`)
- Cadeia de blocos para montar, reordenar (arrastando) e ligar/desligar: gate, drive, compressor, EQ paramétrico, chorus/flanger, phaser, tremolo, wah, delay, delay duplo com uma figura rítmica por lado e reverb
- Presets `.timbrex` com navegador, busca, quatro cenas por preset e 5 presets de fábrica; desfazer e refazer
- Afinador cromático, calibração de entrada na primeira abertura e CPU/latência na barra de status
- App standalone e plugin VST3 / AU, com o estado salvo no projeto do seu DAW

## Compilar

Requisitos: CMake 3.24+, um compilador C++20 (Xcode 15+, Visual Studio 2022 ou GCC 12+/Clang 15+) e Git. O JUCE, o NAM Core, o Signalsmith Stretch e o chowdsp_utils são baixados automaticamente na primeira configuração.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DTIMBREX_BUILD_TESTS=ON
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Saídas em `build/Timbrex_artefacts/Release/`:

| Formato | Onde |
|---|---|
| App | `Standalone/Timbrex.app` (macOS) |
| VST3 | `VST3/Timbrex.vst3` |
| AU | `AU/Timbrex.component` (macOS) |

### Durante o desenvolvimento

```bash
sh dev.sh          # compila o que mudou, fecha o app e abre de novo
sh dev.sh test     # compila e roda os testes
sh dev.sh clean    # build do zero
```

Só os arquivos alterados são recompilados, então cada volta leva poucos segundos. Com o [Ninja](https://ninja-build.org) instalado (`brew install ninja`), o script usa ele automaticamente e fica mais rápido.

No VS Code, as tarefas **Timbrex: configurar / compilar / testar / abrir app** já estão prontas (Cmd+Shift+B compila; F5 abre com o depurador).

> No Linux, instale antes: `libasound2-dev libfreetype-dev libfontconfig1-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxcomposite-dev libxext-dev`.

### Publicar uma versão

1. Suba o número em `project(Timbrex VERSION X.Y.Z)`, no `CMakeLists.txt`.
2. No `CHANGELOG.md`, troque `[Unreleased]` por `[X.Y.Z] - AAAA-MM-DD`. O texto é em inglês e vira as notas da versão.
3. Com isso na `main` e o CI verde, crie a tag: `git tag vX.Y.Z && git push origin vX.Y.Z`.
4. O CI confere a tag, testa e deixa a versão em **rascunho** nas [releases](https://github.com/victorcosta/timbrex/releases), com o pacote universal do Mac e o do Windows.
5. Baixe e teste os dois pacotes. Só então publique o rascunho: a partir daí o app avisa quem usa a versão anterior.

Uma versão publicada não muda. Para corrigir, publique outro número.

## Onde achar capturas e IRs

- Capturas NAM: [TONE3000](https://www.tone3000.com/)
- O NAM Core traz capturas de exemplo em `build/_deps/neuralampmodelercore-src/example_models/`

A maioria das capturas é feita em 48 kHz. Deixe sua interface nessa taxa para o timbre ficar fiel.

## Estrutura

```
Source/           código do app e do plugin
  dsp/            blocos de áudio (NAM, delay, ...)
Tests/            testes de linha de comando (ctest)
ThirdParty/       código de terceiros copiado (reverbs), com licença e PATCHES.md
docs/
  ROADMAP.md      plano completo, tarefa por tarefa
  ARCHITECTURE.md arquitetura e regras de tempo real
  DESIGN.md       design system e especificação da interface
  design/         mockup navegável da interface
  decisions/      ADRs
AGENTS.md         regras para agentes de IA
CLAUDE.md         fluxo, modelos e skills para o Claude Code
.agents/ .claude/ .github/agents/   papéis dos agentes por ferramenta
```

## Desenvolvendo com agentes de IA

O projeto está preparado para continuar com agentes (Claude Code ou o chat do VS Code). As regras estão em `AGENTS.md` e `CLAUDE.md`. Cada papel indica o modelo preferido: **Opus** para orquestrar e decidir arquitetura, **Sonnet** para DSP, design, planejamento e revisão, **Haiku** para escrever código, testes e CI.

Para começar, peça ao agente:

> Leia o AGENTS.md e o CLAUDE.md e execute a próxima tarefa do docs/ROADMAP.md.

## Licença

[AGPL-3.0](LICENSE). O Timbrex usa o [JUCE](https://juce.com) sob AGPLv3.

## Créditos

- [Neural Amp Modeler](https://github.com/sdatkinson/NeuralAmpModelerCore), de Steven Atkinson (MIT)
- [JUCE](https://github.com/juce-framework/JUCE) (AGPLv3)
- [Eigen](https://eigen.tuxfamily.org) (MPL-2.0) e [nlohmann/json](https://github.com/nlohmann/json) (MIT)
- [Signalsmith Stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch) e [Signalsmith Linear](https://github.com/Signalsmith-Audio/linear), de Geraint Luff / Signalsmith Audio (MIT): transposição nos blocos Pitch e Octaver
- Reverbs (código em `ThirdParty/`, com a licença e as mudanças de cada um):
  - [Freeverb3](https://www.nongnu.org/freeverb3/), de Teru Kamogashira (GPL-2 ou posterior), na cópia e na cadeia do [Dragonfly Reverb](https://github.com/michaelwillis/dragonfly-reverb), de Michael Willis (GPL-3): blocos Room e Hall
  - Plate de Dattorro do [Plateau](https://github.com/ValleyAudio/ValleyRackFree), de Dale Johnson / Valley Audio (GPL-3 ou posterior): bloco Plate
  - Spring Reverb do [BYOD](https://github.com/Chowdhury-DSP/BYOD) e [chowdsp_utils](https://github.com/Chowdhury-DSP/chowdsp_utils), de Jatin Chowdhury / ChowDSP (GPL-3; módulos do chowdsp_utils em GPL-3 e BSD-3): bloco Spring
  - [CloudSeedCore](https://github.com/GhostNoteAudio/CloudSeedCore), de Valdemar Erlingsson / Ghost Note Audio (MIT): bloco Cloud
- IRs do Albus Cab: [TL806 and "Basement" 1960B Guitar Cab Impulse Responses](https://zachweeks.gumroad.com/l/tl806cabir), de Zach Weeks (CC BY-SA 4.0), adaptados; os arquivos adaptados seguem a mesma licença (`Resources/cabs/albus-g12-65-evm12l/LICENSE.md`)
- [Big-Bubble-Muff-VST3](https://github.com/rations/Big-Bubble-Muff-VST3), de rations (MIT): netlist e dados de referência do ngspice usados nos testes do Big Fuzz (`Tests/BigBubbleMuffSpice.h`, com a licença); nenhum código copiado
