#!/usr/bin/env python3
"""Referências do ngspice para os amps modelados (TBX-713). Gera Tests/AmpSpice.h, Tests/VocareSpice.h e os .cir de cir/ (ver README.md).

    python3 Tests/spice/amps.py [--lib /caminho/libngspice.dylib] [--op] [dreamer|vocare]     # --op: só o ponto de repouso contra o esquema
    python3 Tests/spice/amps.py --physical                                                      # a potência do Vocare contra um AC30 medido

Cada circuito foi escrito a partir das folhas de fábrica, não do código do Timbrex. Nada aqui lê Source/.
O que esta referência prova: que o DSP resolve o circuito como o ngspice, com as MESMAS equações de válvula. As equações em si são conferidas
contra as folhas da RCA (fit abaixo) e contra as tensões anotadas no esquema (+-20 %).

Fontes:
  esquema      https://www.thetubestore.com/lib/thetubestore/schematics/Fender/Fender-Deluxe-Reverb-AB763-Schematic.pdf
  12AX7A       RCA 10-60 (frank.pocnet.net/sheets/049/1/12AX7A.pdf); grade: Dempwolf e Zoelzer, DAFx-11, tabela 1, RSD-1 (medida)
  12AT7        RCA 3-54 (frank.pocnet.net/sheets/049/1/12AT7.pdf)
  6V6GTA       RCA 1-62 (frank.pocnet.net/sheets/049/6/6V6GTA.pdf), com as curvas de tela e de grade
  GZ34         Philips 1970 (frank.pocnet.net/sheets/010/g/GZ34.pdf); 125P23B: 220,4 ohm de ponta a ponta, medida de um dono (el34world.com/Forum/index.php?topic=30412.0)
  transformador de saída   Hammond 1750H, substituta direta da 125A1A (hammfg.com/files/parts/pdf/1750H.pdf): 6600:8, 428 e 0,41 ohm, 21,4 H, 13,54 mH
  alto-falante Jensen C12K-2, 8 ohm: curva de impedância medida pelo fabricante (jensentone.com/specification-sheet/481)

Vocare (Vox AC30 Top Boost, JMI 1964), uma reconstrução: não há folha de fábrica do Top Boost integrado.
  base         JMI OS/065, AC30/6 "Normal", issue 4 de 11-9-1964 (voxac30.org.uk/images/schematics/closeups/large_os_065.jpg): entrada, potência, inversor, Cut e fonte
  Top Boost    JMI OS/010, issue 3 de fev/1965 (voxac30.org.uk/images/schematics/thumbs3/top_boost_circuit.jpg). Entra cortando a ligação do Volume ao R9 (pontos A e B). A folha
               manda usá-la com o desenho A/026, o AC30/6 de fábrica irmão da OS/065.
  320 V        a OS/065 de 1964 já traz 320 V nas telas. A OS/010 só passou de 230 para 320 V no issue 3; o quadro dela diz que as tensões são do issue 2 (19-6-1963), mas as
               cópias conhecidas do issue 2 trazem 230 V (voxac30.org.uk/vox_ac30_top_boost_circuit.html). As duas concordam em 320 e 290 V, e é o que o modelo usa.
  outras folhas, só para conferir: VSL OS/013 (1969), E.M.E. (1968), VSL 1971, Dallas SC/V/1313 (1974)
  EL84         Mullard, fev/1961, páginas C1 a C5 (placa e tela a 250 e 300 V); Philips, jan/1969 (pontos nominais) (frank.pocnet.net/sheets/129/e/EL84.pdf e 010/e)
  transformador de saída   Hammond 1750V, substituta da original do AC30 (hammfg.com/files/parts/pdf/1750V.pdf): 4000:8, 2 x 70,3 e 0,72 ohm, 6,3 H a 1 V, fuga 5,14 mH
  alto-falante Celestion Blue 8 ohm, sem gabinete: impedância medida por Zollner (gitec-forum-eng.de, poteg-11-2, fig. 11.6). O AC30 usa dois de 16 ohm em paralelo.
  referência física   Zollner, "Physics of the Electric Guitar", 10.5 (gitec-forum-eng.de, poteg-10-05-12): um AC30 do início dos anos 60 medido em bancada
"""
import os, sys
import numpy as np
sys.argv[0] = os.path.abspath(sys.argv[0])
sys.path.insert(0, os.path.dirname(sys.argv[0]))
from drives import Ng, LIB, HERE, aud, R

# Triodo: Ip = G (ln(1 + exp(C (Vpk/mu + Vgk + V0))) / C)^g (1 - exp(-Vpk/6)) ; Ig = Gg (ln(1 + exp(Cg Vgk)) / Cg)^x. A forma é a de Dempwolf e Zoelzer, com o joelho
# perto de 0 V que a folha mostra na curva de grade zero. Ajustado às curvas da RCA: erro médio de 0,035 mA na 12AX7 (até 4 mA) e 0,66 mA na 12AT7 (até 14 mA).
TRIODES = {"ax7": (7.544e-4, 2.9087, 96.511, 1.751, 0.7117), "at7": (4.3014e-3, 1.5268, 58.282, 1.2, -0.19662)}
KNEE = 6.0
GRID = (6.177e-4, 9.901, 1.314)             # também na 12AT7: a folha dela não traz corrente de grade
# 6V6 (placa negativa, só no contragolpe do transformador: 10 mS, sem a grade): Ic = G (ln(1 + exp(C (Vg2/mu + Vgk))) / C)^g ; Ip = Ic (1 + lam Vp) 2/pi atan(Vp/k) ; Ig2 = Ic (a - b 2/pi atan(Vp/k2)) ; Ig1 = Gg Vgk^x
V6 = dict(G=5.8733e-4, C=0.19518, mu=9.1601, g=1.5921, k=14.798, lam=2.3812e-4, a=0.98619, b=0.94734, k2=7.7449)
GRID6 = (3.83e-4, 9.901, 1.14)              # 2,4 mA a +5 V e 8,4 mA a +15 V

def soft(x): return f"({x}>30 ? {x} : ln(1+exp(max(min({x},30),-60))))"
def triode_def(name):
    G, Cc, mu, g, v0 = TRIODES[name]; Gg, Cg, x = GRID
    return f""".subckt {name} p g k
Be e 0 V={soft(f'({Cc}*(v(p,k)/{mu}+v(g,k)+({v0})))')}
Bh h 0 V={soft(f'({Cg}*v(g,k))')}
Bk p k I=v(p,k)>0 ? {G}*pwr(max(v(e),1e-30)/{Cc},{g})*(1-exp(-max(v(p,k),0)/{KNEE})) : 0
Bg g k I={Gg}*pwr(max(v(h),1e-30)/{Cg},{x})
.ends
"""
def pentode_def():
    q = V6; Gg, Cg, x = GRID6
    return f""".subckt v6 p s g k
Be e 0 V={soft(f"({q['C']}*(v(s,k)/{q['mu']}+v(g,k)))")}
Bh h 0 V={soft(f'({Cg}*v(g,k))')}
Bp p k I=v(p,k)<0 ? 10m*v(p,k) : {q['G']}*pwr(max(v(e),1e-30)/{q['C']},{q['g']})*(1+{q['lam']}*v(p,k))*{2/np.pi}*atan(v(p,k)/{q['k']})
Bs s k I={q['G']}*pwr(max(v(e),1e-30)/{q['C']},{q['g']})*({q['a']}-{q['b']}*{2/np.pi}*atan(v(p,k)/{q['k2']}))
Bg g k I={Gg}*pwr(max(v(h),1e-30)/{Cg},{x})
.ends
"""

# tensões anotadas na folha (+-20 %); também o ponto de partida do ngspice
SCHEMATIC = {"va": 420, "vb": 415, "vc": 325, "p1": 170, "k1": 1.3, "p2": 170, "ka": 1.3, "p4": 180, "ke": 1.3, "pa": 170, "pb": 180, "k5": 77, "tl": 75.5, "p7": 415}

# impedância do C12K-2 ao ar livre (121 pontos, 20 Hz a 20 kHz, do gráfico do fabricante): Re + L1 + (L2 // R2) + ressonância; erro 0,43 dB rms
RE, L1, L2, R2, FSPK, QM, RM = 7.145, 0.5291e-3, 1.113e-3, 9.243, 75.33, 10.75, 174.7
N = np.sqrt(6600 / 8)

def dreamer(k, src, supply=True):
    """Fender Deluxe Reverb AB763, canal Vibrato, entrada 1. Reverb em 0 e tremolo desligado, mas com os componentes deles que carregam o som."""
    v, t, b = aud(k[0]), aud(k[1]), aud(k[2])
    w0 = 2 * np.pi * FSPK; cm = QM / (w0 * RM); lm = RM / (w0 * QM)
    ax_caps = lambda n, p, g, c: f"Cgp{n} {g} {p} 1.7p\nCgk{n} {g} {c} 1.6p\n"
    start = ".nodeset " + " ".join(f"v({n})={x}" for n, x in SCHEMATIC.items()) + " v(p8)=415 v(vd)=266 v(p3)=180 v(p2n)=175 v(g7)=-35 v(g8)=-35 v(s7)=415 v(s8)=415\n"
    return start + triode_def("ax7") + triode_def("at7") + pentode_def() + f"""Vin in 0 {src}
* entrada 1: 68k // 68k
Rin in g1 34k
X1 p1 g1 k1 ax7
{ax_caps(1, 'p1', 'g1', 'k1')}Rk1 k1 0 1500
Ck1 k1 0 25u
Rp1 vd p1 100k
C1 p1 t1 250p
R1 p1 s 100k
C2 s t3 0.1u
C3 s m 0.047u
Rta t1 tw {R((1 - t) * 250e3)}
Rtb tw t3 {R(t * 250e3)}
Rb t3 m {R(b * 250e3)}
Rm m 0 6800
Rva tw g2 {R((1 - v) * 1e6)}
Rvb g2 0 {R(v * 1e6)}
Cbr tw g2 47p
X2 p2 g2 ka ax7
{ax_caps(2, 'p2', 'g2', 'ka')}Rp2 vd p2 100k
Rka ka 0 820
Cka ka 0 25u
* segundo triodo do canal Normal, parado, no mesmo catodo
X2n p2n g2n ka ax7
Rg2n g2n 0 1
Rp2n vd p2n 100k
C4 p2 n1 0.02u
C5 n1 r1 500p
Rr1 r1 0 1meg
R5 n1 g4 3.3meg
C6 n1 g4 10p
R6 g4 0 220k
R7 g4 0 470k
X4 p4 g4 ke ax7
{ax_caps(4, 'p4', 'g4', 'ke')}Rp4 vd p4 100k
Rke ke 0 820
Cke ke 0 25u
* recuperador do reverb, parado, no mesmo catodo
X3 p3 g3 ke ax7
Rg3 g3 0 220k
Rp3 vd p3 100k
C7 p4 q 0.1u
Rint q 0 50k
R8 q x 220k
C8 p2n xn 0.047u
R9 xn x 220k
C9 x gp1 0.001u
X5 pa gp1 k5 at7
X6 pb gp2 k5 at7
Cgpa gp1 pa 1.5p
Cgka gp1 k5 2.2p
Cgpb gp2 pb 1.5p
Cgkb gp2 k5 2.2p
Rga gp1 tl 1meg
Rgb gp2 tl 1meg
Rkk k5 tl 470
Rtl tl fb 22k
C10 gp2 fb 0.1u
Rfa fb 0 47
Rfb out fb 820
Rpa vc pa 82k
Rpb vc pb 100k
C11 pa ga 0.1u
C12 pb gb 0.1u
Rba ga bias 220k
Rbb gb bias 220k
Vb bias 0 -35
Rsa ga g7 1500
Rsb gb g8 1500
X7 p7 s7 g7 0 v6
X8 p8 s8 g8 0 v6
Rs7 vb s7 470
Rs8 vb s8 470
* transformador: metades bem acopladas; e = tensão de placa a placa refletida
V7 a7 p7 0
V8 a8 p8 0
R17 va7 a7 214
R18 va8 a8 214
E7 va va7 e 0 0.5
E8 va8 va e 0 0.5
F7 0 e V7 0.5
F8 e 0 V8 0.5
Lm e 0 21.4
* capacitância do enrolamento: estimativa, a folha não traz
Cw e 0 100p
Ll e e2 13.54m
Rl e2 e3 {0.41 * N * N}
* a folha não marca a fase do secundário: é a que torna a realimentação negativa
E9 e3 e4 0 out {N}
Vl e4 0 0
F9 out 0 Vl {N}
Re out sp1 {RE}
Lv1 sp1 sp2 {L1}
Lv2 sp2 sp3 {L2}
Rv2 sp2 sp3 {R2}
Rm2 sp3 0 {RM}
Lm2 sp3 0 {lm}
Cm2 sp3 0 {cm}
""" + (   # lei da fonte: retificador simulado com 330 V, 110 ohm por lado e 17 V de queda na GZ34 a 225 mA; dá 369 V onde a folha da GZ34 mede 380 (2x 350 V, 250 mA)
"""* fonte: GZ34 + 125P23B, corrente média de carga contra a queda; capacitores e resistores do esquema; choke TR2 estimado (4 H, 125 ohm)
Bch 0 va I=7.69e-5*pwr(max(467-v(va),1e-6),1.66)
Ca va 0 32u
Lch va lc 4
Rch lc vb 125
Cb vb 0 16u
Ib vb 0 4.7m
Rcc vb vc 10k
Cc vc 0 16u
Rdd vc vd 10k
Cd vd 0 16u
* 1o triodo do canal Normal
Rp1n vd p1n 100k
X1n p1n 0 k1n ax7
Rk1n k1n 0 1500
Ck1n k1n 0 25u
""" if supply else "")


# EL84: Ic = G (ln(1 + exp(C (Vg2/mu + Vgk + Vp/muA))) / C)^g ; Ip = Ic K(Vp, k, n) ; Ig2 = Ic (a - b K(Vp, k2, n2)) ; K(v, k, n) = v / (v^n + k^n)^(1/n).
# A placa age pela mesma lei da grade, muA vezes mais fraca: nas folhas, gm x resistência interna dá ~415 em cinco pontos. Com a forma da 6V6 (patamar plano vezes um joelho) a
# resistência interna saía quase o dobro da publicada, e o 3o harmônico, 5 a 8 dB acima do de um AC30 medido (ver physical).
# Ajuste às curvas da Mullard (placa, tela, gm e resistência interna) e aos pontos da Philips: placa 4,8 mA rms (até 175 mA), tela 1,3 mA rms, gm a 0,4 mA/V. A grade é a da 6V6.
EL84 = dict(G=0.0086588, C=0.48186, mu=23.672, g=1.1942, muA=465.93, k=52.192, n=2.5667, a=0.50014, b=0.39589, k2=65.141, n2=2.1848)
def el84_def():
    q = EL84; Gg, Cg, x = GRID6
    ic = f"{q['G']}*pwr(max(v(e),1e-30)/{q['C']},{q['g']})"
    knee = lambda k, n: f"max(v(p,k),0)/pwr(pwr(max(v(p,k),1e-9),{n})+pwr({k},{n}),{1/n})"
    return f""".subckt el84 p s g k
Be e 0 V={soft(f"({q['C']}*(v(s,k)/{q['mu']}+v(g,k)+max(v(p,k),0)/{q['muA']}))")}
Bh h 0 V={soft(f'({Cg}*v(g,k))')}
Bp p k I=v(p,k)<0 ? 10m*v(p,k) : {ic}*{knee(q['k'], q['n'])}
Bs s k I={ic}*({q['a']}-{q['b']}*{knee(q['k2'], q['n2'])})
Bg g k I={Gg}*pwr(max(v(h),1e-30)/{Cg},{x})
.ends
"""

# Celestion Blue, 8 ohm, sem gabinete (Zollner, fig. 11.6): Re + L1 + (L2 // R2) + ressonância; erro 0,27 dB rms nos 25 pontos lidos do gráfico
BLUE = (6.3662, 0.33177e-3, 0.70034e-3, 8.0144, 86.518, 10.116, 100.68)
# fonte: GZ34 com 280-0-280 V e 16 uF (lei da corrente média como no Dreamer, em psu.py fora daqui); a resistência do enrolamento não está na folha:
# o pico efetivo (445 V) é o que dá 320 V nas telas, como a folha anota. É uma calibração: com os 280 V do enrolamento lidos como tensão sem carga (pico de 396 V), uma
# simulação do retificador dá só 270 a 316 V antes do choke. Os 280 V podem ser com carga (a folha diz "280 V 160 mA"), mas isso é hipótese.
VOC_PEAK, VOC_RK = 445.0, 50.0
VOC_SCHEMATIC = {"vb": 320, "vd": 290, "ve": 290, "p1": 170, "k1": 1.6, "pa": 180, "ka": 1.65, "kf": 180, "p5": 230, "p6": 230, "k5": 56.5, "tl": 55, "kk": 10}
def vocare(k, src, drive=None, dark=False):
    """Vox AC30/6 Top Boost, JMI 1964 (reconstrução: OS/065 + OS/010). Entrada Brilliant 1; canais Normal e Vib-Trem parados, mas com o que carregam."""
    v, t, b = aud(k[0]), aud(k[1]), aud(k[2]); rc = 250e3 * aud(1 - k[3]); N = np.sqrt(4000 / 8)
    caps = lambda n, p, g, c: f"Cgp{n} {g} {p} 1.7p\nCgk{n} {g} {c} 1.6p\n"
    Re, L1, L2, R2, f0, Q, Rm = BLUE; w0 = 2 * np.pi * f0
    start = ".nodeset " + " ".join(f"v({n})={x}" for n, x in {**VOC_SCHEMATIC, "va": 336, "vc": 290, "p7": 330, "p8": 330}.items()) + "\n"
    net = start + triode_def("ax7") + el84_def() + f"""Vin in 0 {src}
* entrada Brilliant 1: 68k // 68k
Rin in g1 34k
X1 p1 g1 k1 ax7
{caps(1, 'p1', 'g1', 'k1')}Rk1 k1 0 1500
Ck1 k1 0 25u
Rp1 vd p1 220k
* o triodo do canal Normal, parado, no mesmo catodo e na mesma fonte (V1 é dupla)
X1n p1n g1n k1 ax7
Rg1n g1n 0 1
Rp1n vd p1n 220k
* Volume Brilliant (VR2, 500k log). O 100 pF vai do cursor a uma ponta do pot, e as folhas discordam de qual; a chave Mode do bloco escolhe:
*   Bright: a do sinal (VSL OS/013, 1969; Dallas SC/V/1313, 1974)
*   Dark: a do terra (JMI OS/010, issue 3, 1965, a folha-base do Top Boost; E.M.E., 1968; VSL, 1971)
C3 p1 v 500p
Rva v g2 {R((1 - v) * 500e3)}
Rvb g2 0 {R(v * 500e3)}
Cbr g2 {'0' if dark else 'v'} 100p
* Top Boost: 12AX7 com 100k / 1,5k // 25 uF, seguidor de catodo de 56k, Treble 1M log e Bass 1M log
X2 pa g2 ka ax7
{caps(2, 'pa', 'g2', 'ka')}Rka ka 0 1500
Cka ka 0 25u
Rpa ve pa 100k
X3 ve pa kf ax7
{caps(3, 've', 'pa', 'kf')}Rkf kf 0 56k
C43 kf t1 50p
Rta t1 tw {R((1 - t) * 1e6)}
Rtb tw tb {R(t * 1e6)}
R78 kf j 100k
C44 j tb 0.022u
C45 j w 0.022u
R80 w 0 10k
Rba tb w {R(b * 1e6)}
Rbb w 0 {R((1 - b) * 1e6)}
* a saída do Top Boost entra no R9 (220k) da OS/065, contra o R7 (220k) do Volume do canal Normal; com o Normal em 0, esse lado fica no terra
R9 tw x 220k
R7 x 0 220k
C5 {'x' if drive is None else 'xd'} g5 0.047u
C7 g6 0 0.047u
* inversor de cauda longa, sem realimentação da saída
X5 p5 g5 k5 ax7
X6 p6 g6 k5 ax7
{caps(5, 'p5', 'g5', 'k5')}{caps(6, 'p6', 'g6', 'k5')}R8 g5 tl 1meg
R17 g6 tl 1meg
R16 k5 tl 1200
R15 tl 0 47k
R18 vc p5 100k
R19 vc p6 100k
C6 p5 ga 0.15u
C9 p6 gb 0.15u
R20 ga 0 220k
R21 gb 0 220k
* Cut (VR3, 250k log) com 4,7 nF entre as duas grades
Rcut ga cu {R(rc)}
C10 cu gb 0.0047u
"""
    for i, (g, p) in enumerate((("ga", "p7"), ("ga", "p7"), ("gb", "p8"), ("gb", "p8"))):
        net += f"Rs{i} {g} gg{i} 1500\nRsc{i} vb sc{i} 100\nXp{i} {p} sc{i} gg{i} kk el84\n"
    net += f"""* bias de catodo comum: 50 ohm // 250 uF (OS/065 issue 2, 14-6-1963: era 80)
Rkk kk 0 {VOC_RK}
Ckk kk 0 250u
* transformador: as metades bem acopladas, como no Dreamer
V7 a7 p7 0
V8 a8 p8 0
R17t va7 a7 70.3
R18t va8 a8 70.3
E7 va va7 e 0 0.5
E8 va8 va e 0 0.5
F7 0 e V7 0.5
F8 e 0 V8 0.5
* a indutância do primário só foi medida a 1 V (6,3 H); com a corrente de trabalho ela sobe: 30 H põe os graves onde Zollner mediu no amp físico
Lm e 0 30
Cw e 0 100p
Ll e e2 5.14m
Rl e2 e3 {0.36 * N * N}
E9 e3 e4 out 0 {N}
Vl e4 0 0
F9 0 out Vl {N}
* dois Celestion Blue de 16 ohm em paralelo = um de 8: a curva do Blue de 8 ohm
Re out sp1 {Re}
Lv1 sp1 sp2 {L1}
Lv2 sp2 sp3 {L2}
Rv2 sp2 sp3 {R2}
Rm2 sp3 0 {Rm}
Lm2 sp3 0 {Rm / (w0 * Q)}
Cm2 sp3 0 {Q / (w0 * Rm)}
* fonte: GZ34, C39 de 16 uF, choke de 15 H (o meio dos 10 a 20 H da OS/065) e 450 ohm (E.M.E. 1968), C40 nas telas; R11 ao inversor, R10 ao pré, R75 ao Top Boost
Bch 0 va I=1.026e-4*pwr(max({VOC_PEAK}-v(va),1e-6),1.62)
Ca va 0 16u
Lch va lc 15
Rch lc vb 450
Cb vb 0 16u
* o que fica ligado nas telas sem estar no circuito modelado: o canal Vib-Trem e o oscilador (estimativa, 4,8 mA)
Ib vb 0 4.8m
R11 vb vc 22k
Cc vc 0 8u
R10 vb vd 22k
Cd vd 0 8u
R75 vb ve 10k
Ce ve 0 32u
"""
    if drive: net += f"Vxd xd 0 {drive}\n"
    return net

FREQS = [40, 82, 100, 200, 400, 700, 1000, 2000, 3000, 5000, 8000, 12000]
STAGES = ["g2", "g4", "q", "g7", "out"]       # depois do Volume; grade do estágio extra; saída dele; grade de uma 6V6; alto-falante
AMPS, F0, NHARM = [0.02, 0.1, 0.4], 220.0, 20
SMALL = [(.5, .5, .5), (0.1, .5, .5), (.25, .5, .5), (1, .5, .5), (.5, 0, .5), (.5, 1, .5), (.5, .5, 0), (.5, .5, 1), (1, 1, 1), (.3, 0, 0)]
BIG = [(.3, .5, .5), (.5, .5, .5), (.75, .5, .5), (1, .5, .5), (.5, 1, .2), (.6, .3, 1)]
RATE = 48000.0                                # taxa em que as formas de onda são gravadas
OPTIONS = ".options reltol=1e-4 abstol=1e-10 vntol=1e-6 method=gear maxord=2\n"

def tran(ng, k, src, T, names=("out",), step=5e-6):
    v = ng.run(OPTIONS + dreamer(k, "dc 0 " + src), f".tran {step} {T} 0 {step}", ["time", *names])
    if v[0][-1] < 0.999 * T: raise RuntimeError(f"transiente parou em {v[0][-1]} com {k}")
    return v

def big(ng, k, a):
    periods, fs = 8, 192000.0
    T = 0.6 + periods / F0                    # a fonte e os catodos assentam em ~0,3 s
    t, v, vb = tran(ng, k, f"sin(0 {a} {F0})", T, ("out", "va"))
    n = int(round(fs / F0 * periods)); u = T - np.arange(n)[::-1] / fs; y = np.interp(u, t, v)
    h = [abs(2 / n * np.sum(y * np.exp(-2j * np.pi * F0 * q * u))) for q in range(1, NHARM + 1)]
    return h[0], h[1], h[2], float(np.sqrt(np.sum(np.square(h[1:]))) / h[0]), float(np.mean(np.interp(u, t, vb)))

# uma nota de 82,4 Hz com harmônicos e queda exponencial, do repouso: a fonte cede e volta, os acoplamentos carregam
PLUCK = " + ".join(f"{c}*sin({2 * np.pi * 82.4 * h}*time)" for h, c in ((1, .5), (2, .35), (3, .25), (5, .15), (8, .08)))
def pluck(ng, k, a, T=0.12):
    net = dreamer(k, "dc 0").replace("Vin in 0 dc 0", f"Bin in 0 V={a}*exp(-time/0.08)*({PLUCK})")
    t, v = ng.run(OPTIONS + net, f".tran 2.5u {T} 0 2.5u", ["time", "out"])
    if t[-1] < 0.999 * T: raise RuntimeError("transiente da nota parou")
    return np.interp(np.arange(int(T * RATE)) / RATE, t, v)

def main():
    ng = Ng(LIB)
    names = list(SCHEMATIC) + ["vd", "g7", "s7"]
    op = [x[0] for x in ng.run(dreamer((.5, .5, .5), "dc 0"), ".op", names)]
    small, bigs = [], []
    for k in SMALL:
        v = ng.run(dreamer(k, "dc 0 ac 1"), ".ac dec 60 20 20k", ["frequency", *STAGES])
        f = np.log(v[0].real)
        small.append("        { { %s }, { %s } }," % (", ".join("%.2ff" % x for x in k),
            ",\n            ".join("{ " + ", ".join("%.3f" % x for x in np.interp(np.log(FREQS), f, 20 * np.log10(np.abs(s) + 1e-15))) + " }" for s in v[1:])))
    for k in BIG:
        r = [big(ng, k, a) for a in AMPS]; print(k, r, flush=True)
        bigs.append("        { { %s }, { %s } }," % (", ".join("%.2ff" % x for x in k), ", ".join("{ %.5g, %.3g, %.3g, %.5f, %.1f }" % b for b in r)))
    notes = [((.4, .5, .5), 0.3), ((.8, .6, .4), 0.3)]
    waves = [pluck(ng, k, a) for k, a in notes]
    os.makedirs(os.path.join(HERE, "cir"), exist_ok=True)
    with open(os.path.join(HERE, "cir", "dreamer.cir"), "w") as f:
        f.write("* Dreamer (Fender Deluxe Reverb AB763, canal Vibrato), knobs em 0,5. Gerado por amps.py\n" + OPTIONS + dreamer((.5, .5, .5), f"dc 0 ac 1 sin(0 0.1 {F0})")
                + ".control\nop\nprint v(va) v(p1) v(pa) v(pb) v(k5) v(p7)\nac dec 60 20 20k\nplot vdb(out)\n.endc\n.end\n")
    row = lambda xs, n=16: ",\n        ".join(", ".join(xs[i:i + n]) for i in range(0, len(xs), n))
    with open(os.path.join(HERE, "..", "AmpSpice.h"), "w") as f:
        f.write("""#pragma once

// GERADO por Tests/spice/amps.py (ngspice 47). Não editar à mão: ver Tests/spice/README.md.
// Conformidade com a SIMULAÇÃO do esquema do Deluxe Reverb AB763, não com um amp físico.
namespace ampSpice
{
    struct Bias { const char* node; double spice, schematic; };   // V; schematic = anotada na folha (+-20 %%), 0 = sem anotação
    inline constexpr Bias bias[] { %s };
    constexpr double freqs[] { %s };   // Hz
    // nós: grade do 2o estágio (depois do Volume), grade do estágio extra, saída dele, grade de uma 6V6, alto-falante
    struct Small { float knobs[3]; double db[%d][%d]; };   // Volume, Treble, Bass; dB por volt na entrada
    inline constexpr Small small[] {
%s
    };
    constexpr double amps[] { %s };   // V de pico, seno de %g Hz
    constexpr double f0 = %g;
    constexpr int numHarmonics = %d;
    struct Level { double h1, h2, h3, thd, supply; };   // V no alto-falante (pico) e a fonte média (V)
    struct Big { float knobs[3]; Level level[%d]; };
    inline constexpr Big big[] {
%s
    };
    // nota de 82,4 Hz com queda exponencial, do repouso, a %g Hz (ver pluck em amps.py): %s
    constexpr double noteRate = %g;
    inline constexpr struct { float knobs[3]; float amp; } notes[] { %s };
    inline constexpr float wave[%d][%d] {
%s
    };
}
""" % (", ".join('{ "%s", %.2f, %g }' % (n, x, SCHEMATIC.get(n, 0)) for n, x in zip(names, op)), ", ".join(map(str, FREQS)), len(STAGES), len(FREQS), "\n".join(small),
       ", ".join(map(str, AMPS)), F0, F0, NHARM, len(AMPS), "\n".join(bigs), RATE, "0,5 0,35 0,25 0,15 0,08 nos harmônicos 1, 2, 3, 5 e 8", RATE,
       ", ".join("{ { %s }, %.2ff }" % (", ".join("%.2ff" % x for x in k), a) for k, a in notes), len(waves), len(waves[0]),
       ",\n".join("      { " + row([("%.4g" % x if "." in "%.4g" % x or "e" in "%.4g" % x else "%.4g.0" % x) + "f" for x in w]) + " }" for w in waves)))

def physical():
    """A potência do Vocare contra um AC30 do início dos anos 60 medido em bancada por Zollner (figs. 10.5.44 e 10.5.46). Só imprime.
    Independentes: a potência e o 3o harmônico (a válvula é ajustada às folhas dela; a medida só mostrou que a forma antiga estava errada) e os agudos com o Cut aberto. Não são: os
    graves (a indutância do transformador foi escolhida por eles) e o sentido do Cut."""
    ng = Ng(LIB); K = lambda cut: (.5, .5, .5, cut)
    def net(cut, src, load):
        s = vocare(K(cut), "dc 0", drive=src); i, j = s.index("Re out sp1"), s.index("* fonte: GZ34")
        return OPTIONS + s[:i] + f"Rload out 0 {load}\n" + s[j:]
    def k3(a, load):
        T = .5; t, o = ng.run(net(0, f"dc 0 sin(0 {a} 500)", load), f".tran 10u {T} {T - .05} 10u", ["time", "out"])
        u = T - np.arange(4096)[::-1] * (.02 / 4096); y = np.interp(u, t, o)
        h = [abs(2 / 4096 * np.sum(y * np.exp(-2j * np.pi * 500 * q * u))) for q in (1, 3)]
        return h[0] ** 2 / 2 / load, 20 * np.log10(h[1] / h[0])
    for load, table in ((8, {5.2: -44, 15: -36, 30: -26, 37: -20}), (16, {9: -39, 21: -24.5, 30: -15.5})):
        pts = np.array([k3(a, load) for a in (.05, .08, .12, .18, .27, .4, .6, .9, 1.3, 2)])
        print(f"3o harmônico, {load} ohm na saída de 8:", "; ".join(f"{p:g} W {np.interp(p, pts[:, 0], pts[:, 1]):.1f} dB (medido {m:g})" for p, m in table.items()), f"; máximo {k3(6, load)[0]:.0f} W")
    # |Z| da caixa 1960AX usada na medição, no tap de 16 ohm; aqui, metade na saída de 8
    Z = {50: 16.5, 100: 29, 125: 65, 160: 45, 200: 19, 400: 16, 1000: 21, 2000: 26, 5000: 39, 10000: 56}
    for cut, m in ((0, {50: 0, 100: 4.8, 125: 8.9, 160: 8.1, 200: 2.5, 1000: 2.3, 2000: 4.5, 5000: 8.3, 10000: 11}), (1, {400: -.9, 1000: -3.7, 2000: -7.2, 5000: -11.7, 10000: -14.4})):
        db = lambda f, c: 20 * np.log10(abs(ng.run(net(c, "dc 0 ac 1", Z[f] / 2), f".ac lin 1 {f} {f}", ["frequency", "out"])[1][0]))
        ref = db(400, 0); print("resposta, Cut", "fechado:" if cut else "aberto:", "; ".join(f"{f} Hz {db(f, cut) - ref:+.1f} ({v:+g})" for f, v in m.items()))

VSTAGES = ["g2", "kf", "x", "ga", "out"]      # depois do Volume; saída do Top Boost; antes do inversor; grade de um par de EL84; alto-falante
VSMALL = [(.5, .5, .5, .3), (.2, .5, .5, .3), (1, .5, .5, .3), (.5, 0, .5, .3), (.5, 1, .5, .3), (.5, .5, 0, .3), (.5, .5, 1, .3), (.5, .5, .5, 0), (.5, .5, .5, 1), (1, 1, 1, 0), (.3, 0, 0, .5)]
VBIG = [(.3, .5, .5, .3), (.5, .5, .5, .3), (.7, .5, .5, .3), (1, .5, .5, .3), (.5, 1, .2, 0), (.6, .3, 1, .6)]
VNAMES = list(VOC_SCHEMATIC) + ["va", "vc", "p7", "g5", "ga"]

VDARK = [(.5, .5, .5, .3), (.2, .5, .5, .3), (1, .5, .5, .3)]

def vocare_main():
    ng = Ng(LIB)
    op = [x[0] for x in ng.run(vocare((.5, .5, .5, .3), "dc 0"), ".op", VNAMES)]
    small, bigs = [], []
    for k, dark in [(k, False) for k in VSMALL] + [(k, True) for k in VDARK]:
        v = ng.run(vocare(k, "dc 0 ac 1", dark=dark), ".ac dec 60 20 20k", ["frequency", *VSTAGES])
        f = np.log(v[0].real)
        small.append("        { { %s }, { %s } }," % (", ".join("%.2ff" % x for x in (*k, dark)),
            ",\n            ".join("{ " + ", ".join("%.3f" % x for x in np.interp(np.log(FREQS), f, 20 * np.log10(np.abs(s) + 1e-15))) + " }" for s in v[1:])))
    for k in VBIG:
        r = []
        for a in AMPS:
            T = 0.6 + 8 / F0; fs = 192000.0
            t, o, vb = ng.run(OPTIONS + vocare(k, "dc 0 " + f"sin(0 {a} {F0})"), f".tran 5u {T} 0 5u", ["time", "out", "vb"])
            if t[-1] < 0.999 * T: raise RuntimeError(f"transiente parou com {k}")
            n = int(round(fs / F0 * 8)); u = T - np.arange(n)[::-1] / fs; y = np.interp(u, t, o)
            h = [abs(2 / n * np.sum(y * np.exp(-2j * np.pi * F0 * q * u))) for q in range(1, NHARM + 1)]
            r.append((h[0], h[1], h[2], float(np.sqrt(np.sum(np.square(h[1:]))) / h[0]), float(np.mean(np.interp(u, t, vb)))))
        print(k, r, flush=True)
        bigs.append("        { { %s }, { %s } }," % (", ".join("%.2ff" % x for x in k), ", ".join("{ %.5g, %.3g, %.3g, %.5f, %.1f }" % b for b in r)))
    notes = [((.4, .5, .5, .3), 0.3), ((.8, .6, .4, .2), 0.3)]
    waves = []
    for k, a in notes:
        net = vocare(k, "dc 0").replace("Vin in 0 dc 0", f"Bin in 0 V={a}*exp(-time/0.08)*({PLUCK})")
        t, o = ng.run(OPTIONS + net, ".tran 2.5u 0.12 0 2.5u", ["time", "out"])
        waves.append(np.interp(np.arange(int(0.12 * RATE)) / RATE, t, o))
    os.makedirs(os.path.join(HERE, "cir"), exist_ok=True)
    with open(os.path.join(HERE, "cir", "vocare.cir"), "w") as f:
        f.write("* Vocare (Vox AC30/6 Top Boost, JMI 1964, reconstrução OS/065 + OS/010), Volume, Treble e Bass em 0,5, Cut 0,3. Gerado por amps.py\n" + OPTIONS
                + vocare((.5, .5, .5, .3), f"dc 0 ac 1 sin(0 0.1 {F0})") + ".control\nop\nprint v(vb) v(p1) v(kf) v(p5) v(kk) v(p7)\nac dec 60 20 20k\nplot vdb(out)\n.endc\n.end\n")
    row = lambda xs, n=16: ",\n        ".join(", ".join(xs[i:i + n]) for i in range(0, len(xs), n))
    with open(os.path.join(HERE, "..", "VocareSpice.h"), "w") as f:
        f.write("""#pragma once

// GERADO por Tests/spice/amps.py (ngspice 47). Não editar à mão: ver Tests/spice/README.md.
// Conformidade com a SIMULAÇÃO da reconstrução do AC30/6 Top Boost (OS/065 + OS/010), não com um amp físico.
namespace vocareSpice
{
    struct Bias { const char* node; double spice, schematic; };   // V; schematic = anotada nas folhas, 0 = sem anotação
    inline constexpr Bias bias[] { %s };
    constexpr double freqs[] { %s };   // Hz
    // nós: grade do Top Boost (depois do Volume), saída do seguidor de catodo, antes do inversor, grade de um par de EL84, alto-falante
    struct Small { float knobs[5]; double db[%d][%d]; };   // Volume, Treble, Bass, Cut, Mode (0 = Bright, 1 = Dark); dB por volt na entrada
    inline constexpr Small small[] {
%s
    };
    constexpr double amps[] { %s };   // V de pico, seno de %g Hz
    constexpr double f0 = %g;
    constexpr int numHarmonics = %d;
    struct Level { double h1, h2, h3, thd, supply; };   // V no alto-falante (pico) e as telas (V)
    struct Big { float knobs[5]; Level level[%d]; };   // todos em Bright
    inline constexpr Big big[] {
%s
    };
    constexpr double noteRate = %g;
    inline constexpr struct { float knobs[5]; float amp; } notes[] { %s };
    inline constexpr float wave[%d][%d] {
%s
    };
}
""" % (", ".join('{ "%s", %.2f, %g }' % (n, x, VOC_SCHEMATIC.get(n, 0)) for n, x in zip(VNAMES, op)), ", ".join(map(str, FREQS)), len(VSTAGES), len(FREQS), "\n".join(small),
       ", ".join(map(str, AMPS)), F0, F0, NHARM, len(AMPS), "\n".join(bigs), RATE,
       ", ".join("{ { %s }, %.2ff }" % (", ".join("%.2ff" % x for x in k), a) for k, a in notes), len(waves), len(waves[0]),
       ",\n".join("      { " + row([("%.4g" % x if "." in "%.4g" % x or "e" in "%.4g" % x else "%.4g.0" % x) + "f" for x in w]) + " }" for w in waves)))

if __name__ == "__main__":
    if "--op" in sys.argv and "vocare" in sys.argv:
        for n, x in zip(VNAMES, Ng(LIB).run(vocare((.5, .5, .5, .3), "dc 0"), ".op", VNAMES)):
            s = VOC_SCHEMATIC.get(n); print(f"{n:4s} {x[0]:8.2f}" + (f"   esquema {s}   {100 * (x[0] / s - 1):+.0f} %" if s else ""))
    elif "--physical" in sys.argv:
        physical()
    elif "vocare" in sys.argv:
        vocare_main()
    elif "--op" in sys.argv:
        names = list(SCHEMATIC) + ["vd", "g7", "s7"]
        for n, x in zip(names, Ng(LIB).run(dreamer((.5, .5, .5), "dc 0"), ".op", names)):
            s = SCHEMATIC.get(n); print(f"{n:4s} {x[0]:8.2f}" + (f"   esquema {s}   {100 * (x[0] / s - 1):+.0f} %" if s else ""))
    elif "dreamer" in sys.argv:
        main()
    else:
        main()
        vocare_main()
