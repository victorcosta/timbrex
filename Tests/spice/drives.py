#!/usr/bin/env python3
"""Referências do ngspice para os drives. Gera Tests/DriveSpice.h e os .cir de Tests/spice/cir/ (ver README.md).

    pip install numpy;  brew install libngspice
    python3 Tests/spice/drives.py [--lib /caminho/libngspice.dylib]

Cada circuito foi escrito a partir do ESQUEMA citado, não do código do Timbrex: é o que dá valor à comparação. Nada aqui lê Source/.
Terra dos netlists = Vref do pedal (as fontes são ±4,5 V em torno dele), menos no Big Muff (0 a 9 V). Só valores de componentes (dados).
Limites comuns: op-amp genérico (um polo, slew, trilhos com grampo), diodos de Shockley, pots ideais, saída sem carga.
"""
import ctypes as C, os, sys
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
LIB = sys.argv[sys.argv.index("--lib") + 1] if "--lib" in sys.argv else os.environ.get("NGSPICE_LIB", "/opt/homebrew/lib/libngspice.dylib")
FREQS = [50, 100, 200, 400, 700, 1000, 2000, 3000, 5000, 8000]
AMPS = [0.05, 0.25, 0.8]      # V de pico, seno de 220 Hz
F0, NHARM = 220.0, 45         # harmônicos até 9,9 kHz


# ---------------------------------------------------------------- peças
def aud(x): return (81.0 ** x - 1.0) / 80.0            # pot A: 10 % no meio (a lei usada no Timbrex)
def R(x): return max(x, 1.0)                           # cursor nunca fecha em zero

def opamp(name, hi, lo, gbw, slew):
    c = 1e-3 / (2 * np.pi * gbw)
    im = slew * c
    return f""".subckt {name} p n o
B1 0 x I={im}*tanh(1m*(v(p)-v(n))/{im})
R1 x 0 1e8
C1 x 0 {c}
Vh h 0 {hi}
Vl l 0 {lo}
D1 x h dm
D2 l x dm
.model dm D(is=1e-12 n=0.02 rs=0.1)
Eo o 0 x 0 1
.ends
"""

SI = ".model dsi D(is=2.52n n=1.752)\n"                # 1N914 / 1N4148
GE = ".model dge D(is=300n n=1.3)\n"                   # 1N34A: estimativa (0,27 V a 1 mA); varia muito entre peças


# ---------------------------------------------------------------- circuitos
def green(k, mode, src):
    """Ibanez TS9 / TS808. ElectroSmash (tube-screamer-analysis); buffer de saída: R.G. Keen (808: 100 / 10 k; TS9: 470 / 100 k)."""
    d, t, l = k[:3]
    rb, rc = ((470, 100e3), (100, 10e3))[mode]
    return opamp("op", 3.5, -3.5, 3e6, 1.7e6) + SI + f"""Vin in 0 {src}
R1 in a0 1k
C1 a0 a 0.02u
R2 a 0 510k
Eb b 0 a 0 1
C2 b p 1u
R5 p 0 10k
X1 p m o op
R4 m z 4.7k
C3 z 0 0.047u
R6 m w 51k
RD w o {R(aud(d) * 5e5)}
C4 m o 51p
D1 m o dsi
D2 o m dsi
R7 o tp 1k
C5 tp 0 0.22u
R9 tp 0 10k
RTa tp tw {R(t * 2e4)}
RTb tw tn {R((1 - t) * 2e4)}
R8 tw tc 220
C6 tc 0 0.22u
X2 tp tn to op
Rf tn to 1k
C7 to l0 1u
R11 l0 l1 1k
RL1 l1 l2 {R((1 - l) * 1e5)}
RL2 l2 0 {R(l * 1e5)}
Eo e 0 l2 0 1
RB e e2 {rb}
C9 e2 out 10u
RC out 0 {rc}
"""

def bb(k, mode, src):
    """Marshall Bluesbreaker (caixa preta), valores 4,7 k / 3,3 k / 47 pF. General Guitar Gadgets (ggg_mbb_sc.pdf), igual ao Aion Cerulean modo V2."""
    g, t, v = k[:3]
    V = aud(v)
    return opamp("op", 3.5, -3.5, 3e6, 13e6) + SI + f"""Vin in 0 {src}
C1 in p 0.01u
R4 p 0 1meg
X1 p m o op
R2 m j 4.7k
R3 m k 3.3k
C2 k j 0.01u
C3 j 0 0.01u
C4 m o 47p
RG1 m o {R(g * 1e5)}
RG2 o c {R((1 - g) * 1e5)}
C6 c c2 0.1u
R8 c2 n 10k
X2 0 n q op
R10 n q 220k
R11 n d1 6.8k
D1 d1 e1 dsi
D2 e1 q dsi
D3 q e2 dsi
D4 e2 d1 dsi
R9 q s 1k
RT1 s tw {R((1 - t) * 25e3)}
RT2 tw tb {R(t * 25e3)}
C8 tb 0 0.01u
R12 tw x 6.8k
C9 x 0 0.01u
RV1 x y {R((1 - V) * 1e5)}
RV2 y 0 {R(V * 1e5)}
C10 y out 0.1u
R13 out 0 1.5meg
"""

def klon(k, mode, src):
    """Klon Centaur / KTR. ElectroSmash (klon-centaur-analysis) = Aion Refractor = SPICE do ChowCentaur (GainStage2.asc). Pots lineares."""
    g, t, o = k[:3]
    top, bot = R(g * 1e5), R((1 - g) * 1e5)
    return opamp("oa", 3.5, -3.5, 3e6, 13e6) + opamp("ob", 11.7, -13.1, 3e6, 13e6) + GE + f"""Vin in 0 {src}
R1 in a 10k
C1 a b 0.1u
R2 b 0 1meg
Xb b buf buf oa
C3 buf c 0.1u
R6 c p 10k
C5 c p 68n
RA1 p 0 {top}
RA2 0 r {bot}
R10 r q 2k
R11 q m 15k
C7 q m 82n
R12 m vo 422k
C8 m vo 390p
Xa p m vo oa
C9 vo d1 1u
R13 d1 d 1k
D1 d 0 dge
D2 0 d dge
C10 d x 1u
R16 x s 47k
R7 c e 1.5k
C16 e 0 1u
R19 e s 15k
R5 buf f 5.1k
C4 buf f 68n
R8 f 0 1.5k
C6 f f2 390n
R9 f2 0 1k
RB1 f w {top}
RB2 w 0 {bot}
R17 w s 27k
R18 w w2 12k
C12 w2 s 27n
C11 x x2 2.2n
R15 x2 w 22k
Xs 0 s so ob
R20 s so 392k
C13 s so 820p
R22 so tm 100k
R24 tm to 100k
R21 so t1 1.8k
RT1 t1 tw {R((1 - t) * 1e4)}
RT2 tw t2 {R(t * 1e4)}
R23 t2 to 4.7k
C14 tw tm 3.9n
Xt 0 tm to ob
C15 to o1 4.7u
R25 o1 o2 560
RO1 o2 out {R((1 - o) * 1e4)}
RO2 out 0 {R(o * 1e4)}
RL out 0 100k
"""

def ocd(k, mode, src):
    """Fulltone OCD v1.4. Aion Titan (tabela v1.1 a v1.7) = PCB Guitar Mania TOC (coluna V4): Drive 1 M A, 68 nF, 1 nF no clipe, 1N34A em série com um dos
    dois 2N7000, tone 47 nF + 10 k B + 1 k. Volume 500 k A: PCB Guitar Mania, Tone Start e Alberto Dessì (a Aion diz B). mode 0 = HP, 1 = LP."""
    d, t, v = k[:3]
    V = aud(v)
    return opamp("op", 3.5, -3.5, 4e6, 13e6) + GE + f""".model mn NMOS(level=1 vto=2.1 kp=0.1 is=1e-30)
* is=1e-30: o diodo do corpo é só o Db1 / Db2 (o NMOS do ngspice traz um próprio)
.model db D(is=1e-14 n=1)
Vin in 0 {src}
C1 in a 22n
R1 a p 10k
R2 p 0 470k
X1 p m o op
R4 m z 2.2k
C3 z 0 68n
R3 m w 18k
RD w o {R(aud(d) * 1e6)}
C2 m o 220p
R5 o c 10k
C4 c 0 1n
M1 c c 0 0 mn
Db1 0 c db
D3 c s dge
M2 0 0 s s mn
Db2 s 0 db
R6 c p2 10k
X2 p2 m2 o2 op
R8 m2 z2 39k
C6 z2 0 100n
R7 m2 o2 150k
C5 m2 o2 220p
C7 o2 y 1u
R9 y x 33k
{"R10 y x 22k" if mode == 0 else "* LP: R10 (22 k) aberto"}
C8 x t1 47n
RT t1 t2 {R(t * 1e4)}
R11 t2 0 1k
RV1 x out {R((1 - V) * 5e5)}
RV2 out 0 {R(V * 5e5)}
"""

def ds1(k, mode, src):
    """Boss DS-1 (pós-1994, "DS1-A"). ElectroSmash (boss-ds1-analysis). Q2 com BF = 200 (2SC2240: 200 a 700), que reproduz o booster medido por
    Yeh, Abel e Smith (DAFx-07: 36 dB, polo em 600 Hz) e o gráfico do ElectroSmash. Só o Standard: o DS-1W não tem referência independente."""
    d, t, l = k[:3]
    return opamp("op", 3.0, -4.4, 0.6e6, 0.5e6) + SI + f""".model qn NPN(is=1e-14 bf=200 br=3)
Vcc vcc 0 4.5
Vee vee 0 -4.5
Vin in 0 {src}
R1 in a0 1k
C1 a0 a 47n
R2 a 0 470k
Q1 vcc a e1 qn
R3 e1 vee 10k
C2 e1 b1 0.47u
R4 b1 0 100k
C3 b1 b 47n
R5 b vee 100k
R7 b c 470k
C4 b c 250p
R8 vcc c 10k
Q2 c b e qn
R9 e vee 22
C5 c g 68n
R10 g 0 100k
R39 g g2 47k
D8 vee g2 dsi
Xb g2 h h op
X1 h m o op
R11 m w 100k
C7 w o 100p
RD1 w o {R(d * 1e5)}
RD2 w k {R((1 - d) * 1e5)}
R13 k k2 4.7k
C8 k2 0 0.47u
R14 o n1 2.2k
C9 n1 n 0.47u
D4 n 0 dsi
D5 0 n dsi
C10 n 0 10n
C11 n x1 22n
R15 x1 pp 2.2k
R17 pp 0 6.8k
R16 n tt 6.8k
C12 tt 0 0.1u
RT1 tt tw {R(t * 2e4)}
RT2 tw pp {R((1 - t) * 2e4)}
RL1 tw lw {R((1 - l) * 1e5)}
RL2 lw 0 {R(l * 1e5)}
R18 lw r 10k
R19 r 0 1meg
C13 r r2 47n
R20 r2 0 1meg
Q3 vcc r2 e3 qn
R21 e3 vee 10k
R22 e3 e4 1k
C14 e4 out 1u
R23 out 0 100k
"""

def rat(k, mode, src):
    """Pro Co RAT. ElectroSmash (proco-rat). mode 0 = LM308 (GBW 1 MHz, 0,25 V/us), 1 = OP07 (0,6 MHz, 0,3 V/us): as folhas de dados, trilhos estimados."""
    d, f, v = k[:3]
    V = aud(v)
    return (opamp("op", 3.5, -3.5, 1e6, 0.25e6), opamp("op", 2.5, -2.5, 0.6e6, 0.3e6))[mode] + SI + f"""Vin in 0 {src}
C1 in a 22n
R2 a 0 1meg
R3 a p 1k
C2 p 0 1n
X1 p m o op
R4 m z1 47
C5 z1 0 2.2u
R5 m z2 560
C6 z2 0 4.7u
RD m o {R(aud(d) * 1e5)}
C4 m o 100p
C7 o n1 4.7u
R6 n1 n 1k
D1 n 0 dsi
D2 0 n dsi
RF n f1 {R(aud(f) * 1e5)}
R7 f1 y 1.5k
C8 y 0 3.3n
C9 y gt 22n
R8 gt 0 1meg
Vdd vd 0 4.5
Vss vs 0 -4.5
J1 vd gt s jn
.model jn NJF(vto=-3.5 beta=0.75m lambda=10m)
R9 s vs 10k
C10 s vv 1u
RV1 vv out {R((1 - V) * 1e5)}
RV2 out 0 {R(V * 1e5)}
"""

def cruncher(k, mode, src):
    """Madbean Turnabout (Crunch Box / JHS Angry Charlie), conferido no Aion Crescent: o pot de Drive vai do "-" do 1º op-amp (pino 1, com 1 k) ao C5 (pino 3) e o
    cursor é a saída do 1º op-amp, então ele muda os DOIS estágios. NÃO é o JHS AT, que não tem esquema público. Atribuído ao AT: C7 = 2,2 uF (o Turnabout tem
    1 uF) e mode 0/1/2 = 25 W BAT41, 50 W LED, 100 W sem diodos. Escolha: Volume A (o esquema marca B)."""
    g, e, v, a = k
    V = aud(v)
    diode = ("D1 d 0 dc\nD2 0 d dc\n.model dc D(is=0.4n n=1.05)", "D1 d 0 dc\nD2 0 d dc\n.model dc D(is=5.2e-18 n=2)", "* sem diodos")[mode]
    return opamp("op", 2.85, -2.85, 15e6, 7e6) + f"""Vin in 0 {src}
C1 in i1 22n
R2 i1 p 1k
R3 p 0 1meg
C2 p 0 1n
X1 p m o op
R5 m z 1k
C4 z 0 220n
R4 m w 1k
RG1 w o {R(g * 1e5)}
RG2 o c {R((1 - g) * 1e5)}
C3 m o 100p
C5 c c2 100n
R6 c2 n 10k
X2 0 n q op
R7 n q 1meg
C6 n q 100p
C7 q q2 2.2u
R8 q2 d 470
{diode}
RE d t {R(1e4 * aud(1 - e))}
C8 t 0 22n
RA1 t h {R((1 - a) * 25e3)}
RA2 h h2 {R(a * 25e3)}
C9 h2 0 22n
RV1 h out {R((1 - V) * 1e5)}
RV2 out 0 {R(V * 1e5)}
"""

# Kit Rae (bigmuffpage.com): V1 Triangle 72#2, V2 Violet 1st version 1973 #4, V7C/V8 Bubble Font. Transistor e diodo iguais nas três: aproximação.
_MUFF = [dict(R2=33e3, R14=82e3, R9=390e3, C10=560e-12, R13=22e3, R22=82, R23=820, R19=8.2e3, R20=82e3, R17=390e3, C12=560e-12, C6=50e-9, R18=12e3, R21=150,
              R12=8.2e3, R16=82e3, R15=390e3, C11=560e-12, C7=50e-9, R11=22e3, R10=82, C9=4e-9, R5=39e3, R8=39e3, R7=390e3, R6=12e3),
         dict(R2=33e3, R14=100e3, R9=470e3, C10=470e-12, R13=12e3, R22=100, R23=560, R19=8.2e3, R20=100e3, R17=470e3, C12=470e-12, C6=100e-9, R18=12e3, R21=100,
              R12=8.2e3, R16=100e3, R15=470e3, C11=470e-12, C7=100e-9, R11=12e3, R10=100, C9=4e-9, R5=33e3, R8=33e3, R7=470e3, R6=12e3),
         dict(R2=39e3, R14=100e3, R9=470e3, C10=470e-12, R13=12e3, R22=390, R23=1e3, R19=10e3, R20=100e3, R17=470e3, C12=470e-12, C6=47e-9, R18=12e3, R21=390,
              R12=10e3, R16=100e3, R15=470e3, C11=470e-12, C7=47e-9, R11=12e3, R10=390, C9=3.9e-9, R5=22e3, R8=20e3, R7=470e3, R6=10e3)]

def muff(k, mode, src):
    """Electro-Harmonix Big Muff Pi. Kit Rae (bigmuffpage.com). mode 0 = Triangle, 1 = Ram's Head, 2 = Russian. Pots lineares."""
    s, t, v = k[:3]
    p = _MUFF[mode]
    pot = lambda x: x * 1e5 + 1
    def stage(n, b, c, e, rb, rf, cf, rc, re, cd=None):
        out = f"R{n}b {b} 0 {rb}\nR{n}f {c} {b} {rf}\nC{n}f {c} {b} {cf}\nR{n}c vcc {c} {rc}\nR{n}e {e} 0 {re}\nQ{n} {c} {b} {e} qn\n"
        return out + (f"C{n}d {b} d{n} {cd}\nD{n}a d{n} {c} dsi\nD{n}b {c} d{n} dsi\n" if cd else "")
    return SI + f""".model qn NPN(is=4.679e-14 nf=1.01 nr=1.019 bf=458.7 br=11.57)
Vcc vcc 0 9
Vin in 0 {src}
R2 in n1 {p['R2']}
C1 n1 b4 0.1u
""" + stage(4, "b4", "c4", "e4", p["R14"], p["R9"], p["C10"], p["R13"], p["R22"]) + f"""C4 c4 s3 0.1u
RSa s3 s2 {pot(1 - s)}
RSb s2 0 {pot(s) + p['R23']}
C5 s2 n5 0.1u
R19 n5 b3 {p['R19']}
""" + stage(3, "b3", "c3", "e3", p["R20"], p["R17"], p["C12"], p["R18"], p["R21"], p["C6"]) + f"""C13 c3 n13 0.1u
R12 n13 b2 {p['R12']}
""" + stage(2, "b2", "c2", "e2", p["R16"], p["R15"], p["C11"], p["R11"], p["R10"], p["C7"]) + f"""C9 c2 t3 {p['C9']}
R5 t3 0 {p['R5']}
R8 c2 t1 {p['R8']}
C8 t1 0 0.01u
RTa t3 t2 {pot(1 - t)}
RTb t2 t1 {pot(t)}
C3 t2 b1 0.1u
R7 vcc b1 {p['R7']}
R3 b1 0 100k
R6 vcc c1 {p['R6']}
R4 e1 0 2.7k
Q1 c1 b1 e1 qn
C2 c1 v3 0.1u
RVa v3 out {pot(1 - v)}
RVb out 0 {pot(v)}
RL out 0 1meg
"""

def boost(k, mode, src):
    """MXR Micro Amp. ElectroSmash (mxr-microamp), TL061. O knob é o ganho em dB; R5 (o pot) sai da fórmula do ganho."""
    r5 = max(0.0, 56e3 / (10 ** (k[0] / 20) * 1.047 - 1) - 2.7e3)
    return opamp("op", 3.0, -3.0, 1e6, 3.5e6) + f"""Vin in 0 {src}
C1 in p 0.1u
R2 p 0 10meg
X1 p m o op
R4 m o 56k
C2 m o 47p
R5 m a {r5 + 2.7e3}
C3 a 0 4.7u
C5 o q 15u
R9 q out 470
R10 out 0 10k
"""


# ---------------------------------------------------------------- o que é comparado: (pedal, circuito, modos, posições dos knobs)
CASES = [
    ("green", green, (0, 1), [(0, .5, 1), (.5, .5, 1), (1, .5, 1), (.5, .1, 1), (.5, .9, 1), (.5, .5, .5)]),
    ("bb", bb, (0,), [(0, .5, 1), (.25, .5, 1), (.5, .5, 1), (1, .5, 1), (.5, 0, 1), (.5, .25, 1), (.5, .75, 1), (.5, 1, 1), (.5, .5, .5)]),
    ("centauro", klon, (0,), [(0, .5, 1), (.25, .5, 1), (.5, .5, 1), (.75, .5, 1), (1, .5, 1), (0, 0, 1), (0, 1, 1), (.5, 0, 1), (.5, 1, 1), (1, 0, 1), (1, 1, 1), (.5, .5, .5), (.5, .5, .25)]),
    ("odc", ocd, (0, 1), [(0, .5, 1), (.25, .5, 1), (.5, .5, 1), (.75, .5, 1), (1, .5, 1), (.5, 0, 1), (.5, .25, 1), (.5, 1, 1), (.5, .5, .5)]),
    ("rato", rat, (0, 1), [(0, .5, 1), (.5, .5, 1), (1, .5, 1), (.5, 0, 1), (.5, 1, 1), (.5, .5, .5)]),
    ("yellow", ds1, (0,), [(0, .5, 1), (.25, .5, 1), (.5, .5, 1), (.75, .5, 1), (1, .5, 1), (.5, 0, 1), (.5, 1, 1), (.5, .5, .5)]),
    ("cruncher", cruncher, (0, 1, 2), [(0, .5, 1, .5), (.25, .5, 1, .5), (.5, .5, 1, .5), (.75, .5, 1, .5), (1, .5, 1, .5), (.5, 0, 1, 0), (.5, 1, 1, 1), (.5, .5, .5, .5)]),
    ("bigfuzz", muff, (0, 1, 2), [(.5, .5, 1), (1, .5, 1), (.5, 0, 1), (.5, 1, 1), (.5, .5, .5)]),
    ("boost", boost, (0,), [(0,), (6,), (13,), (20,), (26,)]),
]


# ---------------------------------------------------------------- ngspice (libngspice por ctypes)
class _Vec(C.Structure):
    _fields_ = [("name", C.c_char_p), ("type", C.c_int), ("flags", C.c_short), ("re", C.POINTER(C.c_double)), ("im", C.POINTER(C.c_double)), ("n", C.c_int)]

class Ng:
    def __init__(self, path):
        self.l, self.log = C.CDLL(path), []
        self.l.ngGet_Vec_Info.restype, self.l.ngGet_Vec_Info.argtypes = C.POINTER(_Vec), [C.c_char_p]
        text, ends = C.CFUNCTYPE(C.c_int, C.c_char_p, C.c_int, C.c_void_p), C.CFUNCTYPE(C.c_int, C.c_int, C.c_bool, C.c_bool, C.c_int, C.c_void_p)
        self.keep = [text(lambda s, i, p: (self.log.append(s.decode(errors="replace")), 0)[1]), text(lambda s, i, p: 0), ends(lambda *a: 0)]
        self.l.ngSpice_Init(*self.keep, None, None, None, None)

    def vec(self, name):
        p = self.l.ngGet_Vec_Info(name.encode())
        if not p: raise RuntimeError(f"sem o vetor {name}:\n" + "\n".join(self.log[-20:]))
        v = p.contents
        if v.im and not v.re:
            a = np.ctypeslib.as_array(v.im, (2 * v.n,)).copy()
            return a[0::2] + 1j * a[1::2]
        return np.ctypeslib.as_array(v.re, (v.n,)).copy()

    def run(self, net, analysis, names):
        self.log.clear()
        for c in ("destroy all", "remcirc"): self.l.ngSpice_Command(c.encode())
        lines = ["* timbrex"] + net.strip().splitlines() + [analysis, ".end"]
        if self.l.ngSpice_Circ((C.c_char_p * (len(lines) + 1))(*[x.encode() for x in lines], None)) != 0: raise RuntimeError("\n".join(self.log[-20:]))
        self.l.ngSpice_Command(b"run")
        return [self.vec(n) for n in names]

OPTIONS = ".options reltol=1e-4 abstol=1e-13 vntol=1e-7 method=gear maxord=2\n"

def small_signal(ng, net):
    f, v = ng.run(net("dc 0 ac 1"), ".ac dec 60 40 10k", ["frequency", "out"])
    return np.interp(np.log(FREQS), np.log(f.real), 20 * np.log10(np.abs(v) + 1e-15))

def big_signal(ng, net, amp, settle):
    fs, periods = 192000.0, 4
    T = settle + periods / F0
    t, v = ng.run(OPTIONS + net(f"dc 0 ac 1 sin(0 {amp} {F0})"), f".tran {1 / fs} {T} 0 {1 / fs}", ["time", "out"])
    if t[-1] < 0.999 * T: raise RuntimeError(f"transiente parou em {t[-1]}")
    n = int(round(fs / F0 * periods))
    tu = T - np.arange(n)[::-1] / fs
    y = np.interp(tu, t, v)
    h = [abs(2.0 / n * np.sum(y * np.exp(-2j * np.pi * F0 * k * tu))) for k in range(1, NHARM + 1)]
    return h[0], h[1], h[2], float(np.sqrt(np.sum(np.square(h[1:]))) / h[0])

def main():
    ng = Ng(LIB)
    rows = []
    os.makedirs(os.path.join(HERE, "cir"), exist_ok=True)
    for name, circuit, modes, knobs in CASES:
        for mode in modes:
            with open(os.path.join(HERE, "cir", f"{name}{mode}.cir"), "w") as f:   # para abrir no ngspice: knobs em 0,5 (Boost: 20 dB)
                mid = (20,) if name == "boost" else (.5, .5, .5, .5)
                f.write(f"* {name}, modo {mode}, knobs {mid}. Gerado por drives.py\n" + "".join(f"* {x.strip()}\n" for x in circuit.__doc__.splitlines()) + OPTIONS
                        + circuit(mid, mode, f"dc 0 ac 1 sin(0 0.25 {F0})") + ".control\nac dec 60 20 20k\nplot vdb(out)\ntran 5u 0.15\nplot v(in) v(out) xlimit 0.13 0.15\n.endc\n.end\n")
            for k in knobs:
                net = lambda src: circuit(k, mode, src)
                ss = small_signal(ng, net)
                big = [big_signal(ng, net, a, 1.0 if name == "bigfuzz" else 0.3) for a in AMPS]
                kk = list(k) + [0] * (4 - len(k))
                rows.append("        { \"%s\", %d, { %s }, { %s },\n          { %s } }," % (
                    name, mode, ", ".join("%gf" % x if "." in "%g" % x else "%g.0f" % x for x in kk), ", ".join("%.2f" % x for x in ss),
                    ", ".join("{ %.3e, %.2e, %.2e, %.4f }" % b for b in big)))
            print(name, mode, len(knobs), flush=True)
    with open(os.path.join(HERE, "..", "DriveSpice.h"), "w") as f:
        f.write("""#pragma once

// GERADO por Tests/spice/drives.py (ngspice 47). Não editar à mão: ver Tests/spice/README.md.
// Conformidade com a SIMULAÇÃO do esquema, não com um pedal físico.
namespace driveSpice
{
    constexpr double freqs[] { %s };   // Hz
    constexpr double amps[] { %s };   // V de pico, seno de %g Hz
    constexpr double f0 = %g;
    constexpr int numHarmonics = %d;
    struct Big { double h1, h2, h3, thd; };   // V de pico na saída (1º, 2º e 3º harmônicos); thd = raiz da soma dos harmônicos 2 em diante / h1
    struct Point { const char* pedal; int mode; float knobs[4]; double ssDb[%d]; Big big[%d]; };
    inline constexpr Point points[] {
%s
    };
}
""" % (", ".join("%g" % x for x in FREQS), ", ".join("%g" % x for x in AMPS), F0, F0, NHARM, len(FREQS), len(AMPS), "\n".join(rows)))

if __name__ == "__main__":
    main()
