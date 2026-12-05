#include "idioma.h"
#include "ajustes.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------- table
//
// SORTED BY KEY, and the order is checked at run time on first use (see
// conferirOrdem). An unsorted table would make the binary search fail
// SILENTLY: some texts would translate, others wouldn't, and the pattern would
// seem random. No test catches this better than the search itself.
typedef struct { const char *pt, *en; } Par;

static const Par TAB[] = {
#include "idioma_tab.h"
};
#define TAB_N ((int)(sizeof TAB / sizeof *TAB))

// ---------------------------------------------------------------- registry
//
// Survey of the live strings. Stores what it has already seen so it doesn't
// rewrite the same line on every frame — it is ~200 lines per frame at 60fps.
#define REG_MAX 1024
static char *vistos[REG_MAX];
static int   nVistos;
static FILE *arqReg;
static int   regTentado;

void idioma_registrar(const char *s) {
  int i;
  if (!s || !*s) return;
  if (!regTentado) {
    const char *caminho = getenv("NUVIO_TEXTO_DUMP");
    regTentado = 1;
    if (caminho && *caminho) arqReg = fopen(caminho, "w");
  }
  if (!arqReg || nVistos >= REG_MAX) return;
  for (i = 0; i < nVistos; i++) if (!strcmp(vistos[i], s)) return;
  vistos[nVistos] = strdup(s);
  if (!vistos[nVistos]) return;
  nVistos++;
  fprintf(arqReg, "%s\n", s);
  fflush(arqReg);
}

// ---------------------------------------------------------------- traducao

static int ordemOk = -1;
static void conferirOrdem(void) {
  int i;
  ordemOk = 1;
  for (i = 1; i < TAB_N; i++) {
    if (strcmp(TAB[i - 1].pt, TAB[i].pt) >= 0) {
      // Speak up once. An out-of-order table doesn't break the app, it translates
      // HALF — the worst possible defect, because it looks like a choice.
      printf("[idioma] TABELA FORA DE ORDEM em %d: \"%s\" antes de \"%s\"\n",
             i, TAB[i - 1].pt, TAB[i].pt);
      fflush(stdout);
      ordemOk = 0;
      return;
    }
  }
}

// SEARCH CACHE. text.c calls i18n on EVERY drawn line, every frame; with
// English on each call was a binary search of ~11 strcmp over 1500 entries.
// Measured on the Mac (CDP profile, 35 s of home): 268 ms inside i18n, the
// second most expensive function on the main thread after main — and on the
// Samsung the same work costs several times more. Direct table of 1024
// positions keyed by the text's FNV-1a hash: hit = 1 pass over the text +
// 1 strcmp (positive) or 0 strcmp (negative, trusted by the 64-bit hash plus
// the length). Movie titles and synopsis fragments also go in — they are
// precisely the negatives that used to pay for the full search.
#define I18N_CACHE 1024
static struct { unsigned long long h; unsigned n; int idx; } cache[I18N_CACHE];

const char *i18n(const char *s) {
  int lo = 0, hi = TAB_N - 1;
  unsigned long long h = 1469598103934665603ull;
  unsigned n = 0, slot;
  const unsigned char *p;
  idioma_registrar(s);
  if (!s || !*s || !ajustes_idioma_ingles()) return s;
  if (ordemOk < 0) conferirOrdem();
  if (!ordemOk) return s;
  for (p = (const unsigned char *)s; *p; p++, n++) { h ^= *p; h *= 1099511628211ull; }
  slot = (unsigned)(h % I18N_CACHE);
  if (cache[slot].h == h && cache[slot].n == n && (cache[slot].idx < 0 || !strcmp(s, TAB[cache[slot].idx].pt)))
    return cache[slot].idx < 0 ? s : TAB[cache[slot].idx].en;
  while (lo <= hi) {
    int m = (lo + hi) / 2;
    int c = strcmp(s, TAB[m].pt);
    if (c == 0) { cache[slot].h = h; cache[slot].n = n; cache[slot].idx = m; return TAB[m].en; }
    if (c < 0) hi = m - 1; else lo = m + 1;
  }
  cache[slot].h = h; cache[slot].n = n; cache[slot].idx = -1;
  // THERE IS NO POINT COMPLAINING HERE, and I tried: text.c calls i18n on every
  // DRAWN line, so this function also sees movie titles, synopses and each
  // line-break fragment. A 25 s measurement on the Mac produced 96 warnings —
  // Fallout's synopsis word by word, the clock's loose letters — and filled
  // the cap before any interface text showed up. The real signal would be
  // buried in the log of whoever reports. Separating interface from content
  // here would require the same Portuguese heuristic that has already failed
  // three times in the static scan, and it errs equally on "Detalhes" and
  // "Cartazes".
  return s;
}
