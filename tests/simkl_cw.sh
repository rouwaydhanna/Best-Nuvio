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

python3 - src/settings.c <<'PY'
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
cw = vetor("V_CW_SOURCE")
sv = vetor("V_SAVED")
esperado_cw = ["Both", "Nuvio account", "Trakt", "Simkl"]
esperado_sv = ["Nuvio list", "Trakt watchlist", "Simkl Plan to Watch"]
assert cw == esperado_cw, cw
assert sv == esperado_sv, sv
# The ESC count must cover the whole vector, otherwise the new value is never
# reachable by the arrows (and limita() would throw it away when reading the file).
assert qtd("V_CW_SOURCE") == len(cw), qtd("V_CW_SOURCE")
assert qtd("V_SAVED") == len(sv), qtd("V_SAVED")
# The two keys remain local: they do not go up to the account, since the web app
# does not know "Simkl" here.
m = re.search(r'static int onlyOfThisDevice\(int op\) \{(.*?)\n\}', src, re.S)
assert m and "case AJ_CW_SOURCE:" in m.group(1) and "case AJ_SAVED_DEST:" in m.group(1)
# And the CW source does not read web literals (it used to read V_CW's, by mistake).
m = re.search(r'static const char \*const \*literalsOf\(int op\) \{(.*?)\n\}', src, re.S)
assert m and "case AJ_CW_SOURCE:" not in m.group(1)
print("ok  old V_CW_SOURCE and V_SAVED indexes with the same label; Simkl at the end; local ones")
PY

tmp="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-simkl-cw-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
cc -O1 -g -Wall -Wextra -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -Wno-deprecated-declarations -Wno-macro-redefined \
  src/simkl.c src/js.c tests/simkl_cw.c -o "$tmp/simkl_cw" -lpthread
"$tmp/simkl_cw"
