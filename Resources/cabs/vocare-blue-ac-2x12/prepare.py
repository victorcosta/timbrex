#!/usr/bin/env python3
"""Prepara os 22 IRs do Vocare Cab (TBX-753).

Uso:
    python3 -I prepare.py "/caminho/JV-Blue-AC-2x12-IRs/Impulse Responses (WAV)/48k"

Os originais ficam fora do Git. O script verifica nome e PCM, seleciona 11
captações em Regular e EQ, corta 500 ms para 4096 amostras (85 ms) e aplica
fade no último quarto. Taxa, profundidade, polaridade e início não mudam.
"""
import hashlib
import math
import struct
import sys
import wave
from pathlib import Path

SAMPLE_RATE = 48000
LENGTH = 4096
FADE = 1024
PCM_SHA256 = "a3aacf836bbad221e6c2a19fd10edbc3cc64199e934bbf7e8590d9c1947338f3"
SETUPS = [
    ("57", "Single Mic/Blue AC 2x12 57"),
    ("121", "Single Mic/Blue AC 2x12 121"),
    ("160", "Single Mic/Blue AC 2x12 160"),
    ("SR25", "Single Mic/Blue AC 2x12 SR25"),
    ("TF51", "Single Mic/Blue AC 2x12 TF51"),
    ("121+57", "Dual Mic/Blue AC 2x12 121+57"),
    ("121+SR25", "Dual Mic/Blue AC 2x12 121+SR25"),
    ("121+TF51", "Dual Mic/Blue AC 2x12 121+TF51"),
    ("160+57", "Dual Mic/Blue AC 2x12 160+57"),
    ("160+SR25", "Dual Mic/Blue AC 2x12 160+SR25"),
    ("160+TF51", "Dual Mic/Blue AC 2x12 160+TF51"),
]


def read(path):
    with wave.open(str(path), "rb") as wav:
        assert (wav.getnchannels(), wav.getsampwidth(), wav.getframerate(), wav.getnframes()) == (1, 3, SAMPLE_RATE, 24000), path
        pcm = wav.readframes(wav.getnframes())
    values = []
    for at in range(0, len(pcm), 3):
        value = pcm[at] | (pcm[at + 1] << 8) | (pcm[at + 2] << 16)
        values.append(value - (1 << 24) if value & 0x800000 else value)
    return values, pcm


def write(path, values):
    pcm = bytearray()
    for value in values:
        value = max(-(1 << 23), min((1 << 23) - 1, round(value)))
        pcm.extend((value & 255, (value >> 8) & 255, (value >> 16) & 255))
    with wave.open(str(path), "wb") as wav:
        wav.setnchannels(1)
        wav.setsampwidth(3)
        wav.setframerate(SAMPLE_RATE)
        wav.writeframes(pcm)


def main(source):
    here = Path(__file__).resolve().parent
    digest = hashlib.sha256()
    prepared = []
    for setup, stem in SETUPS:
        for eq in (False, True):
            path = source / "_EQ Versions" / f"{stem} EQ.wav" if eq else source / f"{stem}.wav"
            values, pcm = read(path)
            digest.update(path.name.encode())
            digest.update(b"\0")
            digest.update(pcm)
            short = values[:LENGTH]
            for i in range(FADE):
                short[LENGTH - FADE + i] *= 0.5 + 0.5 * math.cos(math.pi * i / (FADE - 1))
            prepared.append(short)
    assert digest.hexdigest() == PCM_SHA256, "os WAVs não são o conjunto conferido"
    for old in here.glob("vc*.wav"):
        old.unlink()
    for index, values in enumerate(prepared):
        write(here / f"vc{index:02}.wav", values)
    print(f"{len(prepared)} arquivos")


if __name__ == "__main__":
    assert len(sys.argv) == 2, "informe a pasta 48k"
    main(Path(sys.argv[1]))
