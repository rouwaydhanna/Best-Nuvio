#!/bin/bash
# Assembles, in a temporary directory, the SUBSET of the art that can be
# distributed — and only it. Prints the path on stdout, for tools/tizen.sh
# to pass in --preload-file.
#
# WHY CHOOSE INSTEAD OF TAKING EVERYTHING. deploy/app/art is 236 MB, and most of it
# IS NOT APP ASSETS: it is the collection of whoever packaged.
#
#   collections/   165 MB, 3197 files  -> the CURATED catalog of the build's owner.
#                                         Whoever installed would see someone
#                                         else's collection as if it were theirs. It is
#                                         already a known pending item of the LG .ipk.
#   cache/          18 MB              -> poster downloaded from the network, disposable
#                                         by construction; tex_cache downscales.
#   catalogo-rede.bin 1.7 MB           -> snapshot of the personal catalog. Each
#                                         row carries the addon's `base`, and
#                                         on Xperience the JWT travels INSIDE the
#                                         path: it is a credential, with an extension
#                                         that doesn't look like one. Today it is born in
#                                         dados_dir() (/nuvio, IDBFS) and no
#                                         longer here, but an old copy of
#                                         deploy/ still has it in the old place.
#   *.txt                              -> A PERSON'S CREDENTIAL (trakt, tmdb,
#                                         mdblist) and settings. Never.
#
# What is left is what the app needs so as not to be born faceless:
#   icones/ badges/ marcas/ prov/  532 KB  -> interface chrome. Without icones/ the
#                                             interface has no icons at all.
#   *.jpg in the root              8.1 MB  -> the home backdrops. Without them the log
#                                             says "home: nenhum backdrop".
#   editorial/ logo/ poster/        12 MB  -> curated art for the rows.
#   cinematic/                      24 MB  -> optional curated heroes. Not
#                                             used by the hero's real source
#                                             selector and stays out of the
#                                             default package.
set -e
cd "$(dirname "$0")/.."

ORIGEM="deploy/app/art"
DESTINO="${NUVIO_ARTE_ESTAGIO:-build/art-pacote}"

rm -rf "$DESTINO"
mkdir -p "$DESTINO"

for d in icones badges marcas prov editorial logo poster ep elenco; do
  [ -d "$ORIGEM/$d" ] && cp -R "$ORIGEM/$d" "$DESTINO/"
done
# Home backdrops: the numbered .jpg files in the root.
cp "$ORIGEM"/*.jpg "$DESTINO"/ 2>/dev/null || true
[ "${NUVIO_ARTE_CINEMATIC:-0}" = "1" ] && [ -d "$ORIGEM/cinematic" ] && cp -R "$ORIGEM/cinematic" "$DESTINO/"

# WEBP BECOMES PNG, because the Tizen target CANNOT READ WEBP.
#
# Emscripten has no libwebp port: asking for -sSDL2_IMAGE_FORMATS with "webp"
# COMPILES the intent and fails midway through SDL_image's own build
# ("webp/decode.h file not found"). And without the format the file is in the package and
# the app silently refuses it, with the log saying "decode falhou (Unsupported image
# format)" — not "No such file". These are the 41 badges in badges/ (p-netflix, r-4k,
# a-dtshdma, co-x265...), that is, ALL of them.
#
# Convert at the stage, not in the repository: deploy/app/art stays as it is
# for the LG and Mac targets, which read webp with no problem. The file name comes from the
# "image" field of badges/index.json, so changing the extension there closes the
# circuit without touching a line of C (see src/badges.c:63).
if find "$DESTINO" -name '*.webp' | grep -q .; then
  command -v sips >/dev/null || { echo "tizen-art.sh: sips ausente, nao da para converter webp" >&2; exit 1; }
  N=0
  for w in $(find "$DESTINO" -name '*.webp'); do
    sips -s format png "$w" --out "${w%.webp}.png" >/dev/null 2>&1 || {
      echo "tizen-art.sh: falhou convertendo $w" >&2; exit 1; }
    rm -f "$w"; N=$((N+1))
  done
  # The index points to the old names; without this the app looks for .webp that no longer
  # exists and swaps one silent defect for another.
  [ -f "$DESTINO/badges/index.json" ] && sed -i '' 's/\.webp"/.png"/g' "$DESTINO/badges/index.json"
  echo "tizen-art.sh: $N webp convertidos para png" >&2
fi

# CHECKS THAT NOTHING PERSONAL GOT IN. It is not paranoia: the .ipk once went out with
# art/trakt.txt inside, handing the owner's token to whoever installed. The check
# is worth more than the intention of whoever edits this script later.
#
# *.tmp went into the sweep along with *.bin: cat_gravar_cache writes to a
# temporary and only then renames, and an interrupted write leaves behind a
# catalogo-rede.bin.tmp that already has the rows inside — same credential, another
# extension. "Another extension" is exactly how collections.json got past the
# .ipk's .txt list once.
if find "$DESTINO" \( -name '*.txt' -o -name '*.bin' -o -name '*.tmp' \) | grep -q .; then
  echo "tizen-art.sh: ARQUIVO DE CREDENCIAL OU CATALOGO no estagio — abortado" >&2
  find "$DESTINO" \( -name '*.txt' -o -name '*.bin' -o -name '*.tmp' \) >&2
  exit 1
fi
if [ -d "$DESTINO/collections" ] || [ -d "$DESTINO/cache" ]; then
  echo "tizen-art.sh: collections/ ou cache/ no estagio — abortado" >&2
  exit 1
fi

# THE ONLY EXCEPTION TO "NO .txt", and it goes in AFTER the check on
# purpose: addons-recomendados.txt is the curated list the guide shows in
# "Sugestoes" — package content, not a person's, with the rule of never containing a
# URL with a key written in its own header. Without it the Samsung guide opened the
# section empty (1.2.0 almost went out like that). If this line is ever
# generalized to "*.txt", the owner's trakt.txt goes back to traveling in the .wgt.
cp "$ORIGEM/addons-recomendados.txt" "$DESTINO/" 2>/dev/null || true

echo "tizen-art.sh: $(du -sh "$DESTINO" | cut -f1) em $DESTINO" >&2
echo "$DESTINO"
