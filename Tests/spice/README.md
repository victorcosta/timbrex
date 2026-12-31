# Referências do ngspice para os drives

`drives.py` descreve o circuito de cada pedal de referência, roda o ngspice e grava `Tests/DriveSpice.h`. O teste `testSpiceReferences` (`Tests/EffectsTestsA.cpp`) compara o DSP com esses números.

**O que isto prova:** conformidade com a simulação do esquema. Não é fidelidade confirmada contra um pedal físico: nenhum drive foi comparado com um.

## Rodar

```bash
pip install numpy
brew install libngspice
python3 Tests/spice/drives.py                      # refaz Tests/DriveSpice.h e cir/
build/TimbrexEffectsTestsA_artefacts/Release/TimbrexEffectsTestsA --spice   # só estas comparações
```

Outro caminho da biblioteca: `--lib /caminho/libngspice.dylib` ou a variável `NGSPICE_LIB`. Os dados atuais são do ngspice 47.

`cir/` tem um netlist pronto por pedal e modo, com os knobs em 0,5, para abrir direto (`ngspice Tests/spice/cir/centauro0.cir`).

## O que cada ponto mede

- Resposta de pequeno sinal em 10 frequências, de 50 Hz a 8 kHz.
- Seno de 220 Hz a 0,05, 0,25 e 0,8 V de pico: nível, 2º harmônico e THD até 9,9 kHz.
- 123 combinações de knobs e modos.

## Pedais, revisões e fontes

| Bloco | Referência | Fontes | Variantes simuladas |
|---|---|---|---|
| Green Drive | Ibanez TS9 e TS808 | ElectroSmash; R.G. Keen (buffer de saída) | as duas |
| BB Drive | Marshall Bluesbreaker, caixa preta (4,7 k / 3,3 k) | General Guitar Gadgets = Aion Cerulean (V2) | única |
| Centauro | Klon Centaur / KTR | ElectroSmash = Aion Refractor = SPICE do ChowCentaur | única |
| ODC | Fulltone OCD v1.4 | Aion Titan = PCB Guitar Mania (V4) | HP e LP |
| Rato | Pro Co RAT | ElectroSmash; folhas do LM308 e do OP07 | Vintage e Modern |
| Yellow Distortion | Boss DS-1 pós-1994 | ElectroSmash; Yeh, Abel e Smith (DAFx-07) para o booster | só o Standard |
| Cruncher | Madbean Turnabout (Crunch Box / Angry Charlie) | Turnabout; Aion Crescent; ElectroSmash (Guv'nor) | 25W, 50W e 100W |
| Big Fuzz | Electro-Harmonix Big Muff | Kit Rae (72#2, Violet 1973 #4, V7C/V8) | as três |
| Boost | MXR Micro Amp | ElectroSmash | 0 a 26 dB |

Fora daqui: o **Yellow Custom** (DS-1W: um único traçado amador, sem referência independente).

## Limites comuns

- Op-amps genéricos (um polo, slew e corte seco); os trilhos a 9 V são estimativas.
- Diodos, MOSFETs e transistores por modelos simples. O 1N34A varia muito entre peças.
- Potenciômetros ideais: a curva A é a de 10 % no meio do curso.
- Saída sem a carga do que vem depois.

## Amps modelados (TBX-713)

`amps.py` faz o mesmo para os amps e grava `Tests/AmpSpice.h`, usado pelo `TimbrexAmpTests`. Leva uns 3 minutos.

```bash
python3 Tests/spice/amps.py --op     # só as tensões de repouso, contra as anotadas no esquema
python3 Tests/spice/amps.py          # refaz Tests/AmpSpice.h, Tests/VocareSpice.h e Tests/AlbusSpice.h e os .cir dos amps (ou só um: dreamer, vocare, albus)
python3 Tests/spice/amps.py --physical   # a potência do Vocare contra um AC30 medido por Zollner; só imprime
python3 Tests/spice/amps.py --6l6        # a 6L6GC do Albus contra o push-pull nominal da GE; só imprime
```

O Vocare é uma reconstrução de duas folhas (JMI OS/065 e OS/010), e a chave Mode dele escolhe entre duas ligações do capacitor de 100 pF do Volume, cada uma de um grupo de folhas: `vocare(..., dark=False)` é Bright, `dark=True` é Dark.

O Albus é engenharia reversa do Overdrive Special nº 124 (ADR-013), com os valores originais no lugar das mudanças de 2025 que a folha publicada traz.

O DSP e a simulação usam as mesmas equações de válvula: a comparação prova que o circuito foi resolvido certo. As equações são conferidas à parte, contra as folhas da RCA e contra as tensões do esquema. As fontes de cada peça estão no começo de `amps.py`.

## Regra ao mexer num pedal

Escreva o netlist a partir do esquema, nunca do código do Timbrex. A fórmula `linearResponse` de cada pedal não serve de referência: ela nasce da mesma leitura do esquema que o DSP, e foi assim que o Centauro, o BB Drive e o Cruncher antigo passaram nos testes com o circuito errado.
