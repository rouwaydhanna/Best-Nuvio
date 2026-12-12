#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
cc tests/stubs_modules.c tests/engine_adapter_stubs.c -O1 -Isrc src/cw_order.c tests/cw_order.c -o /tmp/bn-cwordem-policy
/tmp/bn-cwordem-policy
bash tests/resume_pipeline.sh
