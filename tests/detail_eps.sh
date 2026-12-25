#!/bin/sh
# THE EPISODE ROW SHOWS A SINGLE SEASON, and its column is RELATIVE.
#
# Issue #35: the row chained all the seasons together and the tab was just a
# scroll shortcut, so moving right from T1E4 landed on T2E1 without the tab
# saying anything. Now the tab filters, and a new trap was born: `foco.coluna`
# counts within the displayed season and `cat_episodio()` counts within the
# whole series. Mixing the two doesn't break the build and doesn't break any
# logic test — it shows the WRONG episode on the card, the kind of defect that
# only shows up in a photo.
#
#   bash tests/detail_eps.sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
cd "$ROOT"

cc -fsyntax-only src/detail.c \
  -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -Wno-deprecated-declarations -Wno-macro-redefined

# Nobody reads the row with the raw column. The two forms below are exactly the
# ones that existed before the fix.
if rg -q 'cat_episode\(idx, focus\.column\)' src/detail.c; then
  echo 'detail: cat_episode(idx, foco.coluna) e indice RELATIVO em vetor ABSOLUTO' >&2
  exit 1
fi
if rg -q 'cat_episode\(idx, c\)' src/detail.c; then
  echo 'detail: cat_episode(idx, c) e indice RELATIVO em vetor ABSOLUTO' >&2
  exit 1
fi

# And the section's count counts what the row shows, not the whole series: with
# cat_n_episodios here the focus would walk through columns that don't exist.
rg -q 'case SEC_EPISODES: \{\s*$' src/detail.c
rg -q 'int q = epVisible\(\);' src/detail.c
if rg -q 'int q = cat_n_episodes\(idx\);' src/detail.c; then
  echo 'detail: sectionN counts the whole series, not the season on display' >&2
  exit 1
fi

# The card's drawing also goes through the mapping.
rg -q 'const CatEp \*ep = cat_episode\(idx, epAbsolute\(c\)\);' src/detail.c

# Issue #43: opening from the "Continuar assistindo" row had to light up the tab
# of the season IN PROGRESS (S2E2 on a 4-season series, for example), and not
# that of the series' first episode (S1E1). Without this, detail_abrir always
# picked the season of cat_episodio(idx, 0) and ignored ci->temporada.
if ! rg -q 'ci0->progress > 0 && ci0->progress < 90 &&' src/detail.c; then
  echo 'detail: temporada inicial ignora o progresso de Continuar assistindo' >&2
  exit 1
fi

# And the column had to be born at the RELATIVE position of the in-progress
# episode within the season, not at 0 — otherwise the opening card showed T2E1
# instead of T2E2.
if ! rg -q 'focus\.columnRemembered\[SEC_EPISODES\]\s*=\s*epAnchor;' src/detail.c; then
  echo 'detail: the episode row’s initial column doesn’t use the progress position' >&2
  exit 1
fi

# Going down from the hero can't throw away this memory. The defect reported in
# the issue: "pressing down to select which season returns me to season 1
# episode 1" — because this stretch pinned foco.coluna to 0 on the seasons row,
# and detail_atualizar's synchronizer read that 0 as "the user chose Season 1"
# and rewrote `temporada` over the right value.
if rg -q 'focus\.row = r; focus\.column = 0; level = 1;' src/detail.c; then
  echo 'detail: descer do hero zera a coluna e perde a temporada do progresso' >&2
  exit 1
fi
rg -q 'target = focus\.columnRemembered\[r\];' src/detail.c

# --- EPISODE THAT HASN'T AIRED YET ------------------------------------------
#
# The list drew an unaired episode exactly like one you just hadn't watched —
# the only signal was the ABSENCE of the Trakt rating badge, which is also the
# state of a series nobody has rated. Two different things with the same
# drawing, and the card invited opening something that doesn't exist.
#
# The source must remain the TMDB schedule, which already comes in the body the
# page downloads. Any attempt to deduce it from the episode's DATE runs back
# into CatEp.data, which arrives spelled out and goes through i18n.
rg -q 'static int epNotShown\(const CatEp \*ep\)' src/detail.c
# (episodes_unaired_from: the page, the season's menu and the whole show share it)
rg -q 'extras_schedule_season\(\).*extras_schedule_episode\(\)' src/episodes.c
rg -q 'if \(!ep \|\| !episodes_unaired_from\(idx, &t, &e\)\) return 0;' src/detail.c
rg -q 'if \(nt <= 0 \|\| ne <= 0\) return 0;' src/episodes.c
# WITHOUT A SCHEDULE NOTHING IS ASSERTED: 0 is "we don't know", and then the
# episode is an ordinary one.
if ! rg -q 'if \(!ep \|\| t <= 0 \|\| e <= 0\) return 0;' src/detail.c; then
  echo 'detail: epNotShown claims "not aired" without the TMDB schedule' >&2
  exit 1
fi

# --- SEASON SUMMARY ----------------------------------------------------------
#
# The watched count can only come out when THIS series' map exists. vistoep
# separates "not watched" from "we don't know" (watched_ep.h), and writing "0
# watched" while Trakt hasn't answered is asserting something nobody counted —
# the same defect the card already avoids by not drawing a "not watched" badge
# during the query.
rg -q 'watched_ep_known\(cat_id_source\(ci\)\)' src/detail.c
if ! rg -q 'if \(knows\)' src/detail.c; then
  echo 'detail: the season summary counts watched without knowing if there is a map' >&2
  exit 1
fi

echo 'detail eps: PASS'
