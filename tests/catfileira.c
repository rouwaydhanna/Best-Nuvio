// REMOVING AN ITEM FROM A ROW WITHOUT BREAKING THE OTHERS. Issue #22.
//
// Rows have no vector of their own: each one is a window (ini, n) over the
// single item vector (see CatRow in catalog.h). That's why the obvious
// operation — compacting the vector — would be the wrong one: it would change
// the `ini` of all following rows at once. This test guards exactly that.
//
// WHAT IT PROVES:
//   1. the item leaves the right row and the ORDER of the remaining ones
//      doesn't change;
//   2. the other rows keep pointing at the SAME titles — and the assertion is
//      about the title, not the index, because the title is what the person
//      sees on screen;
//   3. a row that empties LEAVES the list, otherwise the home draws a header
//      with nothing under it;
//   4. an index that isn't in any row changes nothing.
//
//   bash tests/catfileira.sh
#include "../src/catalog.h"
#include "../src/progress.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

// --- DOUBLES -----------------------------------------------------------------
// None of them takes part in the rule: they are here only so catalog.c links
// without dragging SDL, network and discovery along.
int         settings_lang_english(void) { return 0; }
const char *i18n(const char *s)         { return s; }
const char *data_dir(void)             { return ""; }
const char *session_user(void)        { return ""; }
int         profiles_active(void)          { return 1; }
const char *desc_genre_pt(const char *g) { return g; }
int prog_read(ProgLog *out2, int max) { (void)out2; (void)max; return 0; }
int prog_write_local(const char *imdb, int t, int e, double p, double d) {
  (void)imdb; (void)t; (void)e; (void)p; (void)d; return 0;
}

// --- APOIO -------------------------------------------------------------------
#define N_ITEMS 9

static CatItem items[N_ITEMS];
static CatRow rows_[3];

// Three adjacent rows, as the assembly produces them:
//   [0..2] resume   [3..5] popular   [6..8] series
static void build(void) {
  int i;
  memset(items, 0, sizeof items);
  memset(rows_, 0, sizeof rows_);
  for (i = 0; i < N_ITEMS; i++)
    snprintf(items[i].title_text, sizeof items[i].title_text, "T%d", i);
  snprintf(rows_[0].key2, sizeof rows_[0].key2, "retomada");
  rows_[0].ini = 0; rows_[0].n = 3;
  snprintf(rows_[1].key2, sizeof rows_[1].key2, "populares");
  rows_[1].ini = 3; rows_[1].n = 3;
  snprintf(rows_[2].key2, sizeof rows_[2].key2, "series");
  rows_[2].ini = 6; rows_[2].n = 3;
  cat_set_all(items, N_ITEMS, rows_, 3);
}

// The title row `r` shows at position `k` — which is what the person sees.
static const char *in_screen(int r, int k) {
  const CatRow *f = cat_row(r);
  assert(f && k < f->n);
  return cat_item(f->ini + k)->title_text;
}

static const CatRow *byKey(const char *key2) {
  int r;
  for (r = 0; r < cat_n_rows(); r++)
    if (!strcmp(cat_row(r)->key2, key2)) return cat_row(r);
  return NULL;
}

int main(void) {
  // A) FROM THE MIDDLE OF THE FIRST ROW. It's the #22 case: the person removes
  //    the second card from "Continue watching".
  build();
  assert(cat_remove_item_da_row(1) == 1);
  assert(byKey("retomada")->n == 2);
  assert(!strcmp(in_screen(0, 0), "T0"));
  assert(!strcmp(in_screen(0, 1), "T2"));   // ordem preservada, T1 sumiu
  // The other two keep showing the SAME titles. If the removal had compacted the
  // item vector, T4 and T7 would show up here.
  assert(byKey("populares")->n == 3 && !strcmp(in_screen(1, 0), "T3"));
  assert(byKey("series")->n == 3    && !strcmp(in_screen(2, 0), "T6"));
  puts("ok  tira do meio, mantem a ordem e nao desloca as outras fileiras");

  // B) THE LAST ONE IN THE ROW. Nothing to shift; only the window shrinks.
  build();
  assert(cat_remove_item_da_row(2) == 1);
  assert(byKey("retomada")->n == 2);
  assert(!strcmp(in_screen(0, 0), "T0") && !strcmp(in_screen(0, 1), "T1"));
  assert(byKey("populares")->n == 3 && !strcmp(in_screen(1, 0), "T3"));
  puts("ok  tira o ultimo da fileira");

  // C) FROM A MIDDLE ROW, which is where an index error would show: if the shift
  //    went past the end of the window, it would eat the first item of the
  //    next row.
  build();
  assert(cat_remove_item_da_row(3) == 1);
  assert(byKey("populares")->n == 2);
  assert(!strcmp(in_screen(1, 0), "T4") && !strcmp(in_screen(1, 1), "T5"));
  assert(byKey("series")->n == 3 && !strcmp(in_screen(2, 0), "T6"));
  puts("ok  tira da fileira do meio sem comer a seguinte");

  // D) EMPTYING THE ROW takes it out of the list. A row with zero items draws a
  //    header with nothing under it.
  build();
  assert(cat_remove_item_da_row(0) == 1);
  assert(cat_remove_item_da_row(0) == 1);
  assert(cat_remove_item_da_row(0) == 1);
  assert(cat_n_rows() == 2);
  assert(byKey("retomada") == NULL);
  assert(byKey("populares") && !strcmp(byKey("populares")->key2, "populares"));
  puts("ok  fileira que esvazia sai da lista");

  // E) AN INDEX OUTSIDE ANY WINDOW changes nothing. After D) slot 0 became
  //    orphaned — no row references it — and asking to remove it again must be
  //    a non-event, not damage.
  { int before = cat_n_rows();
    assert(cat_remove_item_da_row(0) == 0);
    assert(cat_n_rows() == before);
    assert(cat_remove_item_da_row(-1) == 0);
    assert(cat_remove_item_da_row(9999) == 0); }
  puts("ok  indice fora de fileira nao mexe em nada");

  puts("catfileira: tudo ok");
  return 0;
}
