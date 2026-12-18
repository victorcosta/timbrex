# Dattorro do Plateau (ValleyRackFree)

- **Autor:** Dale Johnson / Valley Audio. Licença GPL-3 ou posterior (`LICENSE.md`, `LICENSE-GPLv3.txt`).
- **Origem:** `src/Plateau/Dattorro.*`, `src/dsp/` e `src/utilities/Utilities.hpp` de [ValleyAudio/ValleyRackFree](https://github.com/ValleyAudio/ValleyRackFree), commit `86f02e4`. O módulo do VCV Rack (`Plateau.cpp`) não entra.
- **Uso:** bloco Plate (ADR-007).

## Mudanças (marcadas com `patch (Timbrex)` em `Plateau/Dattorro.cpp`)

1. O construtor do tanque usa a taxa pedida como taxa máxima. O original limita o tanque a 44,1 kHz, então em 48 kHz ou mais os tempos saíam errados.
2. `Dattorro1997Tank::setSampleRate` passa a taxa aos filtros de corte do tanque (graves e agudos), que ficavam em 44,1 kHz.
3. O mesmo para os 4 LFOs do tanque.

## Cuidados no uso (não são mudanças)

- O construtor e o `setSampleRate` alocam: construa no `prepare`. `setTimeScale` não aloca, desde que não passe do `initMaxTimeScale`.
- Não se protege de denormais: use `ScopedNoDenormals` no `process`.
