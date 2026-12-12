#!/usr/bin/env python3
"""Adds or replaces Portuguese translations in src/lang_tab_pt.h, keeping its sort order.

    python3 tools/i18n-add.py new_strings.tsv
    python3 tools/i18n-add.py new_strings.tsv src/lang_tab.h   # the older pt->en table

new_strings.tsv: one entry per line, "<English literal>\t<Portuguese>", written the
way they appear in C source (escape quotes and backslashes as in C). The table
is looked up by binary search on the UTF-8 bytes of the key, so an entry in the
wrong place silently never matches: this tool inserts each one where it
belongs. An existing key is replaced. Then run `bash tests/i18n.sh`.
"""
import re
import sys

if len(sys.argv) < 2:
    sys.exit(__doc__)
tsv = sys.argv[1]
tabela = sys.argv[2] if len(sys.argv) > 2 else "src/lang_tab_pt.h"
pares = [l.rstrip("\n").split("\t") for l in open(tsv, encoding="utf-8") if l.strip()]
for p in pares:
    if len(p) != 2:
        sys.exit(f"bad line (need exactly one tab): {p!r}")
linhas = open(tabela, encoding="utf-8").read().split("\n")
ent = re.compile(r'^  \{ "((?:[^"\\]|\\.)*)", ')


def chave(cru):
    return re.sub(r"\\(.)", r"\1", cru).encode()


novas = {k for k, _ in pares}
linhas = [l for l in linhas if not (ent.match(l) and ent.match(l).group(1) in novas)]
for k, v in pares:
    kb = chave(k)
    idx = None
    for i, l in enumerate(linhas):
        m = ent.match(l)
        if m and chave(m.group(1)) > kb:
            idx = i
            break
    if idx is None:  # after the last entry
        idx = max(i for i, l in enumerate(linhas) if ent.match(l)) + 1
    linhas.insert(idx, '  { "%s", "%s" },' % (k, v))
open(tabela, "w", encoding="utf-8").write("\n".join(linhas))
print(f"{len(pares)} entries written to {tabela}")
