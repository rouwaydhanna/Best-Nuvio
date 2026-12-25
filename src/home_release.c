// See home_release.h.
#include "home_release.h"
#include "data.h"
#include "discovery.h"
#include "js.h"
#include "net.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define HR_FILE   "home-releases.txt"      // imdb \t early \t when it was asked \t minutes
#define HR_MAX    256
#define HR_NET_S  4
// Out stays out. "Not yet" is asked again the same day: a surprise release is the one
// moment the answer matters.
#define HR_OUT_S    (60L * 24 * 3600)
#define HR_EARLY_S  (4L * 3600)
#define HR_FAILED_S (10L * 60)
#define HR_CINEMA_DAYS 180

typedef struct { char imdb[24]; int early, minutes; long when; } Film;      // early -1 = no answer
static Film films[HR_MAX];
static int nFilms, next, loaded;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static char *(*getTest)(const char *, int);
static const char *keyTest;

static int fresh(const Film *f) {
  long age = (long)time(NULL) - f->when;
  return age >= 0 && age < (f->early == 0 ? HR_OUT_S : f->early == 1 ? HR_EARLY_S : HR_FAILED_S);
}
static Film *find(const char *imdb) {
  int i;
  for (i = 0; i < nFilms; i++) if (!strcmp(films[i].imdb, imdb)) return &films[i];
  return NULL;
}
static void put(const char *imdb, int early, int minutes, long when) {
  Film *f = find(imdb);
  if (!f) {
    if (nFilms < HR_MAX) f = &films[nFilms++];
    else { f = &films[next]; next = (next + 1) % HR_MAX; }
  }
  snprintf(f->imdb, sizeof f->imdb, "%s", imdb);
  f->early = early; f->minutes = minutes; f->when = when;
}
static void load(void) {
  char *t, *line, *ctx = NULL;
  if (loaded) return;
  loaded = 1;
  if (getTest || !(t = data_read(HR_FILE))) return;
  for (line = strtok_r(t, "\n", &ctx); line; line = strtok_r(NULL, "\n", &ctx)) {
    char imdb[24];
    int early, minutes = 0;
    long when;
    if (sscanf(line, "%23s %d %ld %d", imdb, &early, &when, &minutes) >= 3 && (early == 0 || early == 1))
      put(imdb, early, minutes, when);
  }
  free(t);
}
static void store(void) {
  static char t[HR_MAX * 48];
  size_t k = 0;
  int i;
  if (getTest) return;
  t[0] = 0;
  for (i = 0; i < nFilms; i++)
    if (films[i].early >= 0 && fresh(&films[i]))
      k += (size_t)snprintf(t + k, sizeof t - k, "%s\t%d\t%ld\t%d\n",
                            films[i].imdb, films[i].early, films[i].when, films[i].minutes);
  data_write_light(HR_FILE, t);
}

// Days since 1 January 2000, near enough to subtract two of them. 0 = not a date.
static long dayOf(const char *iso) {
  static const int before[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
  int y, m, d;
  if (sscanf(iso, "%4d-%2d-%2d", &y, &m, &d) != 3 || y < 1900 || m < 1 || m > 12) return 0;
  return (y - 2000) * 365L + (y - 1997) / 4 + before[m - 1] + d + 40000;
}

// The value of the first `key` (with its quotes) in [p, end), or NULL.
static const char *valueOf(const char *p, const char *end, const char *key) {
  const char *v = strstr(p, key);
  if (!v || v >= end) return NULL;
  v += strlen(key);
  v += strspn(v, " \t\r\n:");
  return v < end ? v : NULL;
}

int home_release_read(const char *body, const char *today, int *minutes) {
  const char *end, *o, *of, *c;
  char status[40] = "", day[40] = "";
  long now = dayOf(today), cinema = 0, d;
  *minutes = 0;
  if (!body || *body != '{' || !now) return -1;
  end = body + strlen(body);
  *minutes = (int)js_num(body, end, "runtime", 0.0);
  js_text_root_em(body, end, "status", status, sizeof status);
  js_text_root_em(body, end, "release_date", day, sizeof day);
  if (!status[0] && !day[0]) return -1;
  // "buy" alone is not proof: shops take orders before the day.
  if ((o = valueOf(body, end, "\"watch/providers\"")) != NULL && *o == '{') {
    static const char *const KINDS[] = { "\"flatrate\"", "\"free\"", "\"ads\"", "\"rent\"" };
    int k;
    if (!(of = js_end(o))) of = end;
    for (k = 0; k < 4; k++)
      if ((c = valueOf(o, of, KINDS[k])) != NULL && *c == '[' && c[1 + strspn(c + 1, " \t\r\n")] == '{') return 0;
  }
  if ((o = valueOf(body, end, "\"release_dates\"")) != NULL && *o == '{') {
    of = js_end(o);
    for (c = js_array(o, of, "results"); c && of && c < of; c = js_next(js_end(c))) {
      const char *cf = js_end(c), *r;
      if (!cf) break;
      for (r = js_array(c, cf, "release_dates"); r && r < cf; r = js_next(js_end(r))) {
        const char *rf = js_end(r);
        char when[40] = "";
        int kind;
        if (!rf) break;
        kind = (int)js_num(r, rf, "type", 0.0);
        js_text(r, rf, "release_date", when, sizeof when);
        if (!(d = dayOf(when))) continue;
        if (kind >= 4 && d <= now) return 0;                          // digital, disc, TV
        if ((kind == 2 || kind == 3) && (!cinema || d < cinema)) cinema = d;
      }
    }
  }
  if (!cinema) cinema = dayOf(day);
  if (cinema) return now - cinema <= HR_CINEMA_DAYS;
  return status[0] && strcmp(status, "Released") ? 1 : -1;            // still being made
}

static char *get(const char *url) {
  int st = 0;
  char *c = getTest ? getTest(url, HR_NET_S) : net_download_st(url, HR_NET_S, NULL, &st);
  if (c && !getTest && (st < 200 || st >= 300)) { free(c); c = NULL; }
  return c;
}

int home_release_early(const char *imdb) {
  int r = -1;
  Film *f;
  if (!imdb || !*imdb) return -1;
  pthread_mutex_lock(&lock);
  load();
  if ((f = find(imdb)) != NULL) r = f->early;
  pthread_mutex_unlock(&lock);
  return r;
}

int home_release_minutes(const char *imdb) {
  int r = 0;
  Film *f;
  if (!imdb || !*imdb) return 0;
  pthread_mutex_lock(&lock);
  load();
  if ((f = find(imdb)) != NULL) r = f->minutes;
  pthread_mutex_unlock(&lock);
  return r;
}

void home_release_ask(const char *imdb) {
  char url[400], key[160], today[12];
  const char *k = keyTest;
  char *body;
  long id = 0;
  int early = -1, minutes = 0, known;
  time_t t = time(NULL);
  struct tm tmv;
  Film *f;
  if (!imdb || strncmp(imdb, "tt", 2) || strlen(imdb) >= sizeof f->imdb) return;
  if (!k) { k = desc_key_tmdb(); if (!k || !*k) k = desc_key_tmdb_fallback(); }
  if (!k || !*k) return;
  snprintf(key, sizeof key, "%s", k);
  pthread_mutex_lock(&lock);
  load();
  known = (f = find(imdb)) != NULL && fresh(f);
  pthread_mutex_unlock(&lock);
  if (known) return;

  snprintf(url, sizeof url, "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id", imdb, key);
  if ((body = get(url)) != NULL) {
    const char *v = js_array(body, NULL, "movie_results");
    if (v && *v == '{') id = (long)js_num(v, js_end(v), "id", 0.0);
    free(body);
  }
  if (id > 0) {
    snprintf(url, sizeof url, "https://api.themoviedb.org/3/movie/%ld?api_key=%s"
             "&append_to_response=release_dates,watch/providers", id, key);
    if ((body = get(url)) != NULL) {
      if (localtime_r(&t, &tmv)) {
        strftime(today, sizeof today, "%Y-%m-%d", &tmv);
        early = home_release_read(body, today, &minutes);
      }
      free(body);
    }
  }
  pthread_mutex_lock(&lock);
  // A failed request does not wipe out what an older one said.
  if (early >= 0 || !(f = find(imdb))) put(imdb, early, minutes, (long)t);
  if (early >= 0) store();
  pthread_mutex_unlock(&lock);
  printf("[home release] %s: %s\n", imdb,
         early == 1 ? "only in cinemas so far" : early == 0 ? "out" : "not known");
}

void home_release_test(char *(*fn)(const char *, int), const char *key) {
  pthread_mutex_lock(&lock);
  getTest = fn; keyTest = key;
  nFilms = next = 0; loaded = 0;
  pthread_mutex_unlock(&lock);
}
