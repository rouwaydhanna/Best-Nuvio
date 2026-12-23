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
# F1..F12; a number waits that many ms (e.g. "Return,3000"); "hold" before a
# key makes it a long press ("hold,Return").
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
#   --mock        serve the bundled art as a real addon (mock_addon.py): Home rows
#                 and title pages with names, synopses, episodes and sources
#   --film FILE   with --mock: every source plays this file (any FFmpeg format)
#   --tmdb        with --mock: the same titles as TMDB, metahub and Trakt too (Find's rows
#                 and details, recommendations from a watch history)
#   --rebuild     recompile even if the binary looks current
#
# What you get: the bundled catalog cache with its art, logged in as a fake
# user. No network calls succeed in a cloud session (TMDB, addons, Trakt are
# blocked), so what needs live data shows its empty/error state. The GPU is
# Mesa llvmpipe: layout, text and colour are faithful; frame timings are not
# (see docs/DEVELOPING.md). App log: DIR/nuvio.log.
#
# Needs: Xvfb (xvfb-run), ImageMagick (import), libx11-dev libxtst-dev, and the
# build deps of tools/build-linux.sh. ffmpeg for --video.
set -eu
root="$(cd "$(dirname "$0")/../.." && pwd)"
out=/tmp/nuvio-preview wait=20 step=2 video=0 logado=1 data="" rebuild=0 mock=0 film="" tmdb=0
while [ $# -gt 0 ]; do
  case "$1" in
    -o) out="$2"; shift 2 ;;
    --espera) wait="$2"; shift 2 ;;
    --passo) step="$2"; shift 2 ;;
    --video) video=1; shift ;;
    --deslogado) logado=0; shift ;;
    --dados) data="$2"; shift 2 ;;
    --mock) mock=1; shift ;;
    --tmdb) mock=1; tmdb=1; shift ;;
    --film) mock=1; film="$(realpath "$2")"; shift 2 ;;
    --rebuild) rebuild=1; shift ;;
    -h|--help) sed -n '2,/^set -eu/p' "$0" | sed '$d; s/^# \{0,1\}//'; exit 0 ;;
    -*) echo "preview: unknown option $1" >&2; exit 2 ;;
    *) break ;;
  esac
done
steps="${1:-}"
mkdir -p "$out"; rm -f "$out"/[0-9][0-9].png "$out/video.mp4"

bin=/tmp/nuvio-linux key=/tmp/nuvio-tecla
if [ $rebuild = 1 ] || [ ! -x "$bin" ] || [ -n "$(find "$root/src" -newer "$bin" -name '*.[ch]' -print -quit)" ]; then
  echo "preview: compiling the app (about 30-60 s)..."
  NV_SAIDA="$bin" bash "$root/tools/build-linux.sh"
fi
if [ ! -x "$key" ] || [ "$root/tools/preview/key.c" -nt "$key" ]; then
  cc "$root/tools/preview/key.c" -o "$key" -lX11 -lXtst
fi

if [ -z "$data" ]; then data="$(mktemp -d /tmp/nuvio-preview-dados-XXXXXX)"; fi
mkdir -p "$data"
if [ $logado = 1 ] && [ ! -s "$data/sessao.txt" ]; then
  # A session the app accepts offline: JWT whose payload is
  # {"sub":"demo","exp":9999999999}, a refresh token, and expiry 0.
  load="$(printf '{"sub":"demo","exp":9999999999}' | base64 | tr -d '=\n' | tr '/+' '_-')"
  printf 'eyJhbGciOiJub25lIn0.%s.x\nrefresh\n0\n' "$load" > "$data/sessao.txt"
fi

art="$root/deploy/app/art"
if [ $mock = 1 ]; then
  # A copy of art/ (links) that also lists the mock addon; fonts/ sits next to it.
  port=$((20000 + RANDOM % 20000)); mk="$(mktemp -d /tmp/nuvio-preview-mock-XXXXXX)"
  mkdir "$mk/art"; ln -s "$art"/* "$mk/art/"; ln -s "$root/deploy/app/fonts" "$mk/fonts"
  printf 'Mock\thttp://127.0.0.1:%s/manifest.json\t1\t1\t0\n' "$port" > "$mk/art/addons.txt"
  python3 "$root/tools/preview/mock_addon.py" "$port" "$art" $film & mockpid=$!
  trap 'kill $mockpid 2>/dev/null' EXIT
  art="$mk/art"
  if [ $tmdb = 1 ]; then
    export NV_FAKE_NET="http://127.0.0.1:$port"
    echo 0123456789abcdef0123456789abcdef > "$mk/art/tmdb.txt"; printf 'mock\tmock\n' > "$mk/art/trakt.txt"
  fi
fi

export NUVIO_DADOS="$data" SDL_VIDEODRIVER=x11 SDL_VIDEO_X11_FORCE_EGL=1 \
       SDL_OPENGL_ES_DRIVER=1 SDL_AUDIODRIVER=dummy
export NV_BIN="$bin" NV_TECLA="$key" NV_ARTE="$art" NV_SAIDA="$out" \
       NV_ESPERA="$wait" NV_PASSO="$step" NV_VIDEO="$video" NV_PASSOS="$steps"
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
  for step in $NV_PASSOS; do
    "$NV_TECLA" $(echo "$step" | tr "," " ")
    sleep "$NV_PASSO"
    import -window root "$(printf "%s/%02d.png" "$NV_SAIDA" $i)"
    i=$((i + 1))
  done
  kill $APP 2>/dev/null; wait $APP 2>/dev/null
  if [ "$NV_VIDEO" = 1 ]; then kill -INT $GRAVA; wait $GRAVA 2>/dev/null; fi
  true
'
echo "preview: shots in $out ($(ls "$out"/[0-9][0-9].png | wc -l)), log $out/nuvio.log, data $data"
