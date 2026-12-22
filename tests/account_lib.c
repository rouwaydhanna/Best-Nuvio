// Do the account's library and watched items reach the catalog?
//
// THIS TEST EXISTS BECAUSE THE DEFECT WAS SILENT. `pullSoRead` in sync.c
// called `sync_pull_library` and `sync_pull_watched_items`, counted the rows and
// freed the body. There was no error, no failure log: the account answered, the
// settings summary said "12 in the list" and the Library screen stayed empty
// with the "LOCAL" badge. It was @Haylefal's issue on LG webOS 4.
//
// DOES NOT NEED NETWORK. The bodies below are transcribed from the contract in
// section 1.5 of PLANO-CONTA-SYNC.md, checked against the web app
// (NuvioWeb-0.3.38-beta, js/core/profile/savedLibrarySyncService.js and
// watchedItemsSyncService.js) — including the variations the server produces
// in real life: empty `poster`, null `background`, `imdb_rating` as a string,
// `added_at` sometimes a number in ms, sometimes an ISO timestamp.
//
// The catalog here is a double: account_lib.c only needs six functions from it,
// and linking catalog.c would bring discovery, network and SDL along.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "account_lib.h"
#include "catalog.h"

static int failures;

static void check(const char *o_that, int got, int expected) {
  int ok = got == expected;
  printf("  %-58s %s (got %d, expected %d)\n", o_that, ok ? "ok    " : "FALHOU",
         got, expected);
  if (!ok) failures++;
}

static void checkText(const char *o_that, const char *got, const char *expected) {
  int ok = got && !strcmp(got, expected);
  printf("  %-58s %s (got \"%s\", expected \"%s\")\n", o_that,
         ok ? "ok    " : "FALHOU", got ? got : "(null)", expected);
  if (!ok) failures++;
}

// ---------------------------------------------------------------- dubl do catalogo

#define FAKE_MAX 32
static CatItem cat[FAKE_MAX];
static int catN;

// i18n() RETURNING THE KEY, on purpose: this test checks the PORTUGUESE that
// contalib composes ("Programa de TV · Drama"), and a double that translated
// would change what is being verified. What the double proves, together with
// the code, is that the composition GOES THROUGH translation — if someone
// removes the call, the app goes back to mixing languages on the home (#23) and
// this file doesn't even blink. That's why the assertion that matters is in
// i18n.sh, which sweeps the keys; here it only must not break the link.
const char *i18n(const char *s) { return s; }

// saved.c's answer: titles unsaved on this TV (id, epoch ms).
static const char *goneId = ""; static long long goneMs;
long long saved_removed_ms(const char *id) { return !strcmp(id, goneId) ? goneMs : 0; }
int cat_n(void) { return catN; }

const CatItem *cat_item(int i) {
  // The real one wraps the index (`itens[((i % n) + n) % n]`) instead of
  // returning NULL. Copied on purpose: account_lib_reconcile depends on this
  // behavior to check the mark without overrunning the vector.
  if (catN < 1) return 0;
  return &cat[((i % catN) + catN) % catN];
}

static int sameTitle(const char *a, const char *b) {
  while (*a && *b && *a != ':' && *b != ':') { if (*a != *b) return 0; a++; b++; }
  return (!*a || *a == ':') && (!*b || *b == ':');
}

int cat_index_by_imdb(const char *imdb) {
  int i;
  if (!imdb || !imdb[0]) return -1;
  for (i = 0; i < catN; i++)
    if (cat[i].imdb[0] && sameTitle(cat[i].imdb, imdb)) return i;
  return -1;
}

void cat_set_in_list(int i, int inList) {
  if (i >= 0 && i < catN) cat[i].inList = inList ? 1 : 0;
}

int cat_append_batch(const CatItem *v, int count, int *outIdx) {
  int k;
  // The real one REFUSES with an empty catalog (`if (!v || qtd < 1 || n < 1)`),
  // and that refusal is the case the reconciliation has to survive: on a
  // startup with no cache, sync finishes before any catalog exists.
  if (!v || count < 1 || catN < 1) return 0;
  if (catN + count > FAKE_MAX) count = FAKE_MAX - catN;
  for (k = 0; k < count; k++) {
    cat[catN] = v[k];
    if (outIdx) outIdx[k] = catN;
    catN++;
  }
  return count;
}

static char histId[16][24];
static char histKind[16][8];
static int  nHist;

void cat_history_set_id(const char *imdb, const char *kind, int watched) {
  if (!watched || nHist >= 16) return;
  snprintf(histId[nHist], sizeof histId[nHist], "%s", imdb ? imdb : "");
  snprintf(histKind[nHist], sizeof histKind[nHist], "%s", kind ? kind : "");
  nHist++;
}

static int histHas(const char *imdb) {
  int i;
  for (i = 0; i < nHist; i++) if (!strcmp(histId[i], imdb)) return 1;
  return 0;
}

// Seeds the catalog as discovery would: titles that came from the addons.
static void seed(const char *const *ids, int n) {
  int i;
  memset(cat, 0, sizeof cat);
  catN = 0;
  for (i = 0; i < n && i < FAKE_MAX; i++) {
    snprintf(cat[catN].imdb, sizeof cat[catN].imdb, "%s", ids[i]);
    snprintf(cat[catN].title_text, sizeof cat[catN].title_text, "titulo %s", ids[i]);
    snprintf(cat[catN].poster, sizeof cat[catN].poster, "https://addon/%s.jpg", ids[i]);
    catN++;
  }
}

static int inListOf(const char *imdb) {
  int i = cat_index_by_imdb(imdb);
  return i >= 0 ? cat[i].inList : -1;
}

// EVERY item read goes through these two. A regression test has to FAIL against
// the old code, and there account_lib_item returns NULL and cat_index_by_imdb
// returns -1 all the time: dereferencing that kills the process with signal 11,
// and a test that dies doesn't say which contract broke.
static const AccountLibItem ITEM_EMPTY;
static const CatItem CAT_EMPTY;

static const AccountLibItem *item(int i) {
  const AccountLibItem *c = account_lib_item(i);
  return c ? c : &ITEM_EMPTY;
}
static const CatItem *catOf(const char *imdb) {
  int i = cat_index_by_imdb(imdb);
  return i >= 0 ? &cat[i] : &CAT_EMPTY;
}

// ---------------------------------------------------------------- corpos

// Three items, in the shape of section 1.5. The variations are on purpose:
//   - Shawshank is already in the catalog (discovery brought it) -> only gets the mark
//   - Breaking Bad has empty poster and null background          -> fallback art
//   - Inception has ISO added_at and empty genres                 -> other date path
static const char *BIB =
  "[{\"content_id\":\"tt0111161\",\"content_type\":\"movie\","
    "\"name\":\"The Shawshank Redemption\",\"poster\":\"https://art/sr.jpg\","
    "\"poster_shape\":\"POSTER\",\"background\":\"https://art/sr-bg.jpg\","
    "\"description\":\"Dois homens presos.\",\"release_info\":\"1994\","
    "\"imdb_rating\":9.3,\"genres\":[\"Drama\",\"Crime\"],"
    "\"addon_base_url\":\"https://v3-cinemeta.strem.io\","
    "\"added_at\":1756000000000},"
   "{\"content_id\":\"tt0903747\",\"content_type\":\"series\","
    "\"name\":\"Breaking Bad\",\"poster\":\"\",\"poster_shape\":\"POSTER\","
    "\"background\":null,\"description\":\"\",\"release_info\":\"2008-2013\","
    "\"imdb_rating\":\"9.5\",\"genres\":[\"Drama\",\"Thriller\"],"
    "\"addon_base_url\":null,\"added_at\":1757000000000},"
   "{\"content_id\":\"tt1375666\",\"content_type\":\"movie\","
    "\"name\":\"Inception\",\"poster\":\"https://art/in.jpg\","
    "\"release_info\":\"2010\",\"imdb_rating\":8.8,\"genres\":[],"
    "\"added_at\":\"2026-09-01T10:00:00+00:00\"}]";

// Watched: a movie, a whole series and TWO episodes. The episodes can't become
// "watched series" — trakt.c skips the row with "episode" for the same reason,
// and without that an episode of an eight-season show would mark the whole work.
static const char *WATCHED =
  "[{\"content_id\":\"tt0111161\",\"content_type\":\"movie\","
    "\"title\":\"The Shawshank Redemption\",\"season\":null,\"episode\":null,"
    "\"watched_at\":\"2026-08-30T21:15:00+00:00\"},"
   "{\"content_id\":\"tt0903747\",\"content_type\":\"series\","
    "\"title\":\"Breaking Bad\",\"season\":1,\"episode\":1,"
    "\"watched_at\":1756100000000},"
   "{\"content_id\":\"tt0903747\",\"content_type\":\"series\","
    "\"title\":\"Breaking Bad\",\"season\":1,\"episode\":2,"
    "\"watched_at\":1756200000000},"
   "{\"content_id\":\"tt0944947\",\"content_type\":\"series\","
    "\"title\":\"Game of Thrones\",\"season\":null,\"episode\":null,"
    "\"watched_at\":1756300000000}]";

int main(void) {
  static const char *SEED[3] = { "tt0111161", "tt4154796", "tt0068646" };
  static const char *OTHER[2]   = { "tt0816692", "tt0109830" };

  printf("account library reaches the catalog:\n");
  seed(SEED, 3);
  check("the account's three rows are read", account_lib_read_library(BIB), 3);
  check("the account is recognized as a source", account_lib_has_account(), 1);
  // THIS IS THE CASE THAT FAILED. Before, the body was counted and freed; the
  // catalog kept the three discovery titles and no mark.
  check("aplicar marca e acrescenta", account_lib_apply_catalog(), 3);
  check("the catalog grew with the two that were missing", cat_n(), 5);
  check("what was already in the catalog only got the mark",
          inListOf("tt0111161"), 1);
  check("what was missing came in marked", inListOf("tt0903747"), 1);
  check("o terceiro tambem", inListOf("tt1375666"), 1);
  check("the seed that isn't in the account stays unmarked",
          inListOf("tt4154796"), 0);

  printf("\nrow fields:\n");
  checkText("nome vira titulo", item(0)->title_text, "Inception");
  checkText("tipo normalizado", item(1)->kind, "series");
  // Order by added_at DESCENDING: Inception (ISO from September/2026) in front,
  // then Breaking Bad and Shawshank. If the ISO `added_at` were read with
  // js_num, it would become the year 2026 in ms (1970) and Inception would fall
  // to the end.
  checkText("ISO in added_at sorts together with the numeric ones",
               item(2)->title_text, "The Shawshank Redemption");
  checkText("release_info vira meta", item(2)->meta, "1994");
  checkText("genres combined with the type",
               item(2)->genre_name, "Filme · Drama · Crime");
  checkText("empty genres leaves only the type", item(0)->genre_name, "Filme");
  check("imdb_rating vira porcentagem", item(2)->rating, 93);
  check("imdb_rating as a string too", item(1)->rating, 95);
  checkText("empty poster falls back to metahub medium", catOf("tt0903747")->poster,
               "https://images.metahub.space/poster/medium/tt0903747/img");
  checkText("background null tambem", catOf("tt0903747")->backdrop,
               "https://images.metahub.space/background/medium/tt0903747/img");
  checkText("the account's poster is kept", catOf("tt1375666")->poster,
               "https://art/in.jpg");

  printf("\nempty remote list is NOT a deletion (section 1.6, rule 1):\n");
  check("empty array is refused", account_lib_read_library("[]"), -1);
  check("e a lista guardada sobrevive", account_lib_n(), 3);
  check("reply that isn't an array is refused",
          account_lib_read_library("{\"code\":\"PGRST202\"}"), -1);
  check("a lista continua de pe", account_lib_n(), 3);
  check("and the source is still the account", account_lib_has_account(), 1);

  printf("\nreconciliation after discovery swaps the catalog:\n");
  check("nothing to redo with the catalog intact", (account_lib_reconcile(), cat_n()), 5);
  check("the mark stays where it was", inListOf("tt1375666"), 1);
  // cat_set_all: discovery publishes a NEW catalog and everything the
  // account added disappears. Without reconciling, the Library emptied itself
  // about 20 s after startup.
  seed(OTHER, 2);
  check("after the swap, the account left the catalog",
          cat_index_by_imdb("tt0903747"), -1);
  account_lib_reconcile();
  check("a reconciliacao repos os tres", cat_n(), 5);
  check("marcados de novo", inListOf("tt0111161"), 1);
  check("including what only existed in the account", inListOf("tt1375666"), 1);

  printf("\naccount watched items feed the history:\n");
  check("the four rows are read", account_lib_read_watched(WATCHED), 4);
  check("so as de titulo inteiro marcam", account_lib_apply_watched(), 2);
  check("o filme foi marcado", histHas("tt0111161"), 1);
  check("the series without an episode too", histHas("tt0944947"), 1);
  check("the episodes did NOT mark the whole series", histHas("tt0903747"), 0);
  check("empty watched is refused too", account_lib_read_watched("[]"), -1);
  check("e os guardados sobrevivem", account_lib_n_watched(), 4);

  printf("\nsigning out of the account erases everything:\n");
  account_lib_forget();
  check("sem itens", account_lib_n(), 0);
  check("no watched items", account_lib_n_watched(), 0);
  check("and the badge stops saying ACCOUNT again", account_lib_has_account(), 0);
  account_lib_reconcile();   // must not blow up or rewrite anything
  check("reconciling without an account doesn't touch the catalog", cat_n(), 5);

  printf("\naccount with more than the ceiling keeps the MOST RECENT (Owlphibia29):\n");
  // 205 in the counter and the just-saved title vanishing: the ACCOUNT_LIB_MAX cut
  // was made in the response order. Here the server answers from OLDEST to
  // newest (the worst case), with ACCOUNT_LIB_MAX + 40 rows and ONE repeated (two
  // overlapping pages), and the newest of all must stay.
  {
    int total = ACCOUNT_LIB_MAX + 40, i, foundNew = 0, foundOld = 0;
    size_t cap = (size_t)(total + 1) * 200u + 16u, k = 0;
    char *json = (char *)malloc(cap);
    k += (size_t)snprintf(json + k, cap - k, "[");
    for (i = 0; i < total; i++)
      k += (size_t)snprintf(json + k, cap - k,
                            "%s{\"content_id\":\"tt%07d\",\"content_type\":\"movie\","
                            "\"name\":\"T%d\",\"added_at\":%lld}",
                            i ? "," : "", 1000000 + i, i,
                            1700000000000LL + (long long)i * 1000LL);
    // The repeated one: the same older row again, even older.
    k += (size_t)snprintf(json + k, cap - k,
                          ",{\"content_id\":\"tt%07d\",\"content_type\":\"movie\","
                          "\"name\":\"T0\",\"added_at\":1}]", 1000000);
    check("guarda exatamente o teto", account_lib_read_library(json), ACCOUNT_LIB_MAX);
    for (i = 0; i < account_lib_n(); i++) {
      if (!strcmp(item(i)->id, "tt1000539")) foundNew = 1;   // o ultimo salvo
      if (!strcmp(item(i)->id, "tt1000000")) foundOld = 1;
    }
    check("o titulo salvo por ultimo esta la", foundNew, 1);
    check("the oldest is the one that left", foundOld, 0);
    checkText("and it opens the list (list order = newest first)",
                 item(0)->title_text, "T539");
    checkText("the oldest that stayed closes the list",
                 item(ACCOUNT_LIB_MAX - 1)->title_text, "T40");
    free(json);
  }
  account_lib_forget();

  printf("\n%s\n", failures ? "FALHOU" : "PASSOU");
  return failures ? 1 : 0;
}
