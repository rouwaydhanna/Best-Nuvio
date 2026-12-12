#include "ps_bg.h"
#include "catalog.h"
#include "hero_art.h"
#include <stdio.h>
#include <string.h>

// KEEPS THE INDICES, not a range: the chosen row can shrink, the catalog can
// be republished and the draw is non-contiguous by definition. It is the same
// reason written in home.c:heroSet.
static int list[PS_BG_MAX];
static int listN;

// Signature of what the list depends on, so as not to rebuild every frame.
static int  built;
static int  catN;
static char sourceCurrent[192];
static unsigned seedCurrent;

static void build(const char *source2, unsigned seed) {
  int total = cat_n();
  int i;
  listN = 0;
  if (total <= 0) return;

  if (source2[0] == '*' && !source2[1] && seed) {
    // Draw without repetition: PARTIAL Fisher-Yates, only the first PS_BG_MAX
    // steps. Duplicated from home.c on purpose (see the note in ps_bg.h).
    static int deck[512];
    int ceiling = (int)(sizeof deck / sizeof *deck);
    int m = total < ceiling ? total : ceiling;
    int n = m < PS_BG_MAX ? m : PS_BG_MAX;
    unsigned x = seed;
    for (i = 0; i < m; i++) deck[i] = i;
    for (i = 0; i < n; i++) {
      int j;
      x = x * 1103515245u + 12345u;
      j = i + (int)((x >> 16) % (unsigned)(m - i));
      { int t = deck[i]; deck[i] = deck[j]; deck[j] = t; }
      list[listN++] = deck[i];
    }
    return;
  }

  if (source2[0] && !(source2[0] == '*' && !source2[1])) {
    // CHOSEN ROW. Not existing is not an error: the addon may come back, and until
    // then the background falls back to automatic — the same as the home does.
    int nf = cat_n_rows();
    for (i = 0; i < nf; i++) {
      const CatRow *f = cat_row(i);
      int k;
      if (!f || strcmp(f->key2, source2)) continue;
      for (k = 0; k < f->n && listN < PS_BG_MAX; k++) {
        int idx = f->ini + k;
        if (idx >= 0 && idx < total) list[listN++] = idx;
      }
      break;
    }
    if (listN) return;
  }

  for (i = 0; i < total && listN < PS_BG_MAX; i++) list[listN++] = i;
}

void ps_bg_ensure(const char *source2, unsigned seed) {
  if (!source2) source2 = "";
  if (built && cat_n() == catN && seed == seedCurrent
      && !strcmp(source2, sourceCurrent))
    return;
  catN = cat_n();
  seedCurrent = seed;
  snprintf(sourceCurrent, sizeof sourceCurrent, "%s", source2);
  built = 1;
  build(sourceCurrent, seed);
}

int ps_bg_n(void) { return listN; }

int ps_bg_index(int pos) {
  return (pos >= 0 && pos < listN) ? list[pos] : -1;
}

const char *ps_bg_url(int pos) {
  // COPIES the url: hero_art_url returns a static buffer of its own, which the
  // next call overwrites — and whoever draws keeps the string between frames to
  // know whether the art on screen is still the desired one.
  static char buf[512];
  const char *u;
  int idx = ps_bg_index(pos);
  const CatItem *it = idx >= 0 ? cat_item(idx) : NULL;
  if (!it) return NULL;
  u = hero_art_url(it);
  if (!u || !u[0]) return NULL;
  snprintf(buf, sizeof buf, "%s", u);
  return buf;
}

int ps_bg_pos_no_time(unsigned nowMs, unsigned startMs,
                         unsigned intervalMs, int n) {
  unsigned past;
  if (n <= 0 || intervalMs == 0) return 0;
  // SUBTRACTION of unsigned, not of int: SDL_GetTicks goes past 2^31 after 24
  // days of the TV being on, and the unsigned difference stays correct even
  // when the counter wraps around.
  past = nowMs - startMs;
  return (int)((past / intervalMs) % (unsigned)n);
}

void ps_bg_clear(void) {
  built = 0;
  listN = 0;
  catN = 0;
  seedCurrent = 0;
  sourceCurrent[0] = 0;
}
