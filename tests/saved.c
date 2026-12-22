// LOCAL saved list: grows beyond the old cap of 300, goes whole to disk and,
// when full, loses the OLDEST — never the one just saved.
//
// The defect (Owlphibia29's issue, "the counter never passed 205; what I add
// now does not show up or replace the old ones"): the 301st title was refused
// with a line in the log and the "+" lit up all the same.
//
//   bash tests/saved.sh
#include "saved.h"
#include "data.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
static void check(const char *o_that, int got, int expected) {
  int ok = got == expected;
  printf("  %-58s %s (got %d, expected %d)\n", o_that, ok ? "ok   " : "FALHOU",
         got, expected);
  if (!ok) failures++;
}

// ---------------------------------------------------------------- doubles
// The disk is a string: what data_write writes, data_read returns.
static char *disk;
int data_write(const char *name_str, const char *content) {
  (void)name_str; free(disk); disk = strdup(content); return 1;
}
char *data_read(const char *name_str) { (void)name_str; return disk ? strdup(disk) : NULL; }
int data_erase(const char *name_str) { (void)name_str; free(disk); disk = NULL; return 1; }

// Fake catalog. Empty in the first part (what is proved is the local list); in
// the union part it receives the copies the TV had.
static CatItem cat[400];
static int nCat;
int cat_n(void) { return nCat; }
const CatItem *cat_item(int i) { return (i >= 0 && i < nCat) ? &cat[i] : NULL; }
int cat_index_by_imdb(const char *imdb) {
  int i;
  for (i = 0; i < nCat; i++) if (saved_same_title(cat[i].imdb, imdb)) return i;
  return -1;
}
void cat_set_in_list(int i, int inList) {
  if (i >= 0 && i < nCat) cat[i].inList = inList ? 1 : 0;
}
static void putsNoCatalog(const char *imdb, const char *title_text, int inList,
                          int progress, int t, int e) {
  CatItem *c = &cat[nCat++];
  memset(c, 0, sizeof *c);
  snprintf(c->imdb, sizeof c->imdb, "%s", imdb);
  snprintf(c->kind, sizeof c->kind, "series");
  snprintf(c->title_text, sizeof c->title_text, "%s", title_text);
  c->inList = inList;
  c->progress = progress;
  c->season = t;
  c->episode2 = e;
}
static CatItem series2;
static const CatItem *withId(const char *imdb, const char *title_text) {
  memset(&series2, 0, sizeof series2);
  snprintf(series2.imdb, sizeof series2.imdb, "%s", imdb);
  snprintf(series2.kind, sizeof series2.kind, "series");
  snprintf(series2.title_text, sizeof series2.title_text, "%s", title_text);
  return &series2;
}
// How many entries in the union are the title `id`.
static int howmanyTimes(const SavedEntry *u, int n, const char *id) {
  int i, k = 0;
  for (i = 0; i < n; i++) {
    const char *e = u[i].local >= 0 ? saved_item(u[i].local)->id
                                    : cat_item(u[i].cat)->imdb;
    if (saved_same_title(e, id)) k++;
  }
  return k;
}

static CatItem ci;
static const CatItem *title_text(int i) {
  memset(&ci, 0, sizeof ci);
  snprintf(ci.imdb, sizeof ci.imdb, "tt%07d", 2000000 + i);
  snprintf(ci.kind, sizeof ci.kind, "movie");
  snprintf(ci.title_text, sizeof ci.title_text, "Filme %d", i);
  return &ci;
}


// THE OLD QUADRATIC UNION, copied as a reference. saved_union became a single
// pass with a hash table (the Saved panel calls it on every rebuild and, on
// the TV, each CatItem read was a cache miss); the swap is only valid if the
// result is IDENTICAL, in the same order.
static int refBestCopy(const char *id) {
  int i, first = -1;
  for (i = 0; i < nCat; i++) {
    const CatItem *c = &cat[i];
    if (!c->imdb[0] || !saved_same_title(c->imdb, id)) continue;
    if (c->progress > 0) return i;
    if (first < 0) first = i;
  }
  return first;
}
static int refUnion(SavedEntry *out, int cap) {
  int i, k = 0;
  for (i = 0; i < saved_n() && k < cap; i++) {
    out[k].local = i; out[k].cat = refBestCopy(saved_item(i)->id); k++;
  }
  for (i = 0; i < nCat && k < cap; i++) {
    const CatItem *c = &cat[i];
    int j, found = -1;
    if (!c->inList || !c->imdb[0] || saved_has(c->imdb)) continue;
    for (j = 0; j < k && found < 0; j++)
      if (out[j].local < 0 && saved_same_title(cat[out[j].cat].imdb, c->imdb)) found = j;
    if (found >= 0) {
      if (c->progress > 0 && cat[out[found].cat].progress <= 0) out[found].cat = i;
      continue;
    }
    out[k].local = -1; out[k].cat = i; k++;
  }
  return k;
}
static unsigned seed = 12345u;
static int draw(int n) { seed = seed * 1103515245u + 12345u; return (int)((seed >> 8) % (unsigned)n); }

int main(void) {
  int i, joined = 0, lines = 0;
  const char *p;
  char id[24];

  printf("a lista local passa do antigo teto de 300:\n");
  saved_start();
  for (i = 0; i < 450; i++) joined += saved_set(title_text(i), 1);
  check("os 450 entraram", joined, 450);
  check("and they are in the list", saved_n(), 450);
  check("o ultimo salvo esta la", saved_has("tt2000449"), 1);
  for (p = disk; p && (p = strchr(p, '\n')); p++) lines++;
  check("the file has a header + 450 lines", lines, 451);

  printf("\nfull, the OLDEST leaves and the new one comes in:\n");
  for (i = 450; i < SAVED_MAX; i++) saved_set(title_text(i), 1);
  check("lista no teto", saved_n(), SAVED_MAX);
  check("the new one came in even with the list full",
          saved_set(title_text(SAVED_MAX), 1), 1);
  snprintf(id, sizeof id, "tt%07d", 2000000 + SAVED_MAX);
  check("e esta la", saved_has(id), 1);
  check("the oldest left", saved_has("tt2000000"), 0);
  check("the second oldest stayed", saved_has("tt2000001"), 1);
  check("the size didn't go past the ceiling", saved_n(), SAVED_MAX);
  check("and the newest is the last in the list",
          strcmp(saved_item(saved_n() - 1)->id, id) == 0, 1);

  printf("\nremover continua valendo:\n");
  check("removes the newest", saved_set(title_text(SAVED_MAX), 0), 1);
  check("e ele sumiu", saved_has(id), 0);

  saved_forget();
  check("esquecer zera a lista", saved_n(), 0);
  check("and deletes the file", disk == NULL, 1);

  // THE C9 REPORT: the Saved panel showed Widows Bay twice, both on the same
  // episode. Local list with "tt123", account with "tt123" and the catalog with
  // the "Continuar assistindo" copy at "tt123:1:2" (marked inList by the
  // account, because cat_index_by_imdb finds it first) and the watchlist one
  // at "tt123". The panel deduplicated with strcmp.
  printf("\nthe same title with a title id and an episode id:\n");
  {
    char b[64];
    saved_id_title("tt14000001:1:2", b, sizeof b);
    check("tt14000001:1:2 vira tt14000001", strcmp(b, "tt14000001") == 0, 1);
    saved_id_title("tmdb:55:3:4", b, sizeof b);
    check("tmdb:55:3:4 vira tmdb:55", strcmp(b, "tmdb:55") == 0, 1);
    saved_id_title("tmdb:55", b, sizeof b);
    check("tmdb:55 fica inteiro", strcmp(b, "tmdb:55") == 0, 1);
    saved_id_title("cs:channel:abc", b, sizeof b);
    check("canal cs:channel:abc fica inteiro", strcmp(b, "cs:channel:abc") == 0, 1);
    saved_id_title("kitsu:12:1", b, sizeof b);
    check("kitsu:12:1 stays whole (\"kitsu\" isn't a title)",
            strcmp(b, "kitsu:12:1") == 0, 1);
    check("tt123 and tt123:1:2 are the same title",
            saved_same_title("tt123", "tt123:1:2"), 1);
    check("tt123:1:2 and tt123:2:5 (two episodes) are the same title",
            saved_same_title("tt123:1:2", "tt123:2:5"), 1);
    check("kitsu:12:1 and kitsu:12:2 aren't (anime episodes)",
            saved_same_title("kitsu:12:1", "kitsu:12:2"), 0);
    check("tt123 and tt1234 aren't",
            saved_same_title("tt123", "tt1234"), 0);
    check("tmdb:55 and tmdb:5 aren't",
            saved_same_title("tmdb:55", "tmdb:5"), 0);
    check("cs:channel:a and cs:channel:b aren't",
            saved_same_title("cs:channel:a", "cs:channel:b"), 0);
  }

  printf("\nthe panel's union shows Widows Bay ONCE:\n");
  {
    SavedEntry u[16];
    int n, i, found = -1;
    saved_set(withId("tt14000001", "Widows Bay"), 1);
    saved_set(withId("tt0000002", "Outro"), 1);
    nCat = 0;
    putsNoCatalog("tt14000001:1:2", "Widows Bay", 1, 40, 1, 2); // Continuar
    putsNoCatalog("tt0000009", "From account", 1, 0, 0, 0);
    putsNoCatalog("tt14000001", "Widows Bay", 1, 0, 0, 0);      // watchlist
    putsNoCatalog("tt0000009", "From account", 1, 0, 0, 0);         // outra fileira
    putsNoCatalog("tt0000010", "Nao salvo", 0, 0, 0, 0);
    n = saved_union(u, 16);
    check("three titles: 2 local + 1 only from the account", n, 3);
    check("Widows Bay once", howmanyTimes(u, n, "tt14000001"), 1);
    check("the account's once", howmanyTimes(u, n, "tt0000009"), 1);
    check("the unsaved one doesn't go in", howmanyTimes(u, n, "tt0000010"), 0);
    for (i = 0; i < n; i++)
      if (u[i].local >= 0 && !strcmp(saved_item(u[i].local)->id, "tt14000001"))
        found = i;
    check("the local row takes the copy WITH progress (T1E2)",
            found >= 0 && u[found].cat == 0, 1);

    // Copy without progress first, with progress after, none local.
    saved_set(withId("tt14000001", "Widows Bay"), 0);
    nCat = 0;
    putsNoCatalog("tt14000001", "Widows Bay", 1, 0, 0, 0);
    putsNoCatalog("tt14000001:1:2", "Widows Bay", 1, 40, 1, 2);
    n = saved_union(u, 16);
    check("only in the catalog, two copies: one entry", howmanyTimes(u, n, "tt14000001"), 1);
    for (i = 0, found = -1; i < n; i++) if (u[i].local < 0) found = i;
    check("and it points to the copy with progress",
            found >= 0 && cat_item(u[found].cat)->progress == 40, 1);
    nCat = 0;
  }

  printf("\no + do card de Continuar guarda o id do titulo:\n");
  saved_forget();
  check("salvar tt14000001:1:2", saved_set(withId("tt14000001:1:2", "Widows Bay"), 1), 1);
  check("stored as tt14000001",
          strcmp(saved_item(0)->id, "tt14000001") == 0, 1);
  check("saving tt14000001 later doesn't duplicate",
          saved_set(withId("tt14000001", "Widows Bay"), 1), 0);
  check("a lista tem 1", saved_n(), 1);
  check("removing by the episode id removes the title",
          saved_set(withId("tt14000001:2:1", "Widows Bay"), 0), 1);
  check("e a lista fica vazia", saved_n(), 0);

  printf("\nold file with the title twice is read once:\n");
  saved_forget();
  data_write("salvos.txt",
               "# nuvio salvos v1\n"
               "tt14000001:1:2\tseries\t100\t0\t2026\t\tWidows Bay\n"
               "tt14000001\tseries\t200\t0\t2026\t\tWidows Bay\n"
               "tt0000002\tmovie\t300\t0\t2020\t\tOutro\n");
  saved_start();
  check("dois titulos", saved_n(), 2);
  check("the first with the title id",
          strcmp(saved_item(0)->id, "tt14000001") == 0, 1);
  printf("\nthe one-pass union equals the quadratic one (300 draws):\n");
  { static SavedEntry a[800], b[800];
    int round_, equal = 0;
    for (round_ = 0; round_ < 300; round_++) {
      int nt = 3 + draw(40), k, in, nb, ok = 1;
      saved_forget();
      saved_start();
      nCat = 0;
      // Few titles, many copies: it is where the two copy rules (first with
      // progress; a marked copy only swaps if it alone has it) are told apart.
      // Simple ids, with episode, channel and kitsu.
      for (k = 0; k < 2 + draw(12); k++) {
        char idl[32];
        snprintf(idl, sizeof idl, "tt%07d", 100 + draw(nt));
        saved_set(withId(idl, "Local"), 1);
      }
      for (k = 0; k < 20 + draw(300) && nCat < 400; k++) {
        char idc[64];
        int t = 100 + draw(nt), shape = draw(5);
        if (shape == 0) snprintf(idc, sizeof idc, "tt%07d:%d:%d", t, 1 + draw(3), 1 + draw(9));
        else if (shape == 1) snprintf(idc, sizeof idc, "cs:channel:canal-%d", t);
        else if (shape == 2) snprintf(idc, sizeof idc, "kitsu:%d:%d", t, 1 + draw(4));
        else snprintf(idc, sizeof idc, "tt%07d", t);
        putsNoCatalog(idc, "Copia", draw(3) == 0, draw(4) == 0 ? 10 + draw(80) : 0, 0, 0);
      }
      in = saved_union(a, 800);
      nb = refUnion(b, 800);
      if (in != nb) ok = 0;
      for (k = 0; ok && k < in; k++)
        if (a[k].local != b[k].local || a[k].cat != b[k].cat) ok = 0;
      if (ok) equal++;
      else if (equal == round_) printf("  first divergence in round %d: %d x %d entries\n", round_, in, nb);
    }
    check("as 300 rodadas deram a mesma uniao", equal, 300);
    nCat = 0; }

  printf("\nthe list revision goes up on every change:\n");
  { unsigned r0;
    saved_forget();
    saved_start();
    r0 = saved_revision();
    saved_set(withId("tt0000777", "Um"), 1);
    check("salvar sobe a revisao", saved_revision() != r0, 1);
    r0 = saved_revision();
    saved_set(withId("tt0000777", "Um"), 1);
    check("saving what's already there doesn't go up", saved_revision() == r0, 1);
    saved_set(withId("tt0000777", "Um"), 0);
    check("remover sobe", saved_revision() != r0, 1);
    r0 = saved_revision();
    saved_forget();
    check("esquecer sobe", saved_revision() != r0, 1); }
  printf("\nunsaving leaves a dated mark, and saving again clears it:\n");
  { saved_forget();
    saved_start();
    check("nothing removed yet", saved_removed_ms("tt0000888") == 0, 1);
    saved_set(withId("tt0000888", "Account only"), 0);
    check("a title that was never local is marked too", saved_removed_ms("tt0000888") > 0, 1);
    check("the episode id is the same title", saved_removed_ms("tt0000888:1:2") > 0, 1);
    check("another title is not", saved_removed_ms("tt00008881") == 0, 1);
    saved_set(withId("tt0000888", "Account only"), 1);
    check("saving again clears it", saved_removed_ms("tt0000888") == 0, 1);
    saved_forget(); }
  printf("\n%s\n", failures ? "FALHOU" : "PASSOU");
  return failures ? 1 : 0;
}
