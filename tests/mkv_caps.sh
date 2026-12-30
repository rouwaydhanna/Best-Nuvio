#!/bin/bash
# src/net_url.c goes along with src/net.c: net.c prints a redacted URL in the log and
# the redaction lives in that file (see its header). Whoever compiles by glob of
# src/*.c does not need to think about this; whoever lists sources by hand does.
set -eu
cd "$(dirname "$0")/.."
cc -Isrc tests/mkv_caps.c src/audio_kind.c src/langs.c src/net.c src/net_url.c -o /tmp/nuvio-mkv-caps-tests \
  -I/opt/homebrew/include -Wno-deprecated-declarations 2>/dev/null || \
cc -Isrc tests/mkv_caps.c src/audio_kind.c src/langs.c src/net.c src/net_url.c -o /tmp/nuvio-mkv-caps-tests -I/opt/homebrew/include
/tmp/nuvio-mkv-caps-tests
