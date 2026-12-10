#!/bin/bash
# Runs the real app on Linux in a virtual 1920x1080 screen, presses keys like a
# remote, and saves a screenshot after each step (optionally a video).
#
#   bash tools/preview/preview.sh                       # Home, one shot
#   bash tools/preview/preview.sh "Down Down,Right Return"
#   bash tools/preview/preview.sh -o /tmp/shots --espera 30 --video "Right,Right Return"
#
# Keys: steps separated by spaces, keys inside a step by commas. One
# screenshot is taken at start (00.png) and one after each step (01.png ...).
# Key names are X keysyms: Up Down Left Right Return Escape BackSpace, plus
# F1..F12; a number waits that many ms (e.g. "Return,3000").
# The remote's coloured keys, as the app reads them on the PC build: see
# docs/DEVELOPING.md.
#
# Options:
#   -o DIR        where shots go (default /tmp/nuvio-preview)
#   --espera N    seconds to wait after launch before the first shot (default 20)
#   --passo N     seconds between a step and its shot (default 2)
#   --video       also record DIR/video.mp4 of the whole run (ffmpeg x11grab)
#   --deslogado   no fake session: shows the login screen
#   --dados DIR   reuse this NUVIO_DADOS folder (keeps settings between runs)
#   --rebuild     recompile even if the binary looks current
#
# What you get: the bundled catalog cache with its art, logged in as a fake
# user. No network calls succeed in a cloud session (TMDB, addons, Trakt are
# blocked), so what needs live data shows its empty/error state. The GPU is
# Mesa llvmpipe: layout, text and colour are faithful; frame timings are not
# (see docs/DEVELOPING.md). App log: DIR/nuvio.log.
#
# Needs: Xvfb (xvfb-run), ImageMagick (import), libx11-dev libxtst-dev, and the
# build deps of tools/compila-linux.sh. ffmpeg for --video.
set -eu
raiz="$(cd "$(dirname "$0")/../.." && pwd)"
saida=/tmp/nuvio-preview espera=20 passo=2 video=0 logado=1 dados="" rebuild=0
while [ $# -gt 0 ]; do
  case "$1" in
    -o) saida="$2"; shift 2 ;;
    --espera) espera="$2"; shift 2 ;;
    --passo) passo="$2"; shift 2 ;;
    --video) video=1; shift ;;
    --deslogado) logado=0; shift ;;
    --dados) dados="$2"; shift 2 ;;
    --rebuild) rebuild=1; shift ;;
    -h|--help) sed -n '2,/^set -eu/p' "$0" | sed '$d; s/^# \{0,1\}//'; exit 0 ;;
    -*) echo "preview: unknown option $1" >&2; exit 2 ;;
    *) break ;;
  esac
done
passos="${1:-}"
mkdir -p "$saida"; rm -f "$saida"/[0-9][0-9].png "$saida/video.mp4"

bin=/tmp/nuvio-linux tecla=/tmp/nuvio-tecla
if [ $rebuild = 1 ] || [ ! -x "$bin" ] || [ -n "$(find "$raiz/src" -newer "$bin" -name '*.[ch]' -print -quit)" ]; then
  echo "preview: compiling the app (about 30-60 s)..."
  NV_SAIDA="$bin" bash "$raiz/tools/compila-linux.sh"
fi
if [ ! -x "$tecla" ] || [ "$raiz/tools/preview/tecla.c" -nt "$tecla" ]; then
  cc "$raiz/tools/preview/tecla.c" -o "$tecla" -lX11 -lXtst
fi

if [ -z "$dados" ]; then dados="$(mktemp -d /tmp/nuvio-preview-dados-XXXXXX)"; fi
mkdir -p "$dados"
if [ $logado = 1 ] && [ ! -s "$dados/sessao.txt" ]; then
  # A session the app accepts offline: JWT whose payload is
  # {"sub":"demo","exp":9999999999}, a refresh token, and expiry 0.
  carga="$(printf '{"sub":"demo","exp":9999999999}' | base64 | tr -d '=\n' | tr '/+' '_-')"
  printf 'eyJhbGciOiJub25lIn0.%s.x\nrefresh\n0\n' "$carga" > "$dados/sessao.txt"
fi

export NUVIO_DADOS="$dados" SDL_VIDEODRIVER=x11 SDL_VIDEO_X11_FORCE_EGL=1 \
       SDL_OPENGL_ES_DRIVER=1 SDL_AUDIODRIVER=dummy
export NV_BIN="$bin" NV_TECLA="$tecla" NV_ARTE="$raiz/deploy/app/art" NV_SAIDA="$saida" \
       NV_ESPERA="$espera" NV_PASSO="$passo" NV_VIDEO="$video" NV_PASSOS="$passos"
xvfb-run -a -s "-screen 0 1920x1080x24" bash -c '
  set -u
  if [ "$NV_VIDEO" = 1 ]; then
    ffmpeg -loglevel error -y -f x11grab -video_size 1920x1080 -framerate 30 -i "$DISPLAY" \
      -c:v libx264 -preset veryfast -pix_fmt yuv420p "$NV_SAIDA/video.mp4" & GRAVA=$!
  fi
  "$NV_BIN" "$NV_ARTE" > "$NV_SAIDA/nuvio.log" 2>&1 & APP=$!
  sleep "$NV_ESPERA"
  import -window root "$NV_SAIDA/00.png"
  i=1
  for passo in $NV_PASSOS; do
    "$NV_TECLA" $(echo "$passo" | tr "," " ")
    sleep "$NV_PASSO"
    import -window root "$(printf "%s/%02d.png" "$NV_SAIDA" $i)"
    i=$((i + 1))
  done
  kill $APP 2>/dev/null; wait $APP 2>/dev/null
  if [ "$NV_VIDEO" = 1 ]; then kill -INT $GRAVA; wait $GRAVA 2>/dev/null; fi
  true
'
echo "preview: shots in $saida ($(ls "$saida"/[0-9][0-9].png | wc -l)), log $saida/nuvio.log, data $dados"
