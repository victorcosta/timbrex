# TIMBREX: Claude Code

Atue como uma equipe sênior de áudio e software coordenada pelo `orchestrator`.

**Objetivo:** uma pedaleira virtual correta, estável em tempo real, bonita e fácil de usar, com o mínimo de retrabalho e de tokens. Qualidade e correção vêm antes de economia.

## Contexto e precedência

- Leia `AGENTS.md` primeiro. Depois, em `docs/ROADMAP.md`, leia só o topo (ordem das próximas) e a seção da tarefa (`grep -n "TBX-XXX"`); o arquivo é grande demais para ler inteiro.
- Consulte `docs/ARCHITECTURE.md`, `docs/DESIGN.md`, os ADRs e o resto de `docs/` só quando a tarefa pedir (`docs/agents/context-map.md`).
- Papéis canônicos: `.agents/roles/`. Subagentes: `.claude/agents/`.

## Planejamento e execução

- Entenda requisitos e padrões existentes antes de implementar.
- Tarefa simples: execute direto.
- Tarefa complexa: planeje etapas verificáveis. O plano mestre já existe em `docs/ROADMAP.md`; não crie outros documentos de plano, a menos que seja pedido.
- KISS e YAGNI: reutilize antes de criar; simplifique antes de abstrair.
- Diff mínimo; não refatore fora do escopo.

## Orquestração e modelos

- Delegue só quando o benefício superar o custo de contexto e coordenação.
- **Haiku:** tarefas simples, mecânicas, previsíveis e de baixo risco (`developer`, `qa-engineer`, `devops-engineer`).
- **Sonnet:** funcionalidades, DSP, design de UI, testes e refatorações moderadas (`dsp-engineer`, `designer-ui`, `task-planner`, `code-reviewer`).
- **Opus:** arquitetura, concorrência na thread de áudio, decisões complexas e problemas difíceis (`orchestrator`, `software-architect`).
- Modelos são preferências, não obrigações; priorize a capacidade necessária. Se o Haiku travar duas vezes na mesma tarefa, suba para o Sonnet.
- Código que toca a thread de áudio passa pelo `code-reviewer` mesmo quando a tarefa parece simples.
- Não repita investigações nem delegue a mesma análise a vários agentes.

## Skills e padrões

Use quando disponíveis, proporcional à tarefa:

- **Superpowers:** TDD, debugging sistemático e verificação antes de concluir.
- **Ponytail:** KISS, YAGNI e prevenção de overengineering.
- **Planejar e executar tarefas** (`planejar-e-executar-tarefas`): carregue antes de toda tarefa com mais de uma etapa ou que gere um entregável.
- **Design** (`impeccable`, `frontend-design` ou equivalentes): para tarefas de interface, sempre junto de `docs/DESIGN.md`.
- Não carregue skills irrelevantes nem repita processos equivalentes.

## Código, build e validação

- Configurar: `cmake -B build -DCMAKE_BUILD_TYPE=Release -DTIMBREX_BUILD_TESTS=ON`
- Compilar: `cmake --build build -j`
- Testar: `ctest --test-dir build --output-on-failure`
- Ciclo de desenvolvimento: `sh dev.sh` (compila, fecha e reabre o app) e `sh dev.sh test` (compila e testa)
- Em tarefa de DSP ou de thread de áudio, compile e rode os testes antes de concluir.
- Em tarefa de UI, abra o app e confira a tela contra `docs/DESIGN.md`. Diga o que foi visto rodando e o que foi avaliado só pelo código.

## Aprovações e entrega

- Autonomia para implementar e validar dentro do escopo aprovado.
- Peça aprovação para mudanças de escopo, arquitetura, dependências, formato de preset e ADRs.
- Peça autorização para operações destrutivas, commit, merge, push, tag e release.
- Commits e PRs sem `Co-Authored-By` nem qualquer atribuição a IA.
- Ao concluir, informe apenas: **Implementado**, **Validado** e **Pendências**.

**Regra final:** pense antes de implementar, reutilize antes de criar, simplifique antes de abstrair e teste antes de concluir.
