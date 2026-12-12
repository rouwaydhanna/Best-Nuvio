#!/bin/bash
# Builds for Samsung Tizen: WebAssembly (Emscripten) inside a .wgt.
#
# WHY WASM AND NOT A NATIVE BINARY. Tizen Studio's TV profile only generates
# .wgt; a native .tpk is a mobile/wearable profile and the TV firmware refuses it without a
# partner certificate. Tizen .NET for TV is over and NaCl was discontinued in
# 2021. What Samsung offers instead is WebAssembly, from Tizen 5.5
# (2020 models). So "native on Tizen" = this same src/*.c compiled to
# WASM, with video through the AVPlay API behind a transparent canvas.
#
# UPSTREAM EMSDK, NOT SAMSUNG'S FORK. The fork only adds their WASM
# Player / ML APIs, which this port doesn't use — the video goes out through AVPlay in JS, which
# is an ordinary web app API. Upstream emcc produces standard WASM, which the TV's Chromium
# runs the same.
set -e
cd "$(dirname "$0")/.."

: "${EMSDK_DIR:=$HOME/emsdk}"
[ -f "$EMSDK_DIR/emsdk_env.sh" ] || {
  echo "tizen.sh: emsdk not found in $EMSDK_DIR" >&2
  echo "  git clone https://github.com/emscripten-core/emsdk ~/emsdk && cd ~/emsdk && ./emsdk install latest && ./emsdk activate latest" >&2
  exit 2
}
# shellcheck disable=SC1091
source "$EMSDK_DIR/emsdk_env.sh" >/dev/null 2>&1

# --alto-cache: the same variant as tools/arm.sh --alto-cache, for whoever has a
# Samsung with RAM to spare and wants to test the texture cache pinned at 300 MB
# (NV_TEX_MB_FIXED). Comes out in build/tizen-highcache, and the tizen-wgt.sh that follows
# inherits the folder and the name through the same variables. There the textures live
# in the GPU process, outside the wasm's 256 MiB heap — nobody measured how far
# the TV's browser holds up; and that is why it is a variant, not the default.
VARIANTE=""
# --leve: A/B DIAGNOSTIC BUILD (20/09/2026). A Samsung that ran 1.0.26 well
# hung on 1.3.2 and on 1.3.3, with no log. Between the two versions the thread pool
# went from 12 to 20 and four background jobs were born (notices channel,
# recommendations, periodic sync, focus GIF). This variant puts the pool back at 12
# and turns off the four (NV_LEVE in app.c/notices.c/home.c) so the
# person can compare with 1.0.26 and with the normal one. Not for publishing.
POOL=20
if [ "${1:-}" = "--leve" ]; then
  VARIANTE="leve"
  POOL=12
  export NUVIO_EXTRA_CFLAGS="${NUVIO_EXTRA_CFLAGS:-} -DNV_LIGHT=1"
  export NUVIO_SAIDA="${NUVIO_SAIDA:-build/tizen-leve}"
  export NUVIO_WGT_NOME="${NUVIO_WGT_NOME:-NuvioTV-native-leve}"
  echo "tizen.sh: LIGHT variant (pool 12, no background jobs) -> $NUVIO_SAIDA"
fi
if [ "${1:-}" = "--alto-cache" ] || [ "${1:-}" = "--high-cache" ]; then
  VARIANTE="highcache"
  export NUVIO_EXTRA_CFLAGS="${NUVIO_EXTRA_CFLAGS:-} -DNV_TEX_MB_FIXED=300"
  export NUVIO_SAIDA="${NUVIO_SAIDA:-build/tizen-highcache}"
  export NUVIO_WGT_NOME="${NUVIO_WGT_NOME:-NuvioTV-native-highcache}"
  echo "tizen.sh: variante ALTO CACHE (300 MB de texturas) -> $NUVIO_SAIDA"
fi
SAIDA="${NUVIO_SAIDA:-build/tizen}"
mkdir -p "$SAIDA"

# The same server -D flags as the Mac and the LG TV. The main package has to fail
# before emcc if URL, anon key or login base are empty. Diagnostic
# harnesses are not releases: they have to declare the opt-out explicitly.
if [ "${NUVIO_TIZEN_DIAGNOSTIC:-0}" = "1" ]; then
  ENV_D=$(tools/env.sh --allow-unconfigured)
  echo "tizen.sh: diagnostico explicito — guarda de configuracao desativada"
else
  ENV_D=$(tools/env.sh --require-core)
fi

# -lidbfs.js IS NOT OPTIONAL. Without it the IDBFS object simply doesn't exist in the
# generated JS, FS.mount throws, and the only clue is the line "[dados] IDBFS nao
# montou" — the app keeps working and forgets the session on every reload, which on the
# Tizen target means redoing the QR login every time.
#
# REAL PTHREADS, not a cooperative emulation.
#
# The doubt was whether SharedArrayBuffer exists inside a .wgt — without it there is no
# pthread in the browser. Samsung DOCUMENTS the opposite: their WebAssembly page
# says to use exactly `-pthread -sUSE_PTHREADS=1 -sPTHREAD_POOL_SIZE=N`
# in a TV app. With that the 18 files that create threads (~40 pthread_create) stay
# UNTOUCHED, and src/addons.c's parallel fan-out stays parallel — it is what
# brought the source search down from 16.5 s, querying the addons at the same time.
#
# POOL 12 with STRICT=0: 4 source threads (ADD_FIOS) + subtitles + probe + sync +
# discovery + arts starting at startup. STRICT=0 lets it create beyond the pool
# instead of failing; the pool only avoids the pause of creating the worker on the spot.
#
# ONE KNOWN PENDING ISSUE: Samsung also passes `-s ENVIRONMENT_MAY_BE_TIZEN`,
# which only exists in their Emscripten fork. Upstream emcc doesn't know the
# flag. If the workers don't come up ON THE TV, this is where to look first — and the
# way out is to swap this emsdk for Samsung's fork, not to touch the C code.
#
# ASYNCIFY, not emscripten_set_main_loop: the frame loop in src/main.c has
# ~140 lines of telemetry with state in local variables, and splitting it into a
# callback would trade a 6-line change for a rewrite. The cost is
# size and a bit of performance — both to be measured on the TV, not assumed.
#
# 256 MiB RESERVED UP FRONT, NO GROWTH.
# The photo of the TV from 2026-09-05 shows the heap stuck at 134217728 bytes:
# Memory.grow is refused, malloc fails and a new pthread aborts in the profiler.
# Each active thread reserves 8 MiB of stack, plus TLS; idle pool workers
# are not equivalent to allocated C stacks. Art, catalog and images also
# compete for the heap. tests/tizen-memory.sh reproduces pressure without growth.
# 256 MiB pass the local test; the reservation still needs to be accepted on the TV.
# ABORTING_MALLOC avoids proceeding with NULL: this SDK uses malloc without checking
# in pthread_create, later causing the misleading corruption error at address 0.
# Do not reduce stacks without measuring usage, nor re-enable growth based only on the Mac.
#
# THE ART GOES IN THE PACKAGE, but only a piece of it. deploy/app/art is 236 MB, and
# collections/ (165 MB) is the CURATED catalog of whoever packages — whoever installed
# would see someone else's collection. tools/tizen-art.sh chooses what can leave
# here and ABORTS if a credential or personal catalog gets into the stage.
#
# Without this the app opens with a black rectangle in place of every icon, button, logo,
# cast photo and episode thumbnail: MEASURED in the browser, with the log
# repeating "[tex] decode falhou ... No such file or directory".
ARTE=$(bash tools/tizen-art.sh)

# ONLY png and jpg in SDL2_IMAGE_FORMATS, and NOT webp: Emscripten has no
# libwebp port, and asking for "webp" breaks SDL_image's own build ("webp/decode.h
# file not found"). The 41 webp badges are converted to png by tizen-art.sh.
#
# NETWORK ART IN WEBP doesn't go through tizen-art.sh — it comes from the addon at
# run time, and a posters addon sends webp. What reads that case is src/webp.c,
# which on the Emscripten target hands the file back to the browser itself
# (createImageBitmap) instead of looking for a libwebp that doesn't exist in WASM.
#
# AND DON'T PUT A COMMENT INSIDE THE ARGUMENT LIST below: a `#` in the middle of
# a line continued by `\` ends the command there. The shell then runs the
# rest as a loose command ("-sSDL2_IMAGE_FORMATS=[...]: command not found"),
# emcc runs without the following arguments — including without --preload-file — and the
# build COMES OUT, crooked, with no art at all. I lost a whole round on this.

# Chrome 76 has BigInt in JS, but NOT i64 passing between JS and WASM
# (Chrome 85). clock_gettime in marco_iniciar is the first call that uses it:
# the module instantiates and creates GL, then fails with "wasm function signature
# contains illegal type". esbuild doesn't change the .wasm's ABI; WASM_BIGINT=0
# makes emcc convert those parameters to pairs of i32. Regression:
# tests/tizen-clock.sh, using a V8 older than the support for that integration.

# OPTIONAL LOG COLLECTOR. With NUVIO_LOG_URL set, the shell receives the address
# and the app starts SENDING the log instead of depending on a screen photo. Without the
# variable the placeholder stays in the file and the upload isn't even armed — off by
# default because an app log carries the watched title and the source URL.
#
#   NUVIO_LOG_URL=http://192.168.1.10:8899/log bash tools/tizen.sh
SHELL_USADO="${NUVIO_TIZEN_SHELL:-tools/tizen-shell.html}"
if [ -n "${NUVIO_LOG_URL:-}" ]; then
  SHELL_USADO="$SAIDA/shell-com-log.html"
  sed "s|@NUVIO_LOG_URL@|${NUVIO_LOG_URL}|" tools/tizen-shell.html > "$SHELL_USADO"
  echo "tizen.sh: log will be sent to $NUVIO_LOG_URL"
fi
# DIAGNOSTIC BUILD: NUVIO_DIAG_TOKEN (the recommendations worker's
# DIAG_TOKEN) arms in the shell the automatic upload of the log to
# NUVIO_REC_URL/v1/registro. Never in the release: see the note in tizen-shell.html.
if [ -n "${NUVIO_DIAG_TOKEN:-}" ]; then
  PROP="${NUVIO_PROPERTIES:-$(cd "$(dirname "$0")/../.." && pwd)/NuvioWeb-0.3.38-beta/local.properties}"
  REC_URL=$(sed -n 's/^[[:space:]]*NUVIO_REC_URL[[:space:]]*=[[:space:]]*//p' "$PROP" | head -1 | tr -d '\r"')
  [ -n "$REC_URL" ] || { echo "tizen.sh: NUVIO_REC_URL ausente no local.properties" >&2; exit 1; }
  DIAG_SHELL="$SAIDA/shell-diag.html"
  sed -e "s|@NUVIO_DIAG_TOKEN@|${NUVIO_DIAG_TOKEN}|" -e "s|@NUVIO_REC_URL@|${REC_URL}|" "$SHELL_USADO" > "$DIAG_SHELL"
  SHELL_USADO="$DIAG_SHELL"
  echo "tizen.sh: DIAGNOSTIC BUILD — log uploads on its own to $REC_URL"
fi

EXTRA_SOURCES="${NUVIO_TIZEN_EXTRA_SOURCES:-}"
SOURCES="src/*.c"
if [ -n "${NUVIO_TIZEN_EXCLUDE_MAIN:-}" ]; then
  SOURCES=""
  for source in src/*.c; do
    [ "$source" = "src/main.c" ] || SOURCES="$SOURCES $source"
  done
fi
ASS_ROOT_REAL="${NUVIO_ASS_ROOT:-$PWD/build/ass-wasm}"
ASS_ROOT="$ASS_ROOT_REAL"
ASS_CFLAGS=""
ASS_LIBS=""
if [ "${NUVIO_ASS_LIBASS:-1}" = "1" ]; then
  if [ ! -f "$ASS_ROOT_REAL/include/ass/ass.h" ] || [ ! -f "$ASS_ROOT_REAL/lib/libass.a" ]; then
    echo "tizen.sh: libass WASM ausente em $ASS_ROOT_REAL" >&2
    echo "  run tools/build-ass-wasm.sh after activating emsdk, or use NUVIO_ASS_LIBASS=0 only for diagnostics" >&2
    exit 2
  fi
  # The emcc flags go into the eval below; a checkout path with spaces
  # becomes two arguments even inside ASS_CFLAGS. The symlink stays outside the
  # repository and never replaces a preexisting path that we don't control.
  ASS_ROOT_SHORT="${TMPDIR:-/tmp}/nuvio-ass-wasm-root-$(id -u)"
  ASS_ROOT_CANON=$(cd "$ASS_ROOT_REAL" && pwd -P)
  if [ -L "$ASS_ROOT_SHORT" ]; then
    [ "$(readlink "$ASS_ROOT_SHORT")" = "$ASS_ROOT_CANON" ] || {
      echo "tizen.sh: symlink libass inesperado em $ASS_ROOT_SHORT" >&2
      exit 2
    }
  elif [ -e "$ASS_ROOT_SHORT" ]; then
    echo "tizen.sh: temporary libass path already exists and isn't a symlink: $ASS_ROOT_SHORT" >&2
    exit 2
  else
    ln -s "$ASS_ROOT_CANON" "$ASS_ROOT_SHORT"
  fi
  ASS_ROOT="$ASS_ROOT_SHORT"
  ASS_CFLAGS="-DNV_ASS_LIBASS -I$ASS_ROOT/include"
  ASS_LIBS="-L$ASS_ROOT/lib -Wl,--start-group -lass -lharfbuzz -lfribidi -lfreetype -Wl,--end-group"
fi
eval emcc $SOURCES ${EXTRA_SOURCES} -o "$SAIDA/index.html" -O2 "$ENV_D" ${NUVIO_EXTRA_CFLAGS:-} $ASS_CFLAGS $ASS_LIBS \
  -sWASM_BIGINT=0 \
  -sUSE_SDL=2 -sUSE_SDL_IMAGE=2 -sUSE_SDL_TTF=2 -sUSE_LIBJPEG=1 \
  `# emscripten zlib: epg.c inflates epgshare01's XMLTV .gz with inflate.` \
  -sUSE_ZLIB=1 \
  -sSDL2_IMAGE_FORMATS='["png","jpg"]' \
  -sMAX_WEBGL_VERSION=1 \
  -sINITIAL_MEMORY=268435456 -sALLOW_MEMORY_GROWTH=0 -sABORTING_MALLOC=1 \
  `# 8 MB STACKS, and not emscripten's 64 KB default. This build was` \
  `# WITHOUT the two lines, alone among the project's builds: the AVPlay` \
  `# test bench already used 8 MB in both. A small thread stack already cost dearly here` \
  `# once — it was that, and not the ALLOW_MEMORY_GROWTH I blamed at the time, that` \
  `# caused a "memory access out of bounds". Stack overflow gives no warning: with` \
  `# ASSERTIONS=0 the app dies silently, which is the symptom on the TV.` \
  `# MAIN THREAD STACK 8 MB, WORKERS 2 MB — and the difference matters.` \
  `# MEASURED ON THE TV: malloc=60.3 MiB and free-in-heap=85.5 MiB, that is 146 MiB` \
  `# accounted for, and still the app aborted without finding 28 MiB in a heap of` \
  `# 256. The 110 MiB missing from the count are STACK: 8 MB x 12 pool workers` \
  `# plus the main thread = 104 MB reserved that no counter shows.` \
  `#` \
  `# Os 8 MB vieram de um estouro de pilha real deste projeto, mas aquele era no` \
  `# MAIN THREAD, which stays at 8. A worker here does HTTP and decodes images —` \
  `# 2 MB is emscripten's own default and plenty. Frees ~72 MB, which is more than` \
  `# what the app asked for when it died.` \
  -sSTACK_SIZE=8388608 -sDEFAULT_PTHREAD_STACK_SIZE=2097152 \
  `# 32 KB of asyncify stack, the same value as the working bench. The frame` \
  `# loop unwinds through here on every SwapWindow; 16 KB was tight for no reason.` \
  `# --profiling-funcs: only the function NAMES section in the wasm (~5% of the` \
  `# size), no runtime cost. Without it the profiler (CDP on the Mac or the TV's Web` \
  `# Inspector) shows wasm-function[729] and doesn't say what it is.` \
  --profiling-funcs \
  -sASYNCIFY -sASYNCIFY_STACK_SIZE=32768 \
  `# ONLY main AND dados_iniciar ARE INSTRUMENTED. Without this list ASYNCIFY` \
  `# instruments every function that may be on the stack of an async call` \
  `# — and since nv_ceder_quadro is called from the loop in main, that was the` \
  `# WHOLE app: every drawing, decode and network function got the code of` \
  `# desenrolar/reenrolar pilha (custo em toda chamada, e wasm maior). As duas` \
  `# unicas chamadas assincronas (nv_idbfs_montar em dados_iniciar e` \
  `# nv_ceder_quadro em main) so tem main e dados_iniciar acima delas. Se` \
  `# someone puts another EM_ASYNC_JS deeper, the TV aborts with "unreachable"` \
  `# on unwind — it's the list here that needs to grow. NUVIO_ASYNCIFY_TUDO=1` \
  `# goes back to the old behavior for comparison.` \
  $( [ -n "${NUVIO_ASYNCIFY_TUDO:-}" ] || printf -- "-sASYNCIFY_ONLY=[main,data_start]" ) \
  `# POOL OF 12. It was once 4, on a hunch of mine that the evidence knocked down:` \
  `# I cut it assuming startup was SLOW because of the twelve workers, and the` \
  `# time milestones later showed it was FROZEN, in WASM_BIGINT.` \
  `# A razao do corte evaporou e o corte tem custo real: o app tem 41 pontos de` \
  `# pthread_create, and when the pool runs out every new thread requires creating a Worker` \
  `# and instantiating the 3.2 MB of wasm again. sessao_login_comecar creates a thread on the` \
  `# login screen — which is where the TV hung with the pool at 4.` \
  `# 12 WASN'T ENOUGH, and now there is a field measurement and not an assumption: the log of a TV` \
  `# Samsung em uso mostrou "[fios] livres=0 vivos=12  <<< POOL NO LIMITE"` \
  `# repeated, with the "Blocking on the main thread is very dangerous" warning from` \
  `# Emscripten right before — which is the picture described above, the dry pool.` \
  `# THE MATH explains it: the simultaneous thread budgets add up to more than 20 when` \
  `# as fases se sobrepoem (ADD_FIOS 4, BUSCA_FIOS 3, CAT_FIOS 3, VER_FIOS 4,` \
  `# NV_TEX_FIOS 2 + NV_TEX_FIOS_REDE 2 (4 on LG), TK_FIOS 3, plus the loose sync ones,` \
  `# video and extras). With 12 the pool runs dry on any startup with an account.` \
  `# 20 covers the observed peak comfortably. COST MEASURED in the browser, and it is NOT` \
  `# what I assumed: with 12 and with 20 the heap stays the same (malloc=18.9 MiB,` \
  `# free-in-heap=7.9 MiB). An IDLE worker allocates no stack — the 2 MiB of` \
  `# DEFAULT_PTHREAD_STACK_SIZE only come out at pthread_create. What the 8 extra workers` \
  `# cost is BROWSER memory (each one instantiates the ~3.2 MB of wasm),` \
  `# and it is exactly that work that leaves the critical path: with the pool dry` \
  `# it happened in the MIDDLE of the session and on the MAIN THREAD.` \
  -pthread -sPTHREAD_POOL_SIZE=$POOL -sPTHREAD_POOL_SIZE_STRICT=0 \
  -sEXPORTED_FUNCTIONS='["_main","_malloc","_free"]' \
  `# PThread exported for tizen-shell.html's thread meter. It is NOT` \
  `# optional: without the export, READING the variable triggers the runtime's abort()` \
  `# ("'PThread' was not exported"), ou seja, o proprio medidor mataria o app.` \
  -sEXPORTED_RUNTIME_METHODS='["PThread","ccall"]' \
  -lidbfs.js \
  `# ASSERTIONS=0 IN THE DELIVERY BUILD (20/09/2026, #72). With 1 the glue checks` \
  `# stack and signature on every JS<->wasm call and every FS error builds an` \
  `# ErrnoError with a stack. What it gave — dying while talking instead of silently —` \
  `# today the log in localStorage (tizen-shell.html) gives. NUVIO_ASSERTS=1 turns it on.` \
  -sEXIT_RUNTIME=0 -sASSERTIONS="${NUVIO_ASSERTS:-0}" \
  --preload-file deploy/app/fonts@/app/fonts \
  --preload-file "$ARTE"@/app/art \
  --shell-file "$SHELL_USADO"
# THE DECODE WORKER (#72) is a separate file, loaded by index.html as
# `decoder.js`; without it the app runs, but each art costs main thread.
cp tools/decoder.js "$SAIDA/decoder.js"

# DOWNLEVEL THE GLUE FOR CHROMIUM 76 — without this the app DOES NOT START on the TV.
#
# MEASURED ON THE DEVICE, not assumed. The Samsung TV's userAgent says
# "SMART-TV; LINUX; Tizen 6.0 ... 76.0.3809.146". emcc emits modern JS and the
# glue dies on the FIRST LINE with "Uncaught SyntaxError: Unexpected token" —
# before a single line of our code. On screen that is BLACK after
# 100%, with no other clue; that is exactly how it showed up.
#
# Count in the generated index.js: 45 optional chaining (?.), 36 nullish (??) and
# 11 ??= plus 18 ||= — all Chrome 80/85, all on a single minified line of
# 278 KB, which rules out patching by hand.
#
# WHY NOT -sMIN_CHROME_VERSION=76, which would be the obvious path: this emsdk
# refuses with "MIN_CHROME_VERSION older than 85 is not supported". The alternative
# would be installing an old emsdk; transpiling the output costs less and doesn't tie
# the project to an obsolete SDK version.
#
# The pthread workers are born from THIS SAME file, so downleveling it covers
# the main thread and the workers at once.
# CHROME69, NOT CHROME76. config.xml declares required_version 5.5, and
# Samsung's official engine table says Tizen 5.5 (all 2020 models)
# is Chromium M69 — 6.0 is M76. Downleveling to 76 left the package incompatible
# with the minimum it itself announces.
#
# MEASURED on 18/09, comparing the two esbuild outputs over the SAME glue: the
# chrome69 one comes out 600 B larger, and the diff shows what survived at 76 — CLASS
# FIELDS, which arrived in Chrome 72:
#
#   class ExitStatus { name = "ExitStatus" }      <- M72+
#   class FS         { shared = {} }
#
# They come from the glue generated by Emscripten ITSELF (ExitStatus, ErrnoError, FS's
# classes), so they were in every build. On a 2020 TV this doesn't degrade:
# it is a syntax error at parse, the whole script dies and the screen goes BLACK — the
# same symptom this downleveling exists to avoid in the "?." case.
#
# THE CHECK BELOW WAS ALSO TOO SHORT: it counted only ?. ?? and ||=, which are
# post-M76 syntax, and so said "0" while the class fields got through. Now it
# also looks for class fields.
if command -v npx >/dev/null 2>&1; then
  npx --yes esbuild@0.25.0 "$SAIDA/index.js" --target=chrome69 \
      --outfile="$SAIDA/index.chrome69.js" --log-level=warning
  mv "$SAIDA/index.chrome69.js" "$SAIDA/index.js"
  RESTO=$(grep -oE '\?\.|\?\?|\|\|=' "$SAIDA/index.js" | wc -l | tr -d ' ')
  # CHECK BY IDEMPOTENCE, not by grep.
  #
  # Counting constructs by hand doesn't work: the first version of this line looked
  # only for "?.", "??" and "||=" and said "0" with HUNDREDS of class fields intact in the
  # file — M72 syntax passing through a target that called itself M69. And a grep for a
  # class field matches ordinary assignment and accuses 417 in a clean file.
  #
  # Downleveling again what was already downleveled must change NOTHING. If it does,
  # something is left that the target transforms, and the 2020 TV would give a black screen at parse.
  npx --yes esbuild@0.25.0 "$SAIDA/index.js" --target=chrome69 \
      --outfile="$SAIDA/index.conferencia.js" --log-level=error
  if cmp -s "$SAIDA/index.conferencia.js" "$SAIDA/index.js"; then
    rm -f "$SAIDA/index.conferencia.js"
    echo "tizen.sh: glue downgraded to chrome69 (post-M76 syntax: $RESTO, idempotent)"
  else
    rm -f "$SAIDA/index.conferencia.js"
    echo "tizen.sh: ERROR — the glue still changes when downgraded again." >&2
    echo "  There is leftover syntax the Chromium M69 (Tizen 5.5) doesn't understand." >&2
    exit 1
  fi
else
  echo "tizen.sh: WARNING — npx missing, glue NOT downgraded; the TV will give a black screen" >&2
fi

# globalThis ON THE 2020 TV. esbuild downlevels SYNTAX, it doesn't supply a missing API, and the
# Emscripten glue reads globalThis already on line 6 (ENVIRONMENT_IS_WEB), before
# any code of ours. globalThis is Chrome 71; Tizen 5.5 is M69.
#
# MEASURED on 23/09 with Node 10 (V8 6.8, no globalThis), tests/tizen-globalthis.sh:
# index.js dies with "ReferenceError: globalThis is not defined" on line 6,
# both as a page and as a pthread. On the TV this was NOT measured.
#
# WHY PREPEND HERE and not --pre-js nor esbuild's --banner:
#   * emcc puts the pre-js AFTER the ENVIRONMENT_IS_* block, too late;
#   * the banner would be reprinted by the esbuild of the check above and the
#     idempotence cmp would stop matching.
# The pthread workers do new Worker(<this index.js>), so the first
# line of this file applies to the page and to each worker.
cat tools/tizen-globalthis.js "$SAIDA/index.js" > "$SAIDA/index.polyfill.js"
mv "$SAIDA/index.polyfill.js" "$SAIDA/index.js"
# Check: with globalThis in the body, line 1 MUST be the polyfill, and it
# only once. The same guard runs in tools/tizen-wgt.sh, against an old build.
GT_USOS=$(tail -n +2 "$SAIDA/index.js" | grep -o 'globalThis' | wc -l | tr -d ' ')
GT_SENT=$(grep -c 'nuvio:globalThis' "$SAIDA/index.js" || true)
if [ "$GT_USOS" -gt 0 ] && { [ "$GT_SENT" -ne 1 ] || ! head -n 1 "$SAIDA/index.js" | grep -q 'nuvio:globalThis'; }; then
  echo "tizen.sh: ERROR — index.js uses globalThis $GT_USOS times without the polyfill on line 1" >&2
  echo "  (sentinel nuvio:globalThis found $GT_SENT times). Tizen 5.5/M69 has no globalThis." >&2
  exit 1
fi
echo "tizen.sh: globalThis: polyfill on line 1 ($GT_USOS uses in the glue)"

# Minimal provenance of the artifact. The packager can be called hours after
# a compilation, and an old build/index.wasm with a valid local.properties
# would pass only the environment guard. We keep only fingerprints: neither
# the configuration nor its values go into the stage file.
sha256() {
  if command -v shasum >/dev/null 2>&1; then
    shasum -a 256 "$@" | awk '{print $1}'
  else
    sha256sum "$@" | awk '{print $1}'
  fi
}
fingerprint() {
  if command -v shasum >/dev/null 2>&1; then
    shasum -a 256 | awk '{print $1}'
  else
    sha256sum | awk '{print $1}'
  fi
}
CONFIG_FP=$(printf '%s' "$ENV_D" | fingerprint)
WASM_SHA=$(sha256 "$SAIDA/index.wasm")
{
  printf 'format=1\n'
  printf 'config-fingerprint=%s\n' "$CONFIG_FP"
  printf 'wasm-sha256=%s\n' "$WASM_SHA"
} > "$SAIDA/.nuvio-build-stamp"
chmod 600 "$SAIDA/.nuvio-build-stamp"

echo "tizen.sh: $SAIDA/index.html  ($(du -h "$SAIDA/index.wasm" | cut -f1) de wasm)"
