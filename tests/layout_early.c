// TRAKT DOES NOT WAIT FOR THE ADDONS, AND THE CONDEMNED ROUND DOES NOT GO ALL THE WAY.
//
// Log from the owner's C9 (1.4.6-dev, master), choosing profile 1:
//   ~315s montar: inicio
//   ~315s [sync] addons: perfil 1 (ativo 1) -> 12 line(s)
//   ~315s [desc] remontagem pedida; roda ao fim do ciclo atual
//   ~345s manifestos lidos                        (30 s de manifestos)
//   ~357s [rede] falha 28 em <catalogo>           (um catalogo no timeout)
//   ~360s [trakt] watchlist: 112 ; collection: 98 (45 s depois do perfil)
//   ~360s [desc] montagem descartada: remontagem pedida no meio; recomecando
//   ~360s montar: inicio                          (segunda volta inteira)
//
// The whole of discovery.c via #include, the real build(), with the real catalog.c,
// home_state.c, collections.c and cat_order.c (the same arrangement as
// tests/layout_struct.c). Only the network, Trakt and rows.c are stubs.
//
//   1. package items without rows do not prevent progressive publication;
//   2. more than 12 addons have manifests prepared, including with a partial cache;
//   3. new addons AFTER the list was read: condemns, stops waiting for the
//      catalogs, restarts;
//   4. empty screen: watchlist on screen WHILE the catalogs are still on the network,
//      and in the end a single copy of each title;
//   5. whole home on screen: the new list is merged (mark + append) without
//      waiting for the catalogs;
//   6. a hanging catalog does not hold the round: publishes without it and moves on.
//
//   bash tests/layout_early.sh      (SANITIZE=1 for ASan/UBSan)
#include <assert.h>
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>
int art_fallback_episodes(const char *imdb, const char *body_text) { (void)imdb; (void)body_text; return 0; }

#include "../src/discovery.c"

#define BASE "https://addon.example/abc"
#define AID  "app.addon.demo"

static const char *MANIFEST =
  "{\"id\":\"" AID "\",\"name\":\"Addon\",\"resources\":[\"catalog\"],\"catalogs\":["
  "{\"type\":\"movie\",\"id\":\"cat_a\",\"name\":\"Cat A\"},"
  "{\"type\":\"movie\",\"id\":\"cat_b\",\"name\":\"Cat B\"},"
  "{\"type\":\"movie\",\"id\":\"cat_c\",\"name\":\"Cat C\"},"
  "{\"type\":\"movie\",\"id\":\"cat_d\",\"name\":\"Cat D\"},"
  "{\"type\":\"movie\",\"id\":\"cat_e\",\"name\":\"Cat E\"},"
  "{\"type\":\"movie\",\"id\":\"cat_f\",\"name\":\"Cat F\"}]}";

// ------------------------------------------------------------ a identidade
static char dirData[PATH_MAX];
const char *session_user(void)  { return "dono"; }
int         profiles_active(void)    { return 1; }
int         profiles_needs_choose(void) { return 0; }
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

// ------------------------------------------------------------------ the addon
// The "new" list in case 1 changes the addon's URL (another token in the path, as
// the account does): that is what makes the manifest dropped with the old one useless.
static volatile unsigned versionAddons = 1;
static int nAddonsStub = 1;
static char basesStub[32][96];
#define BASE_NEW BASE "-v2"
static const char *baseCurrent(void)     { return versionAddons > 1 ? BASE_NEW : BASE; }
int   addons_n(void)                   { return nAddonsStub; }
int   addons_has_catalog(int i)       { (void)i; return 1; }
const char *addons_base(int i)         { return nAddonsStub == 1 ? baseCurrent() : basesStub[i]; }
int   addons_active(int i)              { (void)i; return 1; }
const char *addons_id_manifest(int i) { (void)i; return AID; }
const char *addons_name(int i)         { (void)i; return "Addon"; }
unsigned addons_version(void)           { return versionAddons; }
const char *addons_base_by_id(const char *id) { return id && !strcmp(id, AID) ? baseCurrent() : ""; }
void  addons_manifest_read(int i, const char *c) { (void)i; (void)c; }

// ------------------------------------------------------------------ o relogio
static unsigned long long nowMs(void) {
  struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
  return (unsigned long long)t.tv_sec * 1000ull + (unsigned long long)t.tv_nsec / 1000000ull;
}

// ------------------------------------------------------------------ a rede
enum { NOTHING, ADDONS_IN_1A_ROW, WAIT_LIST, HANG_C };
static volatile int armedCatalog = NOTHING;
static volatile int listSawBeforeOfCatalog = -1;
static char imdbExpected[32];
static volatile int requestsCatalog, hanging;
static volatile int requestsManifest;
// Manifest downloaded ON THE ASSEMBLY THREAD = readManifest's serial net_download,
// and not the maniDrop threads.
static pthread_t threadDaLayout;
static volatile int hasThreadDaLayout, manifestsEmSeries;
static pthread_mutex_t pedLock = PTHREAD_MUTEX_INITIALIZER;

static int imdbInScreen(const char *imdb, int (*field)(const CatItem *)) {
  int i, k = 0;
  for (i = 0; i < cat_n(); i++) {
    const CatItem *c = cat_item(i);
    if (c && !strcmp(c->imdb, imdb) && (!field || field(c))) k++;
  }
  return k;
}
static int ehInList(const CatItem *c) { return c->inList; }

char *net_download(const char *url, int t) {
  char buf[600];
  const char *p;
  char id[16] = "";
  int armed;
  (void)t;
  if (strstr(url, "/manifest.json")) {
    __atomic_add_fetch(&requestsManifest, 1, __ATOMIC_SEQ_CST);
    if (hasThreadDaLayout && pthread_equal(pthread_self(), threadDaLayout))
      __atomic_add_fetch(&manifestsEmSeries, 1, __ATOMIC_SEQ_CST);
    return strdup(MANIFEST);
  }
  p = strstr(url, "/catalog/movie/");
  if (!p) return NULL;
  snprintf(id, sizeof id, "%.5s", p + 15);
  pthread_mutex_lock(&pedLock);
  requestsCatalog++;
  armed = armedCatalog;
  if (armed == ADDONS_IN_1A_ROW || armed == WAIT_LIST) armedCatalog = NOTHING;
  pthread_mutex_unlock(&pedLock);
  if (armed == ADDONS_IN_1A_ROW) {
    // The list HAS ALREADY been read: it is the case that has to condemn the round.
    desc_repeat_addons();
  } else if (armed == WAIT_LIST) {
    // THE CATALOG HOLDS THE RESPONSE until the watchlist shows up on screen (or 3 s).
    // If it only came in at the end, as before, this would wait the 3 s in vain.
    int i, saw = 0;
    for (i = 0; i < 300 && !saw; i++) {
      saw = imdbInScreen(imdbExpected, ehInList) > 0;
      if (!saw) usleep(10000);
    }
    listSawBeforeOfCatalog = saw;
  } else if (armed == HANG_C && !strcmp(id, "cat_c")) {
    __atomic_add_fetch(&hanging, 1, __ATOMIC_SEQ_CST);
    usleep(2500 * 1000);          // well above the test's wait cap
    __atomic_sub_fetch(&hanging, 1, __ATOMIC_SEQ_CST);
  }
  snprintf(buf, sizeof buf,
           "{\"metas\":[{\"id\":\"tt%s1\",\"type\":\"movie\",\"name\":\"%s 1\",\"poster\":\"p.jpg\"},"
           "{\"id\":\"tt%s2\",\"type\":\"movie\",\"name\":\"%s 2\",\"poster\":\"p.jpg\"}]}",
           id + 4, id, id + 4, id);
  return strdup(buf);
}
char *net_download_with(const char *u, int t, const char *const *c) { (void)c; return net_download(u, t); }

// ------------------------------------------------------------------ o Trakt
static char listWl[4][32];
static int nListWl;
static volatile int listsRequested;
int trakt_list(const char *q, CatItem *s, int m) {
  int i;
  if (strcmp(q, "watchlist")) return 0;
  __atomic_add_fetch(&listsRequested, 1, __ATOMIC_SEQ_CST);
  for (i = 0; i < nListWl && i < m; i++) {
    memset(&s[i], 0, sizeof s[i]);
    snprintf(s[i].imdb, sizeof s[i].imdb, "%s", listWl[i]);
    snprintf(s[i].kind, sizeof s[i].kind, "movie");
    snprintf(s[i].title_text, sizeof s[i].title_text, "Lista %s", listWl[i]);
    snprintf(s[i].poster, sizeof s[i].poster, "p.jpg");
    s[i].inList = 1;
  }
  return i;
}
// The "sync" that arrives between Trakt and the reading of the addon list.
enum { S_NOTHING, S_ADDONS, S_CREDENTIAL };
static volatile int armedSocial = S_NOTHING;
int trakt_social(CatItem *s, int m) {
  int a = armedSocial;
  (void)s; (void)m;
  armedSocial = S_NOTHING;
  threadDaLayout = pthread_self(); hasThreadDaLayout = 1;
  // New list = new version: the manifest dropped at the start no longer serves.
  if (a == S_ADDONS) { versionAddons++; desc_repeat_addons(); }
  else if (a == S_CREDENTIAL) desc_repeat();
  return 0;
}

// ------------------------------------------------------------- rows.c
static char log_[64][192];
static int nLog;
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
// Stubs for the quota choice (#126), as in homejanelas.c.
int row_chosen(const char *c) { (void)c; return -1; }
void row_register_if_fits(const char *c, const char *t, const char *a,
                             const char *tp) { (void)c; (void)t; (void)a; (void)tp; }
const char *row_hero_source(void)           { return "auto"; }
int   row_hidden(const char *c)            { (void)c; return 0; }
int   row_on_local(const char *c)       { (void)c; return 0; }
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
int   settings_cw_source(void)               { return AJ_CWF_ACCOUNT; }
int   settings_tmdb_on(void)            { return 0; }
int   settings_tmdb_basic(void)            { return 0; }
int   settings_tmdb_art(void)              { return 0; }
int   settings_tmdb_cast(void)            { return 0; }
int   settings_tmdb_cw(void)                { return 0; }
const char *settings_tmdb_lang(void)      { return "pt-BR"; }
const char *settings_tmdb_key(void)       { return ""; }
const char *i18n(const char *s)            { return s; }
int   simkl_active(void)                    { return 0; }
int   simkl_resume(CatItem *s, int m)   { (void)s; (void)m; return 0; }
int   simkl_e_a_follow(const char *id)     { (void)id; return 0; }
int   simkl_plantowatch(CatItem *s, int m) { (void)s; (void)m; return 0; }
int   settings_saved_no_simkl(void)        { return 0; }
int   trakt_decorate_batch(CatItem *s, int n) { (void)s; return n; }
int   trakt_resume(CatItem *s, int m)   { (void)s; (void)m; return 0; }
int   trakt_e_a_follow(const char *id)     { (void)id; return 0; }
const char *cloud_trakt_client(void)      { return ""; }
int   art_fallback_register(const char *url, const char *imdb, int poster) {
  (void)url; (void)imdb; (void)poster; return 1; }

// ------------------------------------------------------------------ o teste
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
static void list_all(const char *label2) {
  int r;
  printf("    %s:", label2);
  for (r = 0; r < cat_n_rows(); r++) printf(" %s(%d)", cat_row(r)->catId, cat_row(r)->n);
  printf("  [%d itens]\n", cat_n());
}
static void reset(void) {
  layouts = 0;
  pthread_mutex_lock(&pedLock); requestsCatalog = 0; pthread_mutex_unlock(&pedLock);
}

int main(void) {
  { CatItem cw = {0}, addon = {0};
    snprintf(cw.imdb, sizeof cw.imdb, "tt1196946:1:1");
    snprintf(cw.kind, sizeof cw.kind, "series");
    snprintf(cw.title_text, sizeof cw.title_text, "The Mentalist");
    snprintf(cw.logo, sizeof cw.logo, "logo-ingles.png");
    snprintf(cw.synopsis, sizeof cw.synopsis, "English overview");
    cw.progress = 42; cw.season = 1; cw.episode2 = 1;
    snprintf(addon.imdb, sizeof addon.imdb, "tt1196946");
    snprintf(addon.kind, sizeof addon.kind, "series");
    snprintf(addon.title_text, sizeof addon.title_text, "O Mentalista");
    snprintf(addon.synopsis, sizeof addon.synopsis, "Sinopse em portugues");
    mergeMetaOfCatalog(&cw, 1, NULL, &addon, 1);
    assert(!strcmp(cw.title_text, "O Mentalista"));
    assert(!strcmp(cw.synopsis, "Sinopse em portugues"));
    assert(!cw.logo[0] && cw.progress == 42 && cw.season == 1 && cw.episode2 == 1);
  }
  const char *tmp = getenv("TMPDIR");
  snprintf(dirData, sizeof dirData, "%snuvio-montagem-cedo-%d",
           tmp && *tmp ? tmp : "/tmp/", (int)getpid());
  assert(mkdir(dirData, 0700) == 0);
  desc_tmdb(dirData);
  home_state_start();
  // The app opens with sample items, but without account rows. This still
  // needs to be treated as a first load so the addon is published early.
  { CatItem package = {0};
    snprintf(package.imdb, sizeof package.imdb, "ttpacote");
    snprintf(package.title_text, sizeof package.title_text, "Exemplo");
    cat_set_all(&package, 1, NULL, 0);
  }
  assert(cat_n() == 1 && cat_n_rows() == 0);

  // ---------------------------------------------------------------- case 4
  // First, with only the package's sample on screen.
  printf("==> pacote sem fileiras: watchlist na tela antes dos catalogos\n");
  nListWl = 2;
  snprintf(listWl[0], sizeof listWl[0], "ttW1");
  snprintf(listWl[1], sizeof listWl[1], "ttW2");
  snprintf(imdbExpected, sizeof imdbExpected, "ttW1");
  armedCatalog = WAIT_LIST;
  reset();
  desc_start();
  waitQuiet();
  list_all("tela");
  assert(listSawBeforeOfCatalog == 1);
  assert(layouts == 1 && listsRequested == 1);
  assert(cat_n_rows() == 3 && hasRow("cat_a") && hasRow("cat_b") && hasRow("cat_c"));
  // The tail draft of the partial publications does not become an extra copy.
  assert(imdbInScreen("ttW1", ehInList) == 1 && imdbInScreen("ttW2", ehInList) == 1);
  assert(!partialInScreen);
  puts("ok  watchlist on screen while the catalogs are on the network; one copy at the end");

  // ---------------------------------------------------------------- caso 5
  printf("\n==> home inteira na tela: lista nova mesclada sem esperar catalogo\n");
  nListWl = 3;
  snprintf(listWl[2], sizeof listWl[2], "ttW3");
  snprintf(imdbExpected, sizeof imdbExpected, "ttW3");
  listSawBeforeOfCatalog = -1;
  armedCatalog = WAIT_LIST;
  reset();
  desc_repeat();
  waitQuiet();
  list_all("tela");
  assert(listSawBeforeOfCatalog == 1);
  assert(layouts == 1);
  assert(imdbInScreen("ttW1", ehInList) == 1 && imdbInScreen("ttW3", ehInList) == 1);
  assert(cat_n_rows() == 3);
  puts("ok  silent lap: marks and adds the list before the end, final publish without a duplicate");

  // ---------------------------------------------------------------- caso 3
  printf("\n==> addons novos depois de a lista ser lida\n");
  armedCatalog = ADDONS_IN_1A_ROW;
  reset();
  desc_repeat();
  waitQuiet();
  list_all("tela");
  assert(layouts == 2);
  assert(cat_n_rows() == 3 && hasRow("cat_a") && hasRow("cat_b") && hasRow("cat_c"));
  puts("ok  list already read: the lap is condemned and restarts with the new one");

  // ---------------------------------------------------------------- caso 6
  printf("\n==> um catalogo pendurado nao segura a rodada\n");
  { unsigned long long t0;
    int i;
    armedCatalog = HANG_C;
    reset();
    t0 = nowMs();
    desc_repeat();
    waitQuiet();
    list_all("tela");
    printf("    volta em %llu ms (o pendurado leva 2500)\n", nowMs() - t0 - 300);
    // cat_c was left out in this round (or with the previous row, which the snapshot
    // keeps) and the next round brought cat_d into the slot that was left.
    assert(nowMs() - t0 < 2500 + 300);
    assert(__atomic_load_n(&hanging, __ATOMIC_SEQ_CST) == 1);
    assert(hasRow("cat_a") && hasRow("cat_b"));
    // The dropped thread ends later, on its own, without writing into anyone's memory
    // (SANITIZE=1 checks).
    for (i = 0; i < 400 && __atomic_load_n(&hanging, __ATOMIC_SEQ_CST); i++) usleep(10000);
    assert(hanging == 0);
    usleep(50000);
    armedCatalog = NOTHING; }
  puts("ok  catalogo lento largado: a home segue, o fio termina sozinho");

  // More addons than the old cap of 12: all manifests must have been
  // prepared. In a second round, even with the first ones in the cache, the
  // remaining ones are still downloaded by the threads.
  nAddonsStub = 17;
  for (int i = 0; i < nAddonsStub; i++)
    snprintf(basesStub[i], sizeof basesStub[i], "https://addon.example/%d", i);
  for (int back = 0; back < 2; back++) {
    int before = __atomic_load_n(&requestsManifest, __ATOMIC_SEQ_CST);
    maniDrop();
    for (int i = 0; i < nAddonsStub; i++) {
      char url[128];
      char *body_text;
      snprintf(url, sizeof url, "%s/manifest.json", basesStub[i]);
      body_text = maniTake(url);
      assert(body_text && !strcmp(body_text, MANIFEST));
      free(body_text);
    }
    { int requests = __atomic_load_n(&requestsManifest, __ATOMIC_SEQ_CST) - before;
      assert(back == 0 ? requests == 17 : requests > 0 && requests < 17);
    }
  }
  puts("ok  17 manifests preparados, inclusive apos cache parcial");

  puts("montagem_cedo: tudo ok");
  return 0;
}
