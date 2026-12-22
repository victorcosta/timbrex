# Roteamento pelo OmniRoute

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
