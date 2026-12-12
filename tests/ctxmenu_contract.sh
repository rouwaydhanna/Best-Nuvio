#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
cd "$ROOT"

# Exercises the scope's build contract without opening SDL or using the network.
cc tests/engine_adapter_stubs.c -Wall -Wextra -Werror -fsyntax-only \
  src/ctxmenu.c src/catalog.c src/pure.c src/trakt.c src/cw_order.c \
  -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -Wno-deprecated-declarations -Wno-macro-redefined

# Regression of the intent: it must be captured before the POST and the same
# value must reach the local mirror when the reply confirms.
linha_intencao=$(rg -n 'intent = !titleSaved\(ci\);' src/ctxmenu.c | cut -d: -f1)
linha_post=$(rg -n 'trakt_watchlist_kind\(ci->imdb, ci->kind, intent\)' src/ctxmenu.c | cut -d: -f1)
# THERE ARE NOW TWO MIRRORS, hence the `head -1`. With "Where + saves" on the
# Nuvio List there is no POST to wait for: the local write already finished, the
# state goes straight to CONFIRMED and the mirror is applied right there. The other
# mirror is still the one from Trakt's 2xx reply, in ctx_atualizar. What the
# test demands is the ORDER — intent captured before the POST, mirror after —, and
# it holds for both; the first is the stricter of the two.
linha_espelho=$(rg -n 'cat_set_in_list\(current, intent\)' src/ctxmenu.c | cut -d: -f1 | head -1)
[ "$linha_intencao" -lt "$linha_post" ]
[ "$linha_post" -lt "$linha_espelho" ]

# A non-null reply alone can never become success: the contract requires HTTP
# 2xx and uses the variant that returns the status.
rg -q 'net_post_st\(url, 20, cab, body_text, &status\)' src/trakt.c
rg -q 'confirmed = status >= 200 && status < 300' src/trakt.c

# A pressao longa continua pertencendo a home.c e chega ao modal via KEYUP.
rg -q 'home.c:.*NV_HOLD_MS.*KEYUP' src/ctxmenu.h

# O TETO DO MENU TEM DE CABER O MENU. Issue #36: CTX_MAX era 3 e havia quatro
# options possible at the same time (movie with progress), so montar() wrote
# into ops[3]. The symptom was the last row never lighting up, because focoAnim was only
# animated up to CTX_MAX. Here we demand that the number of options montar() can
# stack never goes past the array, and that ops[] is only written by juntar().
ctx_max=$(rg -n '^#define CTX_MAX ' src/ctxmenu.c | sed 's/.*CTX_MAX *//')
n_juntar=$(rg -c '^\s*join\(' src/ctxmenu.c)
[ "$n_juntar" -le "$ctx_max" ] || {
  echo "ctxmenu: $n_juntar possible options for CTX_MAX=$ctx_max" >&2; exit 1; }
rg -q 'ops\[nOps\]\.rot = rot' src/ctxmenu.c
[ "$(rg -c 'ops\[nOps\]' src/ctxmenu.c)" -eq 1 ] || {
  echo 'ctxmenu: ops[nOps] escrito fora de join()' >&2; exit 1; }

# Focus must be animated up to where the drawing reads. Reading focoAnim[i] with i < nOps
# enquanto o laco de animacao vai so ate CTX_MAX foi exatamente o defeito.
rg -q 'for \(i = 0; i < CTX_MAX; i\+\+\)' src/ctxmenu.c

echo 'ctxmenu contract: PASS'
