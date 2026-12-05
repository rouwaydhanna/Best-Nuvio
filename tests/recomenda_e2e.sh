#!/bin/bash
# The C client against the real Worker, LOCALLY. See the header of
# tests/recomenda_e2e.c.
#
#   cd servidor/recomendacoes && npx wrangler@4 dev --local --port 8799 &
#   bash tests/recomenda_e2e.sh
#
# Without a server up it SKIPS (exits 0): the suite cannot depend on a service
# that only exists on the machine of whoever brought it up.
set -eu
cd "$(dirname "$0")/.."
BASE="${1:-http://127.0.0.1:8799}"

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-rec-e2e.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT

if ! curl -s -m 3 "$BASE/v1/saude" | grep -q '"ok"'; then
  echo "recomenda_e2e: servidor local fora do ar; PULADO"
  exit 0
fi

# THE SAME SHORT-CIRCUIT as servidor/recomendacoes/teste.sh: identity
# verification is the only point of the service that talks to the internet
# (Trakt or Supabase). A line in `sessao` with the SHA-256 of "<via>:<token>" is
# what the server's cache would write after the first verification.
HASH=$(printf 'nuvio:tok-e2e' | shasum -a 256 | cut -d' ' -f1)
( cd servidor/recomendacoes && npx wrangler@4 d1 execute nuvio-recomendacoes \
    --local --command "INSERT OR REPLACE INTO sessao (hash,id,nome,expira) \
      VALUES ('$HASH','nuvio:e2e','Teste E2E',$(( $(date +%s) + 86400 )))" \
    >/dev/null 2>&1 )

# A REAL RECOMMENDATION WAITING ON THE SERVER. Without it the test would prove
# only that the empty 200 and the 304 work — and the parse, which is what
# breaks most, would never have been exercised against the JSON that the Worker
# actually emits.
HASH_B=$(printf 'nuvio:tok-e2e-b' | shasum -a 256 | cut -d' ' -f1)
( cd servidor/recomendacoes && npx wrangler@4 d1 execute nuvio-recomendacoes \
    --local --command "INSERT OR REPLACE INTO sessao (hash,id,nome,expira) \
      VALUES ('$HASH_B','nuvio:e2e-b','Amigo E2E',$(( $(date +%s) + 86400 )))" \
    >/dev/null 2>&1 )
A=(-H "authorization: Bearer tok-e2e"   -H "x-nuvio-auth: nuvio" -H "content-type: application/json")
B=(-H "authorization: Bearer tok-e2e-b" -H "x-nuvio-auth: nuvio" -H "content-type: application/json")
COD=$(curl -s -X POST "${A[@]}" "$BASE/v1/eu" | sed -E 's/.*"codigo":"([a-z0-9]{6})".*/\1/')
curl -s -X POST "${B[@]}" "$BASE/v1/eu" > /dev/null
curl -s -X POST "${B[@]}" -d "{\"codigo\":\"$COD\"}" "$BASE/v1/contatos" > /dev/null
# THE LOCAL D1 IS PERSISTENT, AND THE SERVER ONLY ACCEPTS 5 SENDS PER PAIR PER
# DAY. Without this cleanup, the SIXTH run of the test on the same day gets 429
# on the line below, no new recommendation is planted, and the test fails on
# "it counts for the badge: 0" — a failure that has nothing to do with the
# client and that only shows up for whoever has already run the suite five
# times. MEASURED on 16/09/2026.
( cd servidor/recomendacoes && npx wrangler@4 d1 execute nuvio-recomendacoes \
    --local --command "DELETE FROM rec WHERE para = 'nuvio:e2e' OR para = 'nuvio:e2e-b'" \
    >/dev/null 2>&1 )

# `nota` GOES IN THE BODY because that is how the client sends it: whoever
# recommends has the CatItem in hand and is the only one who has it. The value
# is in hundredths (88 = 8.8).
curl -s -X POST "${B[@]}" -d '{"para":"nuvio:e2e","imdb":"tt0111161","tipo":"movie","titulo":"Um Sonho de Liberdade","poster":"https://exemplo/p.jpg","ano":"1994","modelo":2,"nota":88}' \
  "$BASE/v1/rec" > /dev/null

sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/recomenda.c) continue;; esac
  sources+=("$source")
done
cc "${sources[@]}" tests/recomenda_e2e.c -Isrc -o /tmp/nuvio-recomenda-e2e \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-recomenda-e2e
