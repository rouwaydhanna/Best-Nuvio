#!/bin/bash
# Proves the .ipk does NOT carry a person's credentials — without needing docker.
#
# Runs only the packaging stretch of arm.sh (the same stage, the same exclusion
# list, the same check) using the nuvio-proto already in
# deploy/app. It exists because the normal cycle requires compiling for ARM, and nobody
# is going to run a 30s build just to check a file list.
#
# TWO TRAPS that this test exists to keep from coming back:
#   1. `ares-package deploy/app` takes the WHOLE folder, and art/ has the Trakt
#      token, addon URLs with the debrid key, the TMDB key and the
#      mdblist one (mode 0600).
#   2. the .ipk is a Debian package: `tar tzf package.ipk` lists WITHOUT ERROR only
#      debian-binary / control.tar.gz / data.tar.gz. A check written
#      that way always passes, even with the secret inside.
#
# Checked both ways: with the exclusion, it comes out clean; letting trakt.txt
# in on purpose, the test ACCUSES and returns 1.
set -e
cd "$(dirname "$0")/.."
ARES="../NuvioWeb-0.3.38-beta/node_modules/.bin/ares-package"
ARQ_DE_PESSOA="trakt.txt addons.txt tmdb.txt mdblist.txt ajustes.txt
               progresso.txt watch-progress-v3.json nuvem.txt sessao.txt perfil.txt cliente.txt home-pos.txt"
PALCO=$(mktemp -d)
trap 'rm -rf "$PALCO"' EXIT
cp -R deploy/app "$PALCO/app"
rm -rf "$PALCO/app/art/cache"
for f in $ARQ_DE_PESSOA; do rm -f "$PALCO/app/art/$f"; done

SAIDA=$(mktemp -d)
"$ARES" "$PALCO/app" -o "$SAIDA" >/dev/null
IPK=$(ls -t "$SAIDA"/*.ipk | head -1)

LISTA=$(cd "$PALCO" && ar x "$IPK" 2>/dev/null && tar tzf data.tar.gz 2>/dev/null)
[ -z "$LISTA" ] && { echo "ABORTED: couldn't READ the package to check"; exit 1; }

echo "pacote de teste: $(du -h "$IPK" | cut -f1)"
echo "arquivos .txt dentro de art/:"
printf '%s\n' "$LISTA" | grep -E "art/.*\.txt$" | sed 's|.*/art/|  |' | sort
VAZOU=""
for f in $ARQ_DE_PESSOA; do
  printf '%s\n' "$LISTA" | grep -q "art/$f$" && VAZOU="$VAZOU $f"
done
rm -rf "$SAIDA"
if [ -n "$VAZOU" ]; then echo "FAILED: the package carries a credential ->$VAZOU"; exit 1; fi
echo "OK: no credential in the package"
