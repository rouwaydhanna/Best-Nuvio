#!/bin/bash
# Assembles the .wgt from what tools/tizen.sh compiled.
#
# THE .wgt IS THE DELIVERABLE. There is no native .tpk for a Samsung TV: Tizen Studio's
# TV profile only generates a widget, a native .tpk and a mobile/wearable profile and the firmware
# refuses it without a partner certificate, Tizen .NET for TV is over and NaCl was
# discontinued in 2021.
#
# ---------------------------------------------------------------------------
# WHO SIGNS AND WHO INSTALLS, AND THAT IS NOT OUR CHOICE
#
# Tizen's DISTRIBUTOR certificate carries a WHITELIST OF DUIDs — the
# identifier of each TV. Up to 50 fit, and it CANNOT BE CHANGED after it
# is created. A .wgt signed here would only install on the TVs that were on that list
# at the moment the certificate was generated; on anyone else's TV it
# is refused.
#
# That is: distributing a package signed by us is IMPOSSIBLE, not inconvenient.
# The deliverable is the UNSIGNED .wgt, and whoever installs signs it with their own
# certificate, generated with their own TV's DUID. It is what Jellyfin and the rest of the
# community catalog do.
#
# This script ALWAYS produces the unsigned package. If the `tizen` CLI is on
# PATH and TIZEN_PERFIL points to a certificate profile, it ALSO produces a
# signed one — useful only for testing on the compiler's own TV.
# ---------------------------------------------------------------------------
set -e
cd "$(dirname "$0")/.."

ENTRADA="${NUVIO_SAIDA:-build/tizen}"
ESTAGIO="${NUVIO_WGT_ESTAGIO:-build/wgt-stage}"
NAME="${NUVIO_WGT_NOME:-NuvioTV-native}"

[ -f "$ENTRADA/index.html" ] || { echo "tizen-wgt.sh: run tools/tizen.sh first" >&2; exit 2; }

# Never package an old stage without a server by accident. The ASS harness uses
# the explicit opt-out NUVIO_TIZEN_DIAGNOSTIC=1 and has its own package/config.
if [ "${NUVIO_TIZEN_DIAGNOSTIC:-0}" != "1" ]; then
  tools/env.sh --require-core >/dev/null
  STAMP="$ENTRADA/.nuvio-build-stamp"
  [ -s "$STAMP" ] || {
    echo "tizen-wgt.sh: stage without build provenance; run tools/tizen.sh" >&2
    exit 1
  }
  sha256() {
    if command -v shasum >/dev/null 2>&1; then
      shasum -a 256 "$@" | awk '{print $1}'
    else
      sha256sum "$@" | awk '{print $1}'
    fi
  }
  fingerprint() {
    if command -v shasum >/dev/null 2>&1; then
      shasum -a 256 | awk '{print $1}'
    else
      sha256sum | awk '{print $1}'
    fi
  }
  ENV_D_NOW=$(tools/env.sh --require-core)
  EXPECTED_CONFIG_FP=$(printf '%s' "$ENV_D_NOW" | fingerprint)
  STAMP_CONFIG_FP=$(sed -n 's/^config-fingerprint=//p' "$STAMP" | head -1)
  STAMP_WASM_SHA=$(sed -n 's/^wasm-sha256=//p' "$STAMP" | head -1)
  ACTUAL_WASM_SHA=$(sha256 "$ENTRADA/index.wasm")
  [ -n "$STAMP_CONFIG_FP" ] && [ "$STAMP_CONFIG_FP" = "$EXPECTED_CONFIG_FP" ] || {
    echo "tizen-wgt.sh: configuration provenance doesn't match the current environment" >&2
    exit 1
  }
  [ -n "$STAMP_WASM_SHA" ] && [ "$STAMP_WASM_SHA" = "$ACTUAL_WASM_SHA" ] || {
    echo "tizen-wgt.sh: index.wasm foi alterado apos a compilacao" >&2
    exit 1
  }
fi

rm -rf "$ESTAGIO"
mkdir -p "$ESTAGIO"
cp "$ENTRADA"/index.html "$ENTRADA"/index.js "$ENTRADA"/index.wasm "$ENTRADA"/decoder.js "$ESTAGIO"/
[ -f "$ENTRADA/index.data" ] && cp "$ENTRADA/index.data" "$ESTAGIO"/
CONFIG="${NUVIO_TIZEN_CONFIG:-tools/tizen-config.xml}"
[ -s "$CONFIG" ] || { echo "tizen-wgt.sh: config ausente: $CONFIG" >&2; exit 2; }
cp "$CONFIG" "$ESTAGIO"/config.xml
# The version is appinfo.json's, whatever the config file says.
python3 - "$ESTAGIO/config.xml" deploy/app/appinfo.json <<'PY'
import json, re, sys
version = json.load(open(sys.argv[2], encoding="utf-8"))["version"]
text = open(sys.argv[1], encoding="utf-8").read()
# Not the <?xml version="1.0"?> line: the widget's own attribute.
text, n = re.subn(r'(\n\s+version=")[0-9.]+(")', lambda m: m.group(1) + version + m.group(2), text, count=1)
assert n == 1, "no widget version in the Tizen config"
open(sys.argv[1], "w", encoding="utf-8").write(text)
PY
# OFFICIAL SAMSUNG ICON, not the LG's deploy/app/icon.png.
#
# The LG one is 80x80, which is the size webOS asks for and which on Samsung's app
# grid would show up interpolated upward. (It was a flat 211-byte placeholder
# until version 1.0.7, when it became the real brand — but the size
# is still the other target's.) deploy/app/tizen/icon.png is the web app's
# store-assets/samsung/icon-512x423.png, which is the official art at the
# size Samsung specifies for the grid (512 wide).
if [ -f deploy/app/tizen/icon.png ]; then
  cp deploy/app/tizen/icon.png "$ESTAGIO"/icon.png
else
  echo "tizen-wgt.sh: WARNING — no deploy/app/tizen/icon.png, using the LG icon" >&2
  cp deploy/app/icon.png "$ESTAGIO"/icon.png
fi

# CHECK BEFORE CLOSING. A .wgt without the .wasm installs, opens and stays black — the
# same kind of silent failure that already bit the JavaScript fork's Tizen
# packaging, which went out without player.chunk.js and only failed on the TV.
for f in index.html index.js index.wasm decoder.js config.xml icon.png; do
  [ -s "$ESTAGIO/$f" ] || { echo "tizen-wgt.sh: FALTA $f no estagio" >&2; exit 1; }
done
# THE GLUE MUST BE DOWNLEVELED TO CHROME69 (Tizen 5.5, the required_version).
#
# tools/tizen.sh runs index.js through esbuild because the TV's Chromium doesn't
# understand "?.", "??" or "||=" — with them the TV installs the package, opens it and stays
# BLACK, with no error anywhere.
#
# This guard exists because the step can fail WITHOUT bringing the stage down. On
# 17/09 the npm cache pointed to an unmounted SSD: tizen.sh aborted
# correctly (set -e, exit 1), but left build/tizen/index.js with 109 occurrences
# of new syntax. Nothing here would complain about that — the files exist and aren't
# empty —, and the .wgt would come out ready to give a black screen. Running the packager
# after a failed build is the normal path of someone who didn't see the error
# go by on screen.
NOVA=$(grep -oE '\?\.|\?\?|\|\|=' "$ESTAGIO/index.js" 2>/dev/null | wc -l | tr -d ' ')
if [ "${NOVA:-0}" -gt 0 ]; then
  echo "tizen-wgt.sh: index.js tem $NOVA ocorrencias de sintaxe pos-chrome69 —" >&2
  echo "  the glue was NOT downgraded and this .wgt would give a black screen on the TV." >&2
  echo "  Run tools/tizen.sh again and check the 'glue downgraded' line." >&2
  exit 1
fi
# AND THE globalThis POLYFILL MUST BE LINE 1 (see tools/tizen.sh). Without
# it the glue dies on line 6 in a Chromium M69 — page and pthreads, which load
# this same file. Same reason as the guard above: old or partial build.
GT_USOS=$(tail -n +2 "$ESTAGIO/index.js" | grep -o 'globalThis' | wc -l | tr -d ' ')
GT_SENT=$(grep -c 'nuvio:globalThis' "$ESTAGIO/index.js" || true)
if [ "$GT_USOS" -gt 0 ] && { [ "$GT_SENT" -ne 1 ] || ! head -n 1 "$ESTAGIO/index.js" | grep -q 'nuvio:globalThis'; }; then
  echo "tizen-wgt.sh: index.js uses globalThis $GT_USOS times without the polyfill on line 1 —" >&2
  echo "  the 2020 TV (Tizen 5.5, M69) has no globalThis. Run tools/tizen.sh again." >&2
  exit 1
fi

# The packaged art comes in through index.data (--preload-file in tools/tizen.sh), which
# tools/tizen-art.sh already filters: no collections/, no cache/, no credential *.txt.
# Here we only check that nobody got around that by copying by hand.
if find "$ESTAGIO" -name '*.txt' | grep -q .; then
  echo "tizen-wgt.sh: loose .txt file in the stage — may be a credential" >&2
  exit 1
fi

# .wgt is a zip with config.xml at the root. Unsigned, on purpose.
rm -f "$NAME.wgt"
( cd "$ESTAGIO" && zip -q -r -X "../../$NAME.wgt" . )
echo "tizen-wgt.sh: $NAME.wgt ($(du -h "$NAME.wgt" | cut -f1)) — UNSIGNED"

# ROTATION OF OLD PACKAGES.
#
# Each delivery uses a new NUVIO_WGT_NOME ("NuvioTV-1.0.57-tizen"), so nothing
# here overwrites anything: the .wgt files only STACK UP at the repository root. On
# 17/09 there were 49 of them, 1.1 GB, and the Mac's disk filled up — with the disk full the
# harness couldn't even open a command's output file, that is,
# no tool ran. arm.sh already did the equivalent for the .ipk
# ("rm -f ./*.ipk"); it was missing here.
#
# CONSERVATIVE ON PURPOSE, because *.wgt is in .gitignore and deleting here is
# irreversible — there is no copy in git, only by redoing that tag's build:
#   - it only touches names WITH A VERSION (NuvioTV-<n>.<n>.<n>...), never ones
#     named by hand like NuvioTV-native.wgt or NuvioTV-teste-samsung.wgt;
#   - it keeps the most recent NUVIO_WGT_MANTER (5 by default; 0 turns it off);
#   - it prints each file it deletes, to show up in the delivery log.
MANTER="${NUVIO_WGT_MANTER:-5}"
if [ "$MANTER" -gt 0 ] 2>/dev/null; then
  # -t sorts by mtime (newest first); tail cuts the old tail. The
  # `|| true` covers the case of there being none, in which ls fails.
  # `while read`, not `for v in $(...)`: for splits on SPACE, so a
  # "NuvioTV-1.0.49 beta.wgt" became two fragments, `rm -f` on a nonexistent
  # fragment returns 0 and the log printed "apagado" twice without having deleted
  # anything. A log that lies about what it deleted is worse than no log.
  #
  # `rm -f` also returns 0 for a missing file, so the test is the ABSENCE
  # after removal, not the exit code.
  ls -t NuvioTV-[0-9]*.[0-9]*.[0-9]*.wgt 2>/dev/null | tail -n +$((MANTER + 1)) |
  while IFS= read -r v; do
    [ -n "$v" ] || continue
    rm -f -- "$v"
    if [ -e "$v" ]; then
      echo "tizen-wgt.sh: rotation — could NOT delete $v" >&2
    else
      echo "tizen-wgt.sh: rotacao — apagado $v"
    fi
  done
fi

if command -v tizen >/dev/null && [ -n "${TIZEN_PERFIL:-}" ]; then
  echo "tizen-wgt.sh: also signing with the profile '$TIZEN_PERFIL' (only works on YOUR TVs)"
  tizen package -t wgt -s "$TIZEN_PERFIL" -- "$ESTAGIO"
  mv "$ESTAGIO"/*.wgt "$NAME-assinado.wgt" 2>/dev/null || true
fi

cat <<'FIM'

COMO INSTALAR (quem instala assina, ver o cabecalho deste script):

  1. Tizen Studio + TV extension. No Certificate Manager, criar um certificado
     Samsung: author profile, then the distributor one with YOUR TV's DUID.
     A TV mostra o DUID em Apps > digitar 12345 > Developer Mode > About, e o
     sdb tambem responde:  sdb devices
     THAT LIST CAN'T BE CHANGED LATER. Register all the TVs at once.

  2. Na TV: Apps > digitar 12345 > Developer Mode ON > IP desta maquina.

  3. Assinar e instalar:
       unzip NuvioTV-native.wgt -d nuvio-wgt
       tizen package -t wgt -s <seu-perfil> -- nuvio-wgt
       sdb connect <ip-da-tv>
       tizen install -n nuvio-wgt/NuvioTV-native.wgt -t $(sdb devices | awk 'NR==2{print $1}')

  config.xml privileges are all PUBLIC level. A privilege above the
  certificate's level does NOT degrade: it makes the whole install fail with
  MISMATCHED_PRIVILEGE_LEVEL.

  Ressalva conhecida: em firmwares novos o app instalado por Developer Mode para
  to open after a while and needs to be reinstalled.
FIM
