// AS FAIXAS DE EPISODIO SOBREVIVEM AO CATALOGO CRESCER.
//
// Episodes don't live in a per-title array: there is a single array and each title
// keeps a window (epIni, epCount) over it — the same shape as the rows, and the
// same trap. Whoever adds a title at the END doesn't change anyone's
// index, so nothing there may invalidate the others' window.
//
// Era o defeito: ensureTracks() zerava o vetor inteiro e era chamada tambem
// by cat_append and by the batch append. On the TV this erased the episodes of the
// OPEN series as soon as discovery added any title, and the
// episodes section disappeared from the detail page — the D-pad went from
// "Seasons" straight to the tabs, because a section with zero columns is
// intransponivel.
//
// WHAT THIS TEST PROVES:
//   1. adding ONE title doesn't touch the episodes of those already there;
//   2. adding a BATCH doesn't either;
//   3. the NEW title starts with zero episodes, not realloc garbage;
//   4. swapping the whole catalog (cat_set_all) INVALIDATES everything, because then the
//      indexes really changed — the opposite of the cases above.
//
//   bash tests/cateps.sh
// Besides the ranges, the TMDB EPISODE RATING test (issue #87) lives here:
// desc_tmdb_enrich_season e pura sobre JSON + CatEp, e o jeito de linka-la e
// o mesmo de tests/colfileiras.c — discovery.c INTEIRO entra por #include e
// the symbols it needs (addons, net, trakt...) become doubles below. The
// cat_* do NOT become doubles: this file exists exactly to exercise the
// verdade do catalog.c.
#include "../src/series_alias.h"
#include "../src/discovery.c"
#include "../src/progress.h"
#include <assert.h>
#include <stdio.h>
#include <unistd.h>

// --- DOUBLES: none takes part in the rule, they only make discovery.c link ---------
// (the set is the one in tests/colfileiras.c, minus the cat_* — which catalog.c already
// brings — plus the ones this test already had)
int   settings_cw_order(void)               { return 0; }   // Padrao (issue #127)
int   settings_cw_show_not_shown(void) { return 1; }
const char *data_dir(void)             { return ""; }
const char *session_user(void)        { return ""; }
int         profiles_active(void)          { return 1; }
int         profiles_needs_choose(void) { return 0; }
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
int art_fallback_episodes(const char *imdb, const char *body_text) { (void)imdb; (void)body_text; return 0; }
// Context in parts (home_state.h, 1.4.5): constant here, so nothing changes
// in the middle of the build and its end follows the usual path.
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
// Doubles for the quota choice (#126): nothing chosen on the TV, and the log of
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
// Simkl (issue #110): not linked in the row tests, like Trakt above.
int   simkl_active(void)                    { return 0; }
int   simkl_resume(CatItem *s, int m)   { (void)s; (void)m; return 0; }
int   simkl_e_a_follow(const char *id)     { (void)id; return 0; }
int   simkl_plantowatch(CatItem *s, int m) { (void)s; (void)m; return 0; }
int   settings_saved_no_simkl(void)        { return 0; }
int   trakt_decorate_batch(CatItem *s, int n) { (void)s; (void)n; return 0; }
int   trakt_list(const char *q, CatItem *s, int m) { (void)q; (void)s; (void)m; return 0; }
int   trakt_social(CatItem *s, int m)      { (void)s; (void)m; return 0; }
const char *cloud_trakt_client(void)      { return ""; }
static int addonTestActive;
int   addons_n(void)                       { return addonTestActive; }
int   addons_has_catalog(int i)           { (void)i; return 0; }
int   addons_has_meta(int i)               { return addonTestActive && i == 0; }
const char *addons_base(int i)             { (void)i; return "https://metadata.example.test"; }
int addons_build_url(int i, const char *r, char *d, size_t n) {
  (void)i; (void)r; if (n) d[0] = 0; return 0;
}
const char *addons_id_manifest(int i)     { (void)i; return ""; }
const char *addons_name(int i)            { (void)i; return "addon"; }
unsigned addons_version(void)             { return 1; }   // estatico no teste
const char *addons_base_by_id(const char *id) { (void)id; return ""; }
void  addons_manifest_read(int i, const char *body_text) { (void)i; (void)body_text; }
static int requestsMonster;
static int requestsLizzie;
char *net_download(const char *u, int t) {
  (void)t;
  if (strstr(u, "/meta/series/tt13207736.json")) {
    requestsMonster++;
    return strdup("{\"meta\":{\"id\":\"tt13207736\",\"name\":\"Monster\","
                  "\"videos\":["
                  "{\"season\":1,\"episode\":1,\"name\":\"Dahmer\",\"thumbnail\":\"dahmer.jpg\"},"
                  "{\"season\":2,\"episode\":1,\"name\":\"Menendez\",\"thumbnail\":\"menendez.jpg\"},"
                  "{\"season\":3,\"episode\":1,\"name\":\"Ed Gein\",\"thumbnail\":\"gein.jpg\"},"
                  "{\"season\":4,\"episode\":1,\"name\":\"Lizzie Borden\",\"thumbnail\":\"mother-lizzie.jpg\"}]}}");
  }
  if (strstr(u, "/meta/series/tmdb:299939.json")) {
    requestsLizzie++;
    return strdup("{\"meta\":{\"id\":\"tmdb:299939\",\"name\":\"Monstro: Lizzie Borden\","
                  "\"videos\":["
                  "{\"season\":1,\"episode\":1,\"name\":\"Banho de Sangue\",\"thumbnail\":\"lizzie-e1.jpg\"},"
                  "{\"season\":1,\"episode\":2,\"name\":\"Flor Forte\",\"thumbnail\":\"lizzie-e2.jpg\"}]}}");
  }
  if (strstr(u, "/meta/series/tmdb:777.json"))
    return strdup("{\"meta\":{\"id\":\"tmdb:777\",\"imdb_id\":\"tt0000777\",\"name\":\"Exemplo\","
                  "\"videos\":[{\"season\":1,\"episode\":1,\"name\":\"Piloto\"}]}}");
  return NULL;
}
char *net_download_with(const char *u, int t, const char *const *c) {
  (void)c; return net_download(u, t); }

// cat_append publishes the fallback together with the item. This spy lets the
// test prove both fields without depending on the network or a
// TMDB implementation: the registry itself is exercised in tests/art_fallback.c.
static int fallbackN;
static char fallbackUrls[8][512];
static char fallbackIds[8][24];
static int fallbackKinds[8];
int art_fallback_register(const char *url, const char *imdb, int poster) {
  if (fallbackN < 8) {
    snprintf(fallbackUrls[fallbackN], sizeof fallbackUrls[fallbackN], "%s", url);
    snprintf(fallbackIds[fallbackN], sizeof fallbackIds[fallbackN], "%s", imdb);
    fallbackKinds[fallbackN] = poster;
  }
  fallbackN++;
  return 1;
}

static CatItem items[3];

static void buildCatalog(void) {
  int i;
  memset(items, 0, sizeof items);
  for (i = 0; i < 3; i++) {
    snprintf(items[i].title_text, sizeof items[i].title_text, "S%d", i);
    snprintf(items[i].imdb, sizeof items[i].imdb, "tt%d", i);
    snprintf(items[i].kind, sizeof items[i].kind, "series");
  }
  cat_set_all(items, 3, NULL, 0);
}

// Three episodes with recognizable names, so the assertion is about CONTENT and
// not only the count: an array of the right size with another
// series' data would pass a test that only counted.
static void publish(int target, const char *prefix, int howmany) {
  CatEp eps[4];
  int i;
  memset(eps, 0, sizeof eps);
  for (i = 0; i < howmany; i++) {
    eps[i].season = 1;
    eps[i].episode2 = i + 1;
    snprintf(eps[i].name_str, sizeof eps[i].name_str, "%s-E%d", prefix, i + 1);
  }
  cat_set_episodes(target, eps, howmany);
}

static int hasEpisodes(int target, const char *prefix, int howmany) {
  int i;
  if (cat_n_episodes(target) != howmany) return 0;
  for (i = 0; i < howmany; i++) {
    char expected[64];
    const CatEp *e = cat_episode(target, i);
    snprintf(expected, sizeof expected, "%s-E%d", prefix, i + 1);
    if (!e || strcmp(e->name_str, expected)) return 0;
  }
  return 1;
}

int main(void) {
  CatItem new_one;
  CatItem batch[2];

  // A) ONE TITLE ADDED at the end doesn't erase the episodes of those already there.
  //    This is the case the TV showed: the open series lost the whole section
  //    when discovery brought one more title.
  buildCatalog();
  publish(0, "A", 3);
  publish(2, "C", 2);
  assert(hasEpisodes(0, "A", 3));
  memset(&new_one, 0, sizeof new_one);
  snprintf(new_one.title_text, sizeof new_one.title_text, "novo");
  { int i = cat_append(&new_one);
    assert(i == 3);
    assert(hasEpisodes(0, "A", 3));
    assert(hasEpisodes(2, "C", 2));
    // And the newcomer starts EMPTY. realloc doesn't initialize what grew: a
    // garbage epCount here would make cat_episode read outside the episodes array.
    assert(cat_n_episodes(i) == 0); }
  puts("ok  adding a title keeps the ranges and the new one starts empty");

  // B) THE SAME FOR THE BATCH, which is another code path.
  buildCatalog();
  publish(1, "B", 4);
  memset(batch, 0, sizeof batch);
  snprintf(batch[0].title_text, sizeof batch[0].title_text, "L0");
  snprintf(batch[1].title_text, sizeof batch[1].title_text, "L1");
  { int idx[2];
    assert(cat_append_batch(batch, 2, idx) == 2);
    assert(hasEpisodes(1, "B", 4));
    assert(cat_n_episodes(idx[0]) == 0 && cat_n_episodes(idx[1]) == 0); }
  puts("ok  acrescentar em lote preserva as faixas");

  // C) TWO APPENDS IN A ROW. The tail zeroed the first time must not be
  //    zeroed again over episodes published after it.
  buildCatalog();
  { int i = cat_append(&new_one);
    publish(i, "D", 2);
    assert(cat_append(&new_one) >= 0);
    assert(hasEpisodes(i, "D", 2)); }
  puts("ok  publishing after growing and growing again keeps what was published");

  // D) TROCAR O CATALOGO INTEIRO INVALIDA, e tem de invalidar: os indices
  //    start pointing to other titles. It is the exact opposite of (A), and that's
  //    why both are in the same file — whoever touches one will read the other.
  buildCatalog();
  publish(0, "A", 3);
  assert(hasEpisodes(0, "A", 3));
  cat_set_all(items, 3, NULL, 0);
  assert(cat_n_episodes(0) == 0);
  puts("ok  trocar o catalogo inteiro invalida as faixas");

  // E) ART APPEND: the single-item path must register poster and backdrop
  // exactly like the batch and the full publish. Repeating the same item is
  // allowed by the catalog, but must reuse the same registry key (the
  // key dedup is covered by the art test); here we make sure that
  // there is no single-item path that simply forgets the art.
  buildCatalog();
  { CatItem art_img;
    int before;
    memset(&art_img, 0, sizeof art_img);
    snprintf(art_img.imdb, sizeof art_img.imdb, "tt9000001");
    snprintf(art_img.poster, sizeof art_img.poster, "https://addon/poster/one.jpg");
    snprintf(art_img.backdrop, sizeof art_img.backdrop, "https://addon/background/one.jpg");
    fallbackN = 0;
    assert(cat_append(&art_img) == 3);
    assert(fallbackN == 2);
    assert(!strcmp(fallbackUrls[0], art_img.poster) && !strcmp(fallbackIds[0], art_img.imdb) && fallbackKinds[0] == 1);
    assert(!strcmp(fallbackUrls[1], art_img.backdrop) && !strcmp(fallbackIds[1], art_img.imdb) && fallbackKinds[1] == 0);
    before = fallbackN;
    assert(cat_append(&art_img) == 4);
    assert(fallbackN == before + 2);
  }
  puts("ok  append unitario registra poster/fundo em novo e repetido item");

  // F) TMDB LOCALIZADO POR EPISODIO. Casa numero e temporada, substitui
  //    translated name/overview without erasing missing fields, and respects the
  //    ajustes independentes de texto e notas.
  { CatEp eps2[4];
    const char *json =
      "{\"episodes\":["
      "{\"episode_number\":1,\"crew\":[{\"name\":\"Pessoa\"}],\"name\":\"O início\",\"overview\":\"Sinopse em português\",\"still_path\":\"/lizzie-e1.jpg\",\"vote_average\":8.3},"
      "{\"episode_number\":2,\"name\":\"\",\"overview\":\"\"},"
      "{\"episode_number\":3,\"name\":\"O final\",\"vote_average\":7.0}]}";
    memset(eps2, 0, sizeof eps2);
    eps2[0].season = 1; eps2[0].episode2 = 1;
    eps2[1].season = 1; eps2[1].episode2 = 2;
    eps2[2].season = 1; eps2[2].episode2 = 3;
    eps2[3].season = 2; eps2[3].episode2 = 1;
    snprintf(eps2[1].name_str, sizeof eps2[1].name_str, "Original");
    snprintf(eps2[1].synopsis, sizeof eps2[1].synopsis, "Resumo original");
    assert(desc_tmdb_enrich_season(json, eps2, 4, 1, 1, 1) == 2);
    assert(!strcmp(eps2[0].name_str, "O início"));
    assert(!strcmp(eps2[0].synopsis, "Sinopse em português"));
    assert(!strcmp(eps2[0].thumb, "https://image.tmdb.org/t/p/w780/lizzie-e1.jpg"));
    assert(eps2[0].rating == 83);          // 8.3 x10
    assert(!strcmp(eps2[1].name_str, "Original"));
    assert(!strcmp(eps2[1].synopsis, "Resumo original"));
    assert(eps2[1].rating == 0);
    assert(!strcmp(eps2[2].name_str, "O final"));
    assert(eps2[2].rating == 70);
    assert(eps2[3].rating == 0 && !eps2[3].name_str[0]);
    // Asking for the wrong season doesn't touch the episodes.
    memset(eps2, 0, sizeof eps2);
    eps2[0].season = 1; eps2[0].episode2 = 1;
    assert(desc_tmdb_enrich_season(json, eps2, 1, 2, 1, 1) == 0);
    assert(eps2[0].rating == 0 && !eps2[0].name_str[0]);
    assert(desc_tmdb_enrich_season(json, eps2, 1, 1, 0, 1) == 1);
    assert(eps2[0].rating == 83 && !eps2[0].name_str[0]); }
  puts("ok  TMDB complements localized episodes without swapping other fields");

  // The running time of each episode, for its card (Roro, 2026-12-30).
  { CatEp e[4];
    memset(e, 0, sizeof e);
    for (int i = 0; i < 4; i++) { e[i].season = 1; e[i].episode2 = i + 1; }
    const char *json = "{\"episodes\":[{\"episode_number\":1,\"runtime\":59},"
      "{\"episode_number\":2,\"runtime\":125},{\"episode_number\":3,\"runtime\":null},"
      "{\"episode_number\":4,\"runtime\":0}]}";
    assert(desc_tmdb_enrich_season(json, e, 4, 1, 1, 1) == 2);
    assert(!strcmp(e[0].duration, "59 min") && !strcmp(e[1].duration, "2h 5min"));
    assert(cat_minutes(e[0].duration) == 59 && cat_minutes(e[1].duration) == 125);
    assert(!e[2].duration[0] && !e[3].duration[0]);
    assert(desc_tmdb_enrich_season(json, e, 4, 1, 1, 1) == 0); }
  puts("ok  each episode says how long it runs");

  // F2) THE DAY AN EPISODE AIRED (air_date.h). Cinemeta stamps American evenings with the
  //     day after; Harry Potter S1E1 (December 25) said December 26 (Roro, 2026-12-25).
  { static const struct { const char *released; int american; const char *day; } days[] = {
      { "2026-12-26T04:00:00.000Z", 1, "2026-12-25" },   // Harry Potter S1E1
      { "2022-08-22T05:00:00.000Z", 1, "2022-08-21" },   // House of the Dragon S1E1
      { "2026-01-01T06:00:00.000Z", 1, "2025-12-31" },   // over the end of a year
      { "2025-04-13T21:00:00.000Z", 1, "2025-04-13" },   // The Last of Us S2E1
      { "2025-12-24T10:00:00.000Z", 1, "2025-12-24" },   // Fallout S2E2
      { "2026-12-25T00:00:00.000Z", 1, "2026-12-25" },
      { "2025-06-27T17:00:00.000Z", 0, "2025-06-27" },   // Squid Game S3E1
      { "2026-12-26T04:00:00.000Z", 0, "2026-12-26" },   // not American: as it comes
      { "2026-12-26", 1, "2026-12-26" }, { "", 1, "" } };
    char day[12];
    for (size_t i = 0; i < sizeof days / sizeof *days; i++) {
      air_day(days[i].released, days[i].american, day);
      assert(!strcmp(day, days[i].day));
    }
    // Out from the morning of the 25th on, and an untouched stamp keeps its hour.
    assert(air_ms("2026-12-26T04:00:00.000Z", 1) == js_ms_iso("2026-12-25T08:00:00Z"));
    assert(air_ms("2026-12-26T04:00:00.000Z", 0) == js_ms_iso("2026-12-26T04:00:00Z"));

    CatItem hp;
    const char *body = "{\"meta\":{\"id\":\"tt13918446\",\"country\":\"United States, United Kingdom\","
      "\"released\":\"2026-12-25T00:00:00.000Z\",\"videos\":["
      "{\"season\":1,\"episode\":1,\"name\":\"The Boy Who Lived\",\"released\":\"2026-12-26T04:00:00.000Z\"},"
      "{\"season\":1,\"episode\":3,\"name\":\"Three\",\"released\":\"2027-01-04T04:00:00.000Z\"}]}}";
    memset(&hp, 0, sizeof hp);
    snprintf(hp.imdb, sizeof hp.imdb, "tt13918446"); snprintf(hp.kind, sizeof hp.kind, "series");
    int at = cat_append(&hp);
    assert(at >= 0 && publishEpisodes(body, at, "Harry Potter", 0) == 2);
    assert(!strcmp(cat_episode(at, 0)->data, "25 December 2026"));
    assert(!strcmp(cat_episode(at, 1)->data, "3 January 2027"));

    // TMDB's exact day settles one day, fills an empty date, and leaves another episode's.
    CatEp e[3];
    memset(e, 0, sizeof e);
    for (int i = 0; i < 3; i++) { e[i].season = 2; e[i].episode2 = i + 1; }
    desc_data_long("2025-01-16", e[0].data, sizeof e[0].data);
    desc_data_long("2025-01-24", e[2].data, sizeof e[2].data);
    assert(desc_tmdb_enrich_season("{\"episodes\":[{\"episode_number\":1,\"air_date\":\"2025-01-17\"},"
      "{\"episode_number\":2,\"air_date\":\"2025-01-24\"},{\"episode_number\":3,\"air_date\":\"2019-03-01\"}]}",
      e, 3, 2, 1, 1) == 2);
    assert(!strcmp(e[0].data, "17 January 2025") && !strcmp(e[1].data, "24 January 2025") &&
           !strcmp(e[2].data, "24 January 2025")); }
  puts("ok  episodes carry the day they aired, not the day after");

  // G) The account's addon can offer translated names without a TMDB key.
  //    Cinemeta's list still rules the episode coverage; the
  //    complemento so troca os pares encontrados e preserva texto ausente.
  { CatEp eps2[3] = {0};
    const char *json = "{\"videos\":["
      "{\"season\":1,\"episode\":1,\"name\":\"Piloto\",\"overview\":\"Apresentação da série\"},"
      "{\"season\":1,\"episode\":2,\"name\":\"\"},"
      "{\"season\":2,\"episode\":1,\"name\":\"Outra temporada\"}]}";
    eps2[0].season = 1; eps2[0].episode2 = 1;
    eps2[1].season = 1; eps2[1].episode2 = 2;
    eps2[2].season = 3; eps2[2].episode2 = 1;
    snprintf(eps2[0].name_str, sizeof eps2[0].name_str, "Pilot");
    snprintf(eps2[1].name_str, sizeof eps2[1].name_str, "Second episode");
    assert(desc_addon_enrich_episodes(json, eps2, 3) == 1);
    assert(!strcmp(eps2[0].name_str, "Piloto"));
    assert(!strcmp(eps2[0].synopsis, "Apresentação da série"));
    assert(!strcmp(eps2[1].name_str, "Second episode"));
    assert(!eps2[2].name_str[0]); }
  puts("ok  addon fills in names without a TMDB key or losing episodes");

  // H) Each arc is its own series with season 1 and its own thumbs.
  // The anthology ID stays only to find the video sources.
  { CatItem arcs[4] = {0};
    const char *names[] = {
      "Monstro: A História de Jeffrey Dahmer",
      "Monstros: Irmãos Menendez: Assassinos dos Pais",
      "Monstro: A História de Ed Gein",
      "Monstro: A História de Lizzie Borden"
    };
    for (int i = 0; i < 4; i++) {
      snprintf(arcs[i].title_text, sizeof arcs[i].title_text, "%s", names[i]);
      snprintf(arcs[i].imdb, sizeof arcs[i].imdb, "tmdb:%d", i == 3 ? 299939 : 100 + i);
      snprintf(arcs[i].kind, sizeof arcs[i].kind, "series");
      assert(series_alias_apply(&arcs[i]));
      assert(arcs[i].seasonSource == i + 1);
      assert(!strcmp(cat_id_source(&arcs[i]), "tt13207736"));
      assert(strncmp(arcs[i].imdb, "tmdb:", 5) == 0);
    }
    cat_set_all(arcs, 4, NULL, 0);
    for (int i = 0; i < 4; i++) {
      addonTestActive = i == 3;
      assert(series_alias_monster_card_season(cat_item(i)) == i + 1);
      epItem = i; epTemp = i + 1; threadEpLive = 1;
      fetchEps(NULL);
      if (i == 3) assert(requestsLizzie > 0);
      assert(cat_n_episodes(i) == (i == 3 ? 2 : 1));
      assert(cat_item(i)->nSeasons == 1 && cat_item(i)->seasons[0] == 1);
      assert(cat_item(i)->seasonSource == i + 1);
      assert(!strcmp(cat_item(i)->imdb, arcs[i].imdb));
      assert(cat_episode(i, 0)->season == 1);
      assert(!strcmp(cat_episode(i, 0)->thumb,
                     i == 0 ? "dahmer.jpg" : i == 1 ? "menendez.jpg" :
                     i == 2 ? "gein.jpg" : "lizzie-e1.jpg"));
    }
    addonTestActive = 0;
    assert(requestsMonster == 1);
    CatItem doc = {0};
    snprintf(doc.title_text, sizeof doc.title_text, "Ed Gein: Original Psycho");
    snprintf(doc.kind, sizeof doc.kind, "series");
    assert(!series_alias_apply(&doc));
  }
  puts("ok  Monster arcs show one season and each series' thumbs");

  // I) An add-on's own ID keeps the whole prefix in the /meta URL.
  // Cutting at the first ':' made the episode search die before the network.
  { CatItem own = {0};
    addonTestActive = 1;
    snprintf(own.title_text, sizeof own.title_text, "Exemplo");
    snprintf(own.imdb, sizeof own.imdb, "tmdb:777");
    snprintf(own.kind, sizeof own.kind, "series");
    cat_set_all(&own, 1, NULL, 0);
    epItem = 0; epTemp = 1; threadEpLive = 1;
    fetchEps(NULL);
    assert(cat_n_episodes(0) == 1);
    assert(!strcmp(cat_episode(0, 0)->name_str, "Piloto"));
    assert(!strcmp(cat_item(0)->imdb, "tmdb:777"));
    assert(!strcmp(cat_id_source(cat_item(0)), "tt0000777"));
    addonTestActive = 0;
  }
  puts("ok  series with its own ID gets episodes from the addon's meta");

  // WHERE TO WATCH is one country's answer, and only that one's.
  {
    static const char *body = "{\"id\":1,\"results\":{"
      "\"BR\":{\"link\":\"x\",\"flatrate\":[{\"provider_name\":\"Globoplay\",\"logo_path\":\"/g.jpg\"}]},"
      "\"NO\":{\"rent\":[{\"provider_name\":\"Shop\",\"logo_path\":\"/s.jpg\"}]},"
      "\"SE\":{\"flatrate\":[{\"provider_name\":\"Netflix\",\"logo_path\":\"/n.jpg\"}],\"buy\":[{\"provider_name\":\"Store\"}]}}}";
    CatItem w;
    memset(&w, 0, sizeof w);
    providersOf(&w, body, "SE");
    assert(!strcmp(w.provName, "Netflix") && strstr(w.provLogo, "/n.jpg") && !w.rentName[0] && !strcmp(w.compName, "Store"));
    providersOf(&w, body, "NO");        // the country was changed: nothing of Sweden's stays
    assert(!w.provName[0] && !w.provLogo[0] && !strcmp(w.rentName, "Shop") && !w.compName[0]);
    providersOf(&w, body, "FI");
    assert(!w.provName[0] && !w.rentName[0]);
    snprintf(w.provName, sizeof w.provName, "watched");   // the friends' row keeps its word
    providersOf(&w, body, "FI");
    assert(!strcmp(w.provName, "watched"));
  }
  puts("ok  where to watch is the chosen country's");

  puts("cateps: tudo ok");
  return 0;
}
