#include "lang.h"
#include "settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------- table
//
// SORTED BY KEY, and the order is checked at run time on first use (see
// checkOrder). An unsorted table would make the binary search fail
// SILENTLY: some texts would translate, others wouldn't, and the pattern would
// seem random. No test catches this better than the search itself.
typedef struct { const char *pt, *en; } Pair;

static const Pair TAB[] = {
#include "lang_tab.h"
};
#define TAB_N ((int)(sizeof TAB / sizeof *TAB))

// ---------------------------------------------------------------- registry
//
// Survey of the live strings. Stores what it has already seen so it doesn't
// rewrite the same line on every frame — it is ~200 lines per frame at 60fps.
#define REG_MAX 1024
static char *watched2[REG_MAX];
static int   nWatched;
static FILE *fileReg;
static int   regTried;

void lang_register(const char *s) {
  int i;
  if (!s || !*s) return;
  if (!regTried) {
    const char *path_str = getenv("NUVIO_TEXTO_DUMP");
    regTried = 1;
    if (path_str && *path_str) fileReg = fopen(path_str, "w");
  }
  if (!fileReg || nWatched >= REG_MAX) return;
  for (i = 0; i < nWatched; i++) if (!strcmp(watched2[i], s)) return;
  watched2[nWatched] = strdup(s);
  if (!watched2[nWatched]) return;
  nWatched++;
  fprintf(fileReg, "%s\n", s);
  fflush(fileReg);
}

// ---------------------------------------------------------------- traducao

// Two tables. TAB_EN (lang_tab_pt.h) is keyed by the English the code is
// written in and gives Portuguese, used when the interface is Portuguese.
// TAB (lang_tab.h) is the older table keyed by Portuguese; it stays for the
// texts that are still Portuguese in the code (and for Portuguese data such as
// genre names), and is used when the interface is English.
static const Pair TAB_EN[] = {
#include "lang_tab_pt.h"
};
#define TAB_EN_N ((int)(sizeof TAB_EN / sizeof *TAB_EN))

typedef struct {
  const Pair *t; int n; int orderOk;
  struct { unsigned long long h; unsigned n; int idx; } cache[1024];
} Table;
#define I18N_CACHE 1024
static Table tabPt = { TAB, TAB_N, -1, {{0, 0, 0}} };
static Table tabEn = { TAB_EN, TAB_EN_N, -1, {{0, 0, 0}} };

static void checkOrder(Table *t) {
  int i;
  t->orderOk = 1;
  for (i = 1; i < t->n; i++) {
    if (strcmp(t->t[i - 1].pt, t->t[i].pt) >= 0) {
      // Speak up once. An out-of-order table doesn't break the app, it translates
      // HALF — the worst possible defect, because it looks like a choice.
      printf("[lang] TABLE OUT OF ORDER at %d: \"%s\" before \"%s\"\n",
             i, t->t[i - 1].pt, t->t[i].pt);
      fflush(stdout);
      t->orderOk = 0;
      return;
    }
  }
}

// SEARCH CACHE. text.c calls i18n on EVERY drawn line, every frame. Direct
// table of 1024 positions keyed by the text's FNV-1a hash: hit = 1 pass over
// the text + 1 strcmp (positive) or 0 strcmp (negative, trusted by the 64-bit
// hash plus the length). In each Pair, `pt` is the key and `en` the result.
static const char *lookup(Table *t, const char *s) {
  int lo = 0, hi = t->n - 1;
  unsigned long long h = 1469598103934665603ull;
  unsigned n = 0, slot;
  const unsigned char *p;
  if (t->orderOk < 0) checkOrder(t);
  if (!t->orderOk) return s;
  for (p = (const unsigned char *)s; *p; p++, n++) { h ^= *p; h *= 1099511628211ull; }
  slot = (unsigned)(h % I18N_CACHE);
  // Read ONCE: network threads translate too, and one may turn this position
  // into a miss (-1) between the test and the use.
  { int idx = __atomic_load_n(&t->cache[slot].idx, __ATOMIC_RELAXED);
    if (t->cache[slot].h == h && t->cache[slot].n == n &&
        (idx < 0 || !strcmp(s, t->t[idx].pt)))
      return idx < 0 ? s : t->t[idx].en; }
  while (lo <= hi) {
    int m = (lo + hi) / 2;
    int c = strcmp(s, t->t[m].pt);
    if (c == 0) { t->cache[slot].h = h; t->cache[slot].n = n; t->cache[slot].idx = m; return t->t[m].en; }
    if (c < 0) hi = m - 1; else lo = m + 1;
  }
  t->cache[slot].h = h; t->cache[slot].n = n; t->cache[slot].idx = -1;
  // No complaint on a miss: text.c also sends movie titles, synopses and
  // line-break fragments through here.
  return s;
}

const char *i18n(const char *s) {
  lang_register(s);
  if (!s || !*s) return s;
  return lookup(settings_lang_english() ? &tabPt : &tabEn, s);
}
