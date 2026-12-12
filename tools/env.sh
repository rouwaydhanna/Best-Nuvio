#!/bin/bash
# Reads the web app's settings and the optional keys from this Lab's
# local.properties. No secret goes into a code file: the value travels from the
# property straight to the compiler command line.
#
# Supabase's anon key is public per project — it is what RLS expects to receive, and
# the web app already publishes it in the bundle. What CANNOT go into the package is what
# today lives in art/trakt.txt and art/addons.txt: that is a PERSON's credential.
#
#   eval "cc src/*.c $(tools/env.sh) ..."
set -e

REQUIRE_CORE=0
ALLOW_UNCONFIGURED=0
case "${1:-}" in
  "") ;;
  --require-core) REQUIRE_CORE=1 ;;
  --allow-unconfigured) ALLOW_UNCONFIGURED=1 ;;
  --env-file) ;;
  *)
    echo "env.sh: opcao desconhecida: $1" >&2
    exit 2
    ;;
esac

RAIZ="$(cd "$(dirname "$0")/.." && pwd)"
LAB_PROP="${NUVIO_LAB_PROPERTIES:-${NUVIO_SEEKR_PROPERTIES:-$RAIZ/local.properties}}"
if [ -n "${NUVIO_PROPERTIES:-}" ]; then
  PROP="$NUVIO_PROPERTIES"
else
  # The repository may be next to "Nuvio Enhanced" or inside
  # "Better Nuvio". Look for the main configuration without fixing a folder.
  PROP="$RAIZ/local.properties"
  for candidate in \
    "$RAIZ/../Nuvio Enhanced/local.properties" \
    "$RAIZ/../../Nuvio Enhanced/local.properties" \
    "$RAIZ/../NuvioWeb-0.3.38-beta/local.properties" \
    "$RAIZ/../../NuvioWeb-0.3.38-beta/local.properties"; do
    if [ -f "$candidate" ]; then
      PROP="$candidate"
      break
    fi
  done
fi

valor_em() {
  [ -f "$1" ] || return 0
  sed -n "s/^$2=//p" "$1" | head -1 | tr -d '\r'
}
value() { valor_em "$PROP" "$1"; }
valor_lab_ou_web() {
  if [ -f "$LAB_PROP" ] && grep -q "^$1=" "$LAB_PROP"; then
    valor_em "$LAB_PROP" "$1"
  else
    value "$1"
  fi
}

URL=$(value NUVIO_SUPABASE_URL)
KEY=$(value NUVIO_SUPABASE_ANON_KEY)
TVB=$(value TV_LOGIN_WEB_BASE_URL)
TRK="_LVEA8lNibo-jFH7Z3z0t1OYOS0Qz-EHSWrVulFVt0M"
SMK="${SIMKL_CLIENT_ID:-$(valor_lab_ou_web SIMKL_CLIENT_ID)}"
SMA="${SIMKL_APP_NAME:-$(valor_lab_ou_web SIMKL_APP_NAME)}"
[ -n "$SMA" ] || SMA="Better Nuvio"
TMD=$(value TMDB_API_KEY)
# Private credentials never go into the compiler or the IPK. Trakt exchanges
# codes on the server; each user enters their own Seekr key on the TV.
# Friend recommendations service (servidor/recomendacoes). EMPTY IS A VALID
# STATE AND IS THE DEFAULT: without it the app doesn't show the Social tab, doesn't show
# the "Recomendar a um amigo" item and opens no connection at all. The owner publishes
# builds with this off, so "I forgot to configure it" has to be invisible
# and not a button that errors.
REC=$(value NUVIO_REC_URL)
# The app version comes from appinfo.json — SINGLE SOURCE. It already lived in three
# places (appinfo.json, tizen-config.xml and a #define in settings.c) and the
# third stayed at 1.0.44 for nine releases: the Settings screen lied
# about the version. The binary receives -DNV_VERSION and arm.sh's check requires
# finding the value inside it, as with the other keys.
VER=$(sed -n 's/^[[:space:]]*"version":[[:space:]]*"\([^"]*\)".*/\1/p' "$RAIZ/deploy/app/appinfo.json" | head -1)
VERT=$(grep -v "<?xml" "$RAIZ/tools/tizen-config.xml" | sed -n 's/.*[[:space:]]version="\([0-9.]*\)".*/\1/p' | head -1)
if [ -z "$VER" ]; then
  echo "env.sh: nao achei \"version\" em deploy/app/appinfo.json" >&2; exit 2
fi
if [ "$VER" != "$VERT" ]; then
  echo "env.sh: appinfo.json says $VER and tizen-config.xml says $VERT -- align them before building" >&2; exit 2
fi

MISSING_CORE=()
[ -n "$URL" ] || MISSING_CORE+=(NUVIO_SUPABASE_URL)
[ -n "$KEY" ] || MISSING_CORE+=(NUVIO_SUPABASE_ANON_KEY)
[ -n "$TVB" ] || MISSING_CORE+=(TV_LOGIN_WEB_BASE_URL)
if [ "${#MISSING_CORE[@]}" -gt 0 ]; then
  if [ "$REQUIRE_CORE" -eq 1 ]; then
    # The production build can't install and only discover at the login screen that it
    # received empty macros. List only names, never values or paths.
    echo "env.sh: configuracao obrigatoria ausente: ${MISSING_CORE[*]}" >&2
    exit 3
  elif [ "$ALLOW_UNCONFIGURED" -eq 0 ]; then
    # Permissive mode remains for explicit diagnostic harnesses.
    echo "env.sh: incomplete server configuration; use --require-core for the release" >&2
  fi
fi

# --env-file: writes the variables to a file for `docker run --env-file`.
# It exists because the ARM build runs INSIDE a container: passing the -D flags on the
# command line would need quotes inside quotes inside `sh -c`, and the error
# there is silent — the compiler receives the empty macro and the app comes out WITHOUT LOGIN, which was
# exactly what happened on the first deploy to the TV.
if [ "$1" = "--env-file" ]; then
  [ -n "$2" ] || { echo "env.sh --env-file needs the path" >&2; exit 2; }
  {
    printf 'NV_SUPABASE_URL=%s\n' "$URL"
    printf 'NV_SUPABASE_ANON_KEY=%s\n' "$KEY"
    printf 'NV_TV_LOGIN_BASE=%s\n' "$TVB"
    printf 'NV_TRAKT_CLIENT_ID=%s\n' "$TRK"
    printf 'NV_SIMKL_CLIENT_ID=%s\n' "$SMK"
    printf 'NV_SIMKL_APP=%s\n' "$SMA"
    printf 'NV_TMDB_API_KEY=%s\n' "$TMD"
    printf 'NV_REC_URL=%s\n' "$REC"
    printf 'NV_VERSION=%s\n' "$VER"
  } > "$2"
  chmod 600 "$2"
  exit 0
fi

printf -- '-DNV_SUPABASE_URL=\\"%s\\" -DNV_SUPABASE_ANON_KEY=\\"%s\\" -DNV_TV_LOGIN_BASE=\\"%s\\" -DNV_TRAKT_CLIENT_ID=\\"%s\\" -DNV_SIMKL_CLIENT_ID=\\"%s\\" -DNV_SIMKL_APP=\\"%s\\" -DNV_TMDB_API_KEY=\\"%s\\" -DNV_REC_URL=\\"%s\\" -DNV_VERSION=\\"%s\\"' \
  "$URL" "$KEY" "$TVB" "$TRK" "$SMK" "$SMA" "$TMD" "$REC" "$VER"
