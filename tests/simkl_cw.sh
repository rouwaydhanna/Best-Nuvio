#!/bin/bash
# Simkl in "Continuar assistindo" and in the "+" (issue #110).
#
# Two halves. The first reads the CODE: the label of each stored index of
# "Fonte do Continuar assistindo" (cwFonteLocal) and of "Onde o + salva"
# (salvosDestino) must stay the same — whoever already had "cwFonteLocal 2"
# chose Trakt and must stay on Trakt after updating. The named numbers
# (AJ_CWF_*, AJ_SALVOS_*) are checked by _Static_assert in the .c.
#
# The second runs src/simkl.c against a fake network (tests/simkl_cw.c): only
# simkl.c and js.c come in, the rest (token, cloud, decoration) is a stub. No SDL
# linked, no network.
set -eu
cd "$(dirname "$0")/.."

python3 - src/ajustes.c <<'PY'
import re, sys
src = open(sys.argv[1], encoding="utf-8").read()
def vetor(nome):
    m = re.search(r'static const char \*' + nome + r'\[\]\s*=\s*\{(.*?)\};', src, re.S)
    assert m, nome
    return re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(1))
def qtd(nome):
    m = re.search(r'ESC\("[^\n]*?",\s*' + nome + r',\s*(\d+)\)', src)
    assert m, nome
    return int(m.group(1))
cw = vetor("V_CW_FONTE")
sv = vetor("V_SALVOS")
esperado_cw = ["Ambas", "Conta Nuvio", "Trakt", "Simkl"]
esperado_sv = ["Lista do Nuvio", "Watchlist do Trakt", "Plan to Watch do Simkl"]
assert cw == esperado_cw, cw
assert sv == esperado_sv, sv
# The ESC count must cover the whole vector, otherwise the new value is never
# reachable by the arrows (and limita() would throw it away when reading the file).
assert qtd("V_CW_FONTE") == len(cw), qtd("V_CW_FONTE")
assert qtd("V_SALVOS") == len(sv), qtd("V_SALVOS")
# The two keys remain local: they do not go up to the account, since the web app
# does not know "Simkl" here.
m = re.search(r'static int somenteDesteAparelho\(int op\) \{(.*?)\n\}', src, re.S)
assert m and "case AJ_CW_FONTE:" in m.group(1) and "case AJ_SALVOS_DEST:" in m.group(1)
# And the CW source does not read web literals (it used to read V_CW's, by mistake).
m = re.search(r'static const char \*const \*literaisDe\(int op\) \{(.*?)\n\}', src, re.S)
assert m and "case AJ_CW_FONTE:" not in m.group(1)
print("ok  indices antigos de V_CW_FONTE e V_SALVOS com o mesmo rotulo; Simkl no fim; locais")
PY

tmp="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-simkl-cw-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
cc -O1 -g -Wall -Wextra -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -Wno-deprecated-declarations -Wno-macro-redefined \
  src/simkl.c src/js.c tests/simkl_cw.c -o "$tmp/simkl_cw" -lpthread
"$tmp/simkl_cw"
