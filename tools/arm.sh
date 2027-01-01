#!/bin/bash
# Builds for ARM and installs on the TV by DIRECT COPY. Full cycle (~30s).
#
#   bash tools/arm.sh            # builds, copies, checks and launches
#   bash tools/arm.sh --build    # build only
#   bash tools/arm.sh --ipk      # also generates the .ipk (for distribution)
#   bash tools/arm.sh --ipk --build
#                                # generates the .ipk and STOPS: doesn't touch the TV. It is the mode
#                                # for packaging a variant (webos3, high
#                                # cache) without taking down what is installed.
#   bash tools/arm.sh --high-cache [--ipk|--build]   (--alto-cache still works)
#                                # HIGH CACHE variant: texture budget
#                                # pinned at 300 MB (NV_TEX_MB_FIXED), for a TV
#                                # with lots of RAM. The .ipk comes out with the -highcache suffix
#                                # and the stamped title says "high
#                                # cache". The regular build decides the budget at
#                                # startup from the RAM (see orcamentoMB in
#                                # src/tex_cache.c).
#
# Does NOT use appInstallService, and the reason is written at the point of upload: it
# answers success and doesn't swap the binary.
#
# The image comes from tools/Dockerfile:
#   docker build --platform linux/arm64 -t nuvio-webos-sdk tools/
#
# -ldl is mandatory: video.c opens libluna-service2 via dlopen. The old
# runbook's compile line didn't have it, and the link failed on 'dlsym@@GLIBC_2.4'.
#
# DO NOT add -lcurl. net.c opens libcurl via dlopen at run time, trying
# so.5 and then so.4. Linking curl creates a hard dependency on the SDK's libcurl.so.4,
# and the TV only has /usr/lib/libcurl.so.5 — the binary doesn't even start, with
# "libcurl.so.4 => not found" and no visible message on screen.
set -e
cd "$(dirname "$0")/.."
# tools/env.sh encontra a configuracao existente; NUVIO_PROPERTIES pode
# select another file explicitly.
if [ "${1:-}" = "--ipk" ] || [ "${2:-}" = "--ipk" ] || [ "${3:-}" = "--ipk" ]; then
  for face in Regular Medium; do
    [ -s "deploy/app/fonts/NetflixSans-$face.otf" ] && continue
    # Best Nuvio: NetflixSans is proprietary and not in the repo. With
    # NUVIO_NO_NETFLIX_FONT=1 the package ships without it and the app falls
    # back to the TV's own LG Display font (see src/ass_render.c, src/text.c).
    if [ "${NUVIO_NO_NETFLIX_FONT:-0}" = "1" ]; then
      echo "    warning: no NetflixSans-$face.otf; subtitles use the TV's font" >&2
      continue
    fi
    echo "NetflixSans-$face.otf missing in deploy/app/fonts; an IPK without it would swap the subtitle for another font (NUVIO_NO_NETFLIX_FONT=1 to go on without it)" >&2
    exit 2
  done
fi

TV_IP="${NUVIO_TV_IP:-}"
TV_PASS="${NUVIO_TV_PASS:-}"
APP_ID="com.bestnuvio.app"
ARES="${NUVIO_ARES_PACKAGE:-$(command -v ares-package)}"

# --high-cache may come before or after --build/--ipk. It only changes one -D and the
# names; the code is the same — and that is why the variant needs no branch.
VARIANTE=""
if [ "$1" = "--alto-cache" ] || [ "$1" = "--high-cache" ]; then shift; VARIANTE="highcache"; fi
if [ "$2" = "--alto-cache" ] || [ "$2" = "--high-cache" ]; then set -- "$1"; VARIANTE="highcache"; fi
if [ "$3" = "--alto-cache" ] || [ "$3" = "--high-cache" ]; then set -- "$1" "$2"; VARIANTE="highcache"; fi
if [ "$VARIANTE" = "highcache" ]; then
  export NUVIO_EXTRA_CFLAGS="${NUVIO_EXTRA_CFLAGS:-} -DNV_TEX_MB_FIXED=300"
  echo "==> variante ALTO CACHE (300 MB de texturas)"
fi

echo "==> compilando para ARM"
# The server configuration goes in by ENVIRONMENT VARIABLE and the -D flags are built
# inside the container. Passing them on the `sh -c` line would need quotes inside
# quotes and the error would be SILENT: the macro arrives empty, the binary compiles, installs,
# opens — and the login screen says "pacote montado sem servidor". That is what
# happened on the first deploy of this feature.
# A SINGLE cleanup, with everything inside: `trap` doesn't accumulate — a second `trap ... EXIT`
# replaces the first, and the file with the anonymous key would be left behind in
# /tmp every time --ipk mode was used.
LIXO=""
cleanup() { [ -n "$LIXO" ] && rm -rf $LIXO; }
trap cleanup EXIT
ENVF=$(mktemp); LIXO="$LIXO $ENVF"
tools/env.sh --env-file "$ENVF"
# NUVIO_EXTRA_CFLAGS: extra flags for a test build, without touching the
# code. Born for issue #28's -DNV_PEDIR_4K, which only exists for a person to
# measure on a TV we don't have here.
#
# IT GOES THROUGH -e AND NOT THE ENV-FILE. The env-file is read by the check right
# below, which requires finding each key's VALUE inside the binary — and a
# compile flag is not a string in the binary. Put there, it brought the
# build down with "ABORTED: NUVIO_EXTRA_CFLAGS didn't make it into the ARM binary", which is the
# guard working on the wrong thing.
docker run --rm --platform "${NUVIO_DOCKER_PLATFORM:-linux/arm64}" --env-file "$ENVF" \
  -e NUVIO_EXTRA_CFLAGS="${NUVIO_EXTRA_CFLAGS:-}" \
  -e NUVIO_ASS_LIBASS="${NUVIO_ASS_LIBASS:-1}" \
  -v "$PWD":/work nuvio-webos-sdk sh -c '
  SR=$NUVIO_SYSROOT
  ASS=$NUVIO_ASS_ROOT
  ASS_CFLAGS=""
  ASS_LIBS=""
  if [ "${NUVIO_ASS_LIBASS:-1}" = "1" ]; then
    [ -f "$ASS/include/ass/ass.h" ] || { echo "libass ARM missing from the image; rebuild tools/Dockerfile or use NUVIO_ASS_LIBASS=0" >&2; exit 2; }
    ASS_CFLAGS="-DNV_ASS_LIBASS -I$ASS/include"
    ASS_LIBS="-L$ASS/lib -Wl,--start-group -lass -lharfbuzz -lfribidi -lfreetype -Wl,--end-group"
  fi
  arm-webos-linux-gnueabi-gcc src/*.c -o nuvio-proto.arm -O2 $NUVIO_EXTRA_CFLAGS $ASS_CFLAGS \
    -DNV_SUPABASE_URL="\"$NV_SUPABASE_URL\"" \
    -DNV_SUPABASE_ANON_KEY="\"$NV_SUPABASE_ANON_KEY\"" \
    -DNV_TV_LOGIN_BASE="\"$NV_TV_LOGIN_BASE\"" \
    -DNV_TRAKT_CLIENT_ID="\"$NV_TRAKT_CLIENT_ID\"" \
    -DNV_SIMKL_CLIENT_ID="\"$NV_SIMKL_CLIENT_ID\"" \
    -DNV_SIMKL_APP="\"$NV_SIMKL_APP\"" \
    -DNV_TMDB_API_KEY="\"$NV_TMDB_API_KEY\"" \
    -DNV_REC_URL="\"$NV_REC_URL\"" \
    -DNV_VERSION="\"$NV_VERSION\"" \
    -I$SR/usr/include -I$SR/usr/include/SDL2 \
    -lSDL2 -lSDL2_image -lSDL2_ttf -lGLESv2 -lEGL -ldl -lpthread -lz -lm $ASS_LIBS \
    -Wl,--export-dynamic-symbol=module_appsrc_push_event \
    -Wl,--export-dynamic-symbol=gst_pipeline_new || exit 1
  # LG'"'"'s sound sink has to find that one here before its own (src/truehd_out.c). Not
  # exported, everything builds and the TrueHD goes out with the wrong format notice.
  # And LG'"'"'s player its gst_pipeline_new (src/starfish.c), or the TrueHD has no picture to follow.
  for name in module_appsrc_push_event gst_pipeline_new; do
    arm-webos-linux-gnueabi-readelf --dyn-syms -W nuvio-proto.arm | grep -qE "FUNC +GLOBAL +DEFAULT +[0-9]+ $name" ||
      { echo "$name is not exported" >&2; exit 3; }
  done'

# CHECKS that the configuration really made it into the binary. Without this the only symptom
# is the login screen saying the package went out without a server, already on the TV.
# The check examines EACH key, reading the ENV-FILE's VALUES.
#
# It used to read from the SHELL's environment, and that made it useless without looking it: the
# variables only exist INSIDE the container (--env-file injects them there), so
# on the host they were all empty, each fell into the "warning: empty" and the check
# was SKIPPED. A guard that switches itself off is worse than no guard, because
# it reassures.
while IFS='=' read -r NAME VALOR; do
  [ -z "$NAME" ] && continue
  if [ -z "$VALOR" ]; then
    echo "    warning: $NAME empty in local.properties"
    continue
  fi
  # `--` before the pattern: a value starting with "-" would become a grep option
  # ("grep: unknown --devices option" is how this showed up).
  if ! strings nuvio-proto.arm 2>/dev/null | grep -qF -- "$VALOR"; then
    echo "    ABORTED: $NAME didn't make it into the ARM binary"
    exit 1
  fi
done < "$ENVF"

# A release must refuse even a credential injected through another flag.
# Never prints the value; compares the bytes in every known private location.
python3 tools/check-no-private-keys.py nuvio-proto.arm

cp nuvio-proto.arm deploy/app/nuvio-proto
rm -f ./*.ipk

# The .ipk is only of interest for DISTRIBUTING (installing on another TV, publishing). The
# development cycle doesn't go through it — see the note below.
#
# PACKAGES FROM A CLEAN COPY, never straight from deploy/app. Concrete reason:
# `ares-package deploy/app` takes the WHOLE folder, and art/ has a PERSON's
# credentials — the Trakt token, addon URLs with the debrid key embedded, the
# TMDB key and the mdblist one (the latter even with mode 0600, that secret). An .ipk generated that way hands
# all of that to whoever installs it. Until the login version this
# couldn't be otherwise, because the app depended on the files;
# now it no longer does, and continuing to ship them would be mere carelessness.
#
# ajustes.txt goes out for the same reason, with less damage: it is the LAYOUT
# preference of whoever built it, and it would arrive as if it were the installer's.
ARQ_DE_PESSOA="trakt.txt addons.txt tmdb.txt mdblist.txt ajustes.txt
               progresso.txt watch-progress-v3.json nuvem.txt sessao.txt perfil.txt cliente.txt
               listas.txt guia-fav.txt"

# ONE PER PROFILE, so the name isn't fixed: stalker-p1.txt, stalker-p2.txt...
# These hold the IPTV portal's MAC, which authenticates the subscription of whoever
# configured it — a credential, of the same grade as trakt.txt. The list above is by NAME
# and so doesn't reach them; a glob of its own does. See the lesson recorded
# when collections.json leaked: an exclusion list by name ages, and the
# check has to be about what CANNOT GO OUT.
# trakt-p*/trakt-fluxo*/simkl*: the Trakt and Simkl binding became a
# file PER PROFILE (trakt_auth.c, simkl_auth.c) — the trakt.txt in the name list
# above stopped reaching the token when the data folder falls back to the art one.
GLOB_DE_PESSOA="stalker-p*.txt xtream-p*.txt listas-p*.txt trakt-p*.txt trakt-fluxo*.txt simkl*.txt restricao-p*.txt fila-p*.txt legpref-p*.txt nord.txt servers.txt live-*.txt"

# THE COLLECTION OF WHOEVER PACKAGED, which isn't a login credential and leaks all the same.
#
# collections.json IS A CREDENTIAL, despite the extension. Each folder source
# stores the owner's addon URL, and in those URLs the key travels in the PATH
# ("https://host/manifest/<pid>/<jwt>"). An .ipk published with this file
# hands the owner's addon installation to everyone who installs it. The list of
# .txt files above never caught it because it doesn't end in .txt — and neither did the check,
# because it only looked for that list. This is the same defect that
# already cost the leak of art/trakt.txt once, with another extension.
#
# collections/ is 165 MB of animation frames from the owner's CURATED catalog:
# whoever installed would see someone else's collection as if it were theirs. It was a
# known pending item of this .ipk (tools/tizen-art.sh already refuses it in the .wgt and says
# so in writing) and it comes out now.
#
# NOT A LOSS OF FUNCTIONALITY: without collections.json the app has no LOCAL
# folder at all and collections come only from the ACCOUNT, which is exactly how
# the Tizen target already works. The bundled editorial art was also only used by
# local folders (col_definir_json reuses art only for what has `local`), and its
# keys are the ids of the OWNER's collections — for another account it would never match.
#
# catalogo-rede.bin STAYS IN THE LIST, and now so does its .tmp.
#
# The catalog cache is now written to dados_dir() and no longer to the art folder
# (see the note in caminhoCache, src/catalog.c), which on almost any
# device already takes it out of here by itself. "Almost" won't do for a credential
# check: dados_iniciar has `dirArte` as the LAST candidate, so on a device where no
# other folder accepts writes the file is born again
# exactly here. Besides, any .ipk assembled from an old copy of
# deploy/ still has the old file in the old place.
#
# The .tmp is new on the list and it isn't excess zeal: cat_gravar_cache writes to a
# temporary and renames, and an interrupted write leaves a
# catalogo-rede.bin.tmp with the rows — and therefore with each catalog's `base`,
# which on Xperience carries a JWT inside the PATH. The check matches the
# exact name ("art/$f$"), so the .tmp needed its own item; that is how
# collections.json escaped once.
ACERVO_DE_PESSOA="collections.json catalogo-rede.bin catalogo-rede.bin.tmp"
DIR_DE_PESSOA="collections"

if [ "$1" = "--ipk" ]; then
  echo "==> empacotando (sem credenciais)"
  PALCO=$(mktemp -d); LIXO="$LIXO $PALCO"
  cp -R deploy/app "$PALCO/app"
  cp -R plugin-service "$PALCO/com.bestnuvio.app.plugin"
  # Ship a self-contained ES5 service, not source requiring a modern Node.
  # Building here ensures every IPK contains the runtime tested for webOS.
  node tools/service-build.cjs "$PALCO/com.bestnuvio.app.plugin/runtime/service.cjs"
  # cache/ is a RUNTIME cache, not package art: it is megabytes of downloaded
  # images that the app re-downloads by itself.
  rm -rf "$PALCO/app/art/cache"
  for f in $ARQ_DE_PESSOA $ACERVO_DE_PESSOA; do rm -f "$PALCO/app/art/$f"; done
  for g in $GLOB_DE_PESSOA; do rm -f "$PALCO"/app/art/$g; done
  for d in $DIR_DE_PESSOA; do rm -rf "$PALCO/app/art/$d"; done

  "$ARES" "$PALCO/app" "$PALCO/com.bestnuvio.app.plugin" -o .
  IPK=$(ls -t ./*.ipk | head -1)
  # The variant gets its name in the FILE: two .ipk with the same name and a different
  # md5 is exactly what has already published a wrong build once.
  if [ -n "$VARIANTE" ]; then
    NOVO="${IPK%.ipk}-$VARIANTE.ipk"
    mv -f "$IPK" "$NOVO"; IPK="$NOVO"
  fi

  # CHECKS the FINISHED package, not the folder it came from. The
  # exclusion list above is an intention; the test below is the fact.
  #
  # MEASURED TRAP: the .ipk is a Debian package (an `ar` archive with
  # debian-binary + control.tar.gz + data.tar.gz). `tar tzf package.ipk` LISTS,
  # without any error, just those three names — never the app's files. A
  # check written that way always passes, even when the secret is
  # inside. It has to unpack the `ar` and list data.tar.gz.
  LISTA=$(cd "$PALCO" && ar x "$OLDPWD/$IPK" 2>/dev/null && tar tzf data.tar.gz 2>/dev/null)
  if [ -z "$LISTA" ]; then
    echo "    ABORTED: couldn't READ the package to check; I won't say it's clean"
    rm -f "$IPK"
    exit 1
  fi
  VAZOU=""
  for f in $ARQ_DE_PESSOA $ACERVO_DE_PESSOA; do
    printf '%s\n' "$LISTA" | grep -q "art/$f$" && VAZOU="$VAZOU $f"
  done
  # BY PREFIX, not by name: the per-profile files are stalker-p1.txt,
  # stalker-p2.txt and so on, and the list above only matches an exact name. A
  # prefix covers any number of profiles, including ones that don't exist yet.
  for pre in stalker-p xtream-p listas-p trakt-p trakt-fluxo-p simkl-p; do
    printf '%s\n' "$LISTA" | grep -qE "art/$pre[0-9]+\.txt$" && VAZOU="$VAZOU $pre*.txt"
  done
  printf '%s\n' "$LISTA" | grep -qE "art/(trakt-fluxo|simkl)\.txt$" && VAZOU="$VAZOU trakt-fluxo.txt/simkl.txt"
  # Directory: any path INSIDE it counts as a leak, not just the
  # folder entry — tar may list the files without listing the directory.
  for d in $DIR_DE_PESSOA; do
    printf '%s\n' "$LISTA" | grep -q "art/$d/" && VAZOU="$VAZOU $d/"
  done
  if [ -n "$VAZOU" ]; then
    echo "    ABORTADO: o pacote leva credencial ->$VAZOU"
    rm -f "$IPK"
    exit 1
  fi
  echo "    $IPK ($(du -h "$IPK" | cut -f1)) — sem art/{$(echo $ARQ_DE_PESSOA $GLOB_DE_PESSOA $ACERVO_DE_PESSOA $DIR_DE_PESSOA | tr ' ' ',')}"
fi

if [ "$1" = "--build" ] || [ "$2" = "--build" ]; then exit 0; fi
if [ -z "$TV_IP" ] || [ -z "$TV_PASS" ]; then
  echo "Set NUVIO_TV_IP and NUVIO_TV_PASS to install on the TV" >&2
  exit 2
fi

# THE TV IS ROOTED: direct copy, without going through the installer.
#
# appInstallService answers `"returnValue": true` and `statusValue: 264`
# (installed) and DOES NOT REPLACE THE BINARY — it writes art/, leaves nuvio-proto and
# appinfo.json untouched. I lost three deploys thinking it had gone up: the app on the
# TV ran an old version for 2h30 while the log said success.
#
# With root there is no reason for the middleman. scp + mv + chmod does the same in
# two seconds, and the md5 at the end PROVES it went up — that is the real lesson:
# a deploy without verification is hoping, not delivering.
#
# ares-install doesn't work here either: it expects prisoner@<ip>:9922 from
# Developer Mode, and this TV doesn't run Developer Mode — it's root on port 22.
APPDIR=/media/developer/apps/usr/palm/applications/$APP_ID
# NUVIO_SSH_OPTS lets you choose your TV's SSH options. On the same LAN,
# NUVIO_SSH_OPTS="-o ProxyJump=none" disables a locally configured jump host.
SSH="sshpass -p $TV_PASS ssh -o StrictHostKeyChecking=no ${NUVIO_SSH_OPTS:-}"
SCP="sshpass -p $TV_PASS scp -o StrictHostKeyChecking=no -q ${NUVIO_SSH_OPTS:-}"

# THE DIRECTORY MAY NOT EXIST: the owner may have uninstalled the app from the TV, and
# then every scp below fails with "No such file or directory" — which is exactly
# what happened. Creating it first makes the deploy able to REINSTALL, not just
# update.
$SSH "root@$TV_IP" "mkdir -p $APPDIR"

echo "==> enviando binario para $TV_IP"
$SCP nuvio-proto.arm "root@$TV_IP:$APPDIR/nuvio-proto.novo"
# Rename instead of overwrite: if the app is running, the executable is
# mapped and a direct write fails with ETXTBSY. The rename swaps the inode.
$SSH "root@$TV_IP" "cd $APPDIR && mv -f nuvio-proto.novo nuvio-proto && chmod 755 nuvio-proto"

# The ART changes little, but when it does (new icon, font) it has to go along.
# BUILD STAMP IN THE TITLE.
#
# "is it still the old build" can't be answered by looking at the screen: the binary's md5
# proves what is on DISK, not what was LAUNCHED, and the TV has two Nuvio
# apps (this one and the web "Nuvio TV") — opening the wrong tile gives exactly the same
# symptom. With the first 8 digits of the md5 in the title, the launcher answers
# by itself which build is there.
echo "==> carimbando titulo com a build"
STAMP=$(md5 -q nuvio-proto.arm 2>/dev/null || md5sum nuvio-proto.arm | cut -d' ' -f1)
STAMP=${STAMP:0:8}
[ -n "$VARIANTE" ] && STAMP="$STAMP high cache"
# STAMP BY APPENDING, not by replacing "(BUILD)".
#
# The published package's title is just "Nuvio" — it's the name the person sees on the TV, and
# there's no room in it for a build name. But the DEVELOPMENT INSTALL needs to say
# which binary is there, so the stamp goes next to the name only on the ssh
# deploy path: "Nuvio (08cd72a3)". The release package never goes through here.
#
# The real check is still /proc/<pid>/exe: the app manager caches
# appinfo until reinstall, and it has already happened that the title showed the previous build.
sed "s/\(\"title\": \"[^\"]*\)\"/\1 ($STAMP)\"/" deploy/app/appinfo.json > /tmp/appinfo.stamped.json
cp /tmp/appinfo.stamped.json deploy/app/appinfo.json.stamped

$SCP /tmp/appinfo.stamped.json "root@$TV_IP:$APPDIR/appinfo.json"

echo "==> sincronizando arte"
# --exclude art/cache: it is a RUNTIME CACHE, not package art. With it the tar
# went past 49 MB (27 MB just of posters downloaded on the Mac) and the extraction on the
# TV's busybox died halfway — and what came AFTER "cache/" in alphabetical
# order, "marcas/" included, vanished silently. That is how the Trakt wordmark
# "went up" three times without ever getting there.
#
# Without the cache the tar drops to a few MB. The TV rebuilds its own by itself, and no longer
# inherits the Mac's uid — the same trap the chown below remedies.
#
# 2>&1 and not 2>/dev/null: a hidden tar error is exactly what made the
# deploy lie. The lesson was already written here for the binary (the md5 at the end) and
# the art had been left out of it.
# The xattr noise filter stays on the MAC: the TV's sh is busybox ash and has no
# PIPESTATUS — trying to use it there gave "bad substitution" and brought the deploy down.
#
# And the status comes from a local `set -o pipefail` around the pipe, not from PIPESTATUS
# indexes, which become ambiguous as soon as a `|| true` is added.
if ! ( set -o pipefail
       tar czf - -C deploy/app --exclude 'art/cache' \
           --exclude 'appinfo.json.stamped' \
           art fonts icon.png icon-large.png \
         | $SSH "root@$TV_IP" "tar xzf - -C $APPDIR" ) 2>&1 \
     | grep -v 'unknown extended header keyword'; then
  :
fi
if ! $SSH "root@$TV_IP" "test -f $APPDIR/art/marcas/trakt.png"; then
  echo "    FAILED: the art didn't reach the TV"; exit 1
fi
rm -f deploy/app/appinfo.json.stamped
# The `core` from an old crash stays in the app directory and weighs 118 MB on a
# 4.2 G partition. It's good for nothing once the report has been generated.
$SSH "root@$TV_IP" "rm -f $APPDIR/core; rm -f /tmp/nuvio-shot-req /tmp/nuvio-shot.bmp" || true

# CACHE FOLDER OWNER. The tar is made on the Mac and extracted as ROOT on the TV, so
# art/cache inherits the Mac's uid (13888160) with mode 755. The app runs as uid 5152
# and CANNOT WRITE there: every downloaded image was silently discarded, and the
# two decode threads kept re-downloading what could never be stored.
#
# MEASURED: 91 "decode falhou" in the log with ZERO network errors. After the chown, 15 —
# and the textures went from 87 to 99. Without this line the defect returns on every
# deploy, and the symptom is "poster that doesn't show up", which has already cost half a session.
$SSH "root@$TV_IP" "mkdir -p $APPDIR/art/cache && chown -R 5152:5000 $APPDIR/art && chmod -R u+rwX $APPDIR/art"

echo "==> conferindo"
LOCAL=$(md5 -q nuvio-proto.arm 2>/dev/null || md5sum nuvio-proto.arm | cut -d' ' -f1)
REMOTO=$($SSH "root@$TV_IP" "md5sum $APPDIR/nuvio-proto | cut -d' ' -f1" 2>/dev/null | tr -d '\r')
if [ "$LOCAL" != "$REMOTO" ]; then
  echo "    FAILED: local $LOCAL != TV $REMOTO"
  exit 1
fi
echo "    ok ($LOCAL)"

# launch does NOT restart an app that is already running: it only brings it to the front (see
# FERRAMENTAS.md). Two deploys this afternoon were read from an old process's
# log because of that. Kill first; the SAM relaunches the new binary.
PID=$($SSH "root@$TV_IP" "pidof nuvio-proto" 2>/dev/null | tr -d "\r")
if [ -n "$PID" ]; then
  echo "==> encerrando processo antigo ($PID)"
  $SSH "root@$TV_IP" "kill $PID"
  for _ in 1 2 3 4 5 6 7 8 9 10; do
    sleep 1
    NPID=$($SSH "root@$TV_IP" "pidof nuvio-proto" 2>/dev/null | tr -d "\r")
    [ -z "$NPID" ] && break
  done
  sleep 4
fi
echo "==> lancando"
( sleep 2
  printf 'luna-send -n 1 -f luna://com.webos.applicationManager/launch '"'"'{"id":"%s"}'"'"'\n' "$APP_ID"
  sleep 3
  printf 'exit\n'
) | nc -w20 "$TV_IP" 23 | LC_ALL=C tr -d '\0' | grep -a returnValue
# LC_ALL=C on tr, and grep -a: the telnet response carries non-UTF-8 bytes and,
# with the Mac's locale, tr dies with "Illegal byte sequence" AFTER the app
# has already been launched — the deploy came out as failed with the TV running the new build.
# Measured on 18/09.
