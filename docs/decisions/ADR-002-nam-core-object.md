# ADR-002: `nam_core` como biblioteca OBJECT

- Status: accepted
- Data: 2026-12-15
- Aprovação: técnica (bug comprovado)

## Contexto
O NAM Core registra as arquiteturas (WaveNet, LSTM, A2/SlimmableContainer) por inicializadores estáticos. Compilado como biblioteca STATIC, o linker descarta esses objetos porque nada os referencia, e toda captura falha com "No config parser registered for architecture".

## Decisão
`add_library(nam_core OBJECT ...)`: todos os objetos entram no binário final. O teste `TimbrexTests` carrega capturas de cada arquitetura e falha se isso regredir.

## Consequências
O código do NAM é compilado uma vez por alvo que o usa (app e testes). Custo aceitável.

## Plano de reversão
Alternativa equivalente: STATIC com `--whole-archive` (Linux), `-force_load` (macOS) ou `/WHOLEARCHIVE` (MSVC).
