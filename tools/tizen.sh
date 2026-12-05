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
  echo "tizen.sh: emsdk nao encontrado em $EMSDK_DIR" >&2
  echo "  git clone https://github.com/emscripten-core/emsdk ~/emsdk && cd ~/emsdk && ./emsdk install latest && ./emsdk activate latest" >&2
  exit 2
}
# shellcheck disable=SC1091
source "$EMSDK_DIR/emsdk_env.sh" >/dev/null 2>&1

# --alto-cache: the same variant as tools/arm.sh --alto-cache, for whoever has a
# Samsung with RAM to spare and wants to test the texture cache pinned at 300 MB
# (NV_TEX_MB_FIXO). Comes out in build/tizen-highcache, and the tizen-wgt.sh that follows
# inherits the folder and the name through the same variables. There the textures live
# in the GPU process, outside the wasm's 256 MiB heap — nobody measured how far
# the TV's browser holds up; and that is why it is a variant, not the default.
VARIANTE=""
# --leve: A/B DIAGNOSTIC BUILD (20/09/2026). A Samsung that ran 1.0.26 well
# hung on 1.3.2 and on 1.3.3, with no log. Between the two versions the thread pool
# went from 12 to 20 and four background jobs were born (notices channel,
# recommendations, periodic sync, focus GIF). This variant puts the pool back at 12
# and turns off the four (NV_LEVE in app.c/avisos.c/home.c) so the
# person can compare with 1.0.26 and with the normal one. Not for publishing.
POOL=20
if [ "${1:-}" = "--leve" ]; then
  VARIANTE="leve"
  POOL=12
  export NUVIO_EXTRA_CFLAGS="${NUVIO_EXTRA_CFLAGS:-} -DNV_LEVE=1"
  export NUVIO_SAIDA="${NUVIO_SAIDA:-build/tizen-leve}"
  export NUVIO_WGT_NOME="${NUVIO_WGT_NOME:-NuvioTV-native-leve}"
  echo "tizen.sh: variante LEVE (pool 12, sem trabalhos de fundo) -> $NUVIO_SAIDA"
fi
if [ "${1:-}" = "--alto-cache" ] || [ "${1:-}" = "--high-cache" ]; then
  VARIANTE="highcache"
  export NUVIO_EXTRA_CFLAGS="${NUVIO_EXTRA_CFLAGS:-} -DNV_TEX_MB_FIXO=300"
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
  echo "tizen.sh: log sera enviado para $NUVIO_LOG_URL"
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
  echo "tizen.sh: BUILD DE DIAGNOSTICO — registro sobe sozinho para $REC_URL"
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
    echo "  rode tools/build-ass-wasm.sh apos ativar o emsdk, ou use NUVIO_ASS_LIBASS=0 apenas para diagnostico" >&2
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
    echo "tizen.sh: caminho temporario libass ja existe e nao e symlink: $ASS_ROOT_SHORT" >&2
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
  `# zlib do emscripten: epg.c infla o XMLTV .gz do epgshare01 com inflate.` \
  -sUSE_ZLIB=1 \
  -sSDL2_IMAGE_FORMATS='["png","jpg"]' \
  -sMAX_WEBGL_VERSION=1 \
  -sINITIAL_MEMORY=268435456 -sALLOW_MEMORY_GROWTH=0 -sABORTING_MALLOC=1 \
  `# PILHAS DE 8 MB, e nao o padrao de 64 KB do emscripten. Esta build estava` \
  `# SEM as duas linhas, sozinha entre as builds do projeto: a bancada de teste` \
  `# do AVPlay ja usava 8 MB nos dois. Pilha de fio pequena ja custou caro aqui` \
  `# uma vez — foi ela, e nao o ALLOW_MEMORY_GROWTH que eu acusei na epoca, que` \
  `# causava um "memory access out of bounds". Estouro de pilha nao avisa: com` \
  `# ASSERTIONS=0 o app morre calado, que e o sintoma na TV.` \
  `# PILHA DO FIO PRINCIPAL 8 MB, DOS WORKERS 2 MB — e a diferenca importa.` \
  `# MEDIDO NA TV: malloc=60,3 MiB e livre-no-heap=85,5 MiB, ou seja 146 MiB` \
  `# contabilizados, e mesmo assim o app abortou sem achar 28 MiB num heap de` \
  `# 256. Os 110 MiB que faltavam na conta sao PILHA: 8 MB x 12 workers do pool` \
  `# mais o fio principal = 104 MB reservados que nenhum contador mostra.` \
  `#` \
  `# Os 8 MB vieram de um estouro de pilha real deste projeto, mas aquele era no` \
  `# FIO PRINCIPAL, que segue com 8. Worker daqui faz HTTP e decodifica imagem —` \
  `# 2 MB e o proprio padrao do emscripten e sobra. Libera ~72 MB, que e mais do` \
  `# que o app pedia quando morreu.` \
  -sSTACK_SIZE=8388608 -sDEFAULT_PTHREAD_STACK_SIZE=2097152 \
  `# 32 KB de pilha do asyncify, o mesmo valor da bancada que roda. O laco de` \
  `# quadro desenrola por aqui a cada SwapWindow; 16 KB era aperto sem motivo.` \
  `# --profiling-funcs: so a secao de NOMES das funcoes no wasm (~5% do` \
  `# tamanho), sem custo de execucao. Sem ela o profiler (CDP no Mac ou o Web` \
  `# Inspector da TV) mostra wasm-function[729] e nao diz o que e.` \
  --profiling-funcs \
  -sASYNCIFY -sASYNCIFY_STACK_SIZE=32768 \
  `# SO main E dados_iniciar SAO INSTRUMENTADOS. Sem esta lista o ASYNCIFY` \
  `# instrumenta toda funcao que possa estar na pilha de uma chamada assincrona` \
  `# — e como nv_ceder_quadro e chamada do laco em main, isso era o app` \
  `# INTEIRO: cada funcao de desenho, decode e rede ganhava o codigo de` \
  `# desenrolar/reenrolar pilha (custo em toda chamada, e wasm maior). As duas` \
  `# unicas chamadas assincronas (nv_idbfs_montar em dados_iniciar e` \
  `# nv_ceder_quadro em main) so tem main e dados_iniciar acima delas. Se` \
  `# alguem puser outra EM_ASYNC_JS mais fundo, a TV aborta com "unreachable"` \
  `# no desenrolar — e a lista aqui que precisa crescer. NUVIO_ASYNCIFY_TUDO=1` \
  `# volta ao comportamento antigo para comparar.` \
  $( [ -n "${NUVIO_ASYNCIFY_TUDO:-}" ] || printf -- "-sASYNCIFY_ONLY=[main,dados_iniciar]" ) \
  `# POOL DE 12. Ja esteve em 4, por um palpite meu que a evidencia derrubou:` \
  `# cortei supondo que o arranque estava LENTO por causa dos doze workers, e os` \
  `# marcos de tempo mostraram depois que ele estava CONGELADO, no WASM_BIGINT.` \
  `# A razao do corte evaporou e o corte tem custo real: o app tem 41 pontos de` \
  `# pthread_create, e quando o pool esgota cada fio novo exige criar um Worker` \
  `# e instanciar de novo os 3,2 MB de wasm. sessao_login_comecar cria fio na` \
  `# tela de login — que e onde a TV travou com o pool em 4.` \
  `# 12 NAO BASTOU, e agora ha medida de campo e nao suposicao: o log de uma TV` \
  `# Samsung em uso mostrou "[fios] livres=0 vivos=12  <<< POOL NO LIMITE"` \
  `# repetido, com o aviso "Blocking on the main thread is very dangerous" do` \
  `# Emscripten logo antes — que e o quadro descrito acima, o de pool seco.` \
  `# A CONTA explica: os orcamentos de fios simultaneos somam mais de 20 quando` \
  `# as fases se sobrepoem (ADD_FIOS 4, BUSCA_FIOS 3, CAT_FIOS 3, VER_FIOS 4,` \
  `# NV_TEX_FIOS 2 + NV_TEX_FIOS_REDE 2 (4 no LG), TK_FIOS 3, mais os avulsos de sync,` \
  `# video e extras). Com 12 o pool seca em qualquer arranque com conta.` \
  `# 20 cobre o pico observado com folga. CUSTO MEDIDO no navegador, e ele NAO` \
  `# e o que eu supus: com 12 e com 20 o heap fica igual (malloc=18,9 MiB,` \
  `# livre-no-heap=7,9 MiB). Worker OCIOSO nao aloca pilha — os 2 MiB de` \
  `# DEFAULT_PTHREAD_STACK_SIZE so saem no pthread_create. O que os 8 workers a` \
  `# mais custam e memoria do NAVEGADOR (cada um instancia os ~3,2 MB de wasm),` \
  `# e e exatamente esse trabalho que sai do caminho critico: com o pool seco` \
  `# ele acontecia no MEIO da sessao e no FIO PRINCIPAL.` \
  -pthread -sPTHREAD_POOL_SIZE=$POOL -sPTHREAD_POOL_SIZE_STRICT=0 \
  -sEXPORTED_FUNCTIONS='["_main","_malloc","_free"]' \
  `# PThread exportado para o medidor de fios de tizen-shell.html. NAO e` \
  `# opcional: sem o export, LER a variavel dispara o abort() do runtime` \
  `# ("'PThread' was not exported"), ou seja, o proprio medidor mataria o app.` \
  -sEXPORTED_RUNTIME_METHODS='["PThread","ccall"]' \
  -lidbfs.js \
  `# ASSERTIONS=0 NA BUILD DE ENTREGA (20/09/2026, #72). Com 1 o glue confere` \
  `# pilha e assinatura a cada chamada JS<->wasm e cada erro de FS monta um` \
  `# ErrnoError com pilha. O que ele dava — morrer falando em vez de calado —` \
  `# hoje o registro em localStorage (tizen-shell.html) da. NUVIO_ASSERTS=1 liga.` \
  -sEXIT_RUNTIME=0 -sASSERTIONS="${NUVIO_ASSERTS:-0}" \
  --preload-file deploy/app/fonts@/app/fonts \
  --preload-file "$ARTE"@/app/art \
  --shell-file "$SHELL_USADO"
# THE DECODE WORKER (#72) is a separate file, loaded by index.html as
# `decodificador.js`; without it the app runs, but each art costs main thread.
cp tools/decodificador.js "$SAIDA/decodificador.js"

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
    echo "tizen.sh: glue rebaixado para chrome69 (sintaxe pos-M76: $RESTO, idempotente)"
  else
    rm -f "$SAIDA/index.conferencia.js"
    echo "tizen.sh: ERRO — o glue ainda muda ao ser rebaixado de novo." >&2
    echo "  Sobrou sintaxe que o Chromium M69 (Tizen 5.5) nao entende." >&2
    exit 1
  fi
else
  echo "tizen.sh: AVISO — npx ausente, glue NAO rebaixado; a TV vai dar tela preta" >&2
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
  echo "tizen.sh: ERRO — index.js usa globalThis $GT_USOS vezes sem o polyfill na linha 1" >&2
  echo "  (sentinela nuvio:globalThis encontrada $GT_SENT vezes). Tizen 5.5/M69 nao tem globalThis." >&2
  exit 1
fi
echo "tizen.sh: globalThis: polyfill na linha 1 ($GT_USOS usos no glue)"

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
