// A MONTAGEM DE "CONTINUAR ASSISTINDO" OBEDECE A ORDENACAO (issue #127).
// Part of tests/cw_order.sh: includes src/discovery.c, like tests/cwremover.c,
// with a fake "Trakt" that returns paused and "up next" with past and
// future premieres. It checks, per mode, the order montarContinuar delivers, which it
// publishes as upcoming (cwo_e_future, which home uses to split the row) and the
// `showUnairedNextUp` desligado tirando os futuros de vez.
//
//   bash tests/cw_order.sh
// Doubles of the home state (Codex merge): no valid snapshot here, which is
// the case of a first startup — removal is what this test checks.
#include "../src/home_state.h"
unsigned home_state_gen(void) { return 1; }
int home_state_context_valid(void) { return 0; }
int home_state_has_row(const char *key2) { (void)key2; return 0; }
int home_state_order_row(const char *key2) { (void)key2; return -1; }
int home_state_save_if_gen(const CatRow *rows_, int n, unsigned g) { (void)rows_; (void)n; (void)g; return 1; }
int home_state_identity_gen(unsigned g, char *owner, unsigned sizeOwner, int *profile) {
  (void)g; if (owner && sizeOwner) owner[0] = 0; if (profile) *profile = 0; return 0; }
int art_fallback_episodes(const char *imdb, const char *body_text) { (void)imdb; (void)body_text; return 0; }

#include "../src/discovery.c"
#include "../src/watch_service.c"
#include <assert.h>
#include <stdio.h>
#include <unistd.h>
#define CONT_MAX 50 /* Small fixtures below; large history is allocated separately. */

// --- DUBLES: so fazem discovery.c linkar (o conjunto de tests/cateps.c) -----
int         settings_lang_english(void) { return 0; }
const char *i18n(const char *s)         { return s; }
const char *data_dir(void)             { return ""; }
const char *session_user(void)        { return ""; }
int         profiles_active(void)          { return 1; }
int         profiles_needs_choose(void) { return 0; }
char *data_read(const char *name_str)                 { (void)name_str; return NULL; }
int   data_write(const char *name_str, const char *c) { (void)name_str; (void)c; return 1; }
int   data_erase(const char *name_str)              { (void)name_str; return 1; }
void  SDL_Delay(Uint32 ms)                 { usleep(ms * 1000); }
static int sourceTest = AJ_CWF_BOTH;
int   settings_cw_source(void)               { return sourceTest; }
int   settings_tmdb_on(void)            { return 0; }
int   settings_tmdb_basic(void)            { return 0; }
int   settings_tmdb_art(void)              { return 0; }
const char *settings_tmdb_lang(void)      { return "pt-BR"; }
const char *settings_tmdb_key(void)       { return ""; }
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
// Doubles for the quota choice (#126): nothing chosen on the TV, and the log of
// catalogs outside the quota doesn't matter to this test.
int row_chosen(const char *c) { (void)c; return -1; }
void row_register_if_fits(const char *c, const char *t, const char *a,
                             const char *tp) { (void)c; (void)t; (void)a; (void)tp; }
void  row_register(const char *c, const char *t, const char *a,
                    const char *tp, int items) {
  (void)c; (void)t; (void)a; (void)tp; (void)items;
}
// Context in parts (home_state.h, 1.4.5): constant here, so nothing changes
// in the middle of the build and its end follows the usual path.
void home_state_context(HomeContext *c) { *c = (HomeContext){0}; c->profile = 1; }
int home_state_changes(const HomeContext *a, const HomeContext *b) { (void)a; (void)b; return 0; }
const char *home_state_changes_text(int m, char *b, unsigned t) { (void)m; if (b && t) b[0] = 0; return b; }
int   row_has_order(void)                  { return 0; }
int   row_merge(const char *const *c, int n, int *s, int m) {
  int i; (void)c; for (i = 0; i < n && i < m; i++) s[i] = i; return i;
}
void  milestone(const char *n)                 { (void)n; }
int   simkl_active(void)                    { return 0; }
int   simkl_resume(CatItem *s, int m)   { (void)s; (void)m; return 0; }
int   simkl_plantowatch(CatItem *s, int m) { (void)s; (void)m; return 0; }
int   settings_saved_no_simkl(void)        { return 0; }
int   trakt_decorate_batch(CatItem *s, int n) { (void)s; return n; }
int   trakt_list(const char *q, CatItem *s, int m) { (void)q; (void)s; (void)m; return 0; }
int   trakt_social(CatItem *s, int m)      { (void)s; (void)m; return 0; }
const char *cloud_trakt_client(void)      { return ""; }
static int addonAvailable = 1;
int   addons_n(void)                       { return addonAvailable; }
int   addons_has_catalog(int i)           { (void)i; return 1; }
int   addons_has_meta(int i)               { (void)i; return 1; }
const char *addons_base(int i)             { (void)i; return "https://metadata.test"; }
const char *addons_id_manifest(int i)     { (void)i; return ""; }
const char *addons_name(int i)             { (void)i; return "addon"; }
unsigned addons_version(void)               { return 1; }
const char *addons_base_by_id(const char *id) { (void)id; return ""; }
int addons_build_url(int i, const char *resource, char *dst, size_t size) {
  (void)i; (void)resource; if (size) dst[0] = 0; return 0; }
void  addons_manifest_read(int i, const char *body_text) { (void)i; (void)body_text; }
static int exactLizzieMetadata;
static int tmdbLizzieTest;
static int cinemetaMonster;
static char together[800];   // ttPair: two episodes out together in five hours, a third next week
char *net_download(const char *u, int t)    {
  (void)t;
  if(exactLizzieMetadata&&strstr(u,"tmdb%3A299939"))return strdup("{\"meta\":{\"id\":\"tmdb:299939\",\"name\":\"Monstro: A História de Lizzie Borden\",\"poster\":\"lizzie-fresh.jpg\"}}");
  if (tmdbLizzieTest && strstr(u, "/tv/299939?"))
    return strdup("{\"name\":\"Monstro: A História de Lizzie Borden\",\"poster_path\":\"/lizzie-red.jpg\",\"backdrop_path\":\"/lizzie-bg.jpg\"}");
  if (cinemetaMonster && strstr(u, "v3-cinemeta.strem.io/meta/series/tt13207736.json"))
    return strdup("{\"meta\":{\"id\":\"tt13207736\",\"name\":\"Monster\",\"poster\":\"monster.jpg\"}}");
  if (strstr(u, "metadata.test/meta/series/tt13207736.json"))
    return strdup("{\"meta\":{\"id\":\"tt13207736\",\"name\":\"Monster\",\"poster\":\"monster.jpg\",\"runtime\":\"52 min\"}}");
  // Two seasons of three, on air years ago, and a third that starts in the future.
  if (strstr(u, "metadata.test/meta/series/ttAgain.json"))
    return strdup("{\"meta\":{\"id\":\"ttAgain\",\"name\":\"Again\",\"poster\":\"again.jpg\",\"videos\":["
      "{\"season\":0,\"episode\":9,\"title\":\"Special\",\"released\":\"2010-01-01T00:00:00.000Z\"},"
      "{\"season\":1,\"episode\":1,\"title\":\"One\",\"released\":\"2010-01-01T00:00:00.000Z\"},"
      "{\"season\":1,\"episode\":2,\"title\":\"Two\",\"released\":\"2010-01-02T00:00:00.000Z\"},"
      "{\"season\":1,\"episode\":3,\"title\":\"Three\",\"released\":\"2010-01-03T00:00:00.000Z\"},"
      "{\"season\":2,\"episode\":1,\"title\":\"Four\",\"released\":\"2011-01-01T00:00:00.000Z\"},"
      "{\"season\":2,\"episode\":2,\"title\":\"Five\",\"released\":\"2011-01-02T00:00:00.000Z\"}"
      ",{\"season\":3,\"episode\":1,\"title\":\"New\",\"released\":\"2999-01-01T00:00:00.000Z\"}]}}");
  if (strstr(u, "metadata.test/meta/series/ttPair.json")) return strdup(together);
  if (strstr(u, "metadata.test/meta/"))
    return strdup("{\"meta\":{\"name\":\"Título do addon\",\"description\":\"Sinopse do addon\",\"poster\":\"poster.png\"}}");
  return NULL;
}
char *net_download_with(const char *u, int t, const char *const *c) {
  (void)c; return net_download(u, t); }
int   art_fallback_register(const char *url, const char *imdb, int poster) {
  (void)url; (void)imdb; (void)poster; return 1; }

static int modeTest = CWO_DEFAULT, notShownTest = 1;
int settings_cw_order(void)                { return modeTest; }
int settings_cw_show_not_shown(void) { return notShownTest; }

// --- O "TRAKT" FALSO ---------------------------------------------------------
// By time (most recent first after the build's sorting):
//   ttA:1:3   a seguir, estreia daqui a 10 dias  (futuro)
//   tt1       pausado
//   ttB:2:1   a seguir, estreia amanha           (futuro)
//   ttC:1:8   a seguir, foi ao ar ontem
//   tt2       pausado
#define DAY (24LL * 60 * 60 * 1000)
static long long nowMs;
typedef struct { const char *id; int follow, prog; long long when, premiereDays; } Fake;
static const Fake FAKE[] = {
  { "ttA:1:3", 1,  0, 900500,  10 },
  { "tt1",     0, 40, 900400,   0 },
  { "ttB:2:1", 1,  0, 900300,   1 },
  { "ttC:1:8", 1,  0, 900200,  -1 },
  { "tt2",     0, 60, 900100,   0 },
};
// BROTHERS (owner's C9, 24/09): Trakt sends 10 items, ALL "up next", and the
// most recent is Brothers S1E6 — which premieres on 21/10. The account has 12 in
// progress, one of them Brothers S1E4 (older than Trakt's S1E6). That's 21
// candidates for 12 places. With the simple slice the upcoming one was always the
// one cut: "Separate upcoming" gave "0 upcoming" and Brothers vanished from home.
static const Fake BROTHERS[] = {
  { "tt6773088:1:6",  1, 0, 900900,  27 },
  { "tt32260680:1:2", 1, 0, 900800,  -2 },
  { "tt10541088:1:2", 1, 0, 900700,  -3 },
  { "tt11691774:1:2", 1, 0, 900600,  -4 },
  { "tt31091039:5:4", 1, 0, 900500,  -5 },
  { "tt31937954:1:3", 1, 0, 900400, -183 },
  { "tt2304589:1:2",  1, 0, 900300,  -6 },
  { "tt13111078:1:2", 1, 0, 900200,  -7 },
  { "tt10986410:1:2", 1, 0, 900100,  -8 },
  { "tt8599532:1:2",  1, 0, 900000,  -9 },
};
static const Fake MONSTERS[] = {
  { "tt13207736:3:2", 0, 42, 990000, 0 },
};
// Roro, 2026-12-23: S6E13 is the show's next episode on Trakt.
static const Fake MODERN[] = {
  { "tt1442437:6:13", 1,  0, 900500, -4000 },
  { "tt1",            0, 40, 900400,     0 },
};
// The same show, half way through S6E12.
static const Fake MODERN_HALF[] = {
  { "tt1442437:6:12", 0, 50, 900500, 0 },
  { "tt1",            0, 40, 900400, 0 },
};
static const Fake *table = FAKE;
static int noDataFirst;   // 1 = o primeiro da tabela vem sem `released`
static int nTable = (int)(sizeof FAKE / sizeof *FAKE);
#define NFAKE nTable
int trakt_e_a_follow(const char *id) {
  int i;
  for (i = 0; i < NFAKE; i++) if (!strcmp(table[i].id, id)) return table[i].follow;
  return 0;
}
int simkl_e_a_follow(const char *id) { (void)id; return 0; }
int trakt_resume(CatItem *s, int m) {
  int i;
  for (i = 0; i < NFAKE && i < m; i++) {
    const Fake *f = &table[i];
    memset(&s[i], 0, sizeof s[i]);
    snprintf(s[i].imdb, sizeof s[i].imdb, "%s", f->id);
    snprintf(s[i].title_text, sizeof s[i].title_text, "English title");
    snprintf(s[i].synopsis, sizeof s[i].synopsis, "English description");
    snprintf(s[i].kind, sizeof s[i].kind, "%s", strchr(f->id, ':') ? "series" : "movie");
    if (strchr(f->id, ':')) sscanf(strchr(f->id, ':') + 1, "%d:%d", &s[i].season, &s[i].episode2);
    s[i].progress = f->prog;
    s[i].resumedMs = f->when;
    // What trakt.c does in the decoration, with Cinemeta's `released`.
    if (f->follow)
      cwo_mark_premiere(f->id, noDataFirst && i == 0 ? CWO_NO_DATA
                                                         : nowMs + f->premiereDays * DAY);
  }
  return i;
}

static long long clockProg(void) { return nowMs; }

static void check(const char *label2, const char *const *expected, int n) {
  CatItem batch[CONT_MAX];
  int k, nc = cw_service_build(batch, CONT_MAX, NULL);
  if (nc != n) { fprintf(stderr, "%s: %d items, expected %d\n", label2, nc, n); exit(1); }
  for (k = 0; k < n; k++)
    if (strcmp(batch[k].imdb, expected[k])) {
      fprintf(stderr, "%s: position %d = %s, expected %s\n", label2, k, batch[k].imdb, expected[k]);
      exit(1);
    }
  for (k = 0; k < n; k++) {
    assert(!strcmp(batch[k].title_text, "Título do addon"));
    assert(!strcmp(batch[k].synopsis, "Sinopse do addon"));
  }
}


static void playedHere(const char *id, int s, int e, double pos, double dur) {
  ProgLog r = {0};
  r.percent = -1; r.profile = 1; r.season = s; r.episode2 = e; r.posSec = pos; r.durSec = dur;
  snprintf(r.contentId, sizeof r.contentId, "%s", id);
  snprintf(r.kind, sizeof r.kind, "%s", e > 0 ? "series" : "movie");
  assert(prog_write_log_local(&r));
}
static const CatItem *cardOf(const CatItem *v, int n, const char *id) {
  for (int i = 0; i < n; i++) if (!strcmp(v[i].imdb, id)) return &v[i];
  return NULL;
}
// AN EPISODE OPENED FOR A FEW SECONDS DOES NOT TAKE ITS SHOW OFF THE ROW,
// whichever source the row has. With "Both" the 4-second record was the newest
// thing known about the show and too short to be shown, so nothing was.
static void fewSeconds(void) {
  CatItem v[CONT_MAX], staged[CONT_MAX];
  const CatItem *c;
  const int sources[] = { AJ_CWF_BOTH, AJ_CWF_TRAKT };
  int n;
  modeTest = CWO_DEFAULT; notShownTest = 1;
  for (int k = 0; k < 2; k++) {
    sourceTest = sources[k];
    table = MODERN; nTable = 2;
    prog_forget_all(); cw_service_reset();
    n = cw_service_build(v, CONT_MAX, NULL);
    assert(n == 2 && (c = cardOf(v, n, "tt1442437")) && c->episode2 == 13 && c->resumeFollowing);
    playedHere("tt1442437", 6, 13, 4, 1290);
    n = cw_service_build(v, CONT_MAX, NULL);
    c = cardOf(v, n, "tt1442437");
    if (!c) { fprintf(stderr, "source %d: the show left the row after 4 seconds\n", sourceTest); exit(1); }
    assert(n == 2 && c->season == 6 && c->episode2 == 13 && c->progress == 1 && c->remainingMin == 21);
    // The provisional row, shown while the details are looked up, has it too.
    assert(cardOf(staged, cw_service_snapshot(staged, CONT_MAX), "tt1442437"));
    // Another episode than the one half way: the show is where it was last
    // opened, as on Trakt and on its own page.
    table = MODERN_HALF;
    n = cw_service_build(v, CONT_MAX, NULL);
    assert(n == 2 && (c = cardOf(v, n, "tt1442437")) && c->episode2 == 13);
    // A title that was not in the row still does not enter it by accident.
    playedHere("ttAccident", 0, 0, 4, 7200);
    n = cw_service_build(v, CONT_MAX, NULL);
    assert(n == 2 && !cardOf(v, n, "ttAccident"));
  }
  // Only the account, no Trakt: what was there before stays.
  sourceTest = AJ_CWF_ACCOUNT;
  prog_forget_all(); cw_service_reset();
  nowMs -= 60000; playedHere("tt1442437", 6, 12, 600, 1290);
  nowMs += 60000; playedHere("tt1442437", 6, 13, 4, 1290);
  n = cw_service_build(v, CONT_MAX, NULL);
  assert(n == 1 && !strcmp(v[0].imdb, "tt1442437") && v[0].season == 6);
  // The same episode again: finished or half way, a replay left in seconds does
  // not erase it. A minute of it does count.
  { ProgLog kept;
    prog_forget_all(); cw_service_reset();
    playedHere("ttHalf", 1, 2, 600, 1290);
    assert(!prog_write_local("ttHalf", 1, 2, 4, 1290));
    assert(prog_by_key("ttHalf_s1e2", &kept) && kept.posSec == 600);
    n = cw_service_build(v, CONT_MAX, NULL);
    assert(n == 1 && !strcmp(v[0].imdb, "ttHalf") && v[0].progress == 46);
    playedHere("ttHalf", 1, 2, 1280, 1290);
    assert(!prog_write_local("ttHalf", 1, 2, 4, 1290));
    assert(prog_by_key("ttHalf_s1e2", &kept) && prog_done(&kept));
    playedHere("ttHalf", 1, 2, 61, 1290);
    assert(prog_by_key("ttHalf_s1e2", &kept) && kept.posSec == 61);
    // Removed from the row and opened again: nothing old to keep.
    prog_remove("ttHalf_s1e2");
    playedHere("ttHalf", 1, 2, 4, 1290);
    assert(prog_by_key("ttHalf_s1e2", &kept) && kept.posSec == 4); }
  prog_forget_all(); cw_service_reset();
  table = FAKE; nTable = (int)(sizeof FAKE / sizeof *FAKE);
  puts("ok few seconds: an episode barely started keeps its show in the row");
}

// A FILM WATCHED TO THE END ON THIS TV says so on its own page, whose item is the Continue
// Watching card (or the copy of it kept by the page once the row has dropped the film). It
// kept "47 min left", the place the last session had started from (Roro, 2026-12-24).
static void finishedFilm(void) {
  CatItem v[CONT_MAX], copy;
  const CatItem *c;
  int n, at;
  sourceTest = AJ_CWF_ACCOUNT; modeTest = CWO_DEFAULT; notShownTest = 1;
  prog_forget_all(); cw_service_reset();
  playedHere("ttFilm", 0, 0, 3300, 6120);
  playedHere("ttShow", 1, 2, 600, 1290);
  n = cw_service_build(v, CONT_MAX, NULL);
  assert(n == 2 && (c = cardOf(v, n, "ttFilm")) && c->resumeManaged && c->remainingMin == 47);
  copy = *c;
  cat_set(v, n);
  nowMs += 60000;
  playedHere("ttShow", 1, 2, 900, 1290);
  playedHere("ttFilm", 0, 0, 6120, 6120);
  cat_reapply_progress();
  at = cat_index_by_imdb("ttFilm");
  assert(at >= 0 && cat_item(at)->progress == 100 && cat_item(at)->remainingMin == 0 && cat_item_watched(cat_item(at)));
  // A show's card stays the watch service's: which episode it points to is not only a matter of time.
  assert(cat_item(cat_index_by_imdb("ttShow"))->posSec == 600);
  at = cat_append(&copy);
  assert(at >= 0 && cat_item(at)->progress == 100 && cat_item(at)->remainingMin == 0);
  // A card from another device, newer than anything here, keeps its place.
  copy.resumedMs = nowMs + 1000;
  at = cat_append(&copy);
  assert(at >= 0 && cat_item(at)->remainingMin == 47);
  cat_reapply_progress();
  assert(cat_item(at)->remainingMin == 47);
  prog_forget_all(); cw_service_reset();
  puts("ok finished film: its page forgets the minutes that were left");
}

// A SHOW SEEN IN FULL AND WATCHED AGAIN stays in the row, on the next episode in order
// (Roro, 2026-12-25). One that is finished stays out.
static int seenThrough;          // ttAgain: everything on air was seen (1), all but S2E2 (2)
static long long trakt_last;     // when Trakt says it was watched last
static unsigned mapRev;          // the map of everything watched: its revision
static int mapHas, traktHas;     // ttAgain S2E2 is in it; Trakt's own answer has it
unsigned watched_ep_revision(void) { return mapRev; }
int trakt_resume_seen(const char *id, int s, int e) { return traktHas && !strcmp(id, "ttAgain") && s == 2 && e == 2; }
int watched_ep_state(const char *id, int season, int episode) {
  if (mapHas && !strcmp(id, "ttAgain") && season == 2 && episode == 2) return 1;
  if (strcmp(id, "ttAgain") || !seenThrough || season > 2) return 0;
  return !(seenThrough == 2 && season == 2 && episode == 2);
}
long long trakt_resume_last_ms(const char *imdb) { return strcmp(imdb, "ttAgain") ? 0 : trakt_last; }
static void playedAgain(int s, int e) {
  ProgLog r = {0};
  r.percent = -1; r.profile = 1; r.season = s; r.episode2 = e; r.posSec = r.durSec = 1290; r.again = 1;
  snprintf(r.contentId, sizeof r.contentId, "ttAgain"); snprintf(r.kind, sizeof r.kind, "series");
  assert(prog_write_log_local(&r));
}
static const CatItem *rowNow(void) {
  static CatItem v[CONT_MAX];
  return cardOf(v, cw_service_build(v, CONT_MAX, NULL), "ttAgain");
}
static void watchedAgain(void) {
  static const Fake LISTED[] = { { "ttAgain:1:3", 1, 0, 900500, -4000 } };
  const int sources[] = { AJ_CWF_BOTH, AJ_CWF_ACCOUNT, AJ_CWF_TRAKT };
  const long long start = nowMs;
  const CatItem *c;
  modeTest = CWO_DEFAULT; notShownTest = 0;   // a season in the future stays out of this row
  for (int k = 0; k < 3; k++) {
    sourceTest = sources[k]; nowMs = start; trakt_last = 0; seenThrough = 1;
    table = MODERN; nTable = 2;
    prog_forget_all(); cw_service_reset();
    playedAgain(1, 2);
    c = rowNow();
    if (!c) { fprintf(stderr, "source %d: the show left the row after an episode watched again\n", sourceTest); exit(1); }
    assert(c->season == 1 && c->episode2 == 3 && !strcmp(c->nameEpisode, "Three") && c->resumeFollowing && c->progress == 0);
    nowMs += 60000; playedAgain(1, 3);         // on to the next season
    assert((c = rowNow()) && c->season == 2 && c->episode2 == 1);
    // The last one: finished. Only the season to come is left.
    nowMs += 60000; playedAgain(2, 2);
    assert(!rowNow());
    // Shown when episodes to come are, with its date.
    notShownTest = 1; assert((c = rowNow()) && c->season == 3 && c->episode2 == 1 && cwo_e_future("ttAgain")); notShownTest = 0;

    // While one on air is still unseen, that one, as Trakt has it.
    prog_forget_all(); cw_service_reset(); seenThrough = 2;
    playedAgain(1, 1);
    assert((c = rowNow()) && c->season == 2 && c->episode2 == 2); seenThrough = 1;

    // Finished somewhere else since, or left alone for more than a month.
    prog_forget_all(); cw_service_reset();
    playedAgain(1, 2); trakt_last = nowMs + 3600000;
    assert(!rowNow()); trakt_last = nowMs + 1000;
    assert(rowNow());
    nowMs += 29 * DAY; assert(rowNow());
    nowMs += 2 * DAY; assert(!rowNow());

    // Seen for the first time, the one before last of all: nothing to watch again.
    nowMs = start; trakt_last = 0;
    prog_forget_all(); cw_service_reset();
    playedHere("ttAgain", 1, 2, 1290, 1290);
    assert(!rowNow());
    // Taken off the row by hand: it stays out until it is played again.
    playedAgain(1, 2); assert(rowNow());
    prog_mark_removed("ttAgain"); assert(!rowNow());
    nowMs += 60000; playedAgain(1, 3); assert(rowNow());
  }
  // Trakt has it too, before and after what this TV played.
  sourceTest = AJ_CWF_TRAKT; nowMs = start; prog_forget_all(); cw_service_reset();
  table = LISTED; nTable = 1;
  assert((c = rowNow()) && c->season == 1 && c->episode2 == 3 && !strcmp(c->nameEpisode, "Three"));
  playedAgain(1, 3);
  assert((c = rowNow()) && c->season == 2 && c->episode2 == 1);
  // An old one of the title does not enter by itself: only what was played last counts.
  table = MODERN; nTable = 2;
  nowMs += 60000; playedAgain(2, 2); assert(!rowNow());
  // The record keeps it: written without it, sent by the account, or finished and started over.
  { ProgLog r;
    prog_forget_all();
    playedAgain(1, 2); assert(prog_write_local("ttAgain", 1, 2, 1200, 1290));
    assert(prog_by_key("ttAgain_s1e2", &r) && r.again);
    r.again = 0; r.lastWatchedMs += 5000; r.posSec = 700; assert(prog_apply_remote(&r));
    assert(prog_by_key("ttAgain_s1e2", &r) && r.again && r.posSec == 700);
    playedHere("ttAgain", 1, 3, 600, 1290); playedHere("ttAgain", 1, 3, 1290, 1290);
    assert(prog_by_key("ttAgain_s1e3", &r) && !r.again);
    playedHere("ttAgain", 1, 3, 1250, 1290); assert(prog_by_key("ttAgain_s1e3", &r) && !r.again);
    playedHere("ttAgain", 1, 3, 90, 1290); assert(prog_by_key("ttAgain_s1e3", &r) && r.again); }
  nowMs = start; seenThrough = 0; notShownTest = 1;
  prog_forget_all(); cw_service_reset();
  table = FAKE; nTable = (int)(sizeof FAKE / sizeof *FAKE);
  puts("ok watched again: the show stays on its next episode, a finished one leaves");
}

static void settle(void) {
  for (int k = 0; k < 2000; k++) {
    pthread_mutex_lock(&snapshotMu); int busy = running; pthread_mutex_unlock(&snapshotMu);
    if (!busy) return;
    usleep(1000);
  }
  assert(!"the row never finished");
}
static const CatItem *rowShown(const char *id) {
  static CatItem v[CONT_MAX];
  return cardOf(v, cw_service_snapshot(v, CONT_MAX), id);
}
// THE LAST EPISODE, WATCHED ELSEWHERE (Blue Planet III S1E6; Roro, 2026-12-25). After the app
// was installed again, all that was left here was the account's older record: the one before
// it, finished. Trakt says nothing about a show seen in full, so that record won.
static void lastOneSeen(void) {
  sourceTest = AJ_CWF_BOTH; modeTest = CWO_DEFAULT; notShownTest = 0;
  table = MODERN; nTable = 2;
  prog_forget_all(); cw_service_reset();
  playedHere("ttAgain", 2, 1, 1290, 1290);
  const CatItem *c = rowNow();
  assert(c && c->season == 2 && c->episode2 == 2 && c->resumeFollowing);   // nobody says it was seen
  // Trakt's answer for the show has it: never shown. Not asked when the account is the only source.
  traktHas = 1; cw_service_reset();
  assert(!rowNow());
  sourceTest = AJ_CWF_ACCOUNT; assert(rowNow()); sourceTest = AJ_CWF_BOTH;
  traktHas = 0; cw_service_reset();

  // The map of everything watched comes after the row: the card leaves by itself, once.
  cw_service_pump(0); settle();
  assert(rowShown("ttAgain") && rowShown("tt1442437"));
  mapHas = 1; mapRev++;
  cw_service_pump(0); settle();
  assert(!rowShown("ttAgain") && rowShown("tt1442437"));
  // Nothing new in it: the row is left alone.
  { unsigned before = requested; cw_service_pump(0); cw_service_pump(0); assert(requested == before);
    mapRev++; cw_service_pump(0); assert(requested == before); }
  // While the row was being built counts too.
  mapHas = 0; cw_service_refresh(); settle(); assert(rowShown("ttAgain"));
  mapHas = 1; mapRev++; pthread_mutex_lock(&snapshotMu); running = 1; pthread_mutex_unlock(&snapshotMu);
  cw_service_pump(0); assert(rowShown("ttAgain"));
  pthread_mutex_lock(&snapshotMu); running = 0; revision++; pthread_mutex_unlock(&snapshotMu);
  cw_service_pump(0); settle(); assert(!rowShown("ttAgain"));
  // A show watched again keeps its card, and asks for one new row per change, not for ever.
  seenThrough = 1; mapHas = 0; prog_forget_all(); cw_service_reset(); playedAgain(1, 2);
  cw_service_pump(0); settle(); assert(rowShown("ttAgain"));
  mapRev++;
  { unsigned before = requested;
    for (int k = 0; k < 5; k++) { cw_service_pump(0); settle(); }
    assert(requested == before + 1 && rowShown("ttAgain")); }
  seenThrough = 0;

  // TAKEN OUT BY HAND: a next episode leaves, Undo brings it back, and it stays out until
  // the show is played again.
  prog_forget_all(); cw_service_reset(); playedHere("ttAgain", 2, 1, 1290, 1290);
  cw_service_pump(0); settle(); assert(rowShown("ttAgain"));
  nowMs += 60000; cw_service_remove("ttAgain", 2, 2); settle();
  assert(!rowShown("ttAgain") && prog_taken_ms("ttAgain") && !rowNow());
  assert(cw_service_restore("ttAgain")); settle();
  assert((c = rowShown("ttAgain")) && c->season == 2 && c->episode2 == 2 && !prog_taken_ms("ttAgain"));
  nowMs += 60000; cw_service_remove("ttAgain", 2, 2); settle(); assert(!rowNow());
  // Trakt's own next episode too: it comes with the day the show was last watched.
  assert(rowShown("tt1442437")); cw_service_remove("tt1442437", 6, 13); settle();
  assert(!rowShown("tt1442437"));
  cw_service_refresh(); settle(); assert(!rowShown("tt1442437"));
  nowMs += 60000; playedHere("ttAgain", 2, 1, 1290, 1290); assert(rowNow());
  prog_forget_all(); cw_service_reset(); notShownTest = 1;
  table = FAKE; nTable = (int)(sizeof FAKE / sizeof *FAKE);
  puts("ok last one seen: a next episode already watched is not offered, and any can be taken out");
}

// TWO EPISODES OUT TOGETHER, dated some hours too late (Harry Potter; Roro, 2026-12-25): with
// the first one watched, the second is not "to come".
static void outTogether(void) {
  char at[3][32];
  const long long in[] = { 5 * 3600, 5 * 3600, 9 * 86400 };
  for (int k = 0; k < 3; k++) {
    time_t t = (time_t)(nowMs / 1000 + in[k]); struct tm d; gmtime_r(&t, &d);
    strftime(at[k], sizeof at[k], "%Y-%m-%dT%H:%M:%S.000Z", &d);
  }
  snprintf(together, sizeof together, "{\"meta\":{\"id\":\"ttPair\",\"name\":\"Pair\",\"poster\":\"p.jpg\",\"country\":\"United Kingdom\",\"videos\":["
    "{\"season\":1,\"episode\":1,\"title\":\"One\",\"released\":\"%s\"},{\"season\":1,\"episode\":2,\"title\":\"Two\",\"released\":\"%s\"},"
    "{\"season\":1,\"episode\":3,\"title\":\"Three\",\"released\":\"%s\"}]}}", at[0], at[1], at[2]);
  CatItem v[CONT_MAX]; const CatItem *c;
  sourceTest = AJ_CWF_ACCOUNT; modeTest = CWO_DEFAULT; notShownTest = 1;
  prog_forget_all(); cw_service_reset();
  playedHere("ttPair", 1, 1, 1290, 1290);
  c = cardOf(v, cw_service_build(v, CONT_MAX, NULL), "ttPair");
  assert(c && c->episode2 == 2 && !cwo_e_future("ttPair"));
  nowMs += 60000; playedHere("ttPair", 1, 2, 1290, 1290);
  c = cardOf(v, cw_service_build(v, CONT_MAX, NULL), "ttPair");
  assert(c && c->episode2 == 3 && cwo_e_future("ttPair"));   // next week's is still to come
  prog_forget_all(); cw_service_reset();
  puts("ok out together: the second of two episodes released at once can be watched");
}

int main(void) {
  CatItem canonical;
  assert(ofMeta("{\"id\":\"tmdb:299939\",\"imdb_id\":\"tt13207736\",\"name\":\"Monstro: Lizzie Borden\",\"poster\":\"lizzie.jpg\"}",NULL,"series",&canonical));
  assert(!strcmp(canonical.imdb,"tmdb:299939"));
  nowMs=(long long)time(NULL)*1000;prog_set_clock(clockProg);
  CatItem cards[CONT_MAX];sourceTest=AJ_CWF_TRAKT;modeTest=CWO_STREAMING;
  int n=cw_service_build(cards,CONT_MAX,NULL);assert(n==5);
  const char *expected[]={"tt1","ttC","tt2","ttB","ttA"};
  for(int i=0;i<n;i++){printf("%d: %s expected %s\n",i,cards[i].imdb,expected[i]);assert(!strcmp(cards[i].imdb,expected[i]));assert(!strcmp(cards[i].title_text,"Título do addon"));}
  assert(cards[1].resumeFollowing&&cards[1].season==1&&cards[1].episode2==8);
  notShownTest=0;n=cw_service_build(cards,CONT_MAX,NULL);assert(n==3);
  /* The display publisher cannot erase provider progress or put a completed
   * account episode back over an explicitly selected next episode. */
  cat_swap_resume(cards,n);
  assert(cat_item(0)->progress==cards[0].progress);
  assert(cat_item(1)->season==cards[1].season);
  fewSeconds();
  finishedFilm();
  watchedAgain();
  lastOneSeen();
  outTogether();
  prog_forget_all();sourceTest=AJ_CWF_ACCOUNT;modeTest=CWO_DEFAULT;notShownTest=1;
  // Full account history must survive selection, sorting, worker and publisher.
  {
    enum { TOTAL = 137 };
    ProgLog *history=calloc(TOTAL,sizeof *history);
    CatItem *full=calloc(TOTAL,sizeof *full);
    assert(history && full);
    addonAvailable=0;
    for(int i=0;i<TOTAL;i++) {
      ProgLog *r=&history[i];r->profile=1;r->posSec=600;r->durSec=3600;
      r->percent=-1;r->lastWatchedMs=nowMs-i*1000;
      snprintf(r->contentId,sizeof r->contentId,"tt-history-%03d",i);
      snprintf(r->kind,sizeof r->kind,"movie");
      snprintf(r->title_text,sizeof r->title_text,"History %d",i+1);
      snprintf(r->poster,sizeof r->poster,"poster-%03d.jpg",i);
      prog_key(r->key2,sizeof r->key2,r->contentId,0,0);
    }
    assert(prog_apply_snapshot(1,history,TOTAL));
    assert(prog_read_profile(1,NULL,PROG_MAX)==TOTAL && cw_capacity(1,sourceTest)==TOTAL);
    for(int mode=CWO_DEFAULT;mode<=CWO_SPLIT;mode++) {
      modeTest=mode;
      assert(cw_service_build(full,TOTAL,NULL)==TOTAL);
      for(int i=0;i<TOTAL;i++)assert(!strcmp(full[i].imdb,history[i].contentId));
      assert(cw_service_snapshot(NULL,0)==TOTAL);
    }
    cw_service_refresh();
    for(int tries=0;tries<500;tries++) {
      pthread_mutex_lock(&snapshotMu);int active=running;pthread_mutex_unlock(&snapshotMu);
      if(!active)break;
      usleep(1000);
    }
    pthread_mutex_lock(&snapshotMu);assert(!running && snapshotCount==TOTAL);pthread_mutex_unlock(&snapshotMu);
    lastProfile=1;lastSource=sourceTest;lastRepo=prog_revision();lastAddons=addons_version();
    cw_service_pump(1);
    const CatRow *published=cat_row(0);
    assert(published && !strcmp(published->key2,"continue_watching") && published->n==TOTAL);
    assert(!strcmp(cat_item(published->ini+TOTAL-1)->imdb,history[TOTAL-1].contentId));
    free(history);free(full);cw_service_reset();prog_forget_all();
    addonAvailable=1;modeTest=CWO_DEFAULT;
    puts("ok full account history: 137 titles through all ordering modes, async snapshot and catalog");
  }
  ProgLog row={0};row.percent=0;row.profile=1;row.season=1;row.episode2=1;row.posSec=1482;
  snprintf(row.contentId,sizeof row.contentId,"tmdb:299939");snprintf(row.kind,sizeof row.kind,"series");
  snprintf(row.title_text,sizeof row.title_text,"Monstro: A História de Lizzie Borden");snprintf(row.poster,sizeof row.poster,"lizzie.jpg");
  assert(prog_write_log_local(&row));n=cw_service_build(cards,CONT_MAX,NULL);assert(n==1);
  assert(!strcmp(cards[0].imdb,"tmdb:299939")&&!strcmp(cards[0].poster,"lizzie.jpg")&&cards[0].posSec==1482&&cards[0].season==1);
  exactLizzieMetadata=1;n=cw_service_build(cards,CONT_MAX,NULL);assert(n==1&&!strcmp(cards[0].poster,"lizzie-fresh.jpg"));
  addonAvailable=0;n=cw_service_build(cards,CONT_MAX,NULL);assert(n==1&&!strcmp(cards[0].poster,"lizzie-fresh.jpg"));
  ProgLog completed=row;completed.posSec=3200;completed.durSec=3260;
  assert(prog_write_log_local(&completed));
  CatItem next=cards[0];next.resumeFollowing=1;next.season=1;next.episode2=2;
  next.progress=0;next.posSec=next.durationSec=0;
  cat_swap_resume(&next,1);cat_reapply_progress();
  assert(cat_item(0)->episode2==2 && cat_item(0)->progress==0);
  ProgLog seed;assert(prog_by_key("tmdb:299939_s1e1",&seed));next.resumedMs=seed.lastWatchedMs;
  cw_stage(&next,1,1,settings_cw_source());
  n=cw_service_build(cards,CONT_MAX,NULL);assert(n==1&&cards[0].episode2==2&&cards[0].resumeFollowing);
  CatItem provisional;assert(cw_service_snapshot(&provisional,1)==1&&provisional.episode2==2);
  puts("ok stable next-up: keeps last verified next episode during refresh and metadata outage");
  desc_remove_resume("tmdb:299939",1,1);n=cw_service_build(cards,CONT_MAX,NULL);assert(n==0);
  puts("continuar_pipeline: canonical identity, future ordering, stored artwork, missing metadata and removal OK");return 0;
}
