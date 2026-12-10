#!/bin/bash
# Compiles the whole app for Linux (desktop GL window, FFmpeg video like the
# Mac preview). Used by CI to prove every source file still builds, and by
# tools/preview/ to get a binary to screenshot.
#
#   bash tools/compila-linux.sh            # -> /tmp/nuvio-linux
#   NV_SAIDA=/path/bin bash tools/compila-linux.sh
#   NV_OTIM=-O0 bash tools/compila-linux.sh  # faster compile (default -O1)
#
# Needs (Ubuntu): libsdl2-dev libsdl2-image-dev libsdl2-ttf-dev libass-dev
# libavcodec-dev libavformat-dev libavutil-dev libswscale-dev
# libswresample-dev zlib1g-dev libgl-dev. Credentials are empty: the binary
# runs logged out unless tools/preview/ fakes a session.
set -eu
cd "$(dirname "$0")/.."
saida="${NV_SAIDA:-/tmp/nuvio-linux}"
versao="$(sed -n 's/.*"version" *: *"\([^"]*\)".*/\1/p' deploy/app/appinfo.json | head -1)"
ff="libass libavformat libavcodec libavutil libswscale libswresample"
# shellcheck disable=SC2046
cc src/*.c -o "$saida" ${NV_OTIM:--O1} -g -Wall -Wno-misleading-indentation \
  -DNV_MAC_VIDEO -DNV_ASS_LIBASS "-DNV_VERSAO=\"${versao:-dev}\"" \
  -DNV_SUPABASE_URL='""' -DNV_SUPABASE_ANON_KEY='""' -DNV_TV_LOGIN_BASE='""' \
  -DNV_TRAKT_CLIENT_ID='""' -DNV_TRAKT_CLIENT_SECRET='""' \
  -DNV_SIMKL_CLIENT_ID='""' -DNV_SIMKL_APP='""' -DNV_TMDB_API_KEY='""' \
  -I/usr/include/SDL2 $(pkg-config --cflags $ff) \
  $(pkg-config --libs $ff) -lSDL2 -lSDL2_image -lSDL2_ttf -lz -lGL -lpthread -lm \
  2>/tmp/nuvio-linux-avisos.txt || { cat /tmp/nuvio-linux-avisos.txt >&2; exit 1; }
[ -n "${NV_VER_AVISOS:-}" ] && cat /tmp/nuvio-linux-avisos.txt >&2
echo "build ok: $saida ($(grep -c 'warning:' /tmp/nuvio-linux-avisos.txt || true) warnings, list in /tmp/nuvio-linux-avisos.txt)"
