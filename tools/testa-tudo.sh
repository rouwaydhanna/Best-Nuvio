#!/bin/bash
# Runs the light tests in tests/, in parallel, on macOS or Linux.
#
#   bash tools/testa-tudo.sh              # whole suite
#   bash tools/testa-tudo.sh visto home   # only tests/visto.sh and tests/home.sh
#   NV_JOBS=2 bash tools/testa-tudo.sh    # fewer parallel jobs (default: CPU count)
#
# Each test's output goes to $NV_TEST_LOGS (default /tmp/nvtestes/<name>.log); the
# tail of a failing test is printed at the end.
#
# A test that needs something not every machine has says so in a header line,
#   # precisa: emcc        (Emscripten SDK, the Tizen/wasm tests)
#   # precisa: rede        (real network; run them with NV_TESTES_REDE=1)
#   # precisa: macos       (builds with -D__APPLE__ / Mac-only APIs)
#   # precisa: sips        (macOS image tool)
#   # precisa: netflixsans (the proprietary font in deploy/app/fonts)
#   # precisa: node10      (LEGACY_NODE pointing at a Node 10 binary)
#   # precisa: service-build (npm ci --prefix tools/service-build first)
# and is reported as "skip" when it's missing. Exit code 77 also means skip.
#
# tests/conhecidas.txt lists tests known to fail today (one name per line, with
# the reason). They still run and are reported as "conhecida"; they don't fail
# the run. When one starts passing, the run says so: take it off the list.
#
# On Linux without a display, the whole run goes under xvfb-run (several
# tests open an SDL/GL window).
#
# tests/bin goes first on PATH: its `cc` drops the Mac-only flags the scripts
# carry (-framework, -dead_strip, Homebrew paths) when running on Linux.
#
# Not run (they don't work as a gatekeeper):
#   *_shot / cinematic / director  -> need art and a GL window, judged by eye
#   webp-tizen                     -> starts a server and NEVER exits
#   tizen-clock                    -> depends on the target's clock
#   salvospainel_perf              -> a per-frame measurement to compare trees
cd "$(dirname "$0")/.."
if [ "$(uname -s)" = Linux ] && [ -z "${DISPLAY:-}" ] && [ -z "${NV_SEM_XVFB:-}" ] \
   && command -v xvfb-run >/dev/null; then
  export NV_SEM_XVFB=1
  exec xvfb-run -a -s "-screen 0 1920x1080x24" bash "$0" "$@"
fi
if [ "$(uname -s)" = Linux ]; then
  export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-$(mktemp -d)}"
  export SDL_AUDIODRIVER="${SDL_AUDIODRIVER:-dummy}"
  # GL tests: the Linux build draws with GLES2 (like the TV); under Xvfb that
  # means Mesa's EGL + GLES, same as the preview.
  export SDL_VIDEO_X11_FORCE_EGL="${SDL_VIDEO_X11_FORCE_EGL:-1}" SDL_OPENGL_ES_DRIVER="${SDL_OPENGL_ES_DRIVER:-1}"
fi
export PATH="$PWD/tests/bin:$PATH"
logs="${NV_TEST_LOGS:-/tmp/nvtestes}"
mkdir -p "$logs"
jobs="${NV_JOBS:-$( (nproc || sysctl -n hw.ncpu) 2>/dev/null || echo 4)}"

if [ $# -gt 0 ]; then
  lista=(); for n in "$@"; do lista+=("tests/${n%.sh}.sh"); done
else
  lista=()
  for f in tests/*.sh; do
    case "$(basename "$f")" in
      *_shot.sh|cinematic.sh|director.sh|webp-tizen.sh|tizen-clock.sh|salvospainel_perf.sh) continue;;
    esac
    lista+=("$f")
  done
fi

tem() {
  case "$1" in
    emcc) command -v emcc >/dev/null || [ -f "${EMSDK_DIR:-$HOME/emsdk}/emsdk_env.sh" ] ;;
    macos) [ "$(uname -s)" = Darwin ] ;;
    rede) [ "${NV_TESTES_REDE:-0}" = 1 ] ;;
    sips) command -v sips >/dev/null ;;
    netflixsans) [ -s deploy/app/fonts/NetflixSans-Regular.otf ] ;;
    node10) [ -n "${LEGACY_NODE:-}" ] ;;
    service-build) [ -d tools/service-build/node_modules ] ;;
    *) return 1 ;;
  esac
}
roda() {
  local f="$1" n; n="$(basename "$f" .sh)"
  local t0=$SECONDS rc=0 p
  for p in $(sed -n 's/^# precisa: *//p' "$f" | tr ',' ' '); do
    if ! tem "$p"; then printf '%-9s %s (precisa: %s)\n' skip "$n" "$p"; return; fi
  done
  timeout 600 bash "$f" >"$logs/$n.log" 2>&1 || rc=$?
  local r=ok
  if [ $rc = 77 ]; then r=skip
  elif grep -qx "$n" "$conhecidas"; then
    if [ $rc = 0 ]; then r=PASSOU-JA; else r=conhecida; fi
  elif [ $rc != 0 ]; then r=FALHA; fi
  printf '%-9s %s (%ss)\n' "$r" "$n" "$((SECONDS - t0))"
}
conhecidas="$(mktemp)"; sed 's/[[:space:]]*#.*//;/^$/d' tests/conhecidas.txt > "$conhecidas" 2>/dev/null || :
export -f roda tem; export logs conhecidas
printf '%s\n' "${lista[@]}" | xargs -P "$jobs" -I{} bash -c 'roda "$1"' _ {} | tee "$logs/_resultado.txt"

falhas=$(grep -c '^FALHA' "$logs/_resultado.txt")
for n in $(awk '/^FALHA/{print $2}' "$logs/_resultado.txt"); do
  echo; echo "==== FALHA $n ($logs/$n.log)"; tail -15 "$logs/$n.log"
done
echo
for n in $(awk '/^PASSOU-JA/{print $2}' "$logs/_resultado.txt"); do
  echo "NOTE: $n is in tests/conhecidas.txt but passes now; take it off the list."
done
c() { grep -c "^$1" "$logs/_resultado.txt"; }
echo "$(c ok) ok, $(c skip) skipped, $(c conhecida) known failures, $falhas failed"
[ "$falhas" = 0 ]
