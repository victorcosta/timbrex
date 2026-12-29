#!/usr/bin/env python3
"""Prepara para o Timbrex 28 das 30 IRs criadas pela pedaleira do mantenedor (TBX-751). Ver LICENSE.md.

    python3 prepare.py "/caminho/das/reexportacoes"

O que muda em cada arquivo:
  - corte de 24000 para 4096 amostras (85 ms), com o último quarto descendo a zero. Erro: até 0,6 dB em terços de oitava, em 49 Hz;
  - nível: as fontes vêm normalizadas pelo pico, e o volume percebido variava. LEVEL iguala o volume (BS.1770) com guitarra gravada passando pelo Dreamer;
  - metadados e nome do arquivo.
O que não muda: 48 kHz, 24 bits, polaridade e o tempo da primeira amostra.

The files are licensed under CC BY 4.0 with written permission from the rights holder. Attribution and links were expressly waived.
The private source folder and authorization are not part of the repository.
"""
import hashlib, os, struct, sys
import numpy as np

# Nome + PCM, em ordem: impede preparar por engano outro conjunto ou um arquivo alterado.
PCM_SHA256 = "6975af32717d631ba1fef97054c8f73e69abf714ca1e3fe47cb48ff3730d55e2"
PREFIX = "1966 Deluxe Reverb 1x12 Jensen C12Q - "
LENGTH = 4096
MICS = {"SM57": "57", "i5": "i5", "MD421": "421", "SM7B": "7b", "SM94": "94", "C414": "414", "R121": "121"}
POSITIONS = {"Cap": "cap", "Cap Edge": "cap-edge", "Cone": "cone", "Cone Edge": "cone-edge"}
LEVEL = {   # dB: mantém o mesmo nível percebido aprovado na escuta
    "414-cap-edge": -4.2, "414-cap": -3.7, "414-cone-edge": -9.0, "414-cone": -6.1, "421-cap-edge": -2.2, "421-cap": -1.0, "421-cone-edge": -7.0, "421-cone": -3.4,
    "121-cap-edge": -4.8, "121-cap": -4.6, "121-cone-edge": -9.6, "121-cone": -6.5,
    "57-cap-edge": -1.4, "57-cap": -1.6, "57-cone-edge": -7.2, "57-cone": -3.0,
    "7b-cap-edge": -3.0, "7b-cap": -2.3, "7b-cone-edge": -5.2, "7b-cone": -3.9,
    "94-cap-edge": -3.1, "94-cap": -2.4, "94-cone-edge": -8.5, "94-cone": -4.3,
    "i5-cap-edge": -2.1, "i5-cap": -2.2, "i5-cone-edge": -7.6, "i5-cone": -3.8,
}

def chunks(data):
    i = 12
    while i + 8 <= len(data):
        kind, size = data[i:i + 4], struct.unpack("<I", data[i + 4:i + 8])[0]
        yield kind, data[i + 8:i + 8 + size]
        i += 8 + size + (size & 1)

def read(data):
    fmt = raw = None
    for kind, body in chunks(data):
        if kind == b"fmt ": fmt = struct.unpack("<HHIIHH", body[:16])
        if kind == b"data": raw = body
    assert fmt[1:3] == (1, 48000) and fmt[5] == 24, fmt
    b = np.frombuffer(raw, np.uint8).reshape(-1, 3).astype(np.int32)
    return (((b[:, 0] | (b[:, 1] << 8) | (b[:, 2] << 16)) ^ 0x800000) - 0x800000) / 8388608.0, raw

def write(path, x, info):
    v = np.round (x * 8388608.0).astype(np.int32)
    assert np.abs(v).max() < 8388608
    pcm = np.stack([v & 255, (v >> 8) & 255, (v >> 16) & 255], 1).astype(np.uint8).tobytes()
    chunk = lambda kind, body: kind + struct.pack("<I", len(body)) + body + b"\0" * (len(body) & 1)
    tags = b"INFO" + b"".join(chunk(k, t.encode("ascii") + b"\0") for k, t in info)
    body = b"WAVE" + chunk(b"fmt ", struct.pack("<HHIIHH", 1, 1, 48000, 144000, 3, 24)) + chunk(b"data", pcm) + chunk(b"LIST", tags)
    with open(path, "wb") as f: f.write(b"RIFF" + struct.pack("<I", len(body)) + body)

def prepare(source):
    files = sorted(f for f in os.listdir(source) if f.lower().endswith(".wav"))
    assert len(files) == 30, f"esperava 30 WAVs na pasta de origem, achei {len(files)}"
    digest = hashlib.sha256()
    out = {}
    fade = np.ones(LENGTH)
    fade[-LENGTH // 4:] = 0.5 + 0.5 * np.cos(np.linspace(0, np.pi, LENGTH // 4))
    for name in files:
        data = open(os.path.join(source, name), "rb").read()
        x, pcm = read(data)
        digest.update(name.encode()); digest.update(b"\0"); digest.update(pcm)
        assert name.startswith(PREFIX) and name.endswith(".wav")
        mic, position = name[len(PREFIX):-4].split(" - ")
        assert mic in MICS, mic
        if position not in POSITIONS:   # C414 distante: a interface aprovada usa só as quatro posições próximas
            continue
        key = f"{MICS[mic]}-{POSITIONS[position]}"
        out[key] = (x[:LENGTH] * fade * 10 ** (LEVEL[key] / 20), f"{mic} - {position}")
    assert digest.hexdigest() == PCM_SHA256, "as amostras não são as reexportações conferidas"
    return out

if __name__ == "__main__":
    here = os.path.dirname(os.path.abspath(__file__))
    expected = set(MICS[m] + "-" + POSITIONS[p] for m in MICS for p in POSITIONS)
    irs = prepare(sys.argv[1])
    assert set(irs) == expected and len(irs) == 28
    for old in os.listdir(here):
        if old.endswith(".wav"): os.remove(os.path.join(here, old))
    for key, (x, title) in irs.items():
        write(os.path.join(here, key + ".wav"), x, [(b"INAM", f"1x12 open back, Jensen C12Q - {title}"),
              (b"IPRD", "Dreamer Cab IR set"),
              (b"ICOP", "Licensed under CC BY 4.0 - https://creativecommons.org/licenses/by/4.0/"),
              (b"ICMT", "Created through the maintainer's hardware; trimmed to 85 ms and level-matched. See LICENSE.md"),
              (b"ICRD", "2026-12-29")])
    print(len(irs), "arquivos")
