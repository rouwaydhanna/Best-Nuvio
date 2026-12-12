#include "home_local.h"
#include "settings.h"
#include "discovery.h"
#include "js.h"
#include "net.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HOME_LOCAL_MAX 16
#define HOME_LOCAL_TMDB "https://api.themoviedb.org/3"

typedef struct {
  char imdb[32], kind[8], lang[16];
  char title_text[160], synopsis[900];
  int ready;
} HomeLocal;

typedef struct {
  HomeLocal item;
  char key2[64];
  long tmdb;
} HomeLocalRequest;

static HomeLocal cache[HOME_LOCAL_MAX];
static int next, emFlight;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static char titleVisible[160], synopsisVisible[900];

static int sameKey(const HomeLocal *a, const HomeLocal *b) {
  return !strcmp(a->imdb, b->imdb) && !strcmp(a->kind, b->kind) &&
         !strcmp(a->lang, b->lang);
}

static void *run_query(void *arg) {
  HomeLocalRequest *request = arg;
  HomeLocal result = request->item;
  char url[420], *body_text;
  long tmdb = request->tmdb;
  if (!tmdb) {
    snprintf(url, sizeof url, "%s/find/%s?api_key=%s&external_source=imdb_id",
             HOME_LOCAL_TMDB, request->item.imdb, request->key2);
    body_text = net_download(url, 8);
    if (body_text) {
      const char *p = js_array(body_text, NULL,
                              !strcmp(request->item.kind, "series")
                                  ? "tv_results" : "movie_results");
      if (p) tmdb = (long)js_num(p, js_end(p), "id", 0);
      free(body_text);
    }
  }
  if (tmdb) {
    snprintf(url, sizeof url, "%s/%s/%ld?api_key=%s&language=%s",
             HOME_LOCAL_TMDB,
             !strcmp(request->item.kind, "series") ? "tv" : "movie",
             tmdb, request->key2, request->item.lang);
    body_text = net_download(url, 8);
    if (body_text) {
      js_text_root(body_text,
                    !strcmp(request->item.kind, "series") ? "name" : "title",
                    result.title_text, sizeof result.title_text);
      js_text_root(body_text, "overview", result.synopsis,
                    sizeof result.synopsis);
      free(body_text);
    }
  }
  result.ready = 1;
  pthread_mutex_lock(&lock);
  cache[next] = result;
  next = (next + 1) % HOME_LOCAL_MAX;
  emFlight = 0;
  pthread_mutex_unlock(&lock);
  free(request);
  return NULL;
}

int home_local_get(const CatItem *item, const char **title_text,
                    const char **synopsis) {
  HomeLocal key2 = {0};
  const char *api, *lang;
  int i, localized = 0;
  if (title_text) *title_text = NULL;
  if (synopsis) *synopsis = NULL;
  if (!item || !item->imdb[0] || strncmp(item->imdb, "tt", 2) ||
      (strcmp(item->kind, "movie") && strcmp(item->kind, "series")) ||
      !settings_tmdb_basic()) return 0;
  api = desc_key_tmdb();
  lang = desc_tmdb_lang();
  if (!api || !api[0] || !lang || !lang[0]) return 0;
  snprintf(key2.imdb, sizeof key2.imdb, "%s", item->imdb);
  { char *ep = strchr(key2.imdb, ':'); if (ep) *ep = 0; }
  snprintf(key2.kind, sizeof key2.kind, "%s", item->kind);
  snprintf(key2.lang, sizeof key2.lang, "%s", lang);

  pthread_mutex_lock(&lock);
  for (i = 0; i < HOME_LOCAL_MAX; i++) {
    if (!cache[i].ready || !sameKey(&cache[i], &key2)) continue;
    snprintf(titleVisible, sizeof titleVisible, "%s", cache[i].title_text);
    snprintf(synopsisVisible, sizeof synopsisVisible, "%s", cache[i].synopsis);
    localized = titleVisible[0] || synopsisVisible[0];
    break;
  }
  if (i == HOME_LOCAL_MAX && !emFlight) {
    HomeLocalRequest *request = calloc(1, sizeof *request);
    if (request) {
      pthread_t thread;
      request->item = key2;
      request->tmdb = item->tmdb;
      snprintf(request->key2, sizeof request->key2, "%s", api);
      emFlight = 1;
      if (pthread_create(&thread, NULL, run_query, request) == 0)
        pthread_detach(thread);
      else { emFlight = 0; free(request); }
    }
  }
  pthread_mutex_unlock(&lock);
  if (localized) {
    if (title_text && titleVisible[0]) *title_text = titleVisible;
    if (synopsis && synopsisVisible[0]) *synopsis = synopsisVisible;
  }
  return localized;
}
