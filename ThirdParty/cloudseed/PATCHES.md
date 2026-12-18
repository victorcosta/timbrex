# CloudSeedCore

- **Autor:** Valdemar Erlingsson / Ghost Note Audio. Licença MIT (`LICENSE`); a licença pede que o aviso de copyright acompanhe o código.
- **Origem:** `Parameters.*` e `DSP/` de [GhostNoteAudio/CloudSeedCore](https://github.com/GhostNoteAudio/CloudSeedCore), commit `deb21de`. Os presets (`Programs.h`) e o plugin (`PluginProcessor.cpp`) não entram.
- **Uso:** bloco Cloud (ADR-007).

## Mudanças (marcadas com `patch (Timbrex)`)

1. **Buffers no heap, pelo tamanho da taxa real.** `ModulatedDelay`, `ModulatedAllpass` e `MultitapDelay` tinham arrays fixos para 192 kHz, 64 MB por instância. Agora são `std::vector` alocados num `SetSamplerate` novo, que `DelayLine`, `AllpassDiffuser` e `ReverbChannel` chamam no `SetSamplerate` deles: 2 s nos atrasos e no multitap, como antes, e 110 ms nos all-pass (eram 100 ms; com a modulação o atraso passa um pouco dos 100 ms). Fica em ~16 MB a 48 kHz e ~64 MB a 192 kHz, e acima de 192 kHz não estoura mais.
2. **Sem alocar ao mudar parâmetros.** `RandomBuffer::Generate` ganhou uma versão que escreve no buffer de quem chama, com a mesma sequência. `ReverbChannel::UpdateLines` (roda a cada mudança de Decay e Mod), `AllpassDiffuser` e `MultitapDelay` usam essa versão com arrays fixos, em vez de `std::vector`.
3. **Portabilidade.** `std::sinf`, `std::sqrtf` e `std::expf` viraram `std::sin`, `std::sqrt` e `std::exp`, porque o libstdc++ anterior ao GCC 14 não tem as versões `f`. `Utils.h` inclui `<cmath>`, `<cstdio>`, `<cstdlib>` e `<cstring>`, define `BUFFER_SIZE` (128) e `MAX_STR_SIZE` (64), que vinham do projeto do plugin, e um `strcpy_s` fora do MSVC.
4. **Limpeza em partes.** `ReverbChannel::ClearBuffersPart` e `ReverbController::ClearBuffersPart` (30 partes: em cada canal, filtros e pré-delay, multitap, difusor inicial e uma por linha), para o Timbrex zerar os ~16 MB (64 MB a 192 kHz) na thread de áudio sem pico.

Verificação (2026-12-18): com o mesmo programa completo, a saída corrigida bate com a original dentro do arredondamento de `float` (diferença relativa de 1,5e-5 a 4,5e-5, de 44,1 a 192 kHz). No laço de áudio, mudando Decay, Mod, difusão e prateleiras, o original fez de 2.016 a 8.652 alocações e o corrigido fez 0.

## Cuidados no uso (não são mudanças)

- O construtor e o `SetSamplerate` alocam: construa o `ReverbController` no `prepare`.
- **Defina todos os parâmetros** (`SetParameter` de 0 a `Parameter::COUNT - 1`, como o plugin faz ao carregar um programa) antes de processar. Os valores começam em 0 *já escalados*, e não em `ScaleParam(0)`. Com `LateDiffuseDelay` em 0, o all-pass lê o buffer inteiro, então o atraso vira o tamanho do buffer e a cauda pode crescer.
- `ClearBuffers` zera ~16 MB de uma vez (1 a 2 ms a 48 kHz): na thread de áudio, use `ClearBuffersPart`.
- Os difusores ficam dentro do laço e alongam a volta, e o ganho por volta é calculado só pelo atraso da linha. Nos médios o RT60 quase não muda com a realimentação do difusor (o Timbrex compensa por tabela). Nos graves o atraso de grupo do all-pass chega a ~19x com realimentação 0,9, então, com difusão alta e sem prateleira de graves, a cauda grave dura bem mais que a dos médios.
- O `DelayLine` realimenta a linha com a saída do bloco anterior (`feedbackBuffer`), então o laço fica mais longo pelo tamanho do bloco de cada chamada. O Timbrex entrega fatias de até 64 amostras; com blocos de host de 16 ou 32, o RT60 fica igual (até 2%), mas um seno grave pode mudar de 0,8 a 1,2 dB. Com sinal de guitarra, o teste de nível nos blocos de 32 ficou dentro de ±1,5 dB.
- A 22,05 kHz o RT60 sai ~11% mais curto que a 48 kHz (a calibração é a 48 kHz).
- A fase dos LFOs vem de `std::rand()` nos construtores: para testes determinísticos, chame `std::srand` antes de construir.
