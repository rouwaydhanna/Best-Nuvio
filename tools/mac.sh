#!/bin/bash
# Builds and runs the Native Lab on the Mac, with the same art folder as the TV package.
#
# The Lab's session stays in ~/.nuvio-native-enhanced-lab by default, separate
# from the original fork and from Enhanced web. NUVIO_DADOS lets you change that folder.
#
# To test as a NEW user (the first run of whoever installs),
# point the variable at an empty folder:
#     NUVIO_DADOS=/tmp/nuvio-novo bash tools/mac.sh
#
# On the Mac, FFmpeg decodes the video in the same player to test controls,
# progress and sources. --build only compiles, without opening another window.
set -e
cd "$(dirname "$0")/.."
# tools/env.sh encontra a configuracao existente; NUVIO_PROPERTIES pode
# selecionar outro arquivo explicitamente.
for face in Regular Medium; do
  [ -s "deploy/app/fonts/NetflixSans-$face.otf" ] || {
    echo "Falta NetflixSans-$face.otf em deploy/app/fonts; o player nao exibiria a fonte escolhida" >&2
    exit 2
  }
done
tools/env.sh --require-core >/dev/null
node tools/service-build.cjs
if ! pkg-config --exists libavformat libavcodec libavutil libswscale libswresample; then
  echo "FFmpeg de desenvolvimento ausente (pkg-config libavformat/libavcodec/libswscale/libswresample)" >&2
  exit 1
fi
FF_CFLAGS=$(pkg-config --cflags libavformat libavcodec libavutil libswscale libswresample)
FF_LIBS=$(pkg-config --libs libavformat libavcodec libavutil libswscale libswresample)
read -r -a FF_CFLAGS_ARR <<< "$FF_CFLAGS"
read -r -a FF_LIBS_ARR <<< "$FF_LIBS"
ASS_CFLAGS_ARR=()
ASS_LIBS_ARR=()
if pkg-config --exists libass; then
  read -r -a ASS_CFLAGS_ARR <<< "$(pkg-config --cflags libass)"
  read -r -a ASS_LIBS_ARR <<< "$(pkg-config --libs libass)"
  ASS_CFLAGS_ARR+=(-DNV_ASS_LIBASS)
fi
# Cada macro precisa ser UM argumento do compilador. O eval anterior quebrava
# SIMKL_APP_NAME="Better Nuvio" no espaco e impedia abrir o teste no Mac.
ENV_FILE=$(mktemp)
trap 'rm -f "$ENV_FILE"' EXIT
tools/env.sh --env-file "$ENV_FILE"
DEFINES=()
while IFS='=' read -r chave valor; do
  valor=${valor//\\/\\\\}
  valor=${valor//\"/\\\"}
  DEFINES+=("-D${chave}=\"${valor}\"")
done < "$ENV_FILE"
rm -f "$ENV_FILE"
trap - EXIT
export NUVIO_DADOS="${NUVIO_DADOS:-$HOME/.nuvio-native-enhanced-lab}"
BIN=/tmp/nuvio-native-enhanced-lab-mac
cc src/*.c -o "$BIN" -O1 -g "${DEFINES[@]}" "${FF_CFLAGS_ARR[@]}" \
  -DNV_MAC_VIDEO "${ASS_CFLAGS_ARR[@]}" \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz "${FF_LIBS_ARR[@]}" "${ASS_LIBS_ARR[@]}" \
  -framework OpenGL -Wno-deprecated-declarations -Wno-macro-redefined
if [ "${1:-}" = "--build" ]; then
  echo "Binário Mac atualizado: $BIN"
  exit 0
fi
echo "Abrindo Better Nuvio (dados: $NUVIO_DADOS)"
# On webOS the plugin service is woken by Luna; on the Mac there is no Luna.
# Starting the same local executor before the app lets you test plugins on the PC build.
PLUGIN_PID=""
if command -v node >/dev/null 2>&1 &&
   ! curl --silent --fail --max-time 1 http://127.0.0.1:2742/health >/dev/null 2>&1; then
  mkdir -p "$NUVIO_DADOS"
  (umask 077; NUVIO_PLUGIN_STANDALONE=1 node plugin-service/runtime/service.cjs \
    >"$NUVIO_DADOS/plugin-service.log" 2>&1) &
  PLUGIN_PID=$!
  for tentativa in 1 2 3 4 5 6 7 8 9 10; do
    if curl --silent --fail --max-time 1 http://127.0.0.1:2742/health >/dev/null 2>&1; then
      break
    fi
    sleep 0.1
  done
fi
encerrar_plugin() { if [ -n "$PLUGIN_PID" ]; then kill "$PLUGIN_PID" 2>/dev/null || true; fi; }
trap encerrar_plugin EXIT
"$BIN" "$(pwd)/deploy/app/art" "$@"
