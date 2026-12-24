// The facts of the title that is playing. See title_facts.h.
#include "title_facts.h"
#include "discovery.h"
#include "guests.h"
#include "js.h"
#include "lang.h"
#include "net.h"
#include "showcase.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TMDB "https://api.themoviedb.org/3"

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static char asked[24];      // the title asked for last; a late answer for another is dropped
static int ready;
static TitleFacts facts;
static NextFilm next;       // tmdb 0: none, or not known yet

typedef struct { char imdb[24]; long tmdb; int series2; } Request;

// "tt0903747:1:2" and "tt0903747" are the same title.
static void baseId(char *dst, size_t size, const char *imdb) {
  snprintf(dst, size, "%.*s", (int)strcspn(imdb ? imdb : "", ":"), imdb ? imdb : "");
}

void title_facts_genres(const char *catalog, int max, char *dst, unsigned size) {
  static const char *KIND[] = { "Movie", "Filme", "TV Show", "Series", "Channel", "Programa de TV" };
  const char *p = catalog ? catalog : "";
  size_t used = 0;
  int n = 0;
  dst[0] = 0;
  while (*p && n < max) {
    const char *dot = strstr(p, "\xc2\xb7"), *e = dot ? dot : p + strlen(p);
    char g[48];
    int skip = 0;
    while (*p == ' ') p++;
    while (e > p && e[-1] == ' ') e--;
    snprintf(g, sizeof g, "%.*s", (int)(e > p ? e - p : 0), p);
    for (size_t i = 0; i < sizeof KIND / sizeof KIND[0]; i++)
      if (!strcmp(g, KIND[i]) || !strcmp(g, i18n(KIND[i]))) skip = 1;
    if (g[0] && !skip && used + strlen(g) + 3 < size) {
      used += (size_t)snprintf(dst + used, size - used, "%s%s", used ? ", " : "", g);
      n++;
    }
    if (!dot) break;
    p = dot + 2;
  }
}

int title_facts_read(const char *json, int series2, const char *country, TitleFacts *out) {
  static ShowcaseDetails d;   // large, and only the one worker (or a test) gets here
  static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;
  size_t used = 0;
  memset(out, 0, sizeof *out);
  pthread_mutex_lock(&one);
  if (!showcase_details_read(json, series2, country, &d)) { pthread_mutex_unlock(&one); return 0; }
  title_facts_genres(d.genres, 3, out->genres, sizeof out->genres);
  snprintf(out->age, sizeof out->age, "%s", d.age);
  pthread_mutex_unlock(&one);
  if (!series2) {
    guests_crew_read(json, "Director", out->director, sizeof out->director);
    guests_crew_read(json, "Original Music Composer", out->music, sizeof out->music);
  }
  else {
    int n = 0;
    for (const char *p = js_array(json, NULL, "created_by"); p && n < 2; p = js_next(js_end(p))) {
      char s[64] = "";
      if (!js_text(p, js_end(p), "name", s, sizeof s) || !s[0]) continue;
      used += (size_t)snprintf(out->director + used, sizeof out->director - used, "%s%s", used ? ", " : "", s);
      n++;
    }
  }
  return 1;
}

int title_facts_next_read(const char *json, long tmdb, NextFilm *out) {
  const char *parts;
  char from[12] = "";
  memset(out, 0, sizeof *out);
  if (!json || tmdb <= 0) return 0;
  parts = js_array(json, NULL, "parts");
  for (const char *p = parts; p; p = js_next(js_end(p)))
    if ((long)js_num(p, js_end(p), "id", 0.0) == tmdb) js_text(p, js_end(p), "release_date", from, sizeof from);
  if (strlen(from) != 10) return 0;
  for (const char *p = parts; p; p = js_next(js_end(p))) {
    const char *e = js_end(p);
    char day[12] = "", clip[8] = "", path[120] = "";
    js_text(p, e, "release_date", day, sizeof day);
    js_raw(p, e, "video", clip, sizeof clip);
    if (strlen(day) != 10 || strcmp(day, from) <= 0 || !strcmp(clip, "true")) continue;
    if (out->tmdb && strcmp(day, out->day) >= 0) continue;
    memset(out, 0, sizeof *out);
    out->tmdb = (long)js_num(p, e, "id", 0.0);
    snprintf(out->day, sizeof out->day, "%s", day);
    js_text(p, e, "title", out->title, sizeof out->title);
    if (js_text(p, e, "poster_path", path, sizeof path) && path[0] == '/')
      snprintf(out->poster, sizeof out->poster, "https://image.tmdb.org/t/p/w342%s", path);
  }
  return out->tmdb > 0 && out->title[0];
}

static void *fetch(void *arg) {
  Request *q = arg;
  const char *k = desc_key_tmdb_fallback(), *kind = q->series2 ? "tv" : "movie";
  char url[400], reg[3] = "US", *resp;
  TitleFacts f;
  long id = q->tmdb, series = 0;
  int ok = 0;
  if (k && *k && id <= 0 && !strncmp(q->imdb, "tt", 2)) {
    snprintf(url, sizeof url, "%s/find/%s?api_key=%s&external_source=imdb_id", TMDB, q->imdb, k);
    resp = net_download(url, 10);
    if (resp) {
      const char *v = js_array(resp, NULL, q->series2 ? "tv_results" : "movie_results");
      if (v) id = (long)js_num(v, js_end(v), "id", 0.0);
      free(resp);
    }
  }
  if (k && *k && id > 0) {
    showcase_region_read(reg);
    snprintf(url, sizeof url, "%s/%s/%ld?api_key=%s&language=%s&append_to_response=%s", TMDB, kind, id, k,
             desc_tmdb_lang(), q->series2 ? "content_ratings" : "credits,release_dates");
    resp = net_download(url, 10);
    if (resp) {
      const char *own = q->series2 ? NULL : strstr(resp, "\"belongs_to_collection\"");
      ok = title_facts_read(resp, q->series2, reg, &f);
      if (own) {               // null when the film stands alone
        own += strlen("\"belongs_to_collection\"");
        own += strspn(own, " :\t\n");
        if (*own == '{') series = (long)js_num(own, js_end(own), "id", 0.0);
      }
      free(resp);
    }
  }
  printf("[facts] %s: %s (tmdb %ld)\n", q->imdb, ok ? "ok" : "none", id);
  fflush(stdout);
  pthread_mutex_lock(&lock);
  if (!strcmp(asked, q->imdb)) {
    if (ok) { facts = f; ready = 1; }
    else asked[0] = 0;         // the network may be back for the next episode
  }
  pthread_mutex_unlock(&lock);
  // The facts are there already: the pause screen need not wait for this one.
  if (series > 0) {
    NextFilm n;
    snprintf(url, sizeof url, "%s/collection/%ld?api_key=%s&language=%s", TMDB, series, k, desc_tmdb_lang());
    resp = net_download(url, 10);
    if (resp) {
      int have = title_facts_next_read(resp, id, &n);
      free(resp);
      printf("[facts] %s: next in the series %s (%s)\n", q->imdb, have ? n.title : "none", have ? n.day : "-");
      fflush(stdout);
      pthread_mutex_lock(&lock);
      if (have && !strcmp(asked, q->imdb)) next = n;
      pthread_mutex_unlock(&lock);
    }
  }
  free(q);
  return NULL;
}

void title_facts_request(const char *imdb, long tmdb, int series2) {
  Request *q = calloc(1, sizeof *q);
  pthread_t t;
  int same;
  if (!q) return;
  baseId(q->imdb, sizeof q->imdb, imdb);
  q->tmdb = tmdb; q->series2 = series2;
  pthread_mutex_lock(&lock);
  same = !q->imdb[0] || !strcmp(asked, q->imdb);
  if (!same) { snprintf(asked, sizeof asked, "%s", q->imdb); ready = 0; next.tmdb = 0; }
  pthread_mutex_unlock(&lock);
  if (same || pthread_create(&t, NULL, fetch, q)) { free(q); return; }
  pthread_detach(t);
}

int title_facts_copy(const char *imdb, TitleFacts *out) {
  char id[24];
  int ok;
  baseId(id, sizeof id, imdb);
  pthread_mutex_lock(&lock);
  ok = strcmp(asked, id) ? 0 : ready ? 1 : -1;
  if (ok > 0) *out = facts;
  pthread_mutex_unlock(&lock);
  return ok;
}

int title_facts_next(const char *imdb, NextFilm *out) {
  char id[24];
  int ok;
  baseId(id, sizeof id, imdb);
  pthread_mutex_lock(&lock);
  ok = id[0] && !strcmp(asked, id) && next.tmdb > 0;
  if (ok) *out = next;
  pthread_mutex_unlock(&lock);
  return ok;
}
