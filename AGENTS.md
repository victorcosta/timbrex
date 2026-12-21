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
- **Idioma (decisão do usuário, 2026-12-21; substitui a de 2026-12-16):** toda a interface do Timbrex em inglês: nomes de blocos, categorias, parâmetros, menus, botões, opções, tooltips, acessibilidade e mensagens (ex.: "Cab", "Delay 1: Feedback", "Add Block", "Search effects..."). Documentação técnica, descrições das tarefas, mensagens de commit e a conversa com o usuário continuam em português do Brasil. No roadmap, os blocos aparecem pelo nome oficial em inglês (ex.: "Cab", não "Gabinete"). A migração do texto atual da interface é o TBX-723 (UI Language); até lá convivem os dois idiomas, e o código novo já entra em inglês. Código (nomes de classes, funções e variáveis) em inglês. Texto com acento no código sempre com o sufixo `"..."_u` (`Source/Text.h`); sem ele o JUCE corrompe os acentos.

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

| Papel | Função | Combo OmniRoute | Alias no Claude Code |
|---|---|---|---|
| `orchestrator` | coordena, delega, garante qualidade final | `timbrex-architecture` | `opus` |
| `software-architect` | arquitetura, threading, decisões e ADRs | `timbrex-architecture` | `opus` |
| `task-planner` | quebra tarefas do roadmap em passos verificáveis | `timbrex-analysis` | `sonnet` |
| `dsp-engineer` | algoritmos de áudio, tempo real, performance | `timbrex-analysis` | `sonnet` |
| `designer-ui` | design da interface, LookAndFeel, componentes | `timbrex-analysis` | `sonnet` |
| `developer` | escreve o código de tarefas bem definidas | `timbrex-execution` | `haiku` |
| `qa-engineer` | testes, roteiros de verificação manual | `timbrex-execution` | `haiku` |
| `code-reviewer` | revisa o diff (independente do autor) | `timbrex-analysis` | `sonnet` |
| `devops-engineer` | CMake, CI, empacotamento e release | `timbrex-execution` | `haiku` |

### Roteamento pelo OmniRoute

Quando estiver usando o OmniRoute, use o combo do papel. No Claude Code, configure os aliases `opus`, `sonnet` e `haiku` para apontar para esses combos. Ao delegar, deixe o adaptador do papel escolher o alias, sem sobrescrever o modelo na chamada do subagente. Se o combo retornar um erro de cota após as tentativas do gateway, informe o erro e o combo afetado. A passagem para outro provedor ocorre dentro do combo.

Crie os três combos de chat no OmniRoute com a estratégia **Priority** e teste com **Max Retries = 0**. A ordem de cada coluna, de cima para baixo, é a ordem de tentativa.

| Provedor | `timbrex-architecture` | `timbrex-analysis` | `timbrex-execution` |
|---|---|---|---|
| Claude Code | `cc/claude-opus-4-7` | `cc/claude-sonnet-4-6` | `cc/claude-haiku-4-5-20251001` |
| Kiro | `kr/claude-opus-4.7` | `kr/claude-sonnet-4.6` | `kr/claude-haiku-4.5` |
| GitHub Copilot | `gh/claude-opus-4.7` | `gh/claude-sonnet-4.6` | `gh/claude-haiku-4.5` |
| Cursor | Claude Opus 4.7 | Claude Sonnet 4.6 | Claude Haiku 4.5 |
| Codex | `cx/gpt-5.5-high` | `cx/gpt-5.5-medium` | `cx/gpt-5.4-mini` |

Os IDs acima são candidatos de catálogo. Em **Providers → Available Models**, confirme quais estão disponíveis em cada conexão e selecione o ID exibido. Para Cursor, use os nomes da tabela como referência e copie os IDs pela interface. Se a conexão da OpenAI estiver cadastrada como **Sign in with ChatGPT**, escolha os modelos dessa conexão pelo catálogo dela. Os IDs `cx/` são da conexão **Codex**. Os modelos GPT foram escolhidos pela adequação ao papel.

No perfil do Claude Code que já aponta para o OmniRoute, mescle este trecho em `env` e reabra a sessão. Use `ANTHROPIC_MODEL` para iniciar o orquestrador na rota de arquitetura.

```json
{
  "env": {
    "ANTHROPIC_MODEL": "timbrex-architecture",
    "ANTHROPIC_DEFAULT_OPUS_MODEL": "timbrex-architecture",
    "ANTHROPIC_DEFAULT_SONNET_MODEL": "timbrex-analysis",
    "ANTHROPIC_DEFAULT_HAIKU_MODEL": "timbrex-execution"
  }
}
```

Nos adaptadores `.claude/agents/`, use `model: opus`, `model: sonnet` ou `model: haiku` conforme o papel. Para agentes configurados diretamente no OmniRoute, selecione o alias do combo no campo de modelo. Confirme no log que o orquestrador solicita `timbrex-architecture` e, ao delegar ao `code-reviewer`, que o subagente solicita `timbrex-analysis`. Para verificar a troca de provedor, acompanhe uma requisição cujo primeiro provedor já esteja sem cota e confira se o próximo alvo elegível do combo atende a chamada.

## 4. Princípios de engenharia

- Implemente só o necessário para o critério de aceite (KISS, YAGNI).
- Reutilize o que o JUCE e o NAM Core já oferecem antes de escrever do zero.
- Diff mínimo; não refatore fora do escopo.
- Todo bloco de DSP novo ganha teste em `Tests/` (sinal entra, sai finito, faz o esperado).
- Sem dependência nova sem justificativa e aprovação.
