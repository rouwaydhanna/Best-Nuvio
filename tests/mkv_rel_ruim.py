#!/usr/bin/env python3
# Fixture for tests/mkvass.sh: copies an MKV swapping the CueRelativePosition of the
# CuePoints of ONE track for 1 (same byte width, so nothing else
# moves). The index still says which Cluster the block is in, but the position
# inside it lands in the middle of the Timestamp: it is the "CuePoint with invalid
# position" that mkvass needs to resolve by reading the whole Cluster.
#
#   python3 tests/mkv_rel_ruim.py <input.mkv> <output.mkv> <track>
import sys

def vint(b, o, mascara=True):
    p = b[o]; w = 1; m = 0x80
    while w <= 8 and not (p & m):
        w += 1; m >>= 1
    v = (p & (m - 1)) if mascara else p
    for k in range(1, w):
        v = (v << 8) | b[o + k]
    return v, w

def elementos(b, ini, fim):
    o = ini
    while o < fim:
        eid, wi = vint(b, o, False)
        tam, wt = vint(b, o + wi)
        if tam == (1 << (7 * wt)) - 1:   # tamanho desconhecido: nao ha como pular
            return
        d = o + wi + wt
        yield eid, d, tam
        o = d + tam

entrada, saida, faixa = sys.argv[1], sys.argv[2], int(sys.argv[3])
b = bytearray(open(entrada, "rb").read())
trocados = 0
for eid, d, t in elementos(b, 0, len(b)):
    if eid != 0x18538067:                 # Segment
        continue
    for cid, cd, ct in elementos(b, d, d + t):
        if cid != 0x1C53BB6B:             # Cues
            continue
        for pid, pd, pt in elementos(b, cd, cd + ct):
            if pid != 0xBB:               # CuePoint
                continue
            for kid, kd, kt in elementos(b, pd, pd + pt):
                if kid != 0xB7:           # CueTrackPositions
                    continue
                filhos = list(elementos(b, kd, kd + kt))
                trk = [int.from_bytes(b[x:x + n], "big") for i, x, n in filhos if i == 0xF7]
                if trk != [faixa]:
                    continue
                for i, x, n in filhos:
                    if i == 0xF0:         # CueRelativePosition
                        b[x:x + n] = (1).to_bytes(n, "big")
                        trocados += 1
open(saida, "wb").write(b)
print("mkv_rel_ruim: %d CueRelativePosition trocados por 1" % trocados)
sys.exit(0 if trocados else 1)
