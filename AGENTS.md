# TIMBREX: instruções globais para agentes

> Fonte de verdade das regras do repositório. Comece por `docs/ROADMAP.md` para saber o que fazer a seguir e consulte o restante de `docs/` conforme a tarefa (mapa em `docs/agents/context-map.md`).

## 1. Decisões de produto e arquitetura

Estas decisões são obrigatórias. Só mude com aprovação explícita do usuário.

- **Produto:** Timbrex, pedaleira virtual open source para guitarra (app standalone + plugin VST3/AU), com simulação de amp por capturas NAM, IRs de gabinete e efeitos. Detalhes em `PRODUCT.md`.
- **Stack:** C++20 + JUCE 8 + NeuralAmpModelerCore, compilando com CMake. Sem outro framework de UI, sem Electron/web view (ver `docs/decisions/ADR-001-stack-juce-cpp.md`).
- **Licença:** AGPL-3.0, por causa do JUCE 8 (ver `docs/decisions/ADR-003-licenca-agpl.md`). Dependência nova precisa ter licença compatível.
- **Áudio em tempo real:** nada de alocação, lock bloqueante, I/O, log ou exceção na thread de áudio. Regras em `docs/ARCHITECTURE.md` §3.
- **NAM:** `nam_core` é biblioteca OBJECT, nunca STATIC (ver `docs/decisions/ADR-002-nam-core-object.md`).
- **Design:** toda interface segue `docs/DESIGN.md` (tokens, componentes, interações). A referência visual fica em `docs/design/mockup.html`.
- **Idioma:** interface, docs e mensagens em português do Brasil. Código (nomes de classes, funções e variáveis) em inglês. Texto com acento no código sempre com o sufixo `"..."_u` (`Source/Text.h`); sem ele o JUCE corrompe os acentos.

## 2. Regras operacionais

1. Carregue só o contexto relevante, usando `docs/agents/context-map.md`.
2. Pegue a próxima tarefa em `docs/ROADMAP.md`. Ao terminar, marque `[x]` e anote as evidências.
3. Siga o fluxo de `docs/agents/workflow.md` conforme o risco da tarefa.
4. Respeite os ADRs aceitos em `docs/decisions/`. Se uma tarefa conflitar com algum, pare e pergunte.
5. Não declare build, teste ou verificação sem ter rodado e visto o resultado.
6. Não faça commit, merge, push, tag nem release sem autorização humana.
7. Não sobrescreva nem descarte alterações do usuário sem autorização.

## 3. Papéis

Definições canônicas: `.agents/roles/`. Adaptadores por ferramenta: `.claude/agents/` (Claude Code) e `.github/agents/` (Copilot / chat do VS Code).

| Papel | Função | Modelo preferido |
|---|---|---|
| `orchestrator` | coordena, delega, garante qualidade final | Opus (ou Sonnet) |
| `software-architect` | arquitetura, threading, decisões e ADRs | Opus |
| `task-planner` | quebra tarefas do roadmap em passos verificáveis | Sonnet |
| `dsp-engineer` | algoritmos de áudio, tempo real, performance | Sonnet |
| `designer-ui` | design da interface, LookAndFeel, componentes | Sonnet |
| `developer` | escreve o código de tarefas bem definidas | Haiku |
| `qa-engineer` | testes, roteiros de verificação manual | Haiku |
| `code-reviewer` | revisa o diff (independente do autor) | Sonnet |
| `devops-engineer` | CMake, CI, empacotamento e release | Haiku |

## 4. Princípios de engenharia

- Implemente só o necessário para o critério de aceite (KISS, YAGNI).
- Reutilize o que o JUCE e o NAM Core já oferecem antes de escrever do zero.
- Diff mínimo; não refatore fora do escopo.
- Todo bloco de DSP novo ganha teste em `Tests/` (sinal entra, sai finito, faz o esperado).
- Sem dependência nova sem justificativa e aprovação.
