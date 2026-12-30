#!/bin/bash
# Compiles the whole app for Linux (desktop GL window, FFmpeg video like the
# Mac preview). Used by CI to prove every source file still builds, by
# tools/preview/ to get a binary to screenshot, and by tools/walk/ to walk the
# app with memory checking on.
#
#   bash tools/build-linux.sh            # -> /tmp/nuvio-linux
#   NV_SAIDA=/path/bin bash tools/build-linux.sh
#   NV_OTIM=-O0 bash tools/build-linux.sh  # faster compile (default -O1)
#   NV_SAN=1 bash tools/build-linux.sh   # -> /tmp/nuvio-linux-san: AddressSanitizer
#                                        #    + UBSan (stops on nothing, reports all)
#   NV_SAN=thread bash tools/build-linux.sh  # -> /tmp/nuvio-linux-thread: data races
#   NV_PROBE=1 ...                       # adds tools/walk/probe.c: the walk's remote
#   NV_SRC=/other/checkout bash tools/build-linux.sh  # build another tree
#
# One process per CPU, and through ccache when it is installed: a rebuild after
# touching one file takes a couple of seconds instead of half a minute.
#
# Needs (Ubuntu): libsdl2-dev libsdl2-image-dev libsdl2-ttf-dev libass-dev
# libavcodec-dev libavformat-dev libavutil-dev libswscale-dev
# libswresample-dev zlib1g-dev libgl-dev (ccache optional). Credentials are
# empty: the binary runs logged out unless tools/preview/ fakes a session.
set -eu
probe="$(cd "$(dirname "$0")" && pwd)/walk/probe.c"
cd "${NV_SRC:-$(dirname "$0")/..}"
san=() out=/tmp/nuvio-linux
case "${NV_SAN:-}" in
  ''|0) ;;
  thread) san=(-fsanitize=thread -fno-omit-frame-pointer); out=/tmp/nuvio-linux-thread ;;
  *) san=(-fsanitize=address,undefined -fsanitize-recover=address,undefined -fno-omit-frame-pointer)
     out=/tmp/nuvio-linux-san ;;
esac
out="${NV_SAIDA:-$out}"
warnings="$out-warnings.txt"
version="$(sed -n 's/.*"version" *: *"\([^"]*\)".*/\1/p' deploy/app/appinfo.json | head -1)"
ff="libass libavformat libavcodec libavutil libswscale libswresample"
cc="${CC:-cc}"
if command -v ccache >/dev/null && [ -z "${NV_NO_CCACHE:-}" ]; then cc="ccache $cc"; fi
if [ -n "${NV_PROBE:-}" ]; then san+=(-fno-omit-frame-pointer -fno-optimize-sibling-calls); fi   # who drew it
# shellcheck disable=SC2046
flags=(${NV_OTIM:--O1} -g -Wall -Wno-misleading-indentation ${san[@]+"${san[@]}"}
  # What the TV's compiler refuses stops this build too: a missing #include
  # passed here as a warning and only broke the release (2.0.5).
  -Werror=implicit-function-declaration -Werror=int-conversion -Werror=incompatible-pointer-types
  -DNV_MAC_VIDEO -DNV_ASS_LIBASS "-DNV_VERSION=\"${version:-dev}\""
  '-DNV_SUPABASE_URL=""' '-DNV_SUPABASE_ANON_KEY=""' '-DNV_TV_LOGIN_BASE=""'
  '-DNV_TRAKT_CLIENT_ID=""' '-DNV_TRAKT_CLIENT_SECRET=""'
  '-DNV_SIMKL_CLIENT_ID=""' '-DNV_SIMKL_APP=""' '-DNV_TMDB_API_KEY=""'
  -I/usr/include/SDL2 $(pkg-config --cflags $ff))

# The TV's older C library hides these without _GNU_SOURCE, and the one here doesn't: 2.16.0
# passed every check and only then failed to build for the TV.
hidden=$(grep -lE '(^|[^A-Za-z_"])(strcasestr|strchrnul|memrchr|mempcpy|memmem|asprintf|vasprintf|qsort_r|dladdr) *\(' src/*.c |
         while read -r f; do head -30 "$f" | grep -q '^#define _GNU_SOURCE' || echo "$f"; done)
if [ -n "$hidden" ]; then
  echo "error: these need '#define _GNU_SOURCE' before their first #include, or the TV's compiler refuses them:" >&2
  echo "$hidden" >&2; exit 1
fi

obj="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-obj-XXXXXX")"; trap 'rm -rf "$obj"' EXIT
export NV_OBJ="$obj" NV_CC="$cc"
one() {   # one <file.c> <flags...>: object and warnings side by side in $NV_OBJ
  local f="$1" b; b="$(basename "$1" .c)"; shift
  $NV_CC -c "$f" -o "$NV_OBJ/$b.o" "$@" 2>"$NV_OBJ/$b.txt" || { touch "$NV_OBJ/failed"; }
}
export -f one
printf '%s\n' src/*.c | xargs -P "$(nproc 2>/dev/null || sysctl -n hw.ncpu)" -I{} \
  bash -c 'one "$@"' _ {} "${flags[@]}"
cat "$obj"/*.txt > "$warnings"
if [ -e "$obj/failed" ]; then grep -E -A4 'error' "$warnings" >&2 || cat "$warnings" >&2; exit 1; fi
wraps=()
if [ -n "${NV_PROBE:-}" ]; then
  # Every `int X_is_open(void)` the headers declare becomes a line of the state,
  # and so do the opening and the pause screen, which are named differently.
  { grep -hoE '\b([a-z0-9_]+_is_open|opening_active|pause_screen_visible)\(void\)' src/*.h | sort -u | sed -E 's/^(.*)\(void\)$/int \1(void);/'
    echo 'static const struct { const char *name; int (*fn)(void); } OPEN[] = {'
    grep -hoE '\b([a-z0-9_]+_is_open|opening_active|pause_screen_visible)\(void\)' src/*.h | sort -u | sed -E 's/^(.*)(_is_open|_active|_visible)\(void\)$/  {"\1", \1\2},/'
    echo '  {0, 0} };'; } > "$obj/probe_open.inc"
  cc -c "$probe" -o "$obj/zz_probe.o" "${flags[@]}" -Wno-use-after-free -Isrc -I"$obj"
  objcopy --redefine-sym screen=nv_app_screen --globalize-symbol=nv_app_screen "$obj/app.o"
  for w in SDL_GL_SwapWindow SDL_GetTicks SDL_GetTicks64 SDL_GetPerformanceCounter SDL_Delay \
           glDrawArrays glBindTexture glUniform1f glUniform2f glUniform3f glUniform4f \
           glClear glTexImage2D glTexSubImage2D glCopyTexSubImage2D glGenerateMipmap glUseProgram \
           glScissor glEnable glDisable glViewport glBindFramebuffer gfx_snap_start addons_profile_da_list; do wraps+=("-Wl,--wrap=$w"); done
fi
lld=(); command -v ld.lld >/dev/null && lld=(-fuse-ld=lld)
# shellcheck disable=SC2046
cc "$obj"/*.o -o "$out" ${san[@]+"${san[@]}"} ${lld[@]+"${lld[@]}"} ${wraps[@]+"${wraps[@]}"} \
  $(pkg-config --libs $ff) -lSDL2 -lSDL2_image -lSDL2_ttf -lz -lGL -lpthread -lm \
  2>"$obj/link.log" || { cat "$obj/link.log" >&2; exit 1; }
[ -n "${NV_SHOW_WARNINGS:-}" ] && cat "$warnings" >&2
echo "build ok: $out ($(grep -c 'warning:' "$warnings" || true) warnings, list in $warnings)"
