#include "trailer_ytb.h"
#include "discovery.h"
#include "net.h"
#include "js.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// One title at a time: the button on the page that is open.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static char idCurrent[32], key2[16], reason[64];
static int  answered, emFlight;
static unsigned gen;

typedef struct { char id[32]; long tmdb; int series2; unsigned ger; } Request;

static int keyValid(const char *k) {
  int i;
  for (i = 0; k[i]; i++)
    if (!((k[i] >= '0' && k[i] <= '9') || (k[i] >= 'a' && k[i] <= 'z') ||
          (k[i] >= 'A' && k[i] <= 'Z') || k[i] == '-' || k[i] == '_')) return 0;
  return i >= 6 && i <= 15;
}

// Trailer first, then Teaser; English or no language before others.
static int choose(const char *body_text, char *out, size_t n) {
  const char *v = js_array(body_text, NULL, "results");
  int best = -1;
  out[0] = 0;
  for (; v; v = js_next(js_end(v))) {
    const char *vf = js_end(v);
    char site[24] = "", kind[24] = "", key[20] = "", lg[8] = "";
    int rating;
    js_text(v, vf, "site", site, sizeof site);
    js_text(v, vf, "type", kind, sizeof kind);
    js_text(v, vf, "key", key, sizeof key);
    js_text(v, vf, "iso_639_1", lg, sizeof lg);
    if (strcmp(site, "YouTube") || !keyValid(key)) continue;
    rating = !strcmp(kind, "Trailer") ? 4 : !strcmp(kind, "Teaser") ? 2 : -1;
    if (rating < 0) continue;
    if (!lg[0] || !strcmp(lg, "en")) rating += 1;
    if (rating > best) { best = rating; snprintf(out, n, "%s", key); }
  }
  return out[0] != 0;
}

static void publish(const Request *p, const char *k, const char *m) {
  pthread_mutex_lock(&lock);
  if (p->ger == gen) {
    snprintf(key2, sizeof key2, "%s", k ? k : "");
    snprintf(reason, sizeof reason, "%s", m ? m : "");
    answered = 1; emFlight = 0;
  }
  pthread_mutex_unlock(&lock);
  printf("[trailer] youtube %s: %s\n", p->id, k && k[0] ? k : m);
  fflush(stdout);
}

static void *fetch(void *arg) {
  Request *p = arg;
  const char *ch = desc_key_tmdb_fallback();
  char url[400], key[20] = "";
  char *body_text;
  long tmdb = p->tmdb;
  int series2 = p->series2;
  if (!ch || !ch[0]) { publish(p, "", "no TMDB key in this build"); free(p); return NULL; }
  if (tmdb <= 0 && !strncmp(p->id, "tmdb:", 5)) tmdb = atol(p->id + 5);
  if (tmdb <= 0 && !strncmp(p->id, "tt", 2)) {
    const char *r;
    snprintf(url, sizeof url, "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id",
             p->id, ch);
    body_text = net_download(url, 15);
    if (!body_text) { publish(p, "", "TMDB no answer"); free(p); return NULL; }
    r = js_array(body_text, NULL, series2 ? "tv_results" : "movie_results");
    if (!r) { r = js_array(body_text, NULL, series2 ? "movie_results" : "tv_results"); if (r) series2 = !series2; }
    if (r) tmdb = (long)js_num(r, js_end(r), "id", 0.0);
    free(body_text);
    if (tmdb <= 0) { publish(p, "", "not on TMDB"); free(p); return NULL; }
  }
  if (tmdb <= 0) { publish(p, "", "no id"); free(p); return NULL; }
  snprintf(url, sizeof url, "https://api.themoviedb.org/3/%s/%ld/videos?api_key=%s",
           series2 ? "tv" : "movie", tmdb, ch);
  body_text = net_download(url, 15);
  if (!body_text) { publish(p, "", "TMDB no answer"); free(p); return NULL; }
  if (!choose(body_text, key, sizeof key)) publish(p, "", "TMDB lists no trailer");
  else publish(p, key, "");
  free(body_text);
  free(p);
  return NULL;
}

void trailer_ytb_request(const char *id, long tmdb, int series2) {
  Request *p;
  pthread_t f;
  if (!id || !id[0] || strlen(id) >= sizeof idCurrent) return;
  pthread_mutex_lock(&lock);
  if (!strcmp(idCurrent, id) && (emFlight || answered)) { pthread_mutex_unlock(&lock); return; }
  snprintf(idCurrent, sizeof idCurrent, "%s", id);
  key2[0] = reason[0] = 0; answered = 0; emFlight = 1;
  gen++;
  p = calloc(1, sizeof *p);
  if (p) { snprintf(p->id, sizeof p->id, "%s", id); p->tmdb = tmdb; p->series2 = series2 ? 1 : 0; p->ger = gen; }
  pthread_mutex_unlock(&lock);
  if (!p) return;
  if (pthread_create(&f, NULL, fetch, p) == 0) pthread_detach(f);
  else { free(p); pthread_mutex_lock(&lock); emFlight = 0; answered = 1;
         snprintf(reason, sizeof reason, "no thread"); pthread_mutex_unlock(&lock); }
}

int trailer_ytb_state(const char *id, const char **key) {
  static char copy[16];
  int r;
  pthread_mutex_lock(&lock);
  r = id && !strcmp(id, idCurrent) && answered;
  snprintf(copy, sizeof copy, "%s", r ? key2 : "");
  pthread_mutex_unlock(&lock);
  if (key) *key = copy;
  return r;
}

const char *trailer_ytb_reason(void) {
  static char copy[64];
  pthread_mutex_lock(&lock);
  snprintf(copy, sizeof copy, "%s", reason);
  pthread_mutex_unlock(&lock);
  return copy;
}
