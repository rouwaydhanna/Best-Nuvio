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
table = sys.argv[2] if len(sys.argv) > 2 else "src/lang_tab_pt.h"
pairs = [l.rstrip("\n").split("\t") for l in open(tsv, encoding="utf-8") if l.strip()]
for p in pairs:
    if len(p) != 2:
        sys.exit(f"bad line (need exactly one tab): {p!r}")
lines = open(table, encoding="utf-8").read().split("\n")
ent = re.compile(r'^  \{ "((?:[^"\\]|\\.)*)", ')


def key(raw):
    return re.sub(r"\\(.)", r"\1", raw).encode()


new = {k for k, _ in pairs}
lines = [l for l in lines if not (ent.match(l) and ent.match(l).group(1) in new)]
for k, v in pairs:
    kb = key(k)
    idx = None
    for i, l in enumerate(lines):
        m = ent.match(l)
        if m and key(m.group(1)) > kb:
            idx = i
            break
    if idx is None:  # after the last entry
        idx = max(i for i, l in enumerate(lines) if ent.match(l)) + 1
    lines.insert(idx, '  { "%s", "%s" },' % (k, v))
open(table, "w", encoding="utf-8").write("\n".join(lines))
print(f"{len(pairs)} entries written to {table}")
