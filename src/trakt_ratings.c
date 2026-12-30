#include "trakt_ratings.h"
#include "trakt.h"
#include "data.h"
#include "js.h"
#include "net.h"
#include "profiles.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define FILE_NAME "trakt-ratings-pending.txt"
#define WAIT_MAX 64
#define KEEP_SEC (30 * 24 * 3600L)
#define SETTLE_SEC 2

// What Trakt has.
typedef struct { char imdb[16]; long tmdb; int series, rating; long at; } Rated;
static Rated *rated;
static int nRated, known;          // known: read at least once with this credential
static unsigned sentCount;         // a list asked for before one of ours arrived is already old
static char cred[220];             // the Authorization line `rated` was read with

// What Trakt has not accepted yet.
typedef struct { char id[24]; int series, rating, profile, old; long at; unsigned serial; } Wait;
static Wait waits[WAIT_MAX];
static int nWaits, fileRead, failures, live;
static unsigned serials;
static long tryAt;
static char refused[24];           // the last title Trakt had a "no" for
static int refusedSeries;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

// "tt123:1:2" -> "tt123"; "tmdb:238" keeps its number. 0 when it is neither.
static int titleId(char *dst, size_t n, const char *id) {
  size_t k;
  if (!id) return 0;
  k = !strncmp(id, "tmdb:", 5) ? 5 : 0;
  if (!k && strncmp(id, "tt", 2)) return 0;
  k += strcspn(id + k, ":");
  if (k >= n || k == 5 * !strncmp(id, "tmdb:", 5)) return 0;
  memcpy(dst, id, k); dst[k] = 0;
  return 1;
}
static int isSeries(const char *kind) { return kind && (!strcmp(kind, "series") || !strcmp(kind, "show")); }

// The ones below: with `lock` held.
static Rated *findRated(const char *id, int series) {
  const long tmdb = !strncmp(id, "tmdb:", 5) ? atol(id + 5) : 0;
  for (int i = 0; i < nRated; i++)
    if (rated[i].series == series && (tmdb ? rated[i].tmdb == tmdb : !strcmp(rated[i].imdb, id))) return &rated[i];
  return NULL;
}
// The same title may be asked for by its other id.
static int sameTitle(const char *a, const char *b, int series) {
  Rated *r;
  if (!strcmp(a, b)) return 1;
  r = findRated(a, series);
  return r && r == findRated(b, series);
}
static int findWait(const char *id, int series) {
  for (int i = 0; i < nWaits; i++)
    if (waits[i].profile == profiles_active() && waits[i].series == series && sameTitle(waits[i].id, id, series)) return i;
  return -1;
}
static void writeFile(void) {
  char out[WAIT_MAX * 80];
  size_t n = 0;
  for (int i = 0; i < nWaits; i++)
    n += (size_t)snprintf(out + n, sizeof out - n, "%d\t%s\t%s\t%d\t%ld\n", waits[i].profile,
                          waits[i].series ? "series" : "movie", waits[i].id, waits[i].rating, waits[i].at);
  if (nWaits) data_write(FILE_NAME, out); else data_erase(FILE_NAME);
}
static void drop(int i) { memmove(waits + i, waits + i + 1, (size_t)(--nWaits - i) * sizeof *waits); }
static void readFile(void) {
  char *text, *line, *save = NULL;
  if (fileRead) return;
  fileRead = 1;
  text = data_read(FILE_NAME);
  for (line = text ? strtok_r(text, "\n", &save) : NULL; line && nWaits < WAIT_MAX; line = strtok_r(NULL, "\n", &save)) {
    Wait w;
    char kind[8], id[24];
    memset(&w, 0, sizeof w);
    if (sscanf(line, "%d\t%7[^\t]\t%23[^\t]\t%d\t%ld", &w.profile, kind, id, &w.rating, &w.at) != 5 ||
        !titleId(w.id, sizeof w.id, id) || w.rating < 0 || w.rating > 10) continue;
    w.series = isSeries(kind); w.old = 1; w.serial = ++serials;
    waits[nWaits++] = w;
  }
  free(text);
}
// The one to send now, or -1. Drops those there is nothing to send for.
static int nextWait(int hurry) {
  const long now = (long)time(NULL);
  for (int i = 0; i < nWaits; i++) {
    Rated *r;
    if (waits[i].profile != profiles_active()) continue;
    if (now - waits[i].at > KEEP_SEC) { drop(i--); writeFile(); continue; }
    // Left by an earlier run: another device may have rated it since, and that one counts.
    if (waits[i].old && !known) continue;
    if (!hurry && !waits[i].old && now >= waits[i].at && now - waits[i].at < SETTLE_SEC) continue;
    r = findRated(waits[i].id, waits[i].series);
    if (known && ((r ? r->rating : 0) == waits[i].rating || (waits[i].old && r && r->at > waits[i].at))) {
      drop(i--); writeFile(); continue;
    }
    return i;
  }
  return -1;
}
static void setRated(const char *id, int series, int rating) {
  Rated *r = findRated(id, series), *more;
  if (!r) {
    if (!rating || !(more = realloc(rated, (size_t)(nRated + 1) * sizeof *rated))) return;
    rated = more; r = &rated[nRated++];
    memset(r, 0, sizeof *r);
    if (!strncmp(id, "tmdb:", 5)) r->tmdb = atol(id + 5); else snprintf(r->imdb, sizeof r->imdb, "%.15s", id);
    r->series = series;
  }
  r->rating = rating; r->at = (long)time(NULL);
}

int trakt_rating(const char *id, const char *kind) {
  char t[24];
  int rating = 0, i;
  Rated *r;
  if (!titleId(t, sizeof t, id)) return 0;
  pthread_mutex_lock(&lock);
  if ((i = findWait(t, isSeries(kind))) >= 0) rating = waits[i].rating;
  else if ((r = findRated(t, isSeries(kind)))) rating = r->rating;
  else if (!known) rating = -1;
  pthread_mutex_unlock(&lock);
  return rating;
}

int trakt_ratings_known(void) {
  int k;
  pthread_mutex_lock(&lock); k = known; pthread_mutex_unlock(&lock);
  return k;
}

int trakt_rating_state(const char *id, const char *kind) {
  char t[24];
  int state = TRAKT_RATING_FINE, series = isSeries(kind);
  if (!titleId(t, sizeof t, id)) return state;
  pthread_mutex_lock(&lock);
  if (findWait(t, series) >= 0) { if (failures) state = TRAKT_RATING_WAITS; }
  else if (refused[0] && refusedSeries == series && sameTitle(refused, t, series)) state = TRAKT_RATING_REFUSED;
  pthread_mutex_unlock(&lock);
  return state;
}

// Did Trakt say it doesn't know the title? It answers 201 all the same.
static int notFound(const char *resp, const char *group) {
  const char *o = resp ? strstr(resp, "\"not_found\"") : NULL, *p;
  if (!o || !(o = strchr(o, '{'))) return 0;
  p = js_array(o, js_end(o), group);
  return p && *p == '{';
}

// The HTTP status, 0 when there was no answer.
static int sendOne(const Wait *w, int *unknown) {
  const char *cab[4], *group = w->series ? "shows" : "movies";
  char aut[220], key[140], ids[48], body[160], *resp;
  int status = 0;
  *unknown = 0;
  if (!trakt_headers(cab, aut, sizeof aut, key, sizeof key)) return 0;
  if (!strncmp(w->id, "tmdb:", 5)) snprintf(ids, sizeof ids, "{\"tmdb\":%ld}", atol(w->id + 5));
  else snprintf(ids, sizeof ids, "{\"imdb\":\"%s\"}", w->id);
  if (w->rating) snprintf(body, sizeof body, "{\"%s\":[{\"rating\":%d,\"ids\":%s}]}", group, w->rating, ids);
  else snprintf(body, sizeof body, "{\"%s\":[{\"ids\":%s}]}", group, ids);
  resp = net_post_st(w->rating ? "https://api.trakt.tv/sync/ratings" : "https://api.trakt.tv/sync/ratings/remove",
                     20, cab, body, &status);
  if (w->rating) *unknown = notFound(resp, group);
  printf("[trakt] rating %d for %s (%s) -> HTTP %d%s\n", w->rating, w->id, w->series ? "series" : "movie", status,
         *unknown ? ", title unknown to Trakt" : "");
  fflush(stdout);
  free(resp);
  return status;
}

static int hurried;
static void *sender(void *u) {
  (void)u;
  for (;;) {
    Wait w;
    int i, status, unknown, taken;
    pthread_mutex_lock(&lock);
    i = nextWait(hurried);
    if (i < 0) { live = 0; pthread_mutex_unlock(&lock); return NULL; }
    w = waits[i];
    pthread_mutex_unlock(&lock);
    status = sendOne(&w, &unknown);
    pthread_mutex_lock(&lock);
    // No answer, the token, somebody in between (403), too many requests, Trakt down: worth
    // another try. Any other answer is a last word.
    if (!status || status == 401 || status == 403 || status == 408 || status == 429 || status >= 500) {
      static const int AGAIN[] = { 15, 60, 300, 900 };
      const int s = AGAIN[failures < 3 ? failures : 3];
      failures++;
      tryAt = (long)time(NULL) + s;
      printf("[trakt] %d ratings waiting for Trakt, again in %d s\n", nWaits, s); fflush(stdout);
      live = 0;
      pthread_mutex_unlock(&lock);
      return NULL;
    }
    failures = 0;
    taken = status >= 200 && status < 300 && !unknown;
    if (taken) { setRated(w.id, w.series, w.rating); sentCount++; }
    else { snprintf(refused, sizeof refused, "%s", w.id); refusedSeries = w.series; }
    // Another press may have replaced it meanwhile: that one has its own turn.
    for (i = 0; i < nWaits; i++) if (waits[i].serial == w.serial) { drop(i); writeFile(); break; }
    pthread_mutex_unlock(&lock);
  }
}
static void start(void) {   // with `lock` held
  pthread_t t;
  if (live) return;
  live = 1;
  if (pthread_create(&t, NULL, sender, NULL) != 0) live = 0;
  else pthread_detach(t);
}

int trakt_rate(const char *id, const char *kind, int rating) {
  Wait w;
  int i;
  memset(&w, 0, sizeof w);
  if (!trakt_active() || !titleId(w.id, sizeof w.id, id)) return 0;
  w.series = isSeries(kind); w.rating = rating < 0 || rating > 10 ? 0 : rating;
  w.at = (long)time(NULL); w.profile = profiles_active();
  pthread_mutex_lock(&lock);
  readFile();
  if ((i = findWait(w.id, w.series)) >= 0) drop(i);
  if (nWaits == WAIT_MAX) drop(0);
  if (refused[0] && sameTitle(refused, w.id, w.series)) refused[0] = 0;
  w.serial = ++serials;
  waits[nWaits++] = w;
  tryAt = 0;
  writeFile();
  pthread_mutex_unlock(&lock);
  return 1;
}

void trakt_ratings_pump(long nowSec) {
  const char *cab[4];
  char aut[220] = "", key[140];
  if (pthread_mutex_trylock(&lock)) return;
  if (!trakt_headers(cab, aut, sizeof aut, key, sizeof key)) aut[0] = 0;
  if (strcmp(aut, cred)) {   // another account, a renewed token, or none
    snprintf(cred, sizeof cred, "%s", aut);
    free(rated); rated = NULL; nRated = known = 0;
    refused[0] = 0; tryAt = 0; failures = 0;
  }
  if (aut[0] && !trakt_refused()) {   // refused: the renewal comes first (trakt_auth_step)
    readFile();
    if (nWaits && !live && nowSec >= tryAt && nextWait(0) >= 0) start();
  }
  pthread_mutex_unlock(&lock);
}

void trakt_ratings_wait(int ms) {
  pthread_mutex_lock(&lock);
  if (nWaits && !failures && trakt_active() && !trakt_refused()) { hurried = 1; start(); }
  pthread_mutex_unlock(&lock);
  for (;; ms -= 10) {
    int on;
    pthread_mutex_lock(&lock); on = live; pthread_mutex_unlock(&lock);
    if (!on) break;
    if (ms <= 0) { printf("[trakt] closing with a rating on its way; if it fails it goes at the next start\n"); break; }
    usleep(10000);
  }
  hurried = 0;
}

// One list of Trakt's, added to `*v`. 0 when it did not come whole.
static int readList(const char *const *cab, int series, Rated **v, int *n) {
  char url[80], *json;
  const char *what = series ? "shows" : "movies", *name = series ? "\"show\"" : "\"movie\"";
  snprintf(url, sizeof url, "https://api.trakt.tv/sync/ratings/%s", what);
  json = trakt_download_pages(url, 250, cab);
  if (json && !trakt_pages_whole()) { free(json); json = NULL; }
  if (!json) return 0;
  for (const char *p = js_root_array(json); p; p = js_next(js_end(p))) {
    const char *f = js_end(p), *o = p, *of, *ids;
    char when[40] = "";
    Rated r, *more;
    if (!f) break;
    memset(&r, 0, sizeof r);
    // "type":"movie" comes before "movie":{...}: the object is the one with a brace.
    while ((o = strstr(o, name)) && o < f) { o += strlen(name); o += strspn(o, " :"); if (*o == '{') break; }
    if (!o || o >= f || !(of = js_end(o)) || !(ids = strstr(o, "\"ids\"")) || ids >= of) continue;
    r.series = series;
    r.rating = (int)js_num(p, o, "rating", 0);
    if (!r.rating) r.rating = (int)js_num(of, f, "rating", 0);
    if (!js_text(p, o, "rated_at", when, sizeof when)) js_text(of, f, "rated_at", when, sizeof when);
    r.at = when[0] ? (long)(js_ms_iso(when) / 1000) : 0;
    js_text(ids, of, "imdb", r.imdb, sizeof r.imdb);
    if (strncmp(r.imdb, "tt", 2)) r.imdb[0] = 0;
    r.tmdb = (long)js_num(ids, of, "tmdb", 0);
    if (r.rating < 1 || r.rating > 10 || (!r.imdb[0] && r.tmdb <= 0)) continue;
    if (!(*n & 255)) { if (!(more = realloc(*v, (size_t)(*n + 256) * sizeof r))) break; *v = more; }
    (*v)[(*n)++] = r;
  }
  free(json);
  return 1;
}

int trakt_ratings_read(const char *const *cab) {
  Rated *v = NULL;
  int n = 0, ok;
  unsigned before;
  pthread_mutex_lock(&lock); before = sentCount; pthread_mutex_unlock(&lock);
  ok = readList(cab, 0, &v, &n) && readList(cab, 1, &v, &n);
  pthread_mutex_lock(&lock);
  // One of ours arrived while the list was on its way, or the account changed: ask again.
  if (before != sentCount || strcmp(cab[0], cred)) ok = 0;
  if (ok) { free(rated); rated = v; nRated = n; known = 1; }
  pthread_mutex_unlock(&lock);
  if (!ok) free(v);
  printf("[trakt] ratings read: %d%s\n", n, ok ? "" : ", not used"); fflush(stdout);
  return ok;
}
