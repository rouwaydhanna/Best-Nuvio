#!/bin/bash
# Runs the light tests in tests/, in parallel, on macOS or Linux.
#
#   bash tools/test-all.sh              # whole suite
#   bash tools/test-all.sh visto home   # only tests/watched.sh and tests/home.sh
#   NV_JOBS=2 bash tools/test-all.sh    # fewer parallel jobs (default: CPU count)
#
# Each test's output goes to $NV_TEST_LOGS (default /tmp/nvtestes/<name>.log); the
# tail of a failing test, and the lines before it that name a failure, are
# printed at the end. Tests run side by side: a test must not run another one
# (tests/a.sh calling tests/b.sh), or both write the same files in /tmp.
#
# A test that needs something not every machine has says so in a header line,
#   # needs: emcc        (Emscripten SDK, the Tizen/wasm tests)
#   # needs: net        (real network; run them with NV_TESTES_REDE=1)
#   # needs: macos       (builds with -D__APPLE__ / Mac-only APIs)
#   # needs: sips        (macOS image tool)
#   # needs: netflixsans (the proprietary font in deploy/app/fonts)
#   # needs: node10      (LEGACY_NODE pointing at a Node 10 binary)
#   # needs: gstreamer   (its headers and appsrc: tools/ci-deps.sh)
#   # needs: service-build (npm ci --prefix tools/service-build first)
# and is reported as "skip" when it's missing. Exit code 77 also means skip.
#
# tests/known.txt lists tests known to fail today (one name per line, with
# the reason). They still run and are reported as "known"; they don't fail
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
# Compiled objects shared by the tests of this run, and one lock file per CPU so
# that compilers never outnumber them (tests/bin/cc).
cpus="$( (nproc || sysctl -n hw.ncpu) 2>/dev/null || echo 4)"
export NV_OBJS NV_CC_SLOTS
NV_OBJS="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-test-objs-XXXXXX")"; NV_CC_SLOTS="$NV_OBJS/cpus"
mkdir "$NV_CC_SLOTS"; for i in $(seq "$cpus"); do : > "$NV_CC_SLOTS/$i"; done
conhecidas="$(mktemp)"
trap 'rm -rf "$NV_OBJS" "$conhecidas"' EXIT
logs="${NV_TEST_LOGS:-/tmp/nvtestes}"
mkdir -p "$logs"
jobs="${NV_JOBS:-$( (nproc || sysctl -n hw.ncpu) 2>/dev/null || echo 4)}"

if [ $# -gt 0 ]; then
  list=(); for n in "$@"; do list+=("tests/${n%.sh}.sh"); done
else
  list=()
  for f in tests/*.sh; do
    case "$(basename "$f")" in
      *_shot.sh|cinematic.sh|director.sh|webp-tizen.sh|tizen-clock.sh|saved_panel_perf.sh) continue;;
    esac
    list+=("$f")
  done
fi

has() {
  case "$1" in
    emcc) command -v emcc >/dev/null || [ -f "${EMSDK_DIR:-$HOME/emsdk}/emsdk_env.sh" ] ;;
    macos) [ "$(uname -s)" = Darwin ] ;;
    net) [ "${NV_TESTES_REDE:-0}" = 1 ] ;;
    sips) command -v sips >/dev/null ;;
    netflixsans) [ -s deploy/app/fonts/NetflixSans-Regular.otf ] ;;
    node10) [ -n "${LEGACY_NODE:-}" ] ;;
    gstreamer) pkg-config --exists gstreamer-1.0 gstreamer-base-1.0 2>/dev/null ;;
    service-build) [ -d tools/service-build/node_modules ] ;;
    *) return 1 ;;
  esac
}
run_test() {
  local f="$1" n; n="$(basename "$f" .sh)"
  local t0=$SECONDS rc=0 p
  for p in $(sed -n 's/^# needs: *//p' "$f" | tr ',' ' '); do
    if ! has "$p"; then printf '%-9s %s (needs: %s)\n' skip "$n" "$p"; return; fi
  done
  timeout 600 bash "$f" >"$logs/$n.log" 2>&1 || rc=$?
  local r=ok
  if [ $rc = 77 ]; then r=skip
  elif grep -qx "$n" "$conhecidas"; then
    if [ $rc = 0 ]; then r=PASSES-NOW; else r=known; fi
  elif [ $rc != 0 ]; then r=FAIL; fi
  printf '%-9s %s (%ss)\n' "$r" "$n" "$((SECONDS - t0))"
}
sed 's/[[:space:]]*#.*//;/^$/d' tests/known.txt > "$conhecidas" 2>/dev/null || :
export -f run_test has; export logs conhecidas
printf '%s\n' "${list[@]}" | xargs -P "$jobs" -I{} bash -c 'run_test "$1"' _ {} | tee "$logs/_results.txt"

failures=$(grep -c '^FAIL' "$logs/_results.txt")
for n in $(awk '/^FAIL/{print $2}' "$logs/_results.txt"); do
  echo; echo "==== FAIL $n ($logs/$n.log)"
  # What went wrong can be far above the end: GitHub's log has only this.
  head -n -15 "$logs/$n.log" | grep -nE 'FAIL|FALH|ERRO|rror:|ssert|Segmentation' | grep -v 'EGL' | head -12
  tail -15 "$logs/$n.log"
done
echo
for n in $(awk '/^PASSES-NOW/{print $2}' "$logs/_results.txt"); do
  echo "NOTE: $n is in tests/known.txt but passes now; take it off the list."
done
c() { grep -c "^$1" "$logs/_results.txt"; }
echo "$(c ok) ok, $(c skip) skipped, $(c known) known failures, $failures failed"
[ "$failures" = 0 ]
