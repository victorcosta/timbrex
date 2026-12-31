#!/usr/bin/env python3
"""Prepara os 4 IRs do Albus Cab (TBX-754). Precisa do numpy.

Uso:
    python3 prepare.py "/caminho/tl806-1960b-zach-weeks"

Os originais (96 kHz, 24 bits, mono; CC BY-SA 4.0, ver LICENSE.md) ficam fora do Git. O script confere o PCM, passa a 48 kHz, aplica o corte de agudos que o
autor recomenda para cada IR (12 dB/oitava), iguala o volume percebido, corta em 4096 amostras (85 ms) e aplica fade no último quarto. A polaridade e o começo não mudam.
"""
import hashlib
import sys
import wave
from pathlib import Path

import numpy as np

LENGTH, FADE, FFT = 4096, 1024, 1 << 18
PCM_SHA256 = "76c9fe8ee4c39e108e33f37838bc5cb275c25c7c4f486434ffc56502d8805c82"
# (arquivo, corte em Hz do README do autor, ganho em dB). Os ganhos deixam os quatro com o volume percebido do Dreamer Cab (SM57, Cap Edge), medido com guitarra gravada
# pelo Albus, limpo e com overdrive. A ordem é a do parâmetro no host e nos presets: não muda.
SETUPS = [
    ("God City Basement 1960B/Basement 1960B IR 96 24.wav", 10000.0, -7.05),   # G12-65, e906
    ("God City TL806/TL806 Crimson 57 IR 96 24.wav", 10000.0, -10.76),          # EVM12L, SM57
    ("God City TL806/TL806 AEA N22 IR 96 24.wav", 8000.0, -11.55),              # EVM12L, N22
    ("God City TL806/TL806 Summed IR 96 24.wav", 8000.0, -10.74),               # EVM12L, os dois
]


def prepared(pcm, cut, gain):
    b = np.frombuffer(pcm, np.uint8).reshape(-1, 3).astype(np.int32)
    x = (((b[:, 0] | b[:, 1] << 8 | b[:, 2] << 16) ^ 0x800000) - 0x800000) / 8388608.0
    half = FFT // 4 + 1                                     # até 24 kHz: a metade da faixa é o sinal a 48 kHz
    f = np.arange(half) * 96000.0 / FFT
    q = f / cut
    spectrum = np.fft.rfft(x, FFT)[:half] / (1.0 + 1j * np.sqrt(2.0) * q - q * q) * np.clip((24000.0 - f) / 2000.0, 0.0, 1.0)
    y = np.fft.irfft(spectrum, FFT // 2)[:LENGTH] * 10.0 ** (gain / 20.0)
    y[-FADE:] *= 0.5 + 0.5 * np.cos(np.pi * np.arange(FADE) / (FADE - 1))
    return y


def main(source):
    here, digest = Path(__file__).resolve().parent, hashlib.sha256()
    for index, (name, cut, gain) in enumerate(SETUPS):
        with wave.open(str(source / name), "rb") as wav:
            assert (wav.getnchannels(), wav.getsampwidth(), wav.getframerate()) == (1, 3, 96000), name
            pcm = wav.readframes(wav.getnframes())
        digest.update(pcm)
        v = np.clip(np.round(prepared(pcm, cut, gain) * 8388608.0), -8388608, 8388607).astype(np.int32)
        with wave.open(str(here / f"ac{index:02}.wav"), "wb") as wav:
            wav.setnchannels(1)
            wav.setsampwidth(3)
            wav.setframerate(48000)
            wav.writeframes(np.stack([v & 255, v >> 8 & 255, v >> 16 & 255], 1).astype(np.uint8).tobytes())
    assert digest.hexdigest() == PCM_SHA256, "os WAVs não são o conjunto conferido: " + digest.hexdigest()
    print(f"{len(SETUPS)} arquivos")


if __name__ == "__main__":
    assert len(sys.argv) == 2, "informe a pasta do pacote"
    main(Path(sys.argv[1]))
