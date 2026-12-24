// The scenes on the "Where were we?" card. See recap_scenes.h.
#include "recap_scenes.h"
#include "discovery.h"
#include "gfx.h"
#include "js.h"
#include "net.h"
#include "recap_rules.h"
#include "seekr.h"
#include "tex_cache.h"
#include <SDL.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TMDB "https://api.themoviedb.org/3"

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned gen;                          // another card, or none: late answers are dropped
static SDL_Surface *cut[RECAP_SCENES];        // from Seekr, waiting for the draw thread
static char still[RECAP_SCENES][96];          // from TMDB, by address
static struct { GLuint tex; float aspect; } scene[RECAP_SCENES];   // draw thread only

typedef struct {
  unsigned gen;
  SeekrAsk *ask;
  char imdb[24], thumb[512];
  long tmdb;
  int season, episode;
  double upTo;
} Request;

static void got(int i, SDL_Surface *s, void *ctx) {
  Request *q = ctx;
  pthread_mutex_lock(&lock);
  if (q->gen == gen && i >= 0 && i < RECAP_SCENES && !cut[i]) { cut[i] = s; s = NULL; }
  pthread_mutex_unlock(&lock);
  if (s) SDL_FreeSurface(s);
}

static int fromTmdb(const Request *q, char out[][64]) {
  const char *k = desc_key_tmdb_fallback();
  char url[400], *resp;
  long tv = q->tmdb;
  int n = 0;
  if (!k || !*k) return 0;
  if (tv <= 0 && !strncmp(q->imdb, "tt", 2)) {
    snprintf(url, sizeof url, "%s/find/%s?api_key=%s&external_source=imdb_id", TMDB, q->imdb, k);
    if ((resp = net_download(url, 10))) {
      const char *v = js_array(resp, NULL, "tv_results");
      if (v) tv = (long)js_num(v, js_end(v), "id", 0.0);
      free(resp);
    }
  }
  if (tv <= 0) return 0;
  snprintf(url, sizeof url, "%s/tv/%ld/season/%d/episode/%d/images?api_key=%s", TMDB, tv, q->season, q->episode, k);
  if ((resp = net_download(url, 10))) { n = recap_stills(resp, q->thumb, out, RECAP_SCENES); free(resp); }
  return n;
}

static void *fetch(void *arg) {
  // Where the story turns, and not the titles at either end.
  static const double AT[RECAP_SCENES] = { .12, .32, .52, .72, .90 };
  Request *q = arg;
  double at[RECAP_SCENES];
  int n = 0, stills = 0;
  // Of one that was left halfway, up to the scene it was left in.
  for (int i = 0; i < RECAP_SCENES; i++) at[i] = q->upTo < 1 ? q->upTo * (.08 + .225 * i) : AT[i];
  if (q->ask) n = seekr_ask_pictures(q->ask, at, RECAP_SCENES, got, q);
  if (!n && q->upTo >= 1) {
    char f[RECAP_SCENES][64];
    stills = fromTmdb(q, f);
    pthread_mutex_lock(&lock);
    if (q->gen == gen)
      for (int i = 0; i < stills; i++) snprintf(still[i], sizeof still[i], "https://image.tmdb.org/t/p/w500%.63s", f[i]);
    pthread_mutex_unlock(&lock);
  }
  printf("[recap] S%dE%d: %d scenes, %d stills\n", q->season, q->episode, n, stills);
  fflush(stdout);
  free(q);
  return NULL;
}

void recap_scenes_request(const char *imdb, long tmdb, int season, int episode, double dur,
                          double upTo, const char *thumb) {
  Request *q;
  pthread_t t;
  recap_scenes_close();
  if (!(q = calloc(1, sizeof *q))) return;
  snprintf(q->imdb, sizeof q->imdb, "%.*s", (int)strcspn(imdb ? imdb : "", ":"), imdb ? imdb : "");
  snprintf(q->thumb, sizeof q->thumb, "%s", thumb ? thumb : "");
  q->tmdb = tmdb; q->season = season; q->episode = episode; q->upTo = upTo;
  q->ask = seekr_ask(imdb, tmdb, season, episode, dur);
  pthread_mutex_lock(&lock);
  q->gen = gen;
  pthread_mutex_unlock(&lock);
  if (pthread_create(&t, NULL, fetch, q)) { free(q->ask); free(q); return; }
  pthread_detach(t);
}

void recap_scenes_close(void) {
  pthread_mutex_lock(&lock);
  gen++;
  for (int i = 0; i < RECAP_SCENES; i++) {
    if (cut[i]) SDL_FreeSurface(cut[i]);
    cut[i] = NULL; still[i][0] = 0;
  }
  pthread_mutex_unlock(&lock);
  for (int i = 0; i < RECAP_SCENES; i++) {
    if (scene[i].tex) { gfx_tex_forget(scene[i].tex); glDeleteTextures(1, &scene[i].tex); }
    scene[i].tex = 0;
  }
}

GLuint recap_scenes_picture(int i, float width, float *aspect) {
  char url[sizeof still[0]] = "";
  SDL_Surface *s = NULL;
  *aspect = 0;
  if (i < 0 || i >= RECAP_SCENES) return 0;
  if (!scene[i].tex) {
    pthread_mutex_lock(&lock);
    s = cut[i]; cut[i] = NULL;
    snprintf(url, sizeof url, "%s", still[i]);
    pthread_mutex_unlock(&lock);
  }
  if (s) {
    glGenTextures(1, &scene[i].tex);
    glBindTexture(GL_TEXTURE_2D, scene[i].tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, s->w, s->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, s->pixels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gfx_tex_forget(0);
    scene[i].aspect = s->h > 0 ? (float)s->w / (float)s->h : 1.78f;
    SDL_FreeSurface(s);
  }
  if (scene[i].tex) { *aspect = scene[i].aspect; return scene[i].tex; }
  if (url[0]) {
    GLuint t = tex_get_larg(url, width);
    if (t) *aspect = tex_aspect(url);
    return t;
  }
  return 0;
}
