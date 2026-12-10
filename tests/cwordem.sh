#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
cc tests/stubs_modulos.c tests/engine_adapter_stubs.c -O1 -Isrc src/cwordem.c tests/cwordem.c -o /tmp/bn-cwordem-policy
/tmp/bn-cwordem-policy
bash tests/continuar_pipeline.sh
