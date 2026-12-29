#!/usr/bin/env python3
"""Referências do ngspice para os amps modelados (TBX-713). Gera Tests/AmpSpice.h e cir/dreamer.cir (ver README.md).

    python3 Tests/spice/amps.py [--lib /caminho/libngspice.dylib] [--op]     # --op: só o ponto de repouso contra o esquema

O circuito foi escrito a partir da folha de fábrica do Fender Deluxe Reverb AB763, não do código do Timbrex. Nada aqui lê Source/.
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

if __name__ == "__main__":
    if "--op" in sys.argv:
        names = list(SCHEMATIC) + ["vd", "g7", "s7"]
        for n, x in zip(names, Ng(LIB).run(dreamer((.5, .5, .5), "dc 0"), ".op", names)):
            s = SCHEMATIC.get(n); print(f"{n:4s} {x[0]:8.2f}" + (f"   esquema {s}   {100 * (x[0] / s - 1):+.0f} %" if s else ""))
    else:
        main()
