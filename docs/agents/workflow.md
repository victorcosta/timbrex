# Fluxo de trabalho por risco

| Risco | Exemplos | Fluxo |
|---|---|---|
| Baixo | texto da UI, ajuste de cor, novo parâmetro simples, docs | `developer` implementa → build + testes |
| Médio | efeito novo, componente de UI novo, preset | `task-planner` → `dsp-engineer`/`designer-ui` → `qa-engineer` → `code-reviewer` |
| Alto | thread de áudio, troca de cadeia, formato de preset, dependência nova | `software-architect` (ADR) → aprovação do usuário → fluxo médio |

Regras que valem sempre:
- Build e `ctest` verdes antes de concluir.
- Marcar a tarefa em `docs/ROADMAP.md` com as evidências.
- Commit só com autorização, sem `Co-Authored-By` nem atribuição a IA.
