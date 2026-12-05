#!/bin/bash
# Xtream Codes (src/xtream.c): per-profile registration, channel list and
# playback URL, with network and disk doubled. See tests/xtream.c.
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc ${flags[@]+"${flags[@]}"} ${NUVIO_CFLAGS:-} src/xtream.c src/js.c tests/xtream.c \
  -Isrc -o /tmp/nuvio-xtream-tests -O1 -g -Wall -Wextra -lpthread \
  -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-xtream-tests
# Again with the Tizen branch on (#112): the http list has to go out through the
# recommendations service's proxy, and the rest (https, video) directly.
cc ${flags[@]+"${flags[@]}"} ${NUVIO_CFLAGS:-} src/xtream.c src/js.c tests/xtream.c \
  -Isrc -o /tmp/nuvio-xtream-tests-tizen -O1 -g -Wall -Wextra -lpthread \
  -Wno-deprecated-declarations -Wno-macro-redefined \
  -DNV_XTREAM_PROXY_TESTE '-DNV_REC_URL="https://rec.teste"'
/tmp/nuvio-xtream-tests-tizen
