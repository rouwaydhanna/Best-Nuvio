#!/bin/bash
# Local reproduction of the hang, with a DISPOSABLE NUVIO_DADOS.
#
# NEVER ~/.nuvio: that is the owner's real folder and a test has already destroyed
# his profile once. dados_iniciar's argument is the ART folder, not the data one —
# what rules the data folder is the environment variable.
set -e
cd "$(dirname "$0")"
export NUVIO_DADOS=/tmp/nuvio-crash-$$
mkdir -p "$NUVIO_DADOS"
cc src/*.c -o /tmp/nuvio-crash -O0 -g \
  -DNV_SUPABASE_URL='""' -DNV_SUPABASE_ANON_KEY='""' -DNV_TV_LOGIN_BASE='""' \
  -DNV_TRAKT_CLIENT_ID='""' -DNV_TRAKT_CLIENT_SECRET='""' \
  -DNV_SIMKL_CLIENT_ID='""' -DNV_SIMKL_APP='""' -DNV_TMDB_API_KEY='""' \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf \
  -framework OpenGL -Wno-deprecated-declarations 2>/dev/null
echo "dados descartaveis em $NUVIO_DADOS"
lldb -b -o run -o "bt all" -o quit -- /tmp/nuvio-crash "$(pwd)/deploy/app/art" 2>&1
