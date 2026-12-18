# Freeverb3 (subconjunto)

- **Autor:** Teru Kamogashira. Licença GPL-2 ou posterior (cabeçalho de cada arquivo); `LICENSE` é a GPL-3 do Dragonfly Reverb, de onde a cópia vem.
- **Origem:** `common/freeverb/` e `common/fv3_config.h` de [michaelwillis/dragonfly-reverb](https://github.com/michaelwillis/dragonfly-reverb), commit `faf0322`.
- **Uso:** blocos Room (`progenitor2` + `earlyref`) e Hall (`zrev2` + `earlyref`), mais o `iir_1st` do `efilter` (ADR-007).
- **Arquivos:** só o que essas classes precisam para compilar (`allpass`, `biquad`, `comb`, `delay`, `delayline`, `earlyref`, `efilter`, `progenitor`, `progenitor2`, `revbase`, `slot`, `utils`, `zrev`, `zrev2` e os cabeçalhos `fv3_*`). Compilado com `LIBFV3_FLOAT` (só as versões `float`).

## Mudanças

1. `throw(std::bad_alloc)` removido de todas as declarações e definições: especificação dinâmica de exceção não existe em C++17/20. O código continua igual; os `catch (std::bad_alloc&)` ficaram.

## Cuidados no uso (não são mudanças)

- `setSampleRate`, `setRSFactor` (tamanho da sala), `setPreDelay` e o wander do Hall realocam: chame só no `prepare`.
