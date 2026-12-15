# TIMBREX: GitHub Copilot

Siga `AGENTS.md` (regras) e `CLAUDE.md` (fluxo, modelos e skills). Os agentes em `.github/agents/*.agent.md` são especializações; as responsabilidades canônicas estão em `.agents/roles/`. Cada agente indica o modelo recomendado: Opus para orquestrar e arquitetar, Sonnet para DSP, design, planejamento e revisão, Haiku para escrever código, testes e CI.

Antes de implementar, leia a tarefa em `docs/ROADMAP.md` e os critérios de aceite. Interface segue `docs/DESIGN.md`. Nada de alocação ou lock na thread de áudio. Evidencie build e testes; sem commit, push ou release automáticos. Commits sem `Co-Authored-By` nem atribuição a IA.
