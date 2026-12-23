// STRUCTURE THAT CHANGES IN THE MIDDLE OF THE ASSEMBLY DOES NOT THROW AWAY WHAT ARRIVED.
//
// Field log (Samsung Tizen 6, 1.4.4, @rawldon, 241 collections, 5 addons):
//   18.5s montar: inicio
//   29.6s [colecoes] 241 pastas vindas da conta
//   48.8s [desc] catalogos: ... 16 de 16 row(s) no limite
//   48.9s [desc] montagem descartada: conta/perfil/config mudou no meio
//   85.0s [home] 24 fileiras na tela
//   85.9s [desc] cache descartado: conta/perfil/config mudou durante a montagem
// The account's home appeared at 85 s and not at 49 s, and the next startup
// began without a cache. The same discard line appears 115 times in the logs.
//
// Here the whole of discovery.c comes in via #include and runs the real build()
// (desc_start), with the REAL home_state.c, catalog.c, collections.c and cat_order.c
// — the signature, the snapshot and the disk cache are the app's. Only the
// network, Trakt and rows.c are stubs. The change "arrives from the sync" inside
// simkl_plantowatch, which build() calls AFTER fetching the rows and BEFORE
// deciding whether to publish: it is the same instant as in the log (collections arriving with the
// catalogs already in the air), only deterministic. (It used to be trakt_list("watchlist"),
// which since fix/trakt-cedo-montagem runs on its own thread at the START of the round.)
//
//   1. collections arriving (structure) with what was fetched being enough: ONE
//      assembly, nothing discarded, rows on screen, snapshot and cache valid
//      on the "next startup";
//   2. a collection that swallows a fetched row: publishes what came FIRST,
//      and only then asks for the network cycle that brings the missing catalog;
//   3. the rows.c registry growing (row_register from the assembly itself,
//      row_mirror_order from the home) does not count as a change;
//   4. a change of OWNER in the middle still discards: nothing from the previous owner on
//      screen or in the new one's cache.
//
//   bash tests/layout_struct.sh
#include <assert.h>
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>
int art_fallback_episodes(const char *imdb, const char *body_text) { (void)imdb; (void)body_text; return 0; }

#include "../src/discovery.c"

#define BASE "https://addon.example/abc"
#define AID  "app.addon.demo"

// Six catalogs; limit 3. The manifest order is the home's order.
static const char *MANIFEST =
  "{\"id\":\"" AID "\",\"name\":\"Addon\",\"resources\":[\"catalog\"],\"catalogs\":["
  "{\"type\":\"movie\",\"id\":\"cat_a\",\"name\":\"Cat A\"},"
  "{\"type\":\"movie\",\"id\":\"cat_b\",\"name\":\"Cat B\"},"
  "{\"type\":\"movie\",\"id\":\"cat_c\",\"name\":\"Cat C\"},"
  "{\"type\":\"movie\",\"id\":\"cat_d\",\"name\":\"Cat D\"},"
  "{\"type\":\"movie\",\"id\":\"cat_e\",\"name\":\"Cat E\"},"
  "{\"type\":\"movie\",\"id\":\"cat_f\",\"name\":\"Cat F\"}]}";

// Collection from an addon that is not installed: changes the collections' signature
// and swallows nothing — the common case of "241 folders arrived".
static const char *COLLECTION_FOREIGN =
  "{\"collections\":[{\"id\":\"z\",\"title\":\"Z\",\"folders\":"
  "[{\"id\":\"zf\",\"title\":\"Z\",\"sources\":[{\"provider\":\"addon\","
  "\"addonId\":\"nao.instalado\",\"type\":\"movie\",\"catalogId\":\"z\"}]}]}]}";
// Collection that SWALLOWS cat_a: its slot has to go to cat_d, which nobody
// has fetched yet.
static const char *COLLECTION_SWALLOWS_A =
  "{\"collections\":[{\"id\":\"c9\",\"title\":\"Selecao\",\"folders\":["
  "{\"id\":\"f1\",\"title\":\"Pasta\",\"sources\":["
  "{\"provider\":\"addon\",\"addonId\":\"" AID "\",\"type\":\"movie\",\"catalogId\":\"cat_a\"}]}"
  "]}]}";

// ------------------------------------------------------------ a identidade
static char owner[64] = "dono-A";
static char dirData[PATH_MAX];
const char *session_user(void)  { return owner; }
int         profiles_active(void)    { return 1; }
const char *data_dir(void)       { return dirData; }
static void pathGiven(char *dst, size_t size, const char *name_str) {
  snprintf(dst, size, "%s/%s", dirData, name_str);
}
int data_write(const char *name_str, const char *content) {
  char p[PATH_MAX + 64]; FILE *f; size_t n; int ok;
  pathGiven(p, sizeof p, name_str); f = fopen(p, "wb");
  if (!f) return 0;
  n = strlen(content); ok = fwrite(content, 1, n, f) == n;
  return fclose(f) == 0 && ok;
}
char *data_read(const char *name_str) {
  char p[PATH_MAX + 64]; FILE *f; long n; char *b;
  pathGiven(p, sizeof p, name_str); f = fopen(p, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); n = ftell(f); rewind(f);
  b = malloc((size_t)n + 1);
  if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); fclose(f); return NULL; }
  b[n] = 0; fclose(f); return b;
}
int data_erase(const char *name_str) {
  char p[PATH_MAX + 64]; pathGiven(p, sizeof p, name_str); return unlink(p) == 0;
}

// ------------------------------------------------------------------ o addon
int   addons_n(void)                   { return 1; }
int   addons_has_catalog(int i)       { (void)i; return 1; }
const char *addons_base(int i)         { (void)i; return BASE; }
int   addons_active(int i)              { (void)i; return 1; }
const char *addons_id_manifest(int i) { (void)i; return AID; }
const char *addons_name(int i)         { (void)i; return "Addon"; }
unsigned addons_version(void)           { return 1; }
const char *addons_base_by_id(const char *id) { return id && !strcmp(id, AID) ? BASE : ""; }
void  addons_manifest_read(int i, const char *c) { (void)i; (void)c; }

// ------------------------------------------------------------------ the network
// Each catalog returns 2 titles marked with the catId AND the owner of whoever
// asked: that is how case 4 knows who each item on screen came from.
static volatile int requestsCatalog;
static char requests[64][16];
static pthread_mutex_t pedLock = PTHREAD_MUTEX_INITIALIZER;
char *net_download(const char *url, int t) {
  char buf[600];
  const char *p;
  char id[16] = "";
  (void)t;
  if (strstr(url, "/manifest.json")) return strdup(MANIFEST);
  p = strstr(url, "/catalog/movie/");
  if (!p) return NULL;
  snprintf(id, sizeof id, "%.5s", p + 15);
  pthread_mutex_lock(&pedLock);
  if (requestsCatalog < 64) snprintf(requests[requestsCatalog], sizeof requests[0], "%s", id);
  requestsCatalog++;
  pthread_mutex_unlock(&pedLock);
  snprintf(buf, sizeof buf,
           "{\"metas\":[{\"id\":\"tt%s1%s\",\"type\":\"movie\",\"name\":\"%s %s 1\",\"poster\":\"p.jpg\"},"
           "{\"id\":\"tt%s2%s\",\"type\":\"movie\",\"name\":\"%s %s 2\",\"poster\":\"p.jpg\"}]}",
           id + 4, owner, id, owner, id + 4, owner, id, owner);
  return strdup(buf);
}
char *net_download_with(const char *u, int t, const char *const *c) { (void)c; return net_download(u, t); }
static int wasRequest(const char *id) {
  int i, r = 0;
  pthread_mutex_lock(&pedLock);
  for (i = 0; i < requestsCatalog && i < 64; i++) if (!strcmp(requests[i], id)) r++;
  pthread_mutex_unlock(&pedLock);
  return r;
}

// ------------------------------------------------ "the sync" between the network and the end
enum { NOTHING, COLLECTION_NO_EFFECT, COLLECTION_SWALLOWS, LOG_GROWS, SWAP_OWNER };
static volatile int changeArmed = NOTHING;
int trakt_list(const char *q, CatItem *s, int m) { (void)q; (void)s; (void)m; return 0; }
int simkl_plantowatch(CatItem *s, int m) {
  (void)s; (void)m;
  switch (changeArmed) {
    case COLLECTION_NO_EFFECT: assert(col_set_json(COLLECTION_FOREIGN) > 0); break;
    case COLLECTION_SWALLOWS:     assert(col_set_json(COLLECTION_SWALLOWS_A) > 0); break;
    case SWAP_OWNER:         snprintf(owner, sizeof owner, "dono-B"); break;
    default: break;
  }
  changeArmed = NOTHING;
  return 0;
}

// ------------------------------------------------------------- rows.c
// Only the registry, which is what the assembly and the home rewrite on their own.
static char log_[64][192];
static int nLog;
// Stubs for the quota choice (#126): nothing chosen on the TV, and the log of the
// catalogs outside the quota does not matter to this test.
int row_chosen(const char *c) { (void)c; return -1; }
void row_register_if_fits(const char *c, const char *t, const char *a,
                             const char *tp) { (void)c; (void)t; (void)a; (void)tp; }
void row_register(const char *c, const char *t, const char *a, const char *tp, int items) {
  int i;
  (void)t; (void)a; (void)tp; (void)items;
  for (i = 0; i < nLog; i++) if (!strcmp(log_[i], c)) return;
  if (nLog < 64) snprintf(log_[nLog++], sizeof log_[0], "%s", c);
}
int   row_n(void)                          { return nLog; }
const char *row_key(int i)               { return (i >= 0 && i < nLog) ? log_[i] : ""; }
int   row_line_hidden(int i)              { (void)i; return 0; }
int   row_line_kind(int i)                { (void)i; return ROW_KIND_AUTO; }
int   row_line_size(int i)                 { (void)i; return ROW_SIZE_DEFAULT; }
void  row_write_log(void)            { }
int   row_prune_catalogs(const char *const *ids, const char *const *bases, int n,
                          int profileDaList) {
  (void)ids; (void)bases; (void)n; (void)profileDaList; return 0; }
int   row_addon_new(const char *id, const char *base) { (void)id; (void)base; return 0; }
int   addons_profile_da_list(void)         { return 0; }
int   row_limit(void)                     { return 3; }
const char *row_hero_source(void)           { return "auto"; }
int   row_hidden(const char *c)            { (void)c; return 0; }
// With collections in the account only the catalogs chosen there make rows, or
// the ones switched on here (issue #18): these are, so what counts is the order
// things arrive in.
int   row_on_local(const char *c)          { (void)c; return 1; }
int   row_has_order(void)                  { return 0; }
int   row_merge(const char *const *c, int n, int *s, int m) {
  int i; (void)c; for (i = 0; i < n && i < m; i++) s[i] = i; return i; }

// ------------------------------------------------------------------ o resto
static volatile int layouts;
void  milestone(const char *n)                 { if (!strcmp(n, "montar: inicio")) layouts++; }
void  SDL_Delay(Uint32 ms)                 { usleep(ms * 1000); }
int   settings_lang_english(void)          { return 0; }
int   settings_cw_order(void)               { return 0; }   // Padrao (issue #127)
int   settings_cw_show_not_shown(void) { return 1; }
int   settings_cw_on(void)              { return 1; }
int   settings_cw_style(void)              { return 0; }
int   settings_posters_landscape(void)      { return 0; }
int   settings_labels_poster(void)         { return 1; }
int   settings_hero_source(void)             { return 0; }
int   settings_cw_source(void)               { return 0; }
int   settings_tmdb_on(void)            { return 0; }
int   settings_tmdb_basic(void)            { return 0; }
int   settings_tmdb_art(void)              { return 0; }
int   settings_tmdb_cast(void)            { return 0; }
int   settings_tmdb_cw(void)                { return 0; }
const char *settings_tmdb_lang(void)      { return "pt-BR"; }
const char *settings_tmdb_key(void)       { return ""; }
const char *i18n(const char *s)            { return s; }
int   simkl_active(void)                    { return 1; }
int   simkl_resume(CatItem *s, int m)   { (void)s; (void)m; return 0; }
int   simkl_e_a_follow(const char *id)     { (void)id; return 0; }
int   settings_saved_no_simkl(void)        { return 1; }   // for simkl_plantowatch to run
int   trakt_decorate_batch(CatItem *s, int n) { (void)s; return n; }
int   trakt_social(CatItem *s, int m)      { (void)s; (void)m; return 0; }
int   trakt_resume(CatItem *s, int m)   { (void)s; (void)m; return 0; }
int   trakt_e_a_follow(const char *id)     { (void)id; return 0; }
const char *cloud_trakt_client(void)      { return ""; }
int   art_fallback_register(const char *url, const char *imdb, int poster) {
  (void)url; (void)imdb; (void)poster; return 1; }

// ------------------------------------------------------------------ the test
// Quiet = no assembly in flight for 300 ms in a row: the end of build() zeroes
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

static int hasRow(const char *catId) {
  int r;
  for (r = 0; r < cat_n_rows(); r++)
    if (!strcmp(cat_row(r)->catId, catId)) return 1;
  return 0;
}
static int rowsInScreen(void) { return cat_n_rows(); }
static void list_all(const char *label2) {
  int r;
  printf("    %s:", label2);
  for (r = 0; r < cat_n_rows(); r++) printf(" %s(%d)", cat_row(r)->catId, cat_row(r)->n);
  printf("\n");
}
static int cacheEmDisk(void) {
  char p[PATH_MAX + 64]; struct stat st;
  pathGiven(p, sizeof p, "catalogo-rede.bin");
  return stat(p, &st) == 0;
}
static void eraseCache(void) {
  char p[PATH_MAX + 64]; pathGiven(p, sizeof p, "catalogo-rede.bin"); unlink(p);
}
static void resetRequests(void) {
  pthread_mutex_lock(&pedLock); requestsCatalog = 0; pthread_mutex_unlock(&pedLock);
}
// Every catalog row item on screen came from owner `quem`.
static int itemsSoOf(const char *who) {
  int r, i;
  for (r = 0; r < cat_n_rows(); r++) {
    const CatRow *f = cat_row(r);
    for (i = 0; i < f->n; i++)
      if (!strstr(cat_item(f->ini + i)->title_text, who)) return 0;
  }
  return 1;
}

int main(void) {
  const char *tmp = getenv("TMPDIR");
  snprintf(dirData, sizeof dirData, "%s/nuvio-montagem-estrutura-%d",
           tmp && *tmp ? tmp : "/tmp", (int)getpid());
  assert(mkdir(dirData, 0700) == 0);
  desc_tmdb(dirData);      // and it is what holds the discovery's folder (dirArtDesc)
  home_state_start();

  // ---------------------------------------------------------------- caso 1
  printf("==> colecoes chegando no meio, com o buscado bastando\n");
  changeArmed = COLLECTION_NO_EFFECT;
  desc_start();
  waitQuiet();
  list_all("tela");
  assert(layouts == 1);                     // nothing discarded, nothing redone
  assert(rowsInScreen() == 3 && hasRow("cat_a") && hasRow("cat_b") &&
         hasRow("cat_c"));
  assert(requestsCatalog == 3);
  assert(cacheEmDisk());
  assert(home_state_context_valid() && home_state_has_row(AID "_movie_cat_a"));
  // O "proximo arranque": mesma conta, mesmas colecoes (agora locais).
  home_state_start();
  assert(home_state_context_valid());       // snapshot salvo sob a estrutura final
  cat_set_all(NULL, 0, NULL, 0);
  assert(cat_read_cache(dirData) == 1 && cat_n_rows() == 3);
  puts("ok  structure in the middle: one build, rows on screen, snapshot and cache valid");

  // ---------------------------------------------------------------- caso 2
  printf("\n==> colecao que engole uma fileira ja buscada\n");
  layouts = 0; resetRequests();
  changeArmed = COLLECTION_SWALLOWS;
  desc_repeat();
  waitQuiet();
  list_all("tela");
  // Two rounds, and NONE discarded: the first published, the second only
  // exists to bring the catalog the collection freed up.
  assert(layouts == 2);
  assert(rowsInScreen() == 3 && !hasRow("cat_a") && hasRow("cat_b") &&
         hasRow("cat_c") && hasRow("cat_d"));
  assert(wasRequest("cat_d") == 1);
  assert(cacheEmDisk());
  puts("ok  structure that asks for a new catalog: publishes first, then one network cycle");

  // ---------------------------------------------------------------- caso 3
  printf("\n==> registro de fileiras crescendo nao conta como mudanca\n");
  { HomeContext a, b;
    home_state_context(&a);
    row_register("collection_nova", "Nova", "", "", 3);
    home_state_context(&b);
    assert(home_state_changes(&a, &b) == 0); }
  puts("ok  fil_registrar without the person's choice doesn't change the signature");

  // ---------------------------------------------------------------- caso 4
  printf("\n==> troca de dono no meio continua descartando\n");
  layouts = 0; resetRequests();
  eraseCache();
  changeArmed = SWAP_OWNER;
  desc_repeat();
  waitQuiet();
  list_all("tela");
  assert(layouts == 2);                     // descartada e refeita
  assert(rowsInScreen() == 3 && itemsSoOf("dono-B"));
  assert(cacheEmDisk());
  cat_set_all(NULL, 0, NULL, 0);
  assert(cat_read_cache(dirData) == 1 && itemsSoOf("dono-B"));
  snprintf(owner, sizeof owner, "dono-A");
  assert(cat_read_cache(dirData) == 0);       // and B's does not serve A
  puts("ok  identity in the middle: discards, and nothing of the previous owner on screen or in the cache");

  puts("montagem_estrutura: tudo ok");
  return 0;
}
