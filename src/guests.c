// Guest stars of one episode. See guests.h.
#include "guests.h"
#include "discovery.h"
#include "net.h"
#include "js.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TMDB "https://api.themoviedb.org/3"

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
// The episode asked for last and, once it arrives, its answer. A request for
// another episode replaces the key; a late answer for the old one is dropped.
static char key2[64];
static int ready, n;
static Guest list[GUESTS_MAX];
static char director[96];

typedef struct { char imdb[24]; long tv; int t, e; char key[64]; } Request;

static void buildKey(char *k, size_t size, const char *imdb, int t, int e) {
  snprintf(k, size, "%s:%d:%d", imdb ? imdb : "", t, e);
}

int guests_read(const char *json, Guest *out, int max) {
  const char *p = json ? js_array(json, NULL, "guest_stars") : NULL;
  int k = 0;
  while (p && k < max) {
    const char *f = js_end(p);
    char path_str[128] = "";
    memset(&out[k], 0, sizeof out[k]);
    js_text(p, f, "name", out[k].name_str, sizeof out[k].name_str);
    js_text(p, f, "character", out[k].role, sizeof out[k].role);
    out[k].tmdb = (long)js_num(p, f, "id", 0.0);
    if (js_text(p, f, "profile_path", path_str, sizeof path_str) && path_str[0] == '/')
      snprintf(out[k].photo, sizeof out[k].photo, "https://image.tmdb.org/t/p/w185%s", path_str);
    if (out[k].name_str[0]) k++;
    p = js_next(f);
  }
  return k;
}

void guests_crew_read(const char *json, const char *job2, char *dst, unsigned size) {
  size_t used = 0;
  int k = 0;
  dst[0] = 0;
  for (const char *p = json ? js_array(json, NULL, "crew") : NULL; p && k < 2; p = js_next(js_end(p))) {
    char job[32] = "", name[64] = "";
    js_text(p, js_end(p), "job", job, sizeof job);
    if (strcmp(job, job2) || !js_text(p, js_end(p), "name", name, sizeof name) || !name[0]) continue;
    if (used + strlen(name) + 3 > size) break;
    used += (size_t)snprintf(dst + used, size - used, "%s%s", used ? ", " : "", name);
    k++;
  }
}

static void *fetch(void *arg) {
  Request *q = arg;
  Guest found[GUESTS_MAX];
  const char *k = desc_key_tmdb_fallback();
  char url[400], who[sizeof director] = "";
  char *resp;
  long tv = q->tv;
  int m = 0;
  if (k && *k && tv <= 0 && !strncmp(q->imdb, "tt", 2)) {
    snprintf(url, sizeof url, "%s/find/%s?api_key=%s&external_source=imdb_id", TMDB, q->imdb, k);
    resp = net_download(url, 10);
    if (resp) {
      const char *v = js_array(resp, NULL, "tv_results");
      if (v) tv = (long)js_num(v, js_end(v), "id", 0.0);
      free(resp);
    }
  }
  if (k && *k && tv > 0) {
    snprintf(url, sizeof url, "%s/tv/%ld/season/%d/episode/%d/credits?api_key=%s",
             TMDB, tv, q->t, q->e, k);
    resp = net_download(url, 10);
    if (resp) {
      m = guests_read(resp, found, GUESTS_MAX);
      guests_crew_read(resp, "Director", who, sizeof who);
      free(resp);
    }
  }
  printf("[guests] %s S%dE%d: %d (tmdb %ld)\n", q->imdb, q->t, q->e, m, tv);
  fflush(stdout);
  pthread_mutex_lock(&lock);
  if (!strcmp(key2, q->key)) {
    memcpy(list, found, (size_t)m * sizeof found[0]);
    snprintf(director, sizeof director, "%s", who);
    n = m; ready = 1;
  }
  pthread_mutex_unlock(&lock);
  free(q);
  return NULL;
}

void guests_request(const char *imdb, long tmdbTv, int temp, int ep) {
  char k[64];
  Request *q;
  pthread_t thread;
  if (!imdb || !*imdb || temp < 0 || ep <= 0) return;
  buildKey(k, sizeof k, imdb, temp, ep);
  pthread_mutex_lock(&lock);
  if (!strcmp(key2, k)) { pthread_mutex_unlock(&lock); return; }
  snprintf(key2, sizeof key2, "%s", k);
  ready = 0; n = 0; director[0] = 0;
  pthread_mutex_unlock(&lock);
  q = calloc(1, sizeof *q);
  if (!q) return;
  snprintf(q->imdb, sizeof q->imdb, "%s", imdb);
  snprintf(q->key, sizeof q->key, "%s", k);
  q->tv = tmdbTv; q->t = temp; q->e = ep;
  if (pthread_create(&thread, NULL, fetch, q)) { free(q); return; }
  pthread_detach(thread);
}

void guests_set(const char *imdb, int temp, int ep, const Guest *g, int m) {
  pthread_mutex_lock(&lock);
  buildKey(key2, sizeof key2, imdb, temp, ep);
  n = m < GUESTS_MAX ? m : GUESTS_MAX;
  memcpy(list, g, (size_t)n * sizeof list[0]);
  ready = 1;
  pthread_mutex_unlock(&lock);
}

int guests_copy(const char *imdb, int temp, int ep, Guest *out, int max) {
  char k[64];
  int m = 0;
  buildKey(k, sizeof k, imdb, temp, ep);
  pthread_mutex_lock(&lock);
  if (ready && !strcmp(key2, k)) {
    m = n < max ? n : max;
    if (out) memcpy(out, list, (size_t)m * sizeof list[0]);
  }
  pthread_mutex_unlock(&lock);
  return m;
}

void guests_director(const char *imdb, int temp, int ep, char *dst, unsigned size) {
  char k[64];
  buildKey(k, sizeof k, imdb, temp, ep);
  pthread_mutex_lock(&lock);
  snprintf(dst, size, "%s", ready && !strcmp(key2, k) ? director : "");
  pthread_mutex_unlock(&lock);
}
