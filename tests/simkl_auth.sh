#!/bin/bash
# Simkl link per profile (simkl-p<N>.txt). No SDL and no network: disk and
# network are in-memory doubles; js/jsw are the real ones.
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc ${flags[@]+"${flags[@]}"} src/simkl_auth.c src/js.c src/jsw.c \
  tests/simkl_auth_profile.c \
  -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -o /tmp/nuvio-simklauth-tests -O1 -g -lpthread \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-simklauth-tests
