# Spring Reverb do BYOD

- **Autor:** Jatin Chowdhury / ChowDSP. Licença GPL-3 (`LICENSE`).
- **Origem:** `src/processors/other/spring_reverb/` (`SpringReverb.h`, `SpringReverb.cpp`, `ReflectionNetwork.h`, `SchroederAllpass.h`) de [Chowdhury-DSP/BYOD](https://github.com/Chowdhury-DSP/BYOD), commit `1cf22b6`. O processador do BYOD (`SpringReverbProcessor.*`), com os parâmetros e a interface dele, não entra.
- **Dependência:** [chowdsp_utils](https://github.com/Chowdhury-DSP/chowdsp_utils) commit `34db5bd`, via `FetchContent` no `CMakeLists.txt`, sem mudanças. Módulos usados: `chowdsp_dsp_utils`, `chowdsp_filters` e `chowdsp_dsp_data_structures` (GPL-3); `chowdsp_buffers`, `chowdsp_math`, `chowdsp_simd`, `chowdsp_data_structures` e `chowdsp_core` (BSD-3).
- **Uso:** bloco Spring (ADR-007).

## Mudanças

O `pch.h` desta pasta é nosso: substitui o `src/pch.h` do BYOD, que puxa o plugin inteiro, e inclui só o JUCE e os módulos do chowdsp que a mola usa. Ele também tem o `clearDelayLine` (item 2).

Nos arquivos copiados (marcadas com `patch (Timbrex)`):

1. `SpringReverb::resetStatePart(part)`, com `resetParts = 5`: zera o estado sem alocar, em partes (o estado pequeno e uma linha de reflexão por parte), para não zerar tudo num bloco só. O `reset()` herdado do `RebufferedProcessor` só zera os buffers de reblocagem, e o `prepare` aloca. `ReflectionNetwork` ganhou `resetDelay(i)`.
2. Os `reset()` de `SchroederAllpass` e `ReflectionNetwork` e o `resetStatePart()` usam `clearDelayLine` (em `pch.h`). O `reset()` do `chowdsp::DelayLine` chama `Buffer::clear()`, que não faz nada quando o buffer se acha limpo, e o `DelayLine` escreve por ponteiros guardados no `prepare`, sem marcar o buffer como sujo. Resultado: depois do `prepare`, o `reset()` nunca zerava as amostras, e a cauda voltava inteira ~0,2 s depois de um reset.
3. `ReflectionNetwork::reset()` zera também o filtro de prateleira (o `prepare` zerava; o `reset` não).
4. Atraso base da mola: `1000` amostras fixas viraram `1000 * fs / 24000`, as mesmas 1000 amostras de 48 kHz (24 kHz depois da redução por 2) em qualquer taxa. Antes o RT60 ia de 1,2 s a 22,05 kHz a 2,1 s a 192 kHz com o mesmo ajuste; a 48 kHz nada muda.
5. Memória: as linhas de reflexão eram dimensionadas na taxa cheia e com 2 canais, mas rodam a `fs / 2` e, no Timbrex, mono. Agora usam `fs / 2` e os canais do `prepare`: um quarto da memória (~3,5 MB a 192 kHz, contra 14 MB). Zerar tudo de uma vez levava de 600 a 1040 µs a 192 kHz (revisão do TBX-415); em partes, o pior bloco fica em ~50 µs.
6. `t60Seconds` e `feedbackGain` (e o feedback da `ReflectionNetwork`) em `double` / `exp(log×…)`: com `-ffast-math` o GCC no Linux aproximava o `pow` em float e o RT60 medido caía ~25% em relação ao Clang.

## Cuidados no uso (não são mudanças)

- O construtor e o `prepare` alocam.
- `setParams` com `shake` ligado reescreve um buffer (sem realocar, dentro da capacidade reservada no `prepare`). O Timbrex não usa o shake.
- O `chaos` usa um `juce::Random` interno, sem semente fixa: com `chaos` acima de 0 a saída não é determinística.
- A mola processa em blocos de 2 ms a metade da taxa (`RebufferedProcessor`): o wet chega ~2 ms atrasado e a banda vai até ~1/4 da taxa.
- Aceita estéreo (2 canais no registro SIMD); o Timbrex usa mono (soma L e R).
- No laço de áudio da audição (2026-12-17, bloco de 128, `setParams` a cada bloco) ela não alocou nada.
