#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
flags=(-O1 -g -ffunction-sections -fdata-sections -Wno-deprecated-declarations -Wno-macro-redefined -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2)
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc tests/stubs_modules.c tests/engine_adapter_stubs.c "${flags[@]}" tests/resume_pipeline.c src/catalog.c src/progress.c src/pure.c src/resume_engine.c src/cw_order.c src/js.c src/jsw.c src/collections.c src/cat_order.c -Wl,-dead_strip -o /tmp/bn-continuar-pipeline
/tmp/bn-continuar-pipeline
