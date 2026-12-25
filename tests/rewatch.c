// THE NEXT EPISODE OF A SHOW WATCHED AGAIN (rewatch.c), and what Trakt's part of Continue
// Watching makes of it (trakt_resume). Trakt's next_episode is the first one never watched,
// so a show seen in full left the row after every episode of a second time through.
#include "../src/rewatch.h"
#include "../src/trakt.h"
#include "../src/progress.h"
#include "../src/cw_order.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define DAY (24LL * 3600)
#define TOKEN "TOKEN-TRAKT-REWATCH"

static const char *iso(time_t t) {
  static _Thread_local char b[8][40]; static _Thread_local int k;   // six threads ask at once
  struct tm u; char *d = b[k++ % 8];
  gmtime_r(&t, &u);
  strftime(d, 40, "%Y-%m-%dT%H:%M:%S.000Z", &u);
  return d;
}

// ---------------------------------------------------------------- a show
typedef struct {
  int id, plays, perSeason, seasons;
  time_t seen[4][8];        // when each episode was watched last, 0 = never; [0] = specials
  const char *next;         // Trakt's own next_episode, NULL = null
  int aired;
} Show;

static char *progressOf(const Show *s) {
  char *b = malloc(16384);
  int n = 0, done = 0;
  for (int t = 1; t <= s->seasons; t++) for (int e = 1; e <= s->perSeason; e++) done += s->seen[t][e] > 0;
  n += sprintf(b + n, "{\"aired\":%d,\"completed\":%d,\"last_watched_at\":null,\"reset_at\":null,\"seasons\":[", s->aired, done);
  for (int t = 0; t <= s->seasons; t++) {
    n += sprintf(b + n, "%s{\"number\":%d,\"title\":null,\"aired\":%d,\"completed\":%d,\"episodes\":[", t ? "," : "", t, s->perSeason, s->perSeason);
    for (int e = 1; e <= s->perSeason; e++)
      n += s->seen[t][e]
        ? sprintf(b + n, "%s{\"number\":%d,\"completed\":true,\"last_watched_at\":\"%s\"}", e > 1 ? "," : "", e, iso(s->seen[t][e]))
        : sprintf(b + n, "%s{\"number\":%d,\"completed\":false,\"last_watched_at\":null}", e > 1 ? "," : "", e);
    n += sprintf(b + n, "]}");
  }
  sprintf(b + n, "],\"next_episode\":%s,\"last_episode\":{\"season\":%d,\"number\":%d}}", s->next ? s->next : "null", s->seasons, s->perSeason);
  return b;
}
static time_t now;
// Two seasons of four episodes, all seen a year ago, one a day.
static Show seenInFull(int id) {
  Show s = { .id = id, .perSeason = 4, .seasons = 2, .aired = 8, .plays = 8 };
  for (int t = 1; t <= 2; t++) for (int e = 1; e <= 4; e++) s.seen[t][e] = now - 400 * DAY + ((t - 1) * 4 + e) * DAY;
  return s;
}
static void again(Show *s, int t, int e, time_t when) { s->seen[t][e] = when; s->plays++; }
static int ask(const Show *s, int *t, int *e) {
  char *b = progressOf(s);
  int r = rewatch_next(b, s->plays, (long long)now * 1000, t, e);
  free(b);
  return r;
}

static void theRule(void) {
  int t = 0, e = 0;
  Show s = seenInFull(1);
  assert(!ask(&s, &t, &e));                       // seen once: finished
  again(&s, 1, 1, now - 2 * DAY);
  assert(ask(&s, &t, &e) && t == 1 && e == 2);    // the first one again
  again(&s, 1, 2, now - DAY); again(&s, 1, 3, now - 7200); again(&s, 1, 4, now - 3600);
  assert(ask(&s, &t, &e) && t == 2 && e == 1);    // across the season
  again(&s, 2, 4, now - 60);
  assert(!ask(&s, &t, &e));                       // the last one: finished again

  s = seenInFull(1); again(&s, 1, 2, now - 31 * DAY);
  assert(!ask(&s, &t, &e));                       // left alone for a month
  s.seen[1][2] = now - 29 * DAY;
  assert(ask(&s, &t, &e) && t == 1 && e == 3);

  // An episode left out the first time is not a second time: each was played once.
  s = seenInFull(1); s.seen[1][3] = now - DAY;
  assert(!ask(&s, &t, &e));
  // Everything marked as watched at once, and one season marked again.
  s = seenInFull(1);
  for (int a = 1; a <= 2; a++) for (int b = 1; b <= 4; b++) s.seen[a][b] = now - DAY;
  s.plays = 16;
  assert(!ask(&s, &t, &e));
  // The one after it was never watched: that is Trakt's own next_episode.
  s = seenInFull(1); s.seen[2][1] = 0; s.plays = 9; s.seen[1][4] = now - DAY;
  assert(!ask(&s, &t, &e));
  // A special watched last changes nothing.
  s = seenInFull(1); again(&s, 1, 2, now - DAY); again(&s, 0, 1, now - 60);
  assert(ask(&s, &t, &e) && t == 1 && e == 3);
  assert(!rewatch_next(NULL, 9, 0, &t, &e) && !rewatch_next("{}", 9, 0, &t, &e) && !rewatch_next("[]", 9, 0, &t, &e));
  puts("ok the rule: a second time through offers the next one in order, a finished show does not");
}

// ---------------------------------------------------------------- a pretend Trakt
static Show shows[8];
static int nShows;
static const char *playback = "[]", *premiere;
static const char *premiereLast;   // of the episode watched last, when it has its own
char *net_download_with(const char *u, int s, const char *const *c) {
  (void)s; (void)c;
  char part[64];
  if (strstr(u, "/sync/watched/shows")) {
    if (!strstr(u, "?page=1&")) return strdup("[]");
    char *b = malloc(8192); int n = sprintf(b, "[");
    for (int i = 0; i < nShows; i++) {
      time_t last = 0;
      for (int t = 0; t < 4; t++) for (int e = 0; e < 8; e++) if (shows[i].seen[t][e] > last) last = shows[i].seen[t][e];
      n += sprintf(b + n, "%s{\"plays\":%d,\"last_watched_at\":\"%s\",\"reset_at\":null,\"show\":{\"title\":\"Show %d\",\"ids\":{\"trakt\":%d,\"imdb\":\"tt%07d\",\"tmdb\":%d}},"
                          "\"seasons\":[{\"number\":1,\"episodes\":[{\"number\":1,\"plays\":77}]}]}",
                   i ? "," : "", shows[i].plays, iso(last), shows[i].id, shows[i].id, shows[i].id, 500 + shows[i].id);
    }
    sprintf(b + n, "]");
    return b;
  }
  if (strstr(u, "/sync/playback")) return strdup(playback);
  for (int i = 0; i < nShows; i++) {
    snprintf(part, sizeof part, "/shows/%d/progress/watched", shows[i].id);
    if (strstr(u, part)) return progressOf(&shows[i]);
    snprintf(part, sizeof part, "/shows/%d/seasons/", shows[i].id);
    char last[48]; snprintf(last, sizeof last, "/seasons/%d/episodes/%d?", shows[i].seasons, shows[i].perSeason);
    if (strstr(u, part) && strstr(u, last) && premiereLast) { char b[120]; snprintf(b, sizeof b, "{\"first_aired\":\"%s\"}", premiereLast); return strdup(b); }
    if (strstr(u, part) && premiere) { char b[120]; snprintf(b, sizeof b, "{\"first_aired\":\"%s\"}", premiere); return strdup(b); }
  }
  return strdup("[]");
}
const char *cloud_trakt_client(void) { return "client"; }
const char *cloud_simkl_client(void) { return ""; }
const char *cloud_simkl_app(void) { return ""; }
void cloud_url_escape(const char *v, char *dst, unsigned size) { snprintf(dst, size, "%s", v); }
const char *i18n(const char *s) { return s; }
int profiles_active(void) { return 1; }
char *net_post(const char *u, int s, const char *const *c, const char *b) { (void)u; (void)s; (void)c; (void)b; return NULL; }
char *net_post_st(const char *u, int s, const char *const *c, const char *b, int *st) { *st = 0; return net_post(u, s, c, b); }
char *net_erase(const char *u, int s, const char *const *c, int *st) { (void)u; (void)s; (void)c; *st = 0; return NULL; }
void net_notify_401(void (*f)(const char *url)) { (void)f; }
const char *cat_kind_by_imdb(const char *imdb) { (void)imdb; return "series"; }
void cat_history_set_id(const char *i, const char *t, int v) { (void)i; (void)t; (void)v; }
const char *desc_key_tmdb(void) { return ""; }
const char *desc_tmdb_lang(void) { return "en-US"; }
char *data_read(const char *n) { (void)n; return NULL; }
int data_write(const char *n, const char *c) { (void)n; (void)c; return 1; }
int data_erase(const char *n) { (void)n; return 1; }

static const CatItem *cardOf(const CatItem *v, int n, int id) {
  char want[16]; snprintf(want, sizeof want, "tt%07d", id);
  for (int i = 0; i < n; i++) if (!strncmp(v[i].imdb, want, 9)) return &v[i];
  return NULL;
}

static void theRow(void) {
  static CatItem v[64];
  const CatItem *c;
  int n;
  assert(trakt_set(TOKEN, "client"));
  // 1: watched again. 2: finished. 3: half way, its next one from Trakt.
  // 4: watched again, with a new season announced. 5: seen, waiting for that new season.
  shows[0] = seenInFull(1); again(&shows[0], 1, 2, now - 3600);
  shows[1] = seenInFull(2);
  shows[2] = seenInFull(3); shows[2].seen[2][4] = 0; shows[2].next = "{\"season\":2,\"number\":4,\"title\":\"The last\"}";
  shows[2].plays = 9; shows[2].seen[1][1] = now - 1800;
  shows[3] = seenInFull(4); shows[3].next = "{\"season\":3,\"number\":1,\"title\":\"Back\"}"; again(&shows[3], 2, 1, now - 600);
  shows[4] = seenInFull(5); shows[4].next = shows[3].next;
  nShows = 5; premiere = strdup(iso(now + 90 * DAY)); premiereLast = strdup(iso(now - 400 * DAY));
  n = trakt_resume(v, 64);
  assert(n == 3);
  assert((c = cardOf(v, n, 1)) && !strcmp(c->imdb, "tt0000001:1:3") && c->season == 1 && c->episode2 == 3 && c->progress == 0);
  assert(!c->nameEpisode[0] && trakt_e_a_follow("tt0000001:1:3"));
  assert(c->resumedMs / 1000 == now - 3600);
  assert(!cardOf(v, n, 2));
  assert((c = cardOf(v, n, 3)) && !strcmp(c->imdb, "tt0000003:2:4") && !strcmp(c->nameEpisode, "The last"));
  assert((c = cardOf(v, n, 4)) && !strcmp(c->imdb, "tt0000004:2:2"));
  assert(!cardOf(v, n, 5));
  assert(v[0].resumedMs > v[1].resumedMs && v[1].resumedMs > v[2].resumedMs);
  assert(trakt_resume_last_ms("tt0000002") / 1000 == now - 400 * DAY + 8 * DAY && !trakt_resume_last_ms("tt0000099"));

  // The new season airs in three days: the one waiting for it shows it, the other goes on
  // with the second time through until it is there.
  shows[4].id = 6; shows[3].id = 7; premiere = strdup(iso(now + 3 * DAY));
  n = trakt_resume(v, 64);
  assert(n == 4 && (c = cardOf(v, n, 6)) && !strcmp(c->imdb, "tt0000006:3:1"));
  assert((c = cardOf(v, n, 7)) && !strcmp(c->imdb, "tt0000007:2:2"));

  // Half way through the next one: the pause is newer and wins, as before.
  char p[600];
  snprintf(p, sizeof p, "[{\"progress\":40,\"paused_at\":\"%s\",\"id\":9,\"type\":\"episode\",\"episode\":{\"season\":1,\"number\":3},"
                        "\"show\":{\"title\":\"Show 1\",\"ids\":{\"trakt\":1,\"imdb\":\"tt0000001\"}}}]", iso(now - 60));
  playback = p;
  n = trakt_resume(v, 64);
  assert(n == 4 && (c = cardOf(v, n, 1)) && !strcmp(c->imdb, "tt0000001:1:3") && c->progress == 40);
  puts("ok the row: a show watched again stays, a finished one and one without its new season don't");
}

// ONE EPISODE SEEN, THE NEXT ONE OUT WITH IT, and Trakt's date for both some hours away
// (Harry Potter; Roro, 2026-12-25).
static Show firstSeen(int id) {
  Show s = { .id = id, .perSeason = 1, .seasons = 1, .aired = 0, .plays = 1, .next = "{\"season\":1,\"number\":2,\"title\":\"Two\"}" };
  s.seen[1][1] = now - 600;
  return s;
}
static void outTogether(void) {
  static CatItem v[64];
  const CatItem *c;
  int n;
  playback = "[]"; nShows = 1;
  shows[0] = firstSeen(20); premiere = premiereLast = strdup(iso(now + 5 * 3600));
  n = trakt_resume(v, 64);
  assert(n == 1 && (c = cardOf(v, n, 20)) && !strcmp(c->imdb, "tt0000020:1:2"));
  assert(cwo_premiere(c->imdb) <= (long long)now * 1000);
  // The next one is a week later: to come, with its own date.
  shows[0] = firstSeen(21); premiereLast = strdup(iso(now - DAY)); premiere = strdup(iso(now + 6 * DAY));
  n = trakt_resume(v, 64);
  assert(n == 1 && cwo_premiere(v[0].imdb) / 1000 == now + 6 * DAY);
  // An hour apart on the same evening counts, four hours don't. Unknown stays as it is.
  assert(cwo_same_release(1000, 1000 + 3600000) && !cwo_same_release(1000, 1000 + 4 * 3600000LL));
  assert(!cwo_same_release(0, 5) && !cwo_same_release(CWO_NO_DATA, 5) && !cwo_same_release(9000, 5));
  puts("ok out together: the second of two episodes released at once is not to come");
}

// WHAT HAS BEEN WATCHED, per the read that made the row: by either id.
static void whatWasSeen(void) {
  static CatItem v[64];
  shows[0] = seenInFull(30); shows[1] = seenInFull(31); shows[1].seen[2][4] = 0;
  shows[1].next = "{\"season\":2,\"number\":4,\"title\":\"The last\"}"; nShows = 2;
  trakt_resume(v, 64);
  assert(trakt_resume_seen("tt0000030", 2, 4) && trakt_resume_seen("tmdb:530", 2, 4));
  assert(trakt_resume_seen("tt0000031", 2, 3) && !trakt_resume_seen("tt0000031", 2, 4) && !trakt_resume_seen("tmdb:531", 2, 4));
  assert(!trakt_resume_seen("tt0000030", 3, 1) && !trakt_resume_seen("tt0000099", 1, 1) && !trakt_resume_seen("tmdb:9", 1, 1) && !trakt_resume_seen(NULL, 1, 1));
  puts("ok what was seen: the last episode of a finished show is known at once");
}

int main(void) {
  now = time(NULL);
  setenv("TZ", "UTC", 1);
  theRule();
  theRow();
  outTogether();
  whatWasSeen();
  return 0;
}
