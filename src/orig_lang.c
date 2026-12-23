// The original language of a title. See orig_lang.h.
#include "orig_lang.h"
#include "data.h"
#include "discovery.h"
#include "js.h"
#include "net.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define TMDB "https://api.themoviedb.org/3"
#define FILE_NAME "origlang.txt"   // one "id<TAB>language" per line, newest last
#define OL_MAX 400

typedef struct { char id[24], lang[8]; } Known;
static Known known[OL_MAX];
static int nKnown, loaded;
// The title asked for last. A request for another one replaces it; the late
// answer of the old one is still kept, because it is still true.
static char asked[24];
static int  asking;   // 1 = on its way
// `lock` is taken by the UI thread every frame while an answer is awaited, so
// the file is written outside of it, under a lock of its own.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER, fileLock = PTHREAD_MUTEX_INITIALIZER;

typedef struct { char id[24]; int series; long tmdb; } Request;

// "tt1:2:3" -> "tt1", "tmdb:12" stays whole. 0 when it does not fit.
static int baseId(const char *imdb, char *dst, size_t size) {
  size_t k = !imdb ? 0 : !strncmp(imdb, "tt", 2) ? strcspn(imdb, ":") : strlen(imdb);
  if (!k || k >= size) { dst[0] = 0; return 0; }
  memcpy(dst, imdb, k); dst[k] = 0;
  return !strpbrk(dst, "\t\r\n");
}

// All with `lock` held.
static Known *find(const char *id) {
  for (int i = 0; i < nKnown; i++) if (!strcmp(known[i].id, id)) return &known[i];
  return NULL;
}
static void keep(const char *id, const char *lang) {
  if (nKnown == OL_MAX) { memmove(&known[0], &known[1], (OL_MAX - 1) * sizeof *known); nKnown--; }
  snprintf(known[nKnown].id, sizeof known[nKnown].id, "%s", id);
  snprintf(known[nKnown].lang, sizeof known[nKnown].lang, "%s", lang);
  nKnown++;
}
static void load(void) {
  char *s, *line, *next = NULL;
  if (loaded) return;
  loaded = 1;
  if (!(s = data_read(FILE_NAME))) return;
  for (line = strtok_r(s, "\r\n", &next); line && nKnown < OL_MAX; line = strtok_r(NULL, "\r\n", &next)) {
    char *t = strchr(line, '\t');
    if (!t || !t[1] || t == line) continue;
    *t = 0;
    if (!find(line)) keep(line, t + 1);
  }
  free(s);
}

void orig_lang_learn(const char *imdb, const char *lang) {
  char id[24], *text;
  size_t cap = OL_MAX * sizeof(Known) + 1, len = 0;
  Known *k;
  if (!baseId(imdb, id, sizeof id) || !lang || !lang[0] || strlen(lang) >= sizeof known[0].lang) return;
  pthread_mutex_lock(&fileLock);
  pthread_mutex_lock(&lock);
  load();
  k = find(id);
  if (k && !strcmp(k->lang, lang)) { pthread_mutex_unlock(&lock); pthread_mutex_unlock(&fileLock); return; }
  if (k) snprintf(k->lang, sizeof k->lang, "%s", lang); else keep(id, lang);
  if ((text = malloc(cap)))
    for (int i = 0; i < nKnown; i++)
      len += (size_t)snprintf(text + len, cap - len, "%s\t%s\n", known[i].id, known[i].lang);
  pthread_mutex_unlock(&lock);
  if (text) { data_write_light(FILE_NAME, text); free(text); }
  pthread_mutex_unlock(&fileLock);
}

int orig_lang_of(const char *imdb, char *dst, unsigned size) {
  char id[24];
  Known *k;
  int r = -1;
  if (size) dst[0] = 0;
  if (!baseId(imdb, id, sizeof id)) return -1;
  pthread_mutex_lock(&lock);
  load();
  if ((k = find(id))) { snprintf(dst, size, "%s", k->lang); r = 1; }
  else if (asking && !strcmp(asked, id)) r = 0;
  pthread_mutex_unlock(&lock);
  return r;
}

// One trip: /find already answers with the title's record, language included.
static int askTmdb(const Request *q, char *lang, size_t size) {
  const char *key = desc_key_tmdb_fallback(), *v;
  char url[300], *body;
  if (!key || !*key) return 0;
  if (!strncmp(q->id, "tt", 2))
    snprintf(url, sizeof url, TMDB "/find/%s?api_key=%s&external_source=imdb_id", q->id, key);
  else if (q->tmdb > 0)
    snprintf(url, sizeof url, TMDB "/%s/%ld?api_key=%s", q->series ? "tv" : "movie", q->tmdb, key);
  else return 0;
  if (!(body = net_download(url, 10))) return 0;
  if (strncmp(q->id, "tt", 2)) js_text(body, body + strlen(body), "original_language", lang, size);
  else for (int i = 0; i < 2 && !lang[0]; i++)
    if ((v = js_array(body, NULL, i == q->series ? "movie_results" : "tv_results")))
      js_text(v, js_end(v), "original_language", lang, size);
  free(body);
  return 1;
}

static void *look(void *arg) {
  Request *q = arg;
  char lang[8] = "";
  // No answer at all is the network's fault, and it is busiest when a film
  // opens: once more. An answer without a language is an answer.
  if (!askTmdb(q, lang, sizeof lang)) { sleep(2); askTmdb(q, lang, sizeof lang); }
  if (lang[0]) orig_lang_learn(q->id, lang);
  printf("[lang] original language of %s: %s\n", q->id, lang[0] ? lang : "unknown");
  fflush(stdout);
  pthread_mutex_lock(&lock);
  if (!strcmp(asked, q->id)) asking = 0;
  pthread_mutex_unlock(&lock);
  free(q);
  return NULL;
}

void orig_lang_request(const char *imdb, int series, long tmdbId) {
  pthread_t t;
  Request *q;
  char id[24];
  const char *key = desc_key_tmdb_fallback();
  if (!key || !*key || !baseId(imdb, id, sizeof id)) return;
  if (strncmp(id, "tt", 2) && tmdbId <= 0) return;
  pthread_mutex_lock(&lock);
  load();
  if (find(id) || (asking && !strcmp(asked, id)) || !(q = calloc(1, sizeof *q))) {
    pthread_mutex_unlock(&lock); return; }
  snprintf(asked, sizeof asked, "%s", id);
  asking = 1;
  pthread_mutex_unlock(&lock);
  snprintf(q->id, sizeof q->id, "%s", id);
  q->series = series != 0; q->tmdb = tmdbId;
  if (pthread_create(&t, NULL, look, q)) {
    pthread_mutex_lock(&lock); asking = 0; pthread_mutex_unlock(&lock);
    free(q); return;
  }
  pthread_detach(t);
}
