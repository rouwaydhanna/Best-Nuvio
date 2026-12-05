#!/bin/bash
# /v1/xtream route of the recommendations service (#112): allowlist, SSRF, image,
# ceiling and credential-free log. Plain Node, no wrangler or network — see
# servidor/recomendacoes/teste-xtream.mjs. Without node on the machine, it skips.
set -eu
cd "$(dirname "$0")/.."
command -v node >/dev/null || { echo "sem node: pulado"; exit 0; }
node --no-warnings servidor/recomendacoes/teste-xtream.mjs
