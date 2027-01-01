#!/bin/bash
# DIAGNOSTICS AND OPTIMIZATION: per-device table, restore rule, automatic
# application flow against the real tex_cache and the screen's translation keys.
#
# The third part exists because tests/i18n.sh doesn't see this screen's
# phrases: they reach i18n() through variables (painelTitulo, metrica,
# BOTAO_ROTULO...), and the sweep only reads literals inside txt_*. That's how
# "Modo", "Artes" and "Resultado geral" showed up in Portuguese with the app in
# English (C9, 22/09).
set -eu
cd "$(dirname "$0")/.."

cc tests/diagnostics.c src/tv_profile.c -Isrc -o /tmp/nuvio-diagnostico \
  -O1 -g -Wall -Wextra
/tmp/nuvio-diagnostico

sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/diagnostics.c) continue;; esac
  sources+=("$source")
done
# -DNV_DADOS_TRAVA_TESTE: Tizen's file lock, which is a no-op on the Mac.
# A double lock on the same thread aborts (issue #113: it froze the Samsung).
# The numbers in the test are those of a device whose RAM is unknown, as on the
# Mac: on Linux the read of /proc/meminfo goes through the test, which refuses it.
ram=(); [ "$(uname -s)" = Linux ] && ram=(-Wl,--wrap=fopen)
cc "${sources[@]}" tests/diagnostics_flow.c ${ram[@]+"${ram[@]}"} -Isrc -o /tmp/nuvio-diagnostico-fluxo \
  -DNV_DATA_LOCK_TEST -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-diagnostico-fluxo | grep '^ok'

python3 - <<'EOF'
import re, importlib.util, sys
spec = importlib.util.spec_from_file_location('v', 'tools/i18n-scan.py')
v = importlib.util.module_from_spec(spec); spec.loader.exec_module(v)
chaves = v.keys_da_table()
# Iguais nos dois idiomas: unidade, sigla, nome proprio.
IGUAIS = {"MB", "px", "TMDB", "Trakt", "Metahub", "Logo", "dev", "manifest.json"}
faltam = []
for arq in ("src/diagnostics.c", "src/tv_profile.c"):
    txt = open(arq, encoding="utf-8").read()
    txt = re.sub(r"//[^\n]*", "", txt)
    txt = re.sub(r"/\*.*?\*/", "", txt, flags=re.S)
    for n, linha in enumerate(txt.split("\n"), 1):
        # Log, report and file stay in Portuguese/ASCII on purpose.
        if re.search(r"\bprintf|ACRESCENTA|dados_(gravar|ler|apagar)|#include|"
                     r"SDL_CreateThread|snprintf\(ck|field\(|memcmp|strstr", linha):
            continue
        for m in re.finditer(r'"((?:[^"\\]|\\.)*)"', linha):
            s = v.decode_(m.group(1))
            if s in IGUAIS or s in chaves: continue
            if re.fullmatch(r"[a-z0-9_.:]*", s): continue          # identificador
            if not re.search(r"[A-Za-zÀ-ú]{2}", s): continue       # so formato
            if re.fullmatch(r"[%\d. →×·a-z/MB]*", s): continue      # "%ld / %ld MB"
            if re.match(r"[a-z0-9_]+=", s): continue                # report line or file on disk
            if re.fullmatch(r"[a-z0-9-]+\.(txt|cfg|checkpoint)", s): continue   # file name
            if v.looks_portuguese(s): faltam.append(f"{arq}:{n}: {s!r}")
if faltam:
    print("Portuguese on the English screen:"); print("\n".join(faltam)); sys.exit(1)
print("ok  no Portuguese is left on the diagnostics screen")
EOF
echo "diagnostics: all ok"
