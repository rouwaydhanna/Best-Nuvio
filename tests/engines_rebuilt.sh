#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
flags=(-O1 -g -Wall -Wextra -Isrc)
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc "${flags[@]}" src/progress.c src/pure.c src/sync_progress.c src/resume_engine.c src/subtitle.c src/sub_case.c src/ass_render.c src/media_clock.c src/js.c src/jsw.c tests/engines_rebuilt.c -o /tmp/bn-engines-rebuilt
/tmp/bn-engines-rebuilt
