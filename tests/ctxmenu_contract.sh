#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
cd "$ROOT"

# Exercises the scope's compilation contract without opening SDL or using the network.
cc -Wall -Wextra -Werror -fsyntax-only \
  src/ctxmenu.c src/catalogo.c src/trakt.c src/cwordem.c \
  -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -Wno-deprecated-declarations -Wno-macro-redefined

# Intent regression: it must be captured before the POST and the same value
# must reach the local mirror when the response confirms.
linha_intencao=$(rg -n 'intencao = !tituloSalvo\(ci\);' src/ctxmenu.c | cut -d: -f1)
linha_post=$(rg -n 'trakt_watchlist_tipo\(ci->imdb, ci->tipo, intencao\)' src/ctxmenu.c | cut -d: -f1)
# THERE ARE NOW TWO MIRRORS, hence the `head -1`. With "Where + saves" on the
# Nuvio List there is no POST to wait for: the local write has already finished,
# the state goes straight to CONFIRMED and the mirror is applied right there.
# The other mirror remains the one from Trakt's 2xx response, in ctx_atualizar.
# What the test demands is the ORDER — intent captured before the POST, mirror
# after —, and it holds for both; the first is the more restrictive of the two.
linha_espelho=$(rg -n 'cat_definir_na_lista\(atual, intencao\)' src/ctxmenu.c | cut -d: -f1 | head -1)
[ "$linha_intencao" -lt "$linha_post" ]
[ "$linha_post" -lt "$linha_espelho" ]

# A non-null response alone can never become success: the contract requires
# HTTP 2xx and uses the variant that returns the status.
rg -q 'rede_postar_st\(url, 20, cab, corpo, &status\)' src/trakt.c
rg -q 'confirmado = status >= 200 && status < 300' src/trakt.c

# The long press still belongs to home.c and reaches the modal via KEYUP.
rg -q 'home.c:.*NV_HOLD_MS.*KEYUP' src/ctxmenu.h

# THE MENU'S CEILING MUST FIT THE MENU. Issue #36: CTX_MAX was 3 and there were
# four possible options at once (movie with progress), so montar() wrote to
# ops[3]. The symptom was the last line never lighting up, because focoAnim was
# only animated up to CTX_MAX. Here we demand that the number of options
# montar() can stack never exceeds the vector, and that ops[] is only written
# by juntar().
ctx_max=$(rg -n '^#define CTX_MAX ' src/ctxmenu.c | sed 's/.*CTX_MAX *//')
n_juntar=$(rg -c '^\s*juntar\(' src/ctxmenu.c)
[ "$n_juntar" -le "$ctx_max" ] || {
  echo "ctxmenu: $n_juntar opcoes possiveis para CTX_MAX=$ctx_max" >&2; exit 1; }
rg -q 'ops\[nOps\]\.rot = rot' src/ctxmenu.c
[ "$(rg -c 'ops\[nOps\]' src/ctxmenu.c)" -eq 1 ] || {
  echo 'ctxmenu: ops[nOps] escrito fora de juntar()' >&2; exit 1; }

# The focus must be animated as far as the drawing reads. Reading focoAnim[i]
# with i < nOps while the animation loop only goes up to CTX_MAX was exactly the
# defect.
rg -q 'for \(i = 0; i < CTX_MAX; i\+\+\)' src/ctxmenu.c

echo 'ctxmenu contract: PASS'
