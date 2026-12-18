# Spring Reverb do BYOD

- **Autor:** Jatin Chowdhury / ChowDSP. Licença GPL-3 (`LICENSE`).
- **Origem:** `src/processors/other/spring_reverb/` (`SpringReverb.h`, `SpringReverb.cpp`, `ReflectionNetwork.h`, `SchroederAllpass.h`) de [Chowdhury-DSP/BYOD](https://github.com/Chowdhury-DSP/BYOD), commit `1cf22b6`. O processador do BYOD (`SpringReverbProcessor.*`), com os parâmetros e a interface dele, não entra.
- **Dependência:** [chowdsp_utils](https://github.com/Chowdhury-DSP/chowdsp_utils) commit `34db5bd`, via `FetchContent` no `CMakeLists.txt`, sem mudanças. Módulos usados: `chowdsp_dsp_utils`, `chowdsp_filters` e `chowdsp_dsp_data_structures` (GPL-3); `chowdsp_buffers`, `chowdsp_math`, `chowdsp_simd`, `chowdsp_data_structures` e `chowdsp_core` (BSD-3).
- **Uso:** bloco Spring (ADR-007).

## Mudanças

Nenhuma nos 4 arquivos copiados. O `pch.h` desta pasta é nosso: substitui o `src/pch.h` do BYOD, que puxa o plugin inteiro, e inclui só o JUCE e os módulos do chowdsp que a mola usa.

## Cuidados no uso (não são mudanças)

- O construtor e o `prepare` alocam.
- `setParams` com `shake` ligado reescreve um buffer (sem realocar, dentro da capacidade reservada no `prepare`). O Timbrex não usa o shake.
- O `chaos` usa um `juce::Random` interno, sem semente fixa: com `chaos` acima de 0 a saída não é determinística.
- A mola processa em blocos de 2 ms a metade da taxa (`RebufferedProcessor`): o wet chega ~2 ms atrasado e a banda vai até ~1/4 da taxa.
- No laço de áudio da audição (2026-12-17, bloco de 128, `setParams` a cada bloco) ela não alocou nada.
