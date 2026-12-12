// ISSUE #18 — CATALOG INSIDE A COLLECTION BECOMING A STRAY ROW ON THE HOME.
//
// Reproduces the reporter's scenario, who kept seeing the defect after
// v1.0.11: his collections are pushed by the Xperience web app and arrive
// through the ACCOUNT, not the package. An account source declares `addonId`
// and does NOT declare a URL — the URL only exists after someone has read that
// addon's manifest, and at startup that happens AFTER sync has stored the
// collection.
//
// The test runs the real assembly (build(), via desc_start) against a fake
// network, with the same sequence measured on the TV:
//   1. sync delivers the collections  -> col_set_json with the probe still mute
//   2. assembly reads the manifest    -> only now does addons_base_by_id know the URL
//   3. assembly filters               -> col_by_catalog must still match
//
// Without the fix, step 3 doesn't match and the collection's catalogs become rows.
#include <assert.h>
#include <unistd.h>
#include "../src/discovery.c"

// ------------------------------------------------------------------ o addon
#define BASE "https://xperience.example/abc"
#define AID  "app.xperience.demo"

static int probeRead;          // addons_manifest_read ja passou?
static int limitRows = 16;
static int addonActive = 1;

// Six catalogs: four inside the collection, two loose. The order puts the
// collection's ones FIRST on purpose — that's how Xperience declares its own,
// and it's what makes the ceiling get spent on the wrong ones.
static const char *MANIFEST =
  "{\"id\":\"" AID "\",\"name\":\"Xperience\",\"resources\":[\"catalog\"],\"catalogs\":["
  "{\"type\":\"movie\",\"id\":\"col_a\",\"name\":\"Col A\"},"
  "{\"type\":\"movie\",\"id\":\"col_b\",\"name\":\"Col B\"},"
  "{\"type\":\"series\",\"id\":\"col_c\",\"name\":\"Col C\"},"
  "{\"type\":\"movie\",\"id\":\"col_d\",\"name\":\"Col D\"},"
  "{\"type\":\"movie\",\"id\":\"solto_a\",\"name\":\"Solto A\"},"
  "{\"type\":\"movie\",\"id\":\"solto_b\",\"name\":\"Solto B\"}]}";

// The account's collection, in the shape of the web's collectionsStore.js:
// `addonId` and no `addonBaseUrl`. This is what the Xperience web app pushes.
static const char *COLLECTION_DA_ACCOUNT =
  "{\"collections\":[{\"id\":\"c9\",\"title\":\"Minha selecao\",\"folders\":["
  "{\"id\":\"f1\",\"title\":\"Pasta 1\",\"sources\":["
  "{\"provider\":\"addon\",\"addonId\":\"" AID "\",\"type\":\"movie\",\"catalogId\":\"col_a\"},"
  "{\"provider\":\"addon\",\"addonId\":\"" AID "\",\"type\":\"movie\",\"catalogId\":\"col_b\"}]},"
  "{\"id\":\"f2\",\"title\":\"Pasta 2\",\"sources\":["
  "{\"provider\":\"addon\",\"addonId\":\"" AID "\",\"type\":\"series\",\"catalogId\":\"col_c\"},"
  "{\"provider\":\"addon\",\"addonId\":\"" AID "\",\"type\":\"movie\",\"catalogId\":\"col_d\"}]}"
  "]}]}";

int   addons_n(void)              { return addonActive; }
int   addons_has_catalog(int i)   { (void)i; return addonActive; }
const char *addons_base(int i)    { (void)i; return BASE; }
const char *addons_id_manifest(int i) { (void)i; return ""; }
const char *addons_name(int i)              { (void)i; return "addon"; }
unsigned addons_version(void)        { return 1; }   // static in the test: no list swap
const char *addons_base_by_id(const char *id) {
  if (!probeRead) return "";       // exactly what addons.c does before the probe
  return id && !strcmp(id, AID) ? BASE : "";
}
void addons_manifest_read(int i, const char *body_text) { (void)i; (void)body_text; probeRead = 1; }

// ------------------------------------------------------------------ a rede
static int requestsOfCatalog;
static int snapshotValid, snapshotHas;
char *net_download(const char *url, int t) {
  (void)t;
  if (strstr(url, "/manifest.json")) return strdup(MANIFEST);
  if (strstr(url, "/catalog/")) {
    requestsOfCatalog++;
    return strdup("{\"metas\":[{\"id\":\"tt1\",\"name\":\"Um\",\"poster\":\"1.jpg\"},"
                  "{\"id\":\"tt2\",\"name\":\"Dois\",\"poster\":\"2.jpg\"}]}");
  }
  return NULL;
}

// ------------------------------------------------------- what the home receives
static CatRow published[CAT_ROW_MAX];
static int nPublished;
static void store(const CatRow *f, int n) {
  if (n > CAT_ROW_MAX) n = CAT_ROW_MAX;
  memcpy(published, f, sizeof(CatRow) * (size_t)n);
  nPublished = n;
}
void cat_set_all(const CatItem *l, int q, const CatRow *f, int n) {
  (void)l; (void)q; store(f, n);
}
void cat_republish_rows(const CatRow *f, int n) { store(f, n); }

// ------------------------------------------------------------------ o resto
void  SDL_Delay(Uint32 ms)                 { usleep(ms * 1000); }
int   settings_cw_source(void)               { return 0; }
int   settings_cw_order(void)               { return 0; }   // Padrao (issue #127)
int   settings_cw_show_not_shown(void) { return 1; }
int   settings_lang_english(void)          { return 0; }
unsigned home_state_gen(void) { return 1; }
int home_state_context_valid(void) { return snapshotValid; }
int home_state_has_row(const char *key2) { return snapshotHas && key2 && !strcmp(key2, "old-row"); }
int home_state_order_row(const char *key2) { (void)key2; return -1; }
void home_state_save(const CatRow *f, int n) { (void)f; (void)n; }
int home_state_save_if_gen(const CatRow *f, int n, unsigned g) { (void)f; (void)n; return g == 1; }
int home_state_identity_gen(unsigned g, char *d, unsigned z, int *p) {
  if (g != 1) return 0;
  if (d && z) snprintf(d, z, ""); if (p) *p = 1; return 1;
}
const char *session_user(void) { return ""; }
// Context in parts (home_state.h, 1.4.5): constant here, so nothing changes
// mid-assembly and its end follows the usual path.
void home_state_context(HomeContext *c) { *c = (HomeContext){0}; c->profile = 1; }
int home_state_changes(const HomeContext *a, const HomeContext *b) { (void)a; (void)b; return 0; }
const char *home_state_changes_text(int m, char *b, unsigned t) { (void)m; if (b && t) b[0] = 0; return b; }
const CatRow *cat_row(int i) {
  return i >= 0 && i < nPublished ? &published[i] : NULL;
}
int cat_n_rows(void) { return nPublished; }
int cat_copy_row(const char *k, CatItem *o, int m, CatRow *meta) {
  (void)k; (void)o; (void)m; (void)meta; return 0;
}
int cat_write_cache_if_identity(const char *d, const char *u, int p) {
  (void)d; (void)u; (void)p; return 1;
}
// TMDB integration on by default, like the real app — the desc_key_tmdb gate
// queries these stubs all the way through.
int   settings_tmdb_on(void)            { return 1; }
const char *settings_tmdb_lang(void)      { return "pt-BR"; }
int   cat_append(const CatItem *i)    { (void)i; return -1; }
int   cat_merge_lists(const CatItem *v, int count) { (void)v; (void)count; return 0; }
void  cat_update_item(int i, const CatItem *n) { (void)i; (void)n; }
void  cat_cache_replaced(void)          { }
void  cat_set_episodes(int i, const CatEp *l, int n) { (void)i; (void)l; (void)n; }
int   cat_of_cache(void)                   { return 0; }
int   cat_n(void)                          { return 0; }
unsigned long cat_signature(void)         { return 0; }
unsigned long cat_signature_of(const CatItem *l, int q, const CatRow *f, int n) {
  (void)l; (void)q; (void)f; (void)n; return 1; }
int   cat_write_cache(const char *d)      { (void)d; return 0; }
int   cat_index_by_imdb(const char *s)   { (void)s; return -1; }
const CatItem *cat_item(int i)             { (void)i; return NULL; }
int   cat_n_episodes(int i)               { (void)i; return 0; }
void  row_write_log(void)            { }
int   row_prune_catalogs(const char *const *ids, const char *const *bases, int n,
                          int profileDaList) {
  (void)ids; (void)bases; (void)n; (void)profileDaList; return 0; }
int   row_addon_new(const char *id, const char *base) { (void)id; (void)base; return 0; }
int   addons_profile_da_list(void)         { return 0; }
int   addons_active(int i)                  { (void)i; return 1; }
int   row_limit(void)                     { return limitRows; }
int   row_hidden(const char *c)            { (void)c; return 0; }
int   row_on_local(const char *c)       { (void)c; return 0; }
// The signature gained addon/type/count when the row sheet started saying where
// each row comes from. This test has no opinion about any of that.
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
const char *i18n(const char *s)            { return s; }
void  milestone(const char *n)                 { (void)n; }
void  prog_key(char *d, unsigned n, const char *c, int t, int e) {
  (void)c; (void)t; (void)e; if (n) d[0] = 0;
}
// prog_content_id: the real one, from src/pure.c.
int   prog_read(ProgLog *s, int m)     { (void)s; (void)m; return 0; }
int   prog_by_key(const char *c, ProgLog *s) { (void)c; (void)s; return 0; }
// "Tirar de Continuar assistindo" (desc_remove_resume, tests/cwremover.sh).
void  prog_remove(const char *c)          { (void)c; }
void  prog_mark_removed(const char *i)  { (void)i; }
int   prog_removed_wins(const char *i, long long ms) { (void)i; (void)ms; return 0; }
int   cat_remove_resume(const char *i)   { (void)i; return 0; }
int   trakt_resume(CatItem *s, int m)   { (void)s; (void)m; return 0; }
// Simkl (issue #110): no link in the row tests, like Trakt above.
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
int   trakt_social(CatItem *s, int m)      { (void)s; (void)m; return 0; }
// Non-addon sources (issue #44) and the redo of the CW row (#38): the tested
// scenario has neither, but the code references the symbols.
void  cat_swap_resume(const CatItem *l, int q) { (void)l; (void)q; }
const char *cloud_trakt_client(void)      { return ""; }
char *net_download_with(const char *u, int t, const char *const *c) {
  (void)c; return net_download(u, t); }

// ------------------------------------------------------------------ o teste
static void waitCycle(void) {
  int i;
  for (i = 0; i < 500 && !fetching; i++) usleep(2000);   // ate o fio pegar
  for (i = 0; i < 5000 && fetching; i++) usleep(2000);
  assert(!fetching);
  usleep(20000);   // the thread publishes and only then zeroes `buscando`; let it settle
}

static int hasRow(const char *catId) {
  int i;
  for (i = 0; i < nPublished; i++)
    if (!strcmp(published[i].catId, catId)) return 1;
  return 0;
}

static void list_all(const char *label2) {
  int i;
  printf("    %s:", label2);
  for (i = 0; i < nPublished; i++) printf(" %s", published[i].catId);
  printf("\n");
}

static void resetCollections(void) {
  // col_set_json deliberately refuses empty (empty doesn't erase). A
  // collection from an addon that doesn't exist here is the honest way to go
  // back to zero.
  col_set_json("{\"collections\":[{\"id\":\"z\",\"title\":\"Z\",\"folders\":"
                   "[{\"id\":\"zf\",\"title\":\"Z\",\"sources\":[{\"provider\":\"addon\","
                   "\"addonId\":\"nao.instalado\",\"type\":\"movie\",\"catalogId\":\"z\"}]}]}]}");
}

int main(void) {
  {
    CatRow old = {0};
    snprintf(old.key2, sizeof old.key2, "old-row");
    snprintf(old.base, sizeof old.base, "%s", BASE);
    // Same configured add-on URL after a profile switch is not evidence that
    // the live CatItems belong to this profile.
    addonActive = 1; snapshotValid = snapshotHas = 0;
    assert(!rowCanBePreserved(&old));
    // A matching snapshot proves that these rows belong to the current
    // owner/profile/config, even if the source disappeared from the add-on list.
    addonActive = 0;
    snapshotValid = snapshotHas = 1;
    assert(rowCanBePreserved(&old));
    puts("ok  same-source rows are rejected without the current-profile snapshot");
    addonActive = 1; snapshotValid = snapshotHas = 0;
  }
  // ---------------------------------------------------------------- case 1
  // The collection arrives BEFORE the cycle (the normal path: sync in ~2 s,
  // manifests in ~7 s) and the probe hasn't passed yet. The collection's four
  // catalogs must NOT become rows; the two loose ones were explicitly chosen on
  // the account and MUST become rows.
  assert(cat_order_read("[{\"settings_json\":{\"catalog_order_keys\":["
    "\"" AID "_movie_col_a\",\"" AID "_movie_col_b\","
    "\"" AID "_series_col_c\",\"" AID "_movie_col_d\","
    "\"" AID "_movie_solto_a\",\"" AID "_movie_solto_b\"]}}]"));
  probeRead = 0;
  assert(col_set_json(COLLECTION_DA_ACCOUNT) == 2);
  assert(!probeRead);   // the sources' base stayed empty, as on the TV
  desc_start();
  waitCycle();
  list_all("caso 1");
  assert(!hasRow("col_a") && !hasRow("col_b") &&
         !hasRow("col_c") && !hasRow("col_d"));
  assert(hasRow("solto_a") && hasRow("solto_b"));
  assert(nPublished == 2);
  puts("ok  #18: account collection catalog (addonId only) doesn't become a loose row");

  // ---------------------------------------------------------------- case 2
  // THE CEILING. With limit 2 and the collection's catalogs at the FRONT of the
  // order, both slots must go to the loose ones: a filtered row can't spend a
  // slot.
  limitRows = 2;
  requestsOfCatalog = 0;
  desc_start();
  waitCycle();
  list_all("caso 2");
  assert(nPublished == 2);
  assert(hasRow("solto_a") && hasRow("solto_b"));
  assert(requestsOfCatalog == 2);   // and it didn't spend a request on the collection's ones
  puts("ok  #18: row inside a collection doesn't use up a slot of the ceiling");

  // ---------------------------------------------------------------- case 3
  // THE COLLECTION ARRIVING AFTER ASSEMBLY (slow sync, or collection created in
  // the web app with the TV on). The ceiling was already spent on the
  // collection's catalogs; on reassembling without network they drop out and
  // the home ends up SMALLER than the limit. A cycle request has to go out to
  // fill the slots.
  resetCollections();
  limitRows = 2;
  desc_start();
  waitCycle();
  list_all("case 3 (no collection)");
  assert(nPublished == 2 && hasRow("col_a") && hasRow("col_b"));
  assert(desc_catalogs_outside() > 0);   // the ceiling LEFT a catalog unrequested
  assert(col_set_json(COLLECTION_DA_ACCOUNT) == 2);
  desc_rebuild_rows();
  waitCycle();
  list_all("case 3 (after the rebuild)");
  assert(nPublished == 2);
  assert(hasRow("solto_a") && hasRow("solto_b"));
  puts("ok  #18: a collection that arrives late doesn't leave home below the limit");

  // Current report's profile: Xperience declares hundreds of catalogs, but the
  // person selected ZERO rows and only built collections. No manifest catalog
  // may be requested to fill the Home limit.
  // The RPC may answer [] when that profile never saved an order.
  cat_order_forget();
  assert(!cat_order_read("[]") && col_has_account());
  requestsOfCatalog = 0;
  desc_start();
  waitCycle();
  assert(nPublished == 0 && requestsOfCatalog == 0);

  // Also covers an empty choice explicitly saved on Xperience.
  assert(cat_order_read("[{\"settings_json\":{\"items\":[]}}]"));
  requestsOfCatalog = 0;
  desc_start();
  waitCycle();
  assert(nPublished == 0 && requestsOfCatalog == 0);
  puts("ok  zero rows chosen and collections present doesn't read Home catalogs");

  puts("colfileiras: tudo ok");
  return 0;
}
