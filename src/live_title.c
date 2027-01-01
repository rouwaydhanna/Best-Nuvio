#include "live_title.h"
#include "discovery.h"
#include "js.h"
#include "live_names.h"
#include "net.h"
#include <ctype.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { char title[200]; int year, film, state; long tmdb; char imdb[24]; _Atomic int done; } Look;   // done: 1 = answered, 2 = nobody waits
static Look *look;

// The same title? 2 = letter by letter, 1 = one is the other with more behind it ("Title: the film").
static int same(const char *a, const char *b) {
  char x[240], y[240];
  size_t n, m;
  live_plain(a, x, sizeof x); live_plain(b, y, sizeof y);
  if (!x[0] || !y[0]) return 0;
  if (!strcmp(x, y)) return 2;
  n = strlen(x); m = strlen(y);
  if (n > m) return m > 5 && !strncmp(x, y, m) && x[m] == ' ';
  return n > 5 && !strncmp(x, y, n) && y[n] == ' ';
}
// How well a result fits; 0 = it is another title. TMDB answers in order of how likely, so
// among equals the first one stays.
static int fits(int like, int year, int when) {
  if (!like) return 0;
  if (!year || !when) return like * 10;
  if (year == when) return like * 10 + 9;
  if (abs(year - when) == 1) return like * 10 + 6;      // made one year, shown the next
  return like == 2 ? 2 : 0;                              // the same name, another film
}
long live_title_pick_tmdb(const char *json, const char *title, int year, int film) {
  long best = 0;
  int most = 0, n = 0;
  for (const char *p = js_array(json, NULL, "results"); p && *p && n < 20; p = js_next(js_end(p)), n++) {
    const char *e = js_end(p);
    char name[240] = "", own[240] = "", day[16] = "";
    int like, f;
    if (!e) break;
    js_text(p, e, film ? "title" : "name", name, sizeof name);
    js_text(p, e, film ? "original_title" : "original_name", own, sizeof own);
    js_text(p, e, film ? "release_date" : "first_air_date", day, sizeof day);
    like = same(title, name);
    if (like < 2) { int o = same(title, own); if (o > like) like = o; }
    // Found by a name it has in another language: only the year can confirm that.
    if (!like && year && atoi(day) == year && !n) like = 1;
    f = fits(like, film ? year : 0, atoi(day));
    if (f > most) { most = f; best = (long)js_num(p, e, "id", 0); }
  }
  return most > 2 ? best : 0;
}
void live_title_pick_meta(const char *json, const char *title, int year, char *imdb, unsigned size) {
  int most = 2, n = 0;
  imdb[0] = 0;
  for (const char *p = js_array(json, NULL, "metas"); p && *p && n < 30; p = js_next(js_end(p)), n++) {
    const char *e = js_end(p);
    char name[240] = "", id[24] = "", when[24] = "";
    int f;
    if (!e) break;
    js_text(p, e, "name", name, sizeof name); js_text(p, e, "releaseInfo", when, sizeof when);
    js_text(p, e, "imdb_id", id, sizeof id);
    if (strncmp(id, "tt", 2)) js_text(p, e, "id", id, sizeof id);
    f = strncmp(id, "tt", 2) ? 0 : fits(same(title, name), year, atoi(when));
    if (f > most) { most = f; snprintf(imdb, size, "%s", id); }
  }
}
static void escaped(const char *s, char *d, size_t size) {
  size_t n = 0;
  for (; *s && n + 4 < size; s++) {
    if (isalnum((unsigned char)*s)) d[n++] = *s;
    else n += (size_t)snprintf(d + n, size - n, "%%%02X", (unsigned char)*s);
  }
  d[n] = 0;
}
static void *work(void *u) {
  Look *l = u;
  const char *key = desc_key_tmdb();
  char q[640], url[1100], *b = NULL;
  escaped(l->title, q, sizeof q);
  if (key && key[0]) {
    snprintf(url, sizeof url, "https://api.themoviedb.org/3/search/%s?api_key=%s&query=%s", l->film ? "movie" : "tv", key, q);
    if ((b = net_download(url, 8))) l->tmdb = live_title_pick_tmdb(b, l->title, l->year, l->film);
    free(b);
  }
  if (!l->tmdb) {
    snprintf(url, sizeof url, "https://v3-cinemeta.strem.io/catalog/%s/top/search=%s.json", l->film ? "movie" : "series", q);
    if ((b = net_download(url, 8))) live_title_pick_meta(b, l->title, l->film ? l->year : 0, l->imdb, sizeof l->imdb);
    free(b);
  }
  l->state = l->tmdb || l->imdb[0] ? 1 : -1;
  if (atomic_exchange(&l->done, 1) == 2) free(l);
  return NULL;
}
void live_title_forget(void) { if (look && atomic_exchange(&look->done, 2) == 1) free(look); look = NULL; }
void live_title_look(const char *title, int year, int film) {
  pthread_t t;
  live_title_forget();
  if (!(look = calloc(1, sizeof *look))) return;
  snprintf(look->title, sizeof look->title, "%s", title); look->year = year; look->film = film;
  if (pthread_create(&t, NULL, work, look)) { look->state = -1; atomic_store(&look->done, 1); return; }
  pthread_detach(t);
}
int live_title_found(long *tmdb, char *imdb, unsigned size) {
  int r;
  if (!look || atomic_load(&look->done) != 1) return 0;
  r = look->state; *tmdb = look->tmdb; snprintf(imdb, size, "%s", look->imdb);
  free(look); look = NULL;
  return r;
}
