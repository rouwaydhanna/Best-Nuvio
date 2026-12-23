// ROW WINDOWS POINTING TO ITEMS FROM ANOTHER BLOCK.
//
// Measured on the owner's LG C9 (A/B against master 226af57): with Codex's
// work the "Amigos assistindo" row showed "The Martian" and "Project Hail
// Mary" with no name and no action, and "Continuar assistindo" showed Fallout/Widow's
// Bay instead of Imperfect Women/Adolescence. Titles from the PACKAGE CATALOG in the
// windows (ini, n) of the synthetic rows.
//
// The log sequence (codex-run.log): the package is on screen (cat_n() > 0, so
// build() does NOT publish in parts); the homeestado signature changes in the middle of
// the assembly (profile/collections/catordem arriving), the end of build() discards the
// batch WITHOUT publishing — but rowsBuilt already had that batch's windows; the sync
// delivers the collections and calls desc_rebuild_rows(), which republishes
// rowsBuilt (windows of the discarded batch) on top of the block that is on screen
// (the package's). Result: "continue_watching" ini=0 n=2 points to the first two
// titles of the package. The social row was removed from the Home.
//
// The catalog here is a faithful FAKE: it keeps the published block and cuts the windows
// like catalog.c (cat_set_all / cat_republish_rows), and
// cat_copy_row copies from the published block. The test checks, row by
// row, that each item came from whoever produced that row.
#include <assert.h>
#include <unistd.h>
// Stubs for the Continue watching removal (fix/cw-remover): this test does not
// exercise the removal, and the catalog here is fake.
void prog_remove(const char *key2) { (void)key2; }
void prog_mark_removed(const char *imdb) { (void)imdb; }
int  prog_removed_wins(const char *imdb, long long instantMs) { (void)imdb; (void)instantMs; return 0; }
int  cat_remove_resume(const char *imdb) { (void)imdb; return 0; }
int art_fallback_episodes(const char *imdb, const char *body_text) { (void)imdb; (void)body_text; return 0; }

#include "../src/discovery.c"

#define BASE "https://addon.example/abc"
#define AID  "app.addon.demo"

static const char *MANIFEST =
  "{\"id\":\"" AID "\",\"name\":\"Addon\",\"resources\":[\"catalog\"],\"catalogs\":["
  "{\"type\":\"movie\",\"id\":\"cat_a\",\"name\":\"Cat A\",\"extraSupported\":[\"search\"]},"
  "{\"type\":\"movie\",\"id\":\"cat_b\",\"name\":\"Cat B\"}]}";

int   addons_n(void)                   { return 1; }
static int hasCatalog = 1;
int   addons_has_catalog(int i)       { (void)i; return hasCatalog; }
int   addons_has_meta(int i)           { (void)i; return 1; }
static const char *baseOther;   // the addon of the quota cases
const char *addons_base(int i)         { (void)i; return baseOther ? baseOther : BASE; }
const char *addons_id_manifest(int i) { (void)i; return ""; }
const char *addons_name(int i)         { (void)i; return "addon"; }
unsigned addons_version(void)           { return 1; }
int profiles_active(void)                 { return 1; }
int profiles_needs_choose(void)      { return 0; }
const char *addons_base_by_id(const char *id) { return id && !strcmp(id, AID) ? BASE : ""; }
void addons_manifest_read(int i, const char *c) { (void)i; (void)c; }

// ------------------------------------------------------------ the homeestado
// Faithful in what matters: the generation changes when the context changes, and the snapshot
// only holds after being saved in the current generation.
static volatile unsigned genState = 1;
static int snapshotValid;
static char snapKeys[CAT_ROW_MAX][192];
static int nSnap;
unsigned home_state_gen(void) { return genState; }
int home_state_context_valid(void) { return snapshotValid; }
int home_state_order_row(const char *c) {
  int i;
  if (!snapshotValid || !c) return -1;
  for (i = 0; i < nSnap; i++) if (!strcmp(snapKeys[i], c)) return i;
  return -1;
}
int home_state_has_row(const char *c) { return home_state_order_row(c) >= 0; }
int home_state_save_if_gen(const CatRow *f, int n, unsigned g) {
  int i;
  if (g != genState) return 0;
  for (i = 0, nSnap = 0; i < n && i < CAT_ROW_MAX; i++)
    snprintf(snapKeys[nSnap++], sizeof snapKeys[0], "%s", f[i].key2);
  snapshotValid = 1;
  return 1;
}
void home_state_save(const CatRow *f, int n) { home_state_save_if_gen(f, n, genState); }
int home_state_identity_gen(unsigned g, char *d, unsigned z, int *p) {
  if (g != genState) return 0;
  if (d && z) d[0] = 0;
  if (p) *p = 1;
  return 1;
}
// SINCE 1.4.5 the assembly asks WHAT changed, and only identity/addons
// discard. What this test changes in the middle (collections/order arriving) is
// STRUCTURE: the generation goes into the collections part, and the end of build() follows
// the "publish and reassemble without network" path — which also has to keep each
// window pointing to the items of its own row.
void home_state_context(HomeContext *c) {
  *c = (HomeContext){0}; c->profile = 1; c->collections = genState; }
int home_state_changes(const HomeContext *a, const HomeContext *b) {
  return a->collections != b->collections ? HOME_STATE_CHANGED_COLLECTIONS : 0; }
const char *home_state_changes_text(int m, char *b, unsigned t) {
  if (b && t) snprintf(b, t, "%s", m ? "colecoes" : "nada"); return b; }
const char *session_user(void) { return ""; }

// ------------------------------------------------------ o catalogo publicado
static pthread_mutex_t pubLockT = PTHREAD_MUTEX_INITIALIZER;
static CatItem pub[4096];
static int nPub;
static CatRow pubRows[CAT_ROW_MAX];
static int nPubRows;

// Same cut as catalog.c: a window outside the block goes out, a window that goes past the
// end is cut. It is exactly this cut that made the old window "fit" in the
// package's block.
static void pubRows2(const CatRow *f, int q) {
  int k, v = 0;
  for (k = 0; k < q && k < CAT_ROW_MAX; k++) {
    CatRow x = f[k];
    if (x.ini < 0 || x.ini > nPub || (x.n < 1 && !x.state)) continue;
    if (x.ini + x.n > nPub) x.n = nPub - x.ini;
    pubRows[v++] = x;
  }
  nPubRows = v;
}
void cat_set_all(const CatItem *l, int q, const CatRow *f, int n) {
  pthread_mutex_lock(&pubLockT);
  if (q > (int)(sizeof pub / sizeof *pub)) q = (int)(sizeof pub / sizeof *pub);
  if (q > 0) memcpy(pub, l, sizeof(CatItem) * (size_t)q);
  nPub = q < 0 ? 0 : q;
  pubRows2(f, n);
  pthread_mutex_unlock(&pubLockT);
}
void cat_republish_rows(const CatRow *f, int n) {
  pthread_mutex_lock(&pubLockT); pubRows2(f, n); pthread_mutex_unlock(&pubLockT);
}
int cat_n(void) { return nPub; }
int cat_n_rows(void) { return nPubRows; }
const CatRow *cat_row(int r) { return (r >= 0 && r < nPubRows) ? &pubRows[r] : NULL; }
int cat_copy_row(const char *key2, CatItem *out2, int max, CatRow *meta) {
  int r, count, got = 0;
  pthread_mutex_lock(&pubLockT);
  for (r = 0; r < nPubRows; r++) {
    CatRow *f = &pubRows[r];
    if (strcmp(f->key2, key2) || f->n < 1) continue;
    count = f->n < max ? f->n : max;
    if (f->ini < 0 || f->ini + count > nPub) break;
    memcpy(out2, pub + f->ini, sizeof(CatItem) * (size_t)count);
    if (meta) *meta = *f;
    got = count;
    break;
  }
  pthread_mutex_unlock(&pubLockT);
  return got;
}
int cat_write_cache_if_identity(const char *d, const char *u, int p) { (void)d; (void)u; (void)p; return 1; }
int   cat_of_cache(void)              { return 0; }
unsigned long cat_signature(void)    { return 0; }
unsigned long cat_signature_of(const CatItem *l, int q, const CatRow *f, int n) {
  (void)l; (void)q; (void)f; (void)n; return 1; }   // sempre "mudou": publica

// ------------------------------------------------------------------ the network
// Each catalog returns 3 titles whose name starts with the catId: that is how
// the check knows where the item came from.
static volatile int requestsCatalog, catBMute;
static char searchLongExpected[1200];
static char searchLongSeriesExpected[1200];
static volatile int searchLongWhole, searchLongSeriesWhole;
// THE ULTRA MAX FROM #126: 174 declared catalogs, and one more that only answers with
// search (it cannot spend a quota slot).
#define ULTRA_N 174
static char *manifestUltra(void) {
  size_t cap = 64u + (size_t)(ULTRA_N + 1) * 96u, k = 0;
  char *b = (char *)malloc(cap);
  int i;
  k += (size_t)snprintf(b + k, cap - k, "{\"id\":\"ultramax\",\"name\":\"Ultra MAX\",\"catalogs\":[");
  k += (size_t)snprintf(b + k, cap - k,
                        "{\"type\":\"movie\",\"id\":\"busca\",\"name\":\"Busca\","
                        "\"extra\":[{\"name\":\"search\",\"isRequired\":true}]}");
  for (i = 0; i < ULTRA_N; i++)
    k += (size_t)snprintf(b + k, cap - k,
                          ",{\"type\":\"movie\",\"id\":\"u%d\",\"name\":\"U%d\"}", i, i);
  snprintf(b + k, cap - k, "]}");
  return b;
}
static volatile int bumpNoFirstCatalog = 1;
char *net_download(const char *url, int t) {
  char buf[512];
  const char *id;
  (void)t;
  if (strstr(url, "ultramax.test/manifest.json")) return manifestUltra();
  if (strstr(url, "/manifest.json")) return strdup(MANIFEST);
  if (strstr(url, "/meta/series/tt900")) {
    const char *id = strstr(url, "tt900");
    snprintf(buf, sizeof buf,
             "{\"meta\":{\"id\":\"%.6s\",\"name\":\"CW %.1s\",\"poster\":\"p.jpg\"}}",
             id, id + 5);
    return strdup(buf);
  }
  if (strstr(url, "/catalog/movie/lookup/search=do.json")) {
    searchLongWhole = !strcmp(url, searchLongExpected);
    return searchLongWhole ? strdup("{\"metas\":[{\"id\":\"tt12345\",\"type\":\"movie\",\"name\":\"Do Filme\",\"poster\":\"p.jpg\"}]}") : NULL;
  }
  if (strstr(url, "/catalog/series/lookup-tv/search=do.json")) {
    searchLongSeriesWhole = !strcmp(url, searchLongSeriesExpected);
    return searchLongSeriesWhole ? strdup("{\"metas\":[{\"id\":\"tt56789\",\"type\":\"series\",\"name\":\"Do Seriado\",\"poster\":\"p.jpg\"}]}") : NULL;
  }
  if (!strstr(url, "/catalog/")) return NULL;
  // PROFILE/CONFIG CHANGING IN THE MIDDLE OF THE FIRST ASSEMBLY: in the LG log the
  // "[perfis] ... ativo=1" and the collections arrive while the catalogs download.
  if (__sync_fetch_and_add(&requestsCatalog, 1) == 0 && bumpNoFirstCatalog)
    genState++;
  id = strstr(url, "cat_a") ? "cat_a" : strstr(url, "cat_b") ? "cat_b" : NULL;
  if (!id) return NULL;
  if (catBMute && !strcmp(id, "cat_b")) return NULL;   // timeout/no reply
  snprintf(buf, sizeof buf,
           "{\"metas\":[{\"id\":\"tt%s1\",\"type\":\"movie\",\"name\":\"%s 1\",\"poster\":\"p.jpg\"},"
           "{\"id\":\"tt%s2\",\"type\":\"movie\",\"name\":\"%s 2\",\"poster\":\"p.jpg\"},"
           "{\"id\":\"tt%s3\",\"type\":\"movie\",\"name\":\"%s 3\",\"poster\":\"p.jpg\"}]}",
           id + 4, id, id + 4, id, id + 4, id);
  return strdup(buf);
}
char *net_download_with(const char *u, int t, const char *const *c) { (void)c; return net_download(u, t); }

// ------------------------------------------------------------- o Trakt
static volatile int callsResume, callsSocial, errorsNoRebuild = -1;
static int check(const char *label2);
// Continue watching comes ready from the watch service; discovery only copies it.
int cw_service_snapshot(CatItem *s, int m) {
  int i;
  if (!s) return 2;
  for (i = 0; i < 2 && i < m; i++) {
    memset(&s[i], 0, sizeof s[i]);
    snprintf(s[i].imdb, sizeof s[i].imdb, "tt900%d", i + 1);
    snprintf(s[i].kind, sizeof s[i].kind, "series");
    snprintf(s[i].title_text, sizeof s[i].title_text, "CW %d", i + 1);
    s[i].progress = 50; s[i].season = 1; s[i].episode2 = i + 1;
  }
  if (++callsResume == 2) {
    // The structure change happens during the second assembly. Checking
    // immediately keeps a later publication from hiding a wrong window.
    desc_rebuild_rows();
    errorsNoRebuild = check("right after desc_remontar_fileiras");
    genState++;
  }
  return i;
}
int trakt_social(CatItem *s, int m) {
  callsSocial++;
  if (m < 1) return 0;
  memset(&s[0], 0, sizeof s[0]);
  snprintf(s[0].imdb, sizeof s[0].imdb, "tt9101");
  snprintf(s[0].kind, sizeof s[0].kind, "series");
  snprintf(s[0].title_text, sizeof s[0].title_text, "Social 1");
  snprintf(s[0].socialName, sizeof s[0].socialName, "Kevin");
  snprintf(s[0].country, sizeof s[0].country, "Kevin");
  snprintf(s[0].socialAction, sizeof s[0].socialAction, "checkin");
  return 1;
}

// ------------------------------------------------------------------ o resto
void  SDL_Delay(Uint32 ms)                 { usleep(ms * 1000); }
int   settings_cw_source(void)               { return AJ_CWF_TRAKT; }
int   settings_cw_order(void)               { return 0; }   // Padrao (issue #127)
int   settings_cw_show_not_shown(void) { return 1; }
int   settings_lang_english(void)          { return 0; }
int   settings_tmdb_on(void)            { return 0; }
int   settings_tmdb_basic(void)            { return 0; }
int   trakt_e_a_follow(const char *id)     { (void)id; return 0; }
const char *settings_tmdb_lang(void)      { return "pt-BR"; }
int   cat_append(const CatItem *i)    { (void)i; return -1; }
void  cat_update_item(int i, const CatItem *n) { (void)i; (void)n; }
void  cat_cache_replaced(void)          { }
void  cat_set_episodes(int i, const CatEp *l, int n) { (void)i; (void)l; (void)n; }
int   cat_write_cache(const char *d)      { (void)d; return 0; }
int   cat_index_by_imdb(const char *s)   { (void)s; return -1; }
const CatItem *cat_item(int i)             { return (i >= 0 && i < nPub) ? &pub[i] : NULL; }
int   cat_n_episodes(int i)               { (void)i; return 0; }
void  row_write_log(void)            { }
int   row_prune_catalogs(const char *const *ids, const char *const *bases, int n,
                          int profileDaList) {
  (void)ids; (void)bases; (void)n; (void)profileDaList; return 0; }
int   row_addon_new(const char *id, const char *base) { (void)id; (void)base; return 0; }
int   addons_profile_da_list(void)         { return 1; }
int   addons_active(int i)                  { (void)i; return 1; }
int   row_limit(void)                     { return 16; }
int   row_hidden(const char *c)            { (void)c; return 0; }
int   row_on_local(const char *c)       { (void)c; return 0; }
// Stubs for the quota choice (#126): nothing chosen on the TV, and the log of the
// catalogs outside the quota does not matter to this test.
int row_chosen(const char *c) { (void)c; return -1; }
void row_register_if_fits(const char *c, const char *t, const char *a,
                             const char *tp) { (void)c; (void)t; (void)a; (void)tp; }
void  row_register(const char *c, const char *t, const char *a, const char *tp, int items) {
  (void)c; (void)t; (void)a; (void)tp; (void)items; }
int   row_has_order(void)                  { return 0; }
int   row_merge(const char *const *c, int n, int *s, int m) {
  int i; (void)c; for (i = 0; i < n && i < m; i++) s[i] = i; return i; }
const char *i18n(const char *s)            { return s; }
void  milestone(const char *n)                 { (void)n; }
void  prog_key(char *d, unsigned n, const char *c, int t, int e) { (void)c; (void)t; (void)e; if (n) d[0] = 0; }
// prog_content_id: the real one, from src/pure.c.
int   prog_read(ProgLog *s, int m)     { (void)s; (void)m; return 0; }
int   prog_by_key(const char *c, ProgLog *s) { (void)c; (void)s; return 0; }
int   simkl_active(void)                    { return 0; }
int   simkl_resume(CatItem *s, int m)   { (void)s; (void)m; return 0; }
int   simkl_e_a_follow(const char *id)     { (void)id; return 0; }
int   simkl_plantowatch(CatItem *s, int m) { (void)s; (void)m; return 0; }
int   settings_saved_no_simkl(void)        { return 0; }
int   trakt_decorate_batch(CatItem *s, int n) { (void)s; (void)n; return 0; }
int   trakt_list(const char *q, CatItem *s, int m) { (void)q; (void)s; (void)m; return 0; }
// Trakt home rows (1.5.44): never offered here (trakt_active stays 0).
int   trakt_row(const char *q, const char *t, CatItem *s, int m, int *r) { (void)q; (void)t; (void)s; (void)m; if (r) *r = 0; return 0; }
int   trakt_lists_personal(TraktListInfo *v, int m) { (void)v; (void)m; return 0; }
int   row_eh_trakt(const char *c) { (void)c; return 0; }
int   trakt_active(void) { return 0; }
void  cat_swap_resume(const CatItem *l, int q) { (void)l; (void)q; }
// trakt_list returns 0 here: nothing to merge.
int   cat_merge_lists(const CatItem *v, int q) { (void)v; (void)q; return 0; }
const char *cloud_trakt_client(void)      { return ""; }

// ------------------------------------------------------------------ the test
// Quiet = no assembly in flight for 300 ms in a row. The end of build() zeroes
// `buscando` and may fire another round right after (repeatToEnd).
static void waitQuiet(void) {
  int i, quiet = 0;
  for (i = 0; i < 500 && !fetching; i++) usleep(2000);
  for (i = 0; i < 10000 && quiet < 150; i++) {
    usleep(2000);
    quiet = fetching ? 0 : quiet + 1;
  }
  assert(quiet >= 150);
}

static void seed_package(void) {
  static CatItem pk[30];
  CatRow f[3];
  int i;
  memset(pk, 0, sizeof pk); memset(f, 0, sizeof f);
  for (i = 0; i < 30; i++) {
    snprintf(pk[i].imdb, sizeof pk[i].imdb, "ttpkg%02d", i);
    snprintf(pk[i].kind, sizeof pk[i].kind, "movie");
    snprintf(pk[i].title_text, sizeof pk[i].title_text, "pacote %d", i);
  }
  for (i = 0; i < 3; i++) {
    snprintf(f[i].key2, sizeof f[i].key2, "pkg_%d", i);
    f[i].ini = i * 10; f[i].n = 10;
  }
  cat_set_all(pk, 30, f, 3);
}

static int account_line(const char *key2) {
  int r;
  for (r = 0; r < nPubRows; r++) if (!strcmp(pubRows[r].key2, key2)) return r;
  return -1;
}

// THE CONTRACT: each item published in a row was produced by it.
static int check(const char *label2) {
  int r, i, errors = 0;
  printf("    %s: %d fileiras, %d itens\n", label2, nPubRows, nPub);
  for (r = 0; r < nPubRows; r++) {
    const CatRow *f = &pubRows[r];
    printf("      %-18s ini=%-3d n=%d:", f->key2, f->ini, f->n);
    for (i = 0; i < f->n; i++) {
      const CatItem *it = &pub[f->ini + i];
      int ok;
      printf(" [%s]", it->title_text);
      if (!strcmp(f->key2, "continue_watching"))
        ok = !strncmp(it->title_text, "CW ", 3);
      else if (!strcmp(f->key2, "social_activity"))
        ok = it->socialName[0] && !strncmp(it->title_text, "Social ", 7);
      else if (!strncmp(f->key2, "pkg_", 4))
        ok = !strncmp(it->title_text, "pacote ", 7);
      else
        ok = f->catId[0] && !strncmp(it->title_text, f->catId, strlen(f->catId));
      if (!ok) { errors++; printf("<ERRADO>"); }
    }
    printf("\n");
  }
  return errors;
}

int main(void) {
  desc_targets_search_reset();
  assert(desc_search_n_targets() == 0);
  hasCatalog = 0;
  desc_targets_search_reset();
  assert(desc_search_n_targets() == 2);
  assert(!strcmp(desc_search_target_addon(0), "Cinemeta"));
  // Manifest with a search catalog, but without the "catalog" resource declared:
  // the real origin must still replace the fallback.
  desc_target_search(BASE, "movie", "search", "Movies", "Xperience");
  searchCinemetaReconcile(0);
  assert(desc_search_n_targets() == 1);
  assert(!strcmp(desc_search_target_addon(0), "Xperience"));
  hasCatalog = 1;
  desc_targets_search_reset();
  puts("ok  Cinemeta only joins the search without a catalog addon");
  // The manifest download releases the search before the slow CW assembly.
  maniDrop();
  { int k;
    for (k = 0; k < 300 && desc_search_n_targets() == 0; k++) usleep(2000);
    assert(desc_search_n_targets() == 1);
    assert(!strcmp(desc_search_target_addon(0), "Addon"));
  }
  desc_targets_search_reset();
  // The addon's configured URL may contain a token and exceed the 300 bytes the
  // search target stored. The request must reach the network whole.
  { char base[550];
    const char *manifest = "{\"id\":\"longo\",\"name\":\"Xperience\",\"catalogs\":["
      "{\"type\":\"movie\",\"id\":\"lookup\",\"name\":\"Resultados\","
      "\"extraSupported\":[\"search\"],\"extra\":[{\"name\":\"skip\"}]},"
      "{\"type\":\"series\",\"id\":\"lookup-tv\",\"name\":\"Resultados\","
      "\"extra\":[{\"name\":\"search\",\"isRequired\":true}]}]}";
    int k;
    strcpy(base, "https://addon.example/");
    memset(base + strlen(base), 'x', 460);
    base[strlen("https://addon.example/") + 460] = 0;
    snprintf(searchLongExpected, sizeof searchLongExpected,
             "%s/catalog/movie/lookup/search=do.json", base);
    snprintf(searchLongSeriesExpected, sizeof searchLongSeriesExpected,
             "%s/catalog/series/lookup-tv/search=do.json", base);
    registerSearchesManifest(0, base, manifest);
    assert(desc_search_n_targets() == 2);
    assert(strstr(desc_search_target_title(0), "Filme"));
    assert(strstr(desc_search_target_title(1), "S\xc3\xa9rie"));
    assert(!strcmp(desc_search_target_addon(0), "Xperience"));
    assert(!strcmp(desc_search_target_addon(1), "Xperience"));
    desc_fetch("do");
    for (k = 0; k < 300 &&
                (desc_search_target_n(0, "do") == 0 ||
                 desc_search_target_n(1, "do") == 0); k++) usleep(2000);
    assert(searchLongWhole && searchLongSeriesWhole);
    assert(desc_search_target_n(0, "do") == 1);
    assert(desc_search_target_n(1, "do") == 1);
    desc_targets_search_reset();
  }
  puts("ok  busca usa manifesto cedo e preserva URL longa do addon");
  // ------------------------------------------------------------- case 0
  // #126: the declaration quota reads IN THE ACCOUNT'S ORDER, and not the first ones in the
  // manifest. Catalog 151 of the Ultra MAX, first in the account's order, was one of
  // the 142 cut.
  { static Decl d[32];
    int real = 0, prom = 0, n, i, has150 = 0, has100 = 0, has31 = 0, hasSearch = 0;
    assert(cat_order_read("[{\"settings_json\":{\"items\":["
                        "{\"addon_id\":\"ultramax\",\"type\":\"movie\",\"catalog_id\":\"u150\",\"order\":0},"
                        "{\"addon_id\":\"ultramax\",\"type\":\"movie\",\"catalog_id\":\"u100\",\"order\":1}"
                        "]}}]") >= 0);
    baseOther = "https://ultramax.test";
    n = readManifest(0, baseOther, d, 32, 1, &real, &prom);
    for (i = 0; i < n; i++) {
      if (!strcmp(d[i].id, "u150")) has150 = 1;
      if (!strcmp(d[i].id, "u100")) has100 = 1;
      if (!strcmp(d[i].id, "u31"))  has31 = 1;
      if (!strcmp(d[i].id, "busca")) hasSearch = 1;
    }
    assert(n == 32);
    assert(real == ULTRA_N);           // what requires search does not count as declared
    assert(has150 && has100);          // the account's enter, beyond position 32
    assert(!has31);                    // the one that gives up the slot is the last one with no choice
    assert(!hasSearch);                 // the search one does not spend a slot
    assert(prom == 2);
    assert(nOutsideQuota == ULTRA_N - 32); // the ones outside stay for the row list
    // Manifest order preserved among the chosen: u100 before u150.
    { int p100 = -1, p150 = -1;
      for (i = 0; i < n; i++) { if (!strcmp(d[i].id, "u100")) p100 = i; if (!strcmp(d[i].id, "u150")) p150 = i; }
      assert(p100 < p150); }
    outsideQuotaRelease();
    nSoSearchBack = 0;
    cat_order_forget(); }
  puts("ok  the quota reads the catalogs in the account order, not just the first ones (#126)");

  // Addon TURNED OFF in the account: the manifest is read (id learned), but none of its
  // catalogs becomes a candidate, "outside the quota" or a search target. On the C9
  // (24/09) Pluto TV, Minha TV and FrostView, turned off, got a row.
  { static Decl d[32];
    int real = -1, prom = -1, n, targets = desc_search_n_targets();
    n = readManifest(0, baseOther, d, 32, 0, &real, &prom);
    baseOther = NULL;
    assert(n == 0);
    assert(real == 0 && prom == 0);
    assert(nOutsideQuota == 0);
    assert(desc_search_n_targets() == targets);
    outsideQuotaRelease();
    nSoSearchBack = 0; }
  puts("ok  addon disabled in the account declares no row or search target");

  // ------------------------------------------------------------- case 1
  // The LG sequence: package on screen, profile/config changing in the middle of the
  // first assembly, collections arriving in the middle of the second.
  seed_package();
  desc_start();
  waitQuiet();
  desc_repeat();          // the "[sync] addons: perfil 1 -> 12 line(s)" from the log
  waitQuiet();
  assert(callsSocial == 0);
  assert(errorsNoRebuild == 0);
  assert(check("caso 1") == 0);
  assert(account_line("continue_watching") >= 0);
  assert(account_line("social_activity") < 0);
  assert(account_line("pkg_0") < 0);   // the account's home replaced the package
  puts("ok  published windows point to the items of their own row");

  // ------------------------------------------------------------- case 2
  // Valid snapshot (case 1 saved it) + cat_b with no answer: cat_b's window
  // comes from the block published by cat_copy_row (linePrev) and goes into the
  // new batch without shifting its neighbors.
  assert(snapshotValid && !home_state_has_row("social_activity"));
  catBMute = 1;
  bumpNoFirstCatalog = 0;
  desc_repeat();
  waitQuiet();
  assert(check("caso 2") == 0);
  assert(account_line("continue_watching") >= 0 && account_line("social_activity") < 0);
  { int k, found = 0;
    for (k = 0; k < nPubRows; k++)
      if (!strcmp(pubRows[k].catId, "cat_b") && pubRows[k].n == 3) found = 1;
    assert(found); }
  puts("ok  snapshot + timeout: fileira preservada traz os proprios itens");

  // ------------------------------------------------------------- case 3
  // Valid snapshot + PROGRESSIVE publication (empty screen): the early block
  // of continue_watching and the per-row publications.
  catBMute = 0;
  pthread_mutex_lock(&pubLockT); nPub = 0; nPubRows = 0; pthread_mutex_unlock(&pubLockT);
  desc_repeat();
  waitQuiet();
  assert(check("caso 3") == 0);
  assert(account_line("continue_watching") >= 0 && account_line("social_activity") < 0);
  puts("ok  snapshot + progressive: windows of the batch that was published");

  puts("homejanelas: tudo ok");
  return 0;
}
