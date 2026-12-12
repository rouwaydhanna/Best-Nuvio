// ANIME DETAIL: UNCERTAIN TYPE DOESN'T BECOME A MOVIE (Mizikashi1's report,
// v1.4.2).
//
// Log 2043 (LG, v1.4.2) showed, on opening Mushoku Tensei (tt13293588):
//   [desc] Mushoku Tensei: Jobless Reincarnation: 3 atores, dir='Miklós Jancsó', 0 temporadas
// The item came from an AIOMetadata catalog with `type: "anime"`; fetchEps did
// `ehMovie = tipo != "series"` and asked Cinemeta for /meta/movie/tt13293588,
// which answers with ANOTHER title ("My Way Home", 1965, dir. Miklos Jancso,
// 3 actors, 0 videos). The /meta cache key was only the id, so the following
// opening, already as a series, read the movie's body ("meta do cache",
// 0 episodes).
//
// WHAT THIS TEST PROVES (fixtures reduced from Cinemeta's real responses):
//   1. a catalog "anime" item whose meta says "series" enters as a series;
//   2. an "anime" item without its own `type`: fetchEps asks /meta/series
//      first, publishes episodes and writes type "series" on the item, without
//      the director of the same-named movie, and zeroes a TMDB id with no
//      proven type;
//   3. the /meta cache separates movie from series of the same id;
//   4. a real movie stays a single request, /meta/movie;
//   5. a non-IMDb id (kitsu:) doesn't go to Cinemeta.
//
//   bash tests/detalheanime.sh
#include "../src/discovery.c"
#include "../src/progress.h"
#include <assert.h>
#include <stdio.h>
#include <unistd.h>

// --- DOUBLES: none takes part in the rule, they only make discovery.c link ---
// (the set is that of tests/colfileiras.c, minus the cat_* — which catalog.c
// already brings — and plus the ones this test already had)
int         settings_lang_english(void) { return 0; }
int   settings_cw_order(void)               { return 0; }   // Padrao (issue #127)
int   settings_cw_show_not_shown(void) { return 1; }
const char *i18n(const char *s)         { return s; }
const char *data_dir(void)             { return ""; }
const char *session_user(void)        { return ""; }
int         profiles_active(void)          { return 1; }
unsigned home_state_gen(void) { return 1; }
int home_state_context_valid(void) { return 0; }
int home_state_has_row(const char *key2) { (void)key2; return 0; }
int home_state_order_row(const char *key2) { (void)key2; return -1; }
int home_state_save_if_gen(const CatRow *f, int n, unsigned g) {
  (void)f; (void)n; return g == 1;
}
int home_state_identity_gen(unsigned g, char *d, unsigned z, int *p) {
  if (g != 1) return 0;
  if (d && z) d[0] = 0;
  if (p) *p = 1;
  return 1;
}
// Context in parts (home_state.h, 1.4.5): constant here, so nothing changes
// mid-assembly and its end follows the usual path.
void home_state_context(HomeContext *c) { *c = (HomeContext){0}; c->profile = 1; }
int home_state_changes(const HomeContext *a, const HomeContext *b) { (void)a; (void)b; return 0; }
const char *home_state_changes_text(int m, char *b, unsigned t) { (void)m; if (b && t) b[0] = 0; return b; }
int prog_read(ProgLog *out2, int max) { (void)out2; (void)max; return 0; }
int prog_write_local(const char *imdb, int t, int e, double p, double d) {
  (void)imdb; (void)t; (void)e; (void)p; (void)d; return 0;
}

void  SDL_Delay(Uint32 ms)                 { usleep(ms * 1000); }
int   settings_cw_source(void)               { return 0; }
int   settings_tmdb_on(void)            { return 1; }
int   settings_tmdb_basic(void)            { return 0; }
int   settings_tmdb_art(void)              { return 0; }
int   settings_tmdb_cast(void)            { return 0; }
int   settings_tmdb_cw(void)                { return 0; }
const char *settings_tmdb_lang(void)      { return "pt-BR"; }
const char *settings_tmdb_key(void)       { return ""; }
void  row_write_log(void)            { }
int   row_prune_catalogs(const char *const *ids, const char *const *bases, int n,
                          int profileDaList) {
  (void)ids; (void)bases; (void)n; (void)profileDaList; return 0; }
int   row_addon_new(const char *id, const char *base) { (void)id; (void)base; return 0; }
int   addons_profile_da_list(void)         { return 0; }
int   addons_active(int i)                  { (void)i; return 1; }
int   row_limit(void)                     { return 16; }
int   row_hidden(const char *c)            { (void)c; return 0; }
int   row_on_local(const char *c)       { (void)c; return 0; }
// Quota-choice doubles (#126): nothing chosen on the TV, and the registry of
// catalogs outside the quota doesn't matter to this test.
int row_chosen(const char *c) { (void)c; return -1; }
void row_register_if_fits(const char *c, const char *t, const char *a,
                             const char *tp) { (void)c; (void)t; (void)a; (void)tp; }
void  row_register(const char *c, const char *t, const char *a,
                    const char *tp, int items) {
  (void)c; (void)t; (void)a; (void)tp; (void)items;
}
int   row_has_order(void)                  { return 0; }
int   row_merge(const char *const *c, int n, int *s, int m) {
  int i; (void)c; for (i = 0; i < n && i < m; i++) s[i] = i; return i;
}
void  milestone(const char *n)                 { (void)n; }
void  prog_key(char *d, unsigned n, const char *c, int t, int e) {
  (void)c; (void)t; (void)e; if (n) d[0] = 0;
}
// prog_content_id: the real one, from src/pure.c.
int   prog_by_key(const char *c, ProgLog *s) { (void)c; (void)s; return 0; }
// "Tirar de Continuar assistindo" (desc_remove_resume, tests/cwremover.sh).
void  prog_remove(const char *c)          { (void)c; }
void  prog_mark_removed(const char *i)  { (void)i; }
int   prog_removed_wins(const char *i, long long ms) { (void)i; (void)ms; return 0; }
int   trakt_resume(CatItem *s, int m)   { (void)s; (void)m; return 0; }
// Simkl (issue #110): no link in the row tests, like Trakt above.
int   simkl_active(void)                    { return 0; }
int   simkl_resume(CatItem *s, int m)   { (void)s; (void)m; return 0; }
int   simkl_e_a_follow(const char *id)     { (void)id; return 0; }
int   simkl_plantowatch(CatItem *s, int m) { (void)s; (void)m; return 0; }
int   settings_saved_no_simkl(void)        { return 0; }
int   trakt_decorate_batch(CatItem *s, int n) { (void)s; (void)n; return 0; }
int   trakt_list(const char *q, CatItem *s, int m) { (void)q; (void)s; (void)m; return 0; }
int   trakt_social(CatItem *s, int m)      { (void)s; (void)m; return 0; }
const char *cloud_trakt_client(void)      { return ""; }
int   addons_n(void)                       { return 0; }
int   addons_has_catalog(int i)           { (void)i; return 0; }
const char *addons_base(int i)             { (void)i; return ""; }
const char *addons_id_manifest(int i)     { (void)i; return ""; }
const char *addons_name(int i)            { (void)i; return "addon"; }
unsigned addons_version(void)             { return 1; }   // estatico no teste
const char *addons_base_by_id(const char *id) { (void)id; return ""; }
void  addons_manifest_read(int i, const char *body_text) { (void)i; (void)body_text; }

// --- REDE FALSA: respostas do Cinemeta, reduzidas --------------------------
static const char *META_MOVIE_WRONG =
  "{\"meta\":{\"id\":\"tt13293588\",\"type\":\"movie\",\"name\":\"My Way Home\","
  "\"director\":[\"Mikl\xc3\xb3s Jancs\xc3\xb3\"],"
  "\"cast\":[\"Andr\xc3\xa1s Koz\xc3\xa1k\",\"Sergey Nikonenko\",\"B\xc3\xa9la Barsi\"],"
  "\"moviedb_id\":94664,\"videos\":[]}}";
static const char *META_SERIES =
  "{\"meta\":{\"id\":\"tt13293588\",\"type\":\"series\","
  "\"name\":\"Mushoku Tensei: Jobless Reincarnation\",\"director\":[],"
  "\"cast\":[\"Yumi Uchiyama\",\"Tomokazu Sugita\",\"Ai Kayano\"],"
  "\"moviedb_id\":94664,\"videos\":["
  "{\"id\":\"tt13293588:1:1\",\"season\":1,\"episode\":1,\"name\":\"Jobless Reincarnation\"},"
  "{\"id\":\"tt13293588:1:2\",\"season\":1,\"episode\":2,\"name\":\"Getting Ahead of Myself\"},"
  "{\"id\":\"tt13293588:2:1\",\"season\":2,\"episode\":1,\"name\":\"The Brokenhearted Mage\"}]}}";
static const char *META_MOVIE_OK =
  "{\"meta\":{\"id\":\"tt0111161\",\"type\":\"movie\",\"name\":\"The Shawshank Redemption\","
  "\"director\":[\"Frank Darabont\"],\"cast\":[\"Tim Robbins\"],\"videos\":[]}}";

static char requests[16][600];
static int nRequests;

char *net_download(const char *u, int t) {
  (void)t;
  if (nRequests < 16) snprintf(requests[nRequests], sizeof requests[0], "%s", u);
  nRequests++;
  if (strstr(u, "cinemeta")) {
    if (strstr(u, "/meta/movie/tt13293588.json"))  return strdup(META_MOVIE_WRONG);
    if (strstr(u, "/meta/series/tt13293588.json")) return strdup(META_SERIES);
    if (strstr(u, "/meta/movie/tt0111161.json"))   return strdup(META_MOVIE_OK);
  }
  return NULL;   // TMDB, addons: fora do teste
}
char *net_download_with(const char *u, int t, const char *const *c) {
  (void)c; return net_download(u, t); }
int art_fallback_register(const char *url, const char *imdb, int poster) {
  (void)url; (void)imdb; (void)poster; return 1; }

static int asked(const char *span) {
  int i;
  for (i = 0; i < nRequests && i < 16; i++) if (strstr(requests[i], span)) return 1;
  return 0;
}
int art_fallback_episodes(const char *imdb, const char *body_text) { (void)imdb; (void)body_text; return 0; }

static void clearCacheMeta(void) {
  int i;
  for (i = 0; i < META_CACHE_N; i++) { free(metaCache[i].body_text); metaCache[i].body_text = NULL; }
}

static void catalogWith(const char *imdb, const char *kind, const char *title_text) {
  CatItem it;
  memset(&it, 0, sizeof it);
  snprintf(it.imdb, sizeof it.imdb, "%s", imdb);
  snprintf(it.kind, sizeof it.kind, "%s", kind);
  snprintf(it.title_text, sizeof it.title_text, "%s", title_text);
  // Any tmdb, like that of a catalog that brought it with the wrong type.
  it.tmdb = 94664;
  cat_set_all(&it, 1, NULL, 0);
}

static void open_(void) {
  nRequests = 0;
  epItem = 0;
  threadEpLive = 1;
  fetchEps(NULL);
}

int main(void) {
  // 1) ofMeta: the item's `type` beats the catalog's "anime"; the "type" in
  //    trailers[] (nested, and comes BEFORE) doesn't count.
  { const char *js =
      "{\"trailers\":[{\"source\":\"x\",\"type\":\"Trailer\"}],"
      "\"id\":\"tt13293588\",\"type\":\"series\",\"name\":\"Mushoku Tensei\","
      "\"poster\":\"https://p/x.jpg\"}";
    CatItem d;
    assert(ofMeta(js, js + strlen(js), "anime", &d));
    assert(!strcmp(d.kind, "series"));
    const char *js2 =
      "{\"id\":\"tt13293588\",\"name\":\"Mushoku Tensei\",\"poster\":\"https://p/x.jpg\"}";
    assert(ofMeta(js2, js2 + strlen(js2), "anime", &d));
    assert(!strcmp(d.kind, "anime"));   // without proof, doesn't invent
    const char *js3 =
      "{\"id\":\"tt1\",\"type\":\"other\",\"name\":\"X\",\"poster\":\"https://p/x.jpg\"}";
    assert(ofMeta(js3, js3 + strlen(js3), "movie", &d));
    assert(!strcmp(d.kind, "movie")); }
  puts("ok  tipo do item (movie/series) vence o do catalogo; o resto fica");

  // 2) "anime" item without its own type: asks as a series, publishes episodes,
  //    writes "series", doesn't bring the same-named movie's director.
  clearCacheMeta();
  catalogWith("tt13293588", "anime", "Mushoku Tensei: Jobless Reincarnation");
  open_();
  assert(asked("/meta/series/tt13293588.json"));
  assert(!asked("/meta/movie/tt13293588.json"));
  { const CatItem *ci = cat_item(0);
    assert(ci);
    assert(!strcmp(ci->kind, "series"));
    assert(ci->direction[0] == 0);
    assert(ci->nSeasons == 2);
    assert(ci->tmdb == 0);           // 94664 without a proven type doesn't stay
    assert(cat_n_episodes(0) == 3); }
  puts("ok  anime becomes a series through /meta: 3 episodes, 2 seasons, no Jancso");

  // 3) Cache by type: the movie's body stored for the same id does NOT serve the
  //    series. Simulates the log's sequence: opened as a movie, then as a series.
  clearCacheMeta();
  catalogWith("tt13293588", "movie", "Mushoku Tensei: Jobless Reincarnation");
  open_();
  assert(asked("/meta/movie/tt13293588.json"));
  catalogWith("tt13293588", "series", "Mushoku Tensei: Jobless Reincarnation");
  open_();
  assert(asked("/meta/series/tt13293588.json"));   // didn't read the movie's
  assert(cat_n_episodes(0) == 3);
  assert(cat_item(0)->direction[0] == 0);
  puts("ok  cache do /meta separa filme e serie do mesmo id");

  // 4) A real movie: one request, /meta/movie, type intact.
  clearCacheMeta();
  catalogWith("tt0111161", "movie", "The Shawshank Redemption");
  open_();
  assert(nRequests >= 1 && strstr(requests[0], "/meta/movie/tt0111161.json"));
  assert(!asked("/meta/series/"));
  assert(!strcmp(cat_item(0)->kind, "movie"));
  assert(!strcmp(cat_item(0)->direction, "Frank Darabont"));
  puts("ok  filme continua um pedido so a /meta/movie");

  // 5) A non-IMDb id doesn't go to Cinemeta (nor does it become the "kitsu" key).
  clearCacheMeta();
  catalogWith("kitsu:41370", "anime", "Mushoku Tensei");
  open_();
  assert(!asked("cinemeta"));
  assert(threadEpLive == 0);
  puts("ok  kitsu id: doesn't ask Cinemeta for /meta");

  // 6) As puras.
  { const char *t[2];
    assert(desc_meta_kinds("series", t) == 1 && !strcmp(t[0], "series"));
    assert(desc_meta_kinds("movie", t) == 1 && !strcmp(t[0], "movie"));
    assert(desc_meta_kinds("anime", t) == 2 && !strcmp(t[0], "series") && !strcmp(t[1], "movie"));
    assert(desc_meta_kinds("", t) == 2);
    assert(desc_meta_has_seasons(META_SERIES));
    assert(!desc_meta_has_seasons(META_MOVIE_WRONG)); }
  puts("detalheanime: tudo ok");
  return 0;
}
