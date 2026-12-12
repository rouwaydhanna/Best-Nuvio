#!/bin/bash
# tools/diag-aggregate.py against synthetic reports (diagnostics.c format,
# 23/09): groups by platform x RAM, counts DEVICES and not reports, never prints
# a person or addon, and proposes for the highlight with another art the fastest
# one that does NOT repeat the card (never metahub/catalog).
#   bash tests/diag_agregado.sh
set -eu
cd "$(dirname "$0")/.."
out=$(python3 tools/diag-aggregate.py --arquivo tests/fixtures/diag_agregado.json)
echo "$out" | grep -q "== webos | lg <3GB | 3 relatorio(s) de 3 aparelho(s)" || { echo "FALHOU: grupo C9"; echo "$out"; exit 1; }
echo "$out" | grep -q "== webos | lg <1,2GB | 1 relatorio(s) de 1 aparelho(s)" || { echo "FAILED: group 1 GB"; exit 1; }
echo "$out" | grep -q "spotlight with other art: trakt" || { echo "FAILED: other art should be trakt (500 ms, different)"; echo "$out"; exit 1; }
if echo "$out" | grep -qi "segredo\|Nome Pessoal\|pessoa"; then echo "FAILED: addon/person leaked"; exit 1; fi
python3 tools/diag-aggregate.py --arquivo tests/fixtures/diag_agregado.json --json | python3 -c "
import json,sys; d=json.load(sys.stdin)
g=[x for x in d if x['faixa']=='lg <3GB'][0]
assert g['aparelhos']==3 and g['proposta']['suficiente'], g
assert g['proposta']['destaque_outra_arte'] not in ('catalog','metahub'), g['proposta']
assert g['proposta']['tex_mb']==128, g['proposta']
print('ok  aggregate: groups, devices, other art without repeating the card, table kept')"
echo "diag_agregado: tudo ok"
