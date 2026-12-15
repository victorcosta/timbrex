# ADR-002: `nam_core` como biblioteca OBJECT

- Status: accepted
- Data: 2026-12-15
- Aprovação: técnica (bug comprovado)

## Contexto
O NAM Core registra as arquiteturas (WaveNet, LSTM, A2/SlimmableContainer) por inicializadores estáticos. Compilado como biblioteca STATIC, o linker descarta esses objetos porque nada os referencia, e toda captura falha com "No config parser registered for architecture".

## Decisão
`add_library(nam_core OBJECT ...)`: todos os objetos entram no binário final. O teste `TimbrexTests` carrega capturas de cada arquitetura e falha se isso regredir.

### Complemento (TBX-108, 2026-12-15, aprovado pelo usuário)
OBJECT sozinho não basta para o app e os plugins. O `juce_add_plugin` junta o código compartilhado, inclusive os objetos do `nam_core`, na biblioteca **estática** `Timbrex_SharedCode`, e só ela é ligada no Standalone, VST3 e AU. O linker voltava a descartar os objetos que só têm o registro (`container.cpp`/SlimmableContainer, `sequential.cpp`), e as capturas `SlimmableContainer` (A2, TONE3000) falhavam no app com "No config parser registered for architecture". Os testes não pegavam porque ligam o `nam_core` direto no executável.

Por isso os objetos também são ligados direto em cada formato: `target_sources(Timbrex_<formato> PRIVATE $<TARGET_OBJECTS:nam_core>)`. O teste `TimbrexNamArchitectures` confere nos binários finais (app, VST3, AU) que o código de `container.cpp`, `sequential.cpp` e `linear.cpp` está lá.

## Consequências
O código do NAM é compilado uma vez por alvo que o usa (app e testes). Custo aceitável. Os formatos recebem os objetos do NAM direto; as cópias dentro de `Timbrex_SharedCode` não são extraídas pelo linker (o símbolo já está definido), então não há duplicação.

## Plano de reversão
Alternativa equivalente: STATIC com `--whole-archive` (Linux), `-force_load` (macOS) ou `/WHOLEARCHIVE` (MSVC).
