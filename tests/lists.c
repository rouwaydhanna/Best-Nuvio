// LISTS: reading the responses, what gets saved and what reaches the Home.
//
// WHERE THIS TEST WRITES, and why that is the FIRST thing it checks.
// A test in this repository once overwrote the owner's real data. Here the
// script exports NUVIO_DADOS to a temporary folder and this program REFUSES to
// run if data_dir() is not exactly it — without the guard, a data.c that
// changed the order of the candidates would take the writes back to ~/.
//
// NO NETWORK. Everything involving HTTP comes in through a file in tests/fixtures: what
// is under test is the READING of the responses and their effect, not curl.
#include "lists.h"
#include "collections.h"
#include "data.h"
#include "profiles.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(cond, ...) do { \
  if (!(cond)) { failures++; printf("  FAILED: "); printf(__VA_ARGS__); printf("\n"); } \
  else { printf("  ok: "); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

static char *read_in(const char *path_str) {
  FILE *f = fopen(path_str, "rb");
  long n;
  char *b;
  if (!f) { printf("couldn't open %s\n", path_str); exit(2); }
  fseek(f, 0, SEEK_END); n = ftell(f); rewind(f);
  b = malloc((size_t)n + 1);
  assert(b);
  assert(fread(b, 1, (size_t)n, f) == (size_t)n);
  b[n] = 0;
  fclose(f);
  return b;
}

// ---------------------------------------------------------------- 1. leitura

static void testTraktMy(void) {
  char *j = read_in("tests/fixtures/trakt_minhas_listas.json");
  int n = lst_read_trakt(j, 0);
  const LstList *a, *b;
  printf("\n[1] /users/me/lists\n");
  CHECK(n == 2, "duas listas lidas (veio %d)", n);
  a = lst_list(0); b = lst_list(1);
  CHECK(a && !strcmp(a->title_text, "Clássicos do terror"), "titulo da primeira");
  CHECK(a && a->traktId == 1049904, "id 1049904 (veio %ld)", a ? a->traktId : -1);
  // THE `user` OBJECT ALSO HAS `ids`. If the reading matched the first occurrence of the
  // name in the text, a response with `user` before `ids` would return the owner's
  // slug as the list's id — and the list would open empty, with no error at all.
  CHECK(a && !strcmp(a->author, "usuario-de-teste"), "author from the root, not from the nested ids");
  CHECK(a && a->items == 42, "item_count 42 (veio %d)", a ? a->items : -1);
  CHECK(a && a->likes == 3, "likes 3 (veio %d)", a ? a->likes : -1);
  CHECK(b && b->traktId == 2200311, "id of the second");
  // A list of shows opened empty while the default was movies.
  CHECK(a && !strcmp(a->media, "ALL"), "opens with movies and shows (got %s)", a ? a->media : "");
  free(j);
}

static void testTraktSearch(void) {
  char *j = read_in("tests/fixtures/trakt_busca_listas.json");
  int n = lst_read_trakt(j, 1);
  const LstList *a;
  printf("\n[2] /search/list (envelope)\n");
  // The third element is a MOVIE result. Trakt's search returns mixed types
  // when the caller does not filter, and a movie becoming a "list" would be
  // a card that opens nothing.
  CHECK(n == 2, "duas listas, o resultado de filme fora (veio %d)", n);
  a = lst_list(0);
  CHECK(a && !strcmp(a->title_text, "A24 — tudo"), "titulo de dentro do envelope");
  CHECK(a && a->traktId == 8842211, "id 8842211 (veio %ld)", a ? a->traktId : -1);
  CHECK(a && !strcmp(a->author, "cinefilo_br"), "autor publico");
  CHECK(a && a->likes == 901, "curtidas 901 (veio %d)", a ? a->likes : -1);
  free(j);
}

static void testSimkl(void) {
  char *j = read_in("tests/fixtures/simkl_plantowatch_movies.json");
  CatItem v[16];
  int n = lst_read_simkl_items(j, 0, v, 16);
  printf("\n[3] /sync/all-items/movies/plantowatch\n");
  // Without imdb there is no way to ask Cinemeta for art or open the detail: the item
  // would be a gray poster that does not respond. It stays out.
  CHECK(n == 2, "two items; the one without imdb out (got %d)", n);
  CHECK(!strcmp(v[0].title_text, "Aftersun"), "titulo do primeiro");
  CHECK(!strcmp(v[0].imdb, "tt19770238"), "imdb de dentro de ids (veio %s)", v[0].imdb);
  CHECK(!strcmp(v[0].kind, "movie"), "tipo movie");
  CHECK(!strcmp(v[0].meta, "2022"), "ano em meta (veio %s)", v[0].meta);
  CHECK(!strcmp(v[1].imdb, "tt6710474"), "imdb do segundo");
  free(j);
}

// ------------------------------------------------- 2. fixar sobrevive ao boot

static LstList listTrakt(long id, const char *name_str) {
  LstList l;
  memset(&l, 0, sizeof l);
  l.source2 = LST_TRAKT;
  l.traktId = id;
  l.items = -1;
  l.likes = -1;
  snprintf(l.title_text, sizeof l.title_text, "%s", name_str);
  snprintf(l.author, sizeof l.author, "usuario-de-teste");
  snprintf(l.media, sizeof l.media, "MOVIE");
  return l;
}

static void testPinSurvives(void) {
  LstList l = listTrakt(1049904, "Clássicos do terror");
  printf("\n[4] fixar sobrevive a um reinicio\n");
  profiles_set_active(1);
  lst_start();
  CHECK(!lst_pinned(&l), "starts with nothing pinned");
  CHECK(lst_toggle_pinned(&l) == 1, "fixa e devolve 1");
  CHECK(lst_pinned(&l), "stays pinned in the same session");

  // THE RESTART, the way the app does it: the process dies with the state in
  // memory and the next session reads from the profile's file. lst_forget + lst_start
  // is exactly that pair.
  lst_forget();
  lst_start();
  CHECK(lst_pinned(&l), "still pinned after the restart");

  lst_request_pinned();
  CHECK(lst_n() == 1, "the Pinned tab shows one (got %d)", lst_n());
  CHECK(lst_list(0) && lst_list(0)->traktId == 1049904, "e a certa");
  // listTrakt() pins as MOVIE, the way every file from before "ALL" says it.
  CHECK(lst_list(0) && !strcmp(lst_list(0)->media, "ALL"),
          "an old MOVIE pin opens with everything");
}

// --------------------------------------------------- 3. isolation per profile

static void testIsolationProfile(void) {
  LstList a = listTrakt(1049904, "Clássicos do terror");
  LstList b = listTrakt(8842211, "A24 — tudo");
  printf("\n[5] each profile has its own\n");
  profiles_set_active(2);
  lst_forget();
  lst_start();
  CHECK(!lst_pinned(&a), "profile 2 doesn't inherit profile 1's pin");
  CHECK(lst_toggle_pinned(&b) == 1, "profile 2 pins its own");
  CHECK(lst_pinned(&b) && !lst_pinned(&a), "profile 2 sees only its own");

  profiles_set_active(1);
  lst_forget();
  lst_start();
  CHECK(lst_pinned(&a), "profile 1 keeps its own");
  CHECK(!lst_pinned(&b), "and doesn't see profile 2's");
  { char expected[64];
    snprintf(expected, sizeof expected, "listas-p1.txt");
    CHECK(!strcmp(lst_file(), expected),
            "profile 1's file is %s (got %s)", expected, lst_file()); }
}

// ----------------------------------------------- 4. the Home receives a row

// WHAT THE HOME DRAWS from a collection group: it sweeps col_folder(i), groups
// by `group` and builds a row with the key col_key_group(group) (see the
// `if (col_n())` block in home.c). So "the Home would have a row" is
// exactly: there is a folder with this group, with a usable source.
static int folderDaList(long id, ColFolder *out2) {
  char target[96];
  int i;
  snprintf(target, sizeof target, "lista_trakt_%ld", id);
  for (i = 0; i < col_n(); i++) {
    const ColFolder *f = col_folder(i);
    if (f && !strcmp(f->id, target)) { if (out2) *out2 = *f; return 1; }
  }
  return 0;
}

static void testAddInHome(void) {
  LstList l = listTrakt(1049904, "Clássicos do terror");
  ColFolder f;
  char key2[192];
  printf("\n[6] adicionar a Home produz a fileira\n");
  profiles_set_active(1);
  lst_forget();
  lst_start();
  lst_toggle_pinned(&l);
  CHECK(!folderDaList(1049904, NULL), "before the action there is no folder");
  CHECK(lst_toggle_home(&l) == 1, "a acao devolve 1 (ligada)");
  CHECK(folderDaList(1049904, &f), "a pasta existe em col_folder()");
  CHECK(f.nSources == 1, "with one source (got %d)", f.nSources);
  // REUSE, and not a new mechanism: it is the SAME ColSource that collections.c builds for
  // the site editor's "trakt" provider, and the same one that desc_see_all_source fetches
  // at /lists/<id>/items.
  CHECK(!strcmp(f.sources[0].prov, "trakt"), "provedor trakt (veio %s)", f.sources[0].prov);
  CHECK(f.sources[0].traktList == 1049904, "list id in the source (got %ld)",
          f.sources[0].traktList);
  CHECK(!strcmp(f.group, "My lists"), "row group (got %s)", f.group);
  col_key_group(f.group, key2, sizeof key2);
  CHECK(!strncmp(key2, "collection_", 11),
          "a chave de fileira e de colecao: %s", key2);

  // THE ACCOUNT SYNC MUST NOT ERASE THE ROW. col_set_json rebuilds
  // folders[] from scratch on every pull; without the reinjection of col_extra_set the
  // row would vanish by itself a few seconds after startup.
  { const char *json =
      "[{\"id\":\"c1\",\"title\":\"A24\",\"folders\":[{\"id\":\"f1\",\"title\":\"Dramas\","
      "\"sources\":[{\"provider\":\"addon\",\"addonBaseUrl\":\"https://x.tv\","
      "\"type\":\"movie\",\"catalogId\":\"top\"}]}]}]";
    int fresh_ones = col_set_json(json);
    CHECK(fresh_ones == 1, "the account pull brought 1 folder (got %d)", fresh_ones);
    CHECK(folderDaList(1049904, NULL), "the list folder survived the pull"); }

  CHECK(lst_toggle_home(&l) == 0, "desligar devolve 0");
  CHECK(!folderDaList(1049904, NULL), "e a pasta sai de col_folder()");

  // Unpinning also removes it from the Home: a row that no screen knows how to turn off
  // would be a dead end.
  lst_toggle_home(&l);
  CHECK(folderDaList(1049904, NULL), "religada");
  lst_toggle_pinned(&l);
  CHECK(!lst_pinned(&l) && !folderDaList(1049904, NULL),
          "desfixar leva a fileira junto");
}

// --------------------------------------------- 5. o logout leva tudo junto

static void testLogout(void) {
  LstList l = listTrakt(1049904, "Clássicos do terror");
  printf("\n[7] o logout esquece as fixadas\n");
  profiles_set_active(1);
  lst_forget();
  lst_start();
  lst_toggle_pinned(&l);
  lst_toggle_home(&l);
  CHECK(lst_pinned(&l) && folderDaList(1049904, NULL), "pinned and on Home");
  // LOGOUT calls this (see the note in lists.h about the missing line in
  // settings.c). The test calls the function directly because it is what is under test.
  lst_forget_account();
  CHECK(!folderDaList(1049904, NULL), "the folder leaves Home on logout");
  lst_start();
  CHECK(!lst_pinned(&l), "and the profile file doesn't bring it back");
}

// ---------------------------------------------------------------------- main

int main(void) {
  const char *want = getenv("NUVIO_DADOS");
  if (!want || !*want) {
    printf("REFUSED: run through tests/lists.sh — NUVIO_DADOS is not set.\n");
    return 2;
  }
  data_start(want);
  if (strcmp(data_dir(), want)) {
    printf("REFUSED: dados_dir()=\"%s\" isn't the test folder \"%s\".\n",
           data_dir(), want);
    return 2;
  }
  printf("gravando em %s\n", data_dir());

  testTraktMy();
  testTraktSearch();
  testSimkl();
  testPinSurvives();
  testIsolationProfile();
  testAddInHome();
  testLogout();

  printf("\n%s (%d failure%s)\n", failures ? "FALHOU" : "PASSOU", failures,
         failures == 1 ? "" : "s");
  return failures ? 1 : 0;
}
