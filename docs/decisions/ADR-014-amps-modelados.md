# ADR-014: Amps modelados do circuito (Dreamer e Vocare)

- Status: **accepted** em 2026-12-31, pelo usuário. Registra decisões que ele já tinha aprovado em 2026-12-22, 29 e 30; o código já existia.
- Tarefa: TBX-713 (amps modelados)
- Relaciona: ADR-004 (blocos e parâmetros), ADR-008 (orçamento de CPU), ADR-010 (cenas), ADR-013 (Albus, que segue esta solução)

## Contexto

O bloco Amp toca capturas NAM: o som de um amp com os knobs parados numa posição. O usuário quer amps com knobs que se comportem como os do original, e não tem os amps físicos.

## Opções consideradas

1. **Só capturas.** São poucos ajustes por pacote, e a licença raramente permite embutir. Não dá knobs de verdade.
2. **Captura com um EQ por cima.** A captura já tem a equalização do amp dentro: seria uma segunda, e não a do circuito.
3. **Rede neural condicionada nos knobs.** Exige o amp físico e centenas de gravações.
4. **"Caixa cinza"**, com blocos simples calibrados por captura. Era o plano de 2026-12-18. O modelo imitaria um exemplar e um microfone, e não o circuito.
5. **Circuito resolvido componente a componente (escolhida).** Os knobs e as interações saem do esquema, e o ngspice confere cada estágio.

## Decisão

### 1. Solução comum

- **Redes ligadas às válvulas** (`Source/dsp/TubeCircuit.h`): resistores, capacitores e transformador viram matrizes fixas (método K). A cada amostra, só as válvulas são resolvidas, por Newton, com limite de voltas.
- **A potência é uma rede só:** inversor, válvulas, transformador, alto-falante e realimentação, sem atraso no laço.
- **A fonte cede com o sinal forte**, como no original.
- **Taxa interna perto de 192 kHz** em qualquer host: 4× a 48 kHz, 2× a 96 kHz e direto a 192 kHz.
- **Sem dependência nova** e sem alocação na thread de áudio.

### 2. Como se valida

| Prova | O que ela diz |
|---|---|
| tensões de repouso contra as da folha | a leitura do esquema está certa |
| cada estágio contra o ngspice | o DSP resolve o circuito, com as mesmas equações de válvula |
| curvas dos fabricantes e amp medido em bancada | as válvulas se comportam como as reais |
| usuário tocando | decide |

A captura é só comparação. Se ela divergir, investiga-se o circuito; o modelo nunca é ajustado para imitá-la.

### 3. No app

- Cada amp é um **bloco próprio**. O bloco Amp, das capturas, não muda.
- Os knobs são os do original. O que é do Timbrex aparece separado no painel e com aviso na dica: o **Output**, nos dois, e a chave **Mode**, no Vocare.
- **Sem efeitos dentro:** reverb e tremolo são outros blocos. O que os componentes deles tiram do som direto continua no modelo.
- **Gabinete em bloco separado:** TBX-751 (Dreamer Cab) e TBX-753 (Vocare Cab). Isto substitui a decisão de 2026-12-18, de gabinete embutido.
- Todos os controles vão para preset, cenas e automação, sem mudar o formato do preset.

### 4. Dreamer

- **Circuito:** Fender Deluxe Reverb AB763, canal Vibrato, pela folha de fábrica, com retificadora GZ34.
- **Controles:** Volume, Treble, Bass e Output. O Middle do original é fixo.
- **Fora:** o canal Normal, que ficou na TBX-750 (Dreamer Normal), e a revisão AB868.

### 5. Vocare

- **Circuito:** Vox AC30/6 com Top Boost, JMI, por volta de 1964. É uma **reconstrução** de duas folhas (OS/065 de 1964 e OS/010 de 1965), porque não há folha de fábrica do Top Boost integrado.
- **Controles:** Volume, Treble, Bass, Cut, Output e Mode.
- **Mode (Bright ou Dark):** as folhas discordam sobre onde vai um capacitor de 100 pF do Volume, e o usuário quis as duas opções. O padrão é Bright.
- **Fora:** os canais Normal e Vib-Trem.

## Consequências

| | Dreamer | Vocare |
|---|---|---|
| Tensões contra as folhas | de −6 a +12 % | 10 das 13 a até 5 %; a pior, 16 % |
| Resposta contra o ngspice | 0,2 dB | 0,3 dB |
| Nota saturando a potência, contra o ngspice | −53 dB | −48 dB |
| CPU no callback do app, 48k/128, sinal forte (Apple M5) | 253 µs (9,5 %) | 265 µs (10 %) |
| Aliasing no máximo, a 1,23 / 2,21 / 3,31 kHz | −51 / −42 / −34 dB | −37 / −37 / −30 dB |

- **Latência, nos dois:** 6 amostras a 48 kHz, 4 a 96 e 0 a 192.
- **Um amp modelado custa mais que uma captura**, que gasta de 87 a 160 µs. A porcentagem do prazo não muda com a taxa, porque o circuito roda sempre perto de 192 kHz.
- **O Vocare foi comparado com um AC30 real medido em bancada** (Zollner), só na potência. O 3º harmônico fica a até 3 dB em 8 Ω e 5 dB em 16 Ω. O Dreamer não tem medida equivalente.
- **A solução serviu ao Albus** quase sem mudança no código comum, e é a base prevista para a TBX-746 (Brit 800) e a TBX-747 (Brit 2000).

**Limites aceitos:**

- Os transformadores são os de reposição, sem saturação do núcleo.
- Os alto-falantes foram medidos fora da caixa.
- A resistência da fonte é estimada ou calibrada, e não há zumbido da rede.
- No Dreamer, o grave perto de 80 Hz deve sair forte demais.
- Bater com o ngspice não prova que soa como um amp físico. Quem decidiu foi o usuário, tocando: Dreamer em 2026-12-29 e Vocare em 2026-12-30.

**Em aberto:** comparar o Dreamer com a captura de um Deluxe Reverb de verdade, e testar os dois numa DAW e no Windows.

## Plano de reversão

Cada amp é um bloco isolado. Antes de uma versão publicada, basta tirá-lo do catálogo. Depois, os presets que o usem abririam sem ele, com o aviso que já existe para bloco desconhecido.
