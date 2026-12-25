// A TITLE TAKEN OUT OF CONTINUE WATCHING, on Trakt and in this TV's records.
//
// Trakt: a film stopped a moment ago was not in the last list read, so its paused record had
// no known id and stayed there. Now what is paused is asked again and all of the title goes.
// This TV: "Resume now" and Tonight ask the records whether the title was removed.
#include "../src/trakt.h"
#include "../src/progress.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Far ahead, so that it is never too old for the row. The shape of the documentation: `type` says "movie" or "episode" before the object does.
#define FILM(id, imdb, tmdb) "{\"progress\":4.2,\"paused_at\":\"2099-12-25T07:40:00.000Z\",\"id\":" #id ",\"type\":\"movie\"," \
  "\"movie\":{\"title\":\"F\",\"year\":2026,\"ids\":{\"trakt\":9" #id ",\"slug\":\"f\",\"imdb\":" imdb ",\"tmdb\":" #tmdb "}}}"
#define EPISODE(id, s, e, imdb, tmdb) "{\"progress\":40,\"paused_at\":\"2099-12-25T07:30:00.000Z\",\"id\":" #id ",\"type\":\"episode\"," \
  "\"episode\":{\"season\":" #s ",\"number\":" #e ",\"title\":\"E\",\"ids\":{\"trakt\":8" #id ",\"imdb\":\"tt5550001\",\"tmdb\":77}}," \
  "\"show\":{\"title\":\"S\",\"year\":2020,\"ids\":{\"trakt\":7" #id ",\"slug\":\"s\",\"imdb\":" imdb ",\"tmdb\":" #tmdb "}}}"

static const char *paused = "[]";
static char erased[256];
static int gets, status = 204;
char *net_download_with(const char *u, int s, const char *const *c) {
  (void)s; (void)c;
  if (!strstr(u, "/sync/playback")) return strdup("[]");
  gets++;
  return paused ? strdup(paused) : NULL;
}
char *net_erase(const char *u, int s, const char *const *c, int *st) {
  (void)s; (void)c;
  size_t n = strlen(erased);
  snprintf(erased + n, sizeof erased - n, "%s ", strrchr(u, '/') + 1);
  *st = status;
  return strdup("");
}
const char *cloud_trakt_client(void) { return "client"; }
const char *cloud_simkl_client(void) { return ""; }
const char *cloud_simkl_app(void) { return ""; }
void cloud_url_escape(const char *v, char *dst, unsigned size) { snprintf(dst, size, "%s", v); }
const char *i18n(const char *s) { return s; }
int profiles_active(void) { return 1; }
char *net_post(const char *u, int s, const char *const *c, const char *b) { (void)u; (void)s; (void)c; (void)b; return NULL; }
char *net_post_st(const char *u, int s, const char *const *c, const char *b, int *st) { *st = 0; return net_post(u, s, c, b); }
void net_notify_401(void (*f)(const char *url)) { (void)f; }
const char *cat_kind_by_imdb(const char *imdb) { (void)imdb; return "series"; }
void cat_history_set_id(const char *i, const char *t, int v) { (void)i; (void)t; (void)v; }
const char *desc_key_tmdb(void) { return ""; }
const char *desc_tmdb_lang(void) { return "en-US"; }
// The records are read again from here after prog_invalidate.
static char *disk;
char *data_read(const char *n) { return disk && !strcmp(n, "watch-progress-v3.json") ? strdup(disk) : NULL; }
int data_write(const char *n, const char *c) { if (!strcmp(n, "watch-progress-v3.json")) { free(disk); disk = strdup(c); } return 1; }
int data_erase(const char *n) { if (!strcmp(n, "watch-progress-v3.json")) { free(disk); disk = NULL; } return 1; }

static int clear(const char *id) { erased[0] = 0; gets = 0; return trakt_playback_clear(id); }

static void onTrakt(void) {
  static CatItem row[8];
  assert(!clear("tt0000001") && !gets);               // not linked: nothing is asked
  trakt_set("token", "client");
  // Never read before: the film stopped a moment ago has no known id here.
  paused = "[" FILM(11, "\"tt0000001\"", 501) "," EPISODE(12, 1, 4, "\"tt0000002\"", 502) ","
           FILM(13, "\"tt00000011\"", 503) "," EPISODE(14, 1, 5, "\"tt0000002\"", 502) "," FILM(15, "null", 504) "]";
  assert(!trakt_playback_remove("tt0000001"));
  assert(clear("tt0000001") == 1 && !strcmp(erased, "11 "));
  assert(clear("tt0000002:1:4") == 2 && !strcmp(erased, "12 14 "));   // the show, not one episode of it
  assert(clear("tmdb:504") == 1 && !strcmp(erased, "15 "));           // a title without an IMDb id
  assert(clear("tmdb:502:1:4") == 2 && !strcmp(erased, "12 14 "));
  assert(!clear("tt5550001") && !clear("tt000000") && !clear("tmdb:77") && !clear("") && !clear(NULL));
  // Refused: it counts as not removed, and another try is possible.
  status = 503; assert(!clear("tt0000001") && !strcmp(erased, "11 ")); status = 204;
  // No answer: the id of the last read does.
  paused = "[" FILM(21, "\"tt0000001\"", 501) "]";
  trakt_resume(row, 8);
  paused = NULL;
  assert(clear("tt0000001") == 1 && !strcmp(erased, "21 "));
  assert(!clear("tt0000001") && !erased[0]);
  paused = "{\"error\":\"x\"}"; assert(!clear("tt0000001") && !erased[0]);
  puts("ok Trakt: everything paused of the title goes, known here or not, and nothing else");
}

static long long now = 1800000000000LL;
static long long clock_(void) { return now; }
static void onThisTv(void) {
  prog_set_clock(clock_);
  prog_forget_all();
  assert(prog_write_local("tt0000001", 0, 0, 600, 6000));
  assert(!prog_removed_ms("tt0000001") && !prog_taken_ms("tt0000001") && !prog_taken_n());
  // What cw_service_remove does.
  now += 1000; prog_undo_take("tt0000001"); prog_remove("tt0000001"); prog_mark_removed("tt0000001"); prog_take_out("tt0000001");
  assert(prog_removed_ms("tt0000001") == now && prog_taken_ms("tt0000001") == now && prog_taken_n() == 1);
  // The deletion goes out to the account a little later (sync_progress_remove), and the app is opened again.
  now += 8000; prog_remove("tt0000001"); prog_invalidate();
  assert(prog_taken_ms("tt0000001") && prog_taken_n() == 1);
  // Undone, removed again, and played again.
  assert(prog_undo_restore("tt0000001") && !prog_removed_ms("tt0000001") && !prog_taken_n());
  now += 1000; prog_mark_removed("tt0000001"); prog_take_out("tt0000001"); assert(prog_taken_n() == 1);
  now += 1000; assert(prog_write_local("tt0000001", 0, 0, 60, 6000));
  assert(!prog_removed_ms("tt0000001") && !prog_taken_ms("tt0000001") && !prog_taken_n());
  // Marked as unwatched: its place is gone, but nobody sent the title away.
  now += 1000; prog_mark_removed("tt0000001");
  assert(prog_removed_ms("tt0000001") && !prog_taken_ms("tt0000001"));
  // A show goes whole, and comes back with any episode.
  assert(prog_write_local("tt0000002", 1, 4, 600, 3000) && prog_write_local("tt0000002", 1, 5, 600, 3000));
  now += 1000; prog_mark_removed("tt0000002:1:4"); prog_take_out("tt0000002:1:4");
  assert(prog_taken_ms("tt0000002") && prog_taken_ms("tt0000002:1:5"));
  now += 1000; assert(prog_write_local("tt0000002", 1, 6, 600, 3000));
  assert(!prog_taken_ms("tt0000002") && !prog_removed_ms("tt0000002:1:4"));
  puts("ok this TV: removed until undone or played again, also after a restart");
}

// Taken out while Trakt could not be reached: the next read of what is paused sends it again.
static void sentAgain(void) {
  static CatItem row[8];
  int n;
  prog_forget_all();
  now = 4101868800000LL + 3600000;   // 2099-12-25 09:00 UTC, after both pauses
  paused = "[" FILM(31, "\"tt0000001\"", 501) "," FILM(32, "\"tt0000003\"", 503) "]";
  erased[0] = 0;
  assert(prog_write_local("tt0000001", 0, 0, 600, 6000));
  now += 1000; prog_mark_removed("tt0000001"); prog_take_out("tt0000001");
  now += 30000; n = trakt_resume(row, 8);
  assert(n == 2 && !erased[0]);                      // Undo may still want it
  now += 60000; n = trakt_resume(row, 8);
  assert(n == 1 && !strcmp(row[0].imdb, "tt0000003") && !strcmp(erased, "31 "));
  // Paused again after that, on another device: it is wanted.
  erased[0] = 0; now = 4101863200000LL;
  prog_forget_all(); prog_mark_removed("tt0000001"); prog_take_out("tt0000001");
  now += 7200000; n = trakt_resume(row, 8);
  assert(n == 2 && !erased[0]);
  // A record written by an older version has no "taken": it counts as taken out.
  prog_forget_all(); free(disk);
  disk = strdup("[{\"profile\":1,\"contentId\":\"tt0000001\",\"type\":\"movie\",\"updatedAt\":4101869200000,\"deleted\":1}]");
  prog_invalidate(); assert(prog_taken_ms("tt0000001") == 4101869200000LL);
  now = 4101869200000LL + 600000; n = trakt_resume(row, 8);
  assert(n == 1 && !strcmp(erased, "31 "));
  puts("ok Trakt: a removal that never got there is sent again with the next read");
}

int main(void) { onTrakt(); onThisTv(); sentAgain(); puts("trakt_paused: ok"); return 0; }
