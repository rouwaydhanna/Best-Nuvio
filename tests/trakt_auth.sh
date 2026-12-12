#!/bin/bash
# Proactive renewal of the Trakt token. No SDL and no network: the test replaces
# rede_postar_st, dados_* and trakt_* with doubles; js/jsw are the real ones.
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# ${arr[@]+...}: macOS's bash 3.2 calls "${flags[@]}" unbound when the vector is
# empty and set -u is on.
cc tests/stubs_modules.c tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} src/trakt_auth.c src/js.c src/jsw.c \
  tests/trakt_auth_renew.c \
  -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -o /tmp/nuvio-traktauth-tests -O1 -g \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-traktauth-tests

# Per-profile link: trakt-p<N>.txt, migration of the old trakt.txt only to
# profile 1, profile switch with a thread in the air. Disk and network are in-memory doubles.
cc tests/stubs_modules.c tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} src/trakt_auth.c src/js.c src/jsw.c \
  tests/trakt_auth_profile.c \
  -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -o /tmp/nuvio-traktauth-perfil-tests -O1 -g -lpthread \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-traktauth-perfil-tests
