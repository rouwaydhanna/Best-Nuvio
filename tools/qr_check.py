#!/usr/bin/env python3
"""Confere o gerador de QR DECODIFICANDO o que ele desenha.

Comparing with another implementation is no proof: two symbols can
diferir modulo a modulo (enchimento diferente, outra mascara escolhida) e os
both be valid. What matters is a single question — does a real reader read it?
That's why the check decodes with OpenCV instead of comparing matrices.

This is NOT paranoia: a wrong QR gives no error. It draws, looks nice on the
screen, the finders are in place, and no phone decodes it. That was
exactly what happened here — the bit order of the format was reversed
e so o decodificador acusou.

Preparo (uma vez):
    python3 -m venv /tmp/qrvenv && /tmp/qrvenv/bin/pip install opencv-python-headless numpy

Uso:
    cc tools/qr_dump.c src/qr.c -o /tmp/qr_despejo -Isrc
    /tmp/qrvenv/bin/python tools/qr_check.py /tmp/qr_despejo
"""
import subprocess
import sys

import cv2
import numpy as np

# One case per reason, not on a whim:
CASES = [
    "https://nuvio.tv/tv-login?code=fa0010cad8b5d2f512e58646ab82ca6b",  # o caso real
    "https://nuvio.tv/tv-login?code=00000000000000000000000000000000",  # almost all-equal data
    "A",                    # a menor entrada possivel
    "HELLO WORLD",
    "12345678901234567",
    "x" * 53,               # last that fits in version 3
    "y" * 54,               # the first that forces version 4
    "z" * 78,               # last of version 4
    "w" * 106,              # versao 5
    "k" * 134,              # versao 6, o limite do modulo
]
# Above the limit the app MUST refuse instead of drawing something truncated.
CASES_THAT_DEVEM_FAIL = ["q" * 135, ""]


def matrix(binary, text_):
    out = subprocess.run([binary, text_], capture_output=True, text=True)
    lines = out.stdout.strip().splitlines()
    if not lines or lines[0].startswith("nao coube"):
        return None
    return [l.strip() for l in lines[1:]]


def decode(m, scale=8, quieta=4):
    side = len(m)
    img = np.full((side + 2 * quieta, side + 2 * quieta), 255, dtype=np.uint8)
    img[quieta:quieta + side, quieta:quieta + side] = np.array(
        [[0 if c == "1" else 255 for c in line] for line in m], dtype=np.uint8
    )
    img = cv2.resize(img, None, fx=scale, fy=scale, interpolation=cv2.INTER_NEAREST)
    text_, _, _ = cv2.QRCodeDetector().detectAndDecode(img)
    return text_


def main():
    binary = sys.argv[1] if len(sys.argv) > 1 else "/tmp/qr_despejo"
    failures = 0
    for text_ in CASES:
        m = matrix(binary, text_)
        rot = text_ if len(text_) <= 34 else f"{text_[:10]}…({len(text_)}B)"
        if m is None:
            print(f"FAILED  {rot}: the app refused, but this fits")
            failures += 1
            continue
        read = decode(m)
        if read == text_:
            print(f"ok     {rot}: {len(m)}x{len(m)} decodificado igual")
        else:
            print(f"FAILED  {rot}: {len(m)}x{len(m)} decoded as {read[:34]!r}")
            failures += 1
    for text_ in CASES_THAT_DEVEM_FAIL:
        if matrix(binary, text_) is None:
            print(f"ok     ({len(text_)}B): refused, as expected")
        else:
            print(f"FAILED  ({len(text_)}B): should have been refused")
            failures += 1
    print("\n" + ("ALL READABLE" if not failures else f"{failures} FALHA(S)"))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
