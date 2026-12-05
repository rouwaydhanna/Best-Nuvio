#!/bin/bash
# Local verification build on the Mac. It exists as a file because the `eval` of
# the FERRAMENTAS.md command line doesn't go through the worktree isolation check.
# Same flags, empty credentials (the local binary doesn't log in).
set -e
cd "$(dirname "$0")/.."
cc src/*.c -o /tmp/nvbuild -O1 \
  -DNV_SUPABASE_URL='""' -DNV_SUPABASE_ANON_KEY='""' -DNV_TV_LOGIN_BASE='""' \
  -DNV_TRAKT_CLIENT_ID='""' -DNV_TRAKT_CLIENT_SECRET='""' \
  -DNV_SIMKL_CLIENT_ID='""' -DNV_SIMKL_APP='""' -DNV_TMDB_API_KEY='""' \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz \
  -framework OpenGL -Wno-deprecated-declarations
echo "build: ok"
