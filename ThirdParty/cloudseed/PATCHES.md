# CloudSeedCore

- **Autor:** Valdemar Erlingsson / Ghost Note Audio. Licença MIT (`LICENSE`); a licença pede que o aviso de copyright acompanhe o código.
- **Origem:** `Parameters.*` e `DSP/` de [GhostNoteAudio/CloudSeedCore](https://github.com/GhostNoteAudio/CloudSeedCore), commit `deb21de`. Os presets (`Programs.h`) e o plugin (`PluginProcessor.cpp`) não entram.
- **Uso:** bloco Cloud (ADR-007).

## Mudanças (marcadas com `patch (Timbrex)`)

1. **Buffers no heap, pelo tamanho da taxa real.** `ModulatedDelay`, `ModulatedAllpass` e `MultitapDelay` tinham arrays fixos para 192 kHz, 64 MB por instância. Agora são `std::vector` alocados num `SetSamplerate` novo, que `DelayLine`, `AllpassDiffuser` e `ReverbChannel` chamam no `SetSamplerate` deles: 2 s nos atrasos e no multitap, como antes, e 110 ms nos all-pass (eram 100 ms; com a modulação o atraso passa um pouco dos 100 ms). Fica em ~16 MB a 48 kHz e ~64 MB a 192 kHz, e acima de 192 kHz não estoura mais.
2. **Sem alocar ao mudar parâmetros.** `RandomBuffer::Generate` ganhou uma versão que escreve no buffer de quem chama, com a mesma sequência. `ReverbChannel::UpdateLines` (roda a cada mudança de Decay e Mod), `AllpassDiffuser` e `MultitapDelay` usam essa versão com arrays fixos, em vez de `std::vector`.
3. **Portabilidade.** `std::sinf`, `std::sqrtf` e `std::expf` viraram `std::sin`, `std::sqrt` e `std::exp`, porque o libstdc++ anterior ao GCC 14 não tem as versões `f`. `Utils.h` inclui `<cmath>`, `<cstdio>`, `<cstdlib>` e `<cstring>`, define `BUFFER_SIZE` (128) e `MAX_STR_SIZE` (64), que vinham do projeto do plugin, e um `strcpy_s` fora do MSVC.

Verificação (2026-12-18): com o mesmo programa completo, a saída corrigida bate com a original dentro do arredondamento de `float` (diferença relativa de 1,5e-5 a 4,5e-5, de 44,1 a 192 kHz). No laço de áudio, mudando Decay, Mod, difusão e prateleiras, o original fez de 2.016 a 8.652 alocações e o corrigido fez 0.

## Cuidados no uso (não são mudanças)

- O construtor e o `SetSamplerate` alocam: construa o `ReverbController` no `prepare`.
- **Defina todos os parâmetros** (`SetParameter` de 0 a `Parameter::COUNT - 1`, como o plugin faz ao carregar um programa) antes de processar. Os valores começam em 0 *já escalados*, e não em `ScaleParam(0)`. Com `LateDiffuseDelay` em 0, o all-pass lê o buffer inteiro, então o atraso vira o tamanho do buffer e a cauda pode crescer.
- `ClearBuffers` zera ~16 MB de uma vez (1 a 2 ms a 48 kHz): na thread de áudio, faça em partes.
- A fase dos LFOs vem de `std::rand()` nos construtores: para testes determinísticos, chame `std::srand` antes de construir.
