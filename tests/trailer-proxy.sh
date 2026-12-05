#!/bin/bash
# Routes /v1/trailer/imdb and /v1/trailer/yt of the recommendations service (#136):
# IMDb's Referer, CORS, the id screening and the page that embeds YouTube with a
# valid origin. Plain Node, no wrangler or network — see
# servidor/recomendacoes/teste-trailer.mjs. Without node on the machine, it skips.
set -eu
cd "$(dirname "$0")/.."
command -v node >/dev/null || { echo "sem node: pulado"; exit 0; }
node --no-warnings servidor/recomendacoes/teste-trailer.mjs
