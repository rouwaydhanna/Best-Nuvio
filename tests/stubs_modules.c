/* Neutral stand-ins for modules a unit test deliberately does NOT link.
 *
 * Every definition is weak: when a test links the real module (or its own
 * double), that one wins and these vanish. When a module grows a call into a
 * new module, add the stand-in here instead of patching each test that links
 * it: that is what broke ~20 tests in late 2026 (they stopped linking after
 * catalog.c/discovery.c started calling Trakt, addon and file-row code).
 *
 * The values are "feature off / nothing there": Trakt not connected, no
 * addons, no session, no network. A test that needs a real answer links the
 * real module or defines its own double.
 *
 * No SDL here, so any test can link it. UI stand-ins go in stubs_ui.c. */
#include <stddef.h>
#include "about.h"
#include "catalog.h"
#include "trakt.h"
#include "trakt_map.h"
#include "rows.h"
#include "addons.h"
#include "settings.h"
#include "session.h"
#include "discovery.h"
#include "net.h"
#include "data.h"
#include "restriction.h"
#include "langs.h"
#include "orig_lang.h"
#include "tonight.h"
#include "rewatch.h"
#include "devmode.h"
#include "backup.h"
#include "home_release.h"
#include "dropped.h"

#define W __attribute__((weak))

/* trakt.c / trakt_map.c: not connected. */
W int trakt_active(void) { return 0; }
W int trakt_headers(const char **cab, char *aut, size_t nAut, char *key2, size_t nKey) {
  (void)cab; (void)aut; (void)nAut; (void)key2; (void)nKey; return 0; }
W int trakt_headers_public(const char **cab, char *key2, size_t nKey) {
  (void)cab; (void)key2; (void)nKey; return 0; }
W int trakt_row(const char *which, const char *kind, CatItem *out2, int max, int *answered) {
  (void)which; (void)kind; (void)out2; (void)max; if (answered) *answered = 0; return 0; }
W int trakt_lists_personal(TraktListInfo *v, int max) { (void)v; (void)max; return 0; }
W long long trakt_resume_last_ms(const char *imdb) { (void)imdb; return 0; }
W int trakt_resume_seen(const char *id, int s, int e) { (void)id; (void)s; (void)e; return 0; }
W unsigned watched_ep_revision(void) { return 0; }
W int trakt_list_whole(void) { return 0; }
W long long trakt_watchlist_ms(const char *imdb) { (void)imdb; return 0; }
W int trakt_map_to_addon(const char *imdb, int s, int e, const char *meta, int *os, int *oe) {
  (void)imdb; (void)meta; if (os) *os = s; if (oe) *oe = e; return 0; }
W int trakt_map_to_trakt(const char *imdb, int s, int e, int *os, int *oe) {
  (void)imdb; if (os) *os = s; if (oe) *oe = e; return 0; }

/* home_release.c: nobody knows whether a film is out. */
W int  home_release_early(const char *imdb) { (void)imdb; return -1; }
W int  home_release_minutes(const char *imdb) { (void)imdb; return 0; }
W void home_release_ask(const char *imdb) { (void)imdb; }

/* progress.c: nothing was ever removed. */
W long long prog_removed_ms(const char *id) { (void)id; return 0; }
W long long prog_taken_ms(const char *id) { (void)id; return 0; }
W long long prog_now_ms(void) { return 0; }

/* devmode.c, backup.c: not a TV that deletes its apps. */
W DevmodeState devmode_state(void) { return DEVMODE_ABSENT; }
W int  devmode_busy(void) { return 0; }
W long devmode_left(void) { return 0; }
W int  devmode_extended(void) { return -1; }
W long devmode_extended_when(void) { return 0; }
W int  devmode_said(void) { return -1; }
W void devmode_extend(void) {}
W int  devmode_notice(char *id, unsigned nId, char *title, unsigned nTitle, char *text, unsigned nText) {
  (void)id; (void)nId; (void)title; (void)nTitle; (void)text; (void)nText; return 0; }
W BackupState backup_state(void) { return BACKUP_ABSENT; }
W int  backup_busy(void) { return 0; }
W void backup_now(void) {}
W void backup_forget(void) {}
W long backup_came_back(void) { return 0; }
W long backup_when(void) { return 0; }
W int  backup_said(void) { return -1; }
W void backup_refusal(char *dst, unsigned size) { if (size) dst[0] = 0; }

/* rewatch.c: nobody watches anything again. */
W int rewatch_next(const char *body, int plays, long long nowMs, int *season, int *episode) {
  (void)body; (void)plays; (void)nowMs; (void)season; (void)episode; return 0; }

/* rows.c: no Trakt rows, no local switches. */
W int row_eh_trakt(const char *key2) { (void)key2; return 0; }
W int row_on_local(const char *key2) { (void)key2; return 0; }

/* orig_lang.c: nobody knows. */
W void orig_lang_request(const char *imdb, int series, long tmdbId) { (void)imdb; (void)series; (void)tmdbId; }
W void orig_lang_learn(const char *imdb, const char *lang) { (void)imdb; (void)lang; }
W int orig_lang_of(const char *imdb, char *dst, unsigned size) { (void)imdb; if (size) dst[0] = 0; return -1; }

/* addons.c: no addons installed. */
W int addons_n(void) { return 0; }
W unsigned addons_version(void) { return 0; }
W int addons_has_meta(int i) { (void)i; return 0; }
W int addons_meta_takes(int i, const char *kind, const char *id) { (void)kind; (void)id; return addons_has_meta(i); }
W const char *addons_base(int i) { (void)i; return ""; }
W int addons_build_url(int i, const char *resource, char *dst, size_t size) {
  const char *base = addons_base(i);   // the test's own, when it has addons
  if (!dst || !size) return 0;
  dst[0] = 0;
  return base && base[0] && snprintf(dst, size, "%s%s", base, resource) < (int)size; }

/* settings.c: defaults, without TMDB. */
W int settings_tmdb_on(void) { return 0; }
W void eyes_watch(float x, float y) { (void)x; (void)y; }
W int opening_busy(void) { return 0; }

/* cloud.c: a build without the Simkl key. */
W const char *cloud_simkl_client(void) { return ""; }

/* session.c: logged out. */
W const char *session_token(void) { return ""; }

/* discovery.c / net.c: no TMDB key, no network. */
W const char *desc_key_tmdb_fallback(void) { return ""; }
W int desc_resume_ready(int profile, unsigned versionAddons) { (void)profile; (void)versionAddons; return 0; }
W char *net_download(const char *url, int seconds) { (void)url; (void)seconds; return NULL; }

/* data.c: nothing is persisted. */
W int data_write(const char *name_str, const char *content) { (void)name_str; (void)content; return 0; }
W void data_mark_dirty(int light) { (void)light; }

/* restriction.c / langs.c */
W const char *RESTRICTION_LABELS[RESTRICTION_N] = { "", "", "", "", "", "" };
W int lang_favorites_mask(void) { return 0; }

/* tonight.c: no "Tonight" row. */
W int tonight_build(const int *cw, int nCw, int resume, TonightPick *out, int max) {
  (void)cw; (void)nCw; (void)resume; (void)out; (void)max; return 0; }
W unsigned tonight_signature(void) { return 1; }
W int tonight_wanted(int i) { (void)i; return -1; }
W int tonight_same(const char *a, const char *b) { (void)a; (void)b; return 0; }

// about.c: nothing known about any title.
W void about_trakt(const char *imdb, int series2, const char *block, const char *end_pos) { (void)imdb; (void)series2; (void)block; (void)end_pos; }
W void about_save(void) {}
W int  about_fill(CatItem *c) { (void)c; return 0; }
W int  about_get(const char *imdb, TitleAbout *out) { (void)imdb; (void)out; return 0; }
W void about_ask(const char *imdb, const char *kind, int synopsis, int first) { (void)imdb; (void)kind; (void)synopsis; (void)first; }
W unsigned about_gen(void) { return 0; }

/* showcase.c: no country was picked in Find. */
W int showcase_region_chosen(char out[3]) { (void)out; return 0; }

/* dropped.c: no show was given up on. */
W int dropped_has(const char *id) { (void)id; return 0; }
W void dropped_add(const char *id) { (void)id; }
W void dropped_back(const char *id) { (void)id; }
W unsigned dropped_revision(void) { return 0; }
W int dropped_read(const char *const *cab) { (void)cab; return 0; }
W void dropped_reload(void) {}
W void dropped_forget(void) {}
