#!/bin/bash
# Per-addon catalog quota rule (src/cat_quota.c), no network or SDL.
#
#   bash tests/cat_quota.sh
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc ${flags[@]+"${flags[@]}"} src/cat_quota.c tests/cat_quota.c \
  -Isrc -o /tmp/nuvio-cotacat-tests -O1 -g \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-cotacat-tests
