#include "imdb_ep.h"
#include "net.h"
#include "js.h"
#include "data.h"
#include "trakt.h"
#include "imdb_ds.h"
#include <SDL2/SDL.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>

// Since 1.6.11 no call goes to IMDb's private GraphQL API (Roro's choice after
// it started answering 403): ratings come from IMDb's daily dataset (imdb_ds.c),
// episode ids from Trakt. Up to 200 episodes per season.
#define IE_PAGE   50
#define IE_PAGES  4
#define IE_EP_MAX   (IE_PAGE * IE_PAGES)
#define IE_TAB      64
#define IE_FLIGHT_MAX  3
#define IE_VALID   (3L * 86400L)   // ratings move slowly; three days is fresh enough
#define IE_CRASH    600L            // no response: try again in ten minutes

typedef struct {
  char  imdb[16];
  int   season;       // 0 = only the title rating (movies)
  int   ratingTitle;
  int   n;
  short num[IE_EP_MAX];
  unsigned char rating[IE_EP_MAX];
  long  when;          // epoch of the answer; 0 = never answered
  int   ok;              // 1 = the answer had data (else retry sooner)
  int   emFlight;
  Uint32 use;            // last read, for eviction
} Entry;

static Entry tab[IE_TAB];
static int nTab, nFlight;
static SDL_mutex *mtx;

static void lock(void)    { if (!mtx) mtx = SDL_CreateMutex(); SDL_LockMutex(mtx); }
static void unlock(void) { SDL_UnlockMutex(mtx); }

// "tt0903747:1:2" -> "tt0903747". 0 when it is not an IMDb id.
static int soImdb(const char *s, char *dst, unsigned size) {
  unsigned k = 0;
  if (!s || strncmp(s, "tt", 2)) return 0;
  while (s[k] && s[k] != ':' && k + 1 < size) {
    char c = s[k];
    if (!((c >= '0' && c <= '9') || c == 't')) return 0;
    dst[k] = c; k++;
  }
  dst[k] = 0;
  return k > 2;
}

static Entry *find(const char *imdb, int temp) {
  int i;
  for (i = 0; i < nTab; i++)
    if (tab[i].season == temp && !strcmp(tab[i].imdb, imdb)) return &tab[i];
  return NULL;
}

static Entry *reserve(const char *imdb, int temp) {
  Entry *e = find(imdb, temp);
  int i, old = -1;
  if (e) return e;
  if (nTab < IE_TAB) e = &tab[nTab++];
  else {
    // Evict the least recently read entry that is not in flight.
    for (i = 0; i < IE_TAB; i++)
      if (!tab[i].emFlight && (old < 0 || tab[i].use < tab[old].use)) old = i;
    if (old < 0) return NULL;
    e = &tab[old];
  }
  memset(e, 0, sizeof *e);
  snprintf(e->imdb, sizeof e->imdb, "%s", imdb);
  e->season = temp;
  return e;
}

// ---- disk cache ------------------------------------------------------------
// Line 1: "<epoch> <titleRating>"; then one "<episode> <rating>" per line.

static void pathDisk(const char *imdb, int temp, char *dst, unsigned size) {
  char folder[512];
  dst[0] = 0;
  if (!data_path(folder, sizeof folder, "imdbep")) return;
  mkdir(folder, 0755);
  snprintf(dst, size, "%s/%s-s%d", folder, imdb, temp);
}

static int readDisk(Entry *e) {
  char c[600], line[64];
  FILE *f;
  long q = 0; int nt = 0;
  pathDisk(e->imdb, e->season, c, sizeof c);
  if (!c[0] || !(f = fopen(c, "r"))) return 0;
  if (!fgets(line, sizeof line, f) || sscanf(line, "%ld %d", &q, &nt) != 2) {
    fclose(f); return 0;
  }
  e->when = q; e->ratingTitle = nt; e->ok = 1; e->n = 0;
  while (e->n < IE_EP_MAX && fgets(line, sizeof line, f)) {
    int ep, rating;
    if (sscanf(line, "%d %d", &ep, &rating) != 2) continue;
    e->num[e->n] = (short)ep;
    e->rating[e->n] = (unsigned char)(rating < 0 ? 0 : rating > 100 ? 100 : rating);
    e->n++;
  }
  fclose(f);
  return 1;
}

static void writeDisk(const Entry *e) {
  char c[600];
  FILE *f;
  int i;
  pathDisk(e->imdb, e->season, c, sizeof c);
  if (!c[0] || !(f = fopen(c, "w"))) return;
  fprintf(f, "%ld %d\n", e->when, e->ratingTitle);
  for (i = 0; i < e->n; i++) fprintf(f, "%d %d\n", e->num[i], e->rating[i]);
  fclose(f);
  data_mark_dirty(1);
}

// strstr bounded by `fim`.
static const char *findEm(const char *p, const char *end_pos, const char *needle) {
  size_t n = strlen(needle);
  for (; p && p + n <= end_pos; p++)
    if (*p == *needle && !memcmp(p, needle, n)) return p;
  return NULL;
}

typedef struct { char imdb[16]; int season; } Request;

// THE DATASET ROUTE (1.6.10). Episode ids come from Trakt (one public request
// per season: /shows/<tt>/seasons/<s> lists each episode with ids.imdb), the
// ratings from IMDb's daily ratings file (imdb_ds.c). Same numbers IMDb shows,
// at most a day old.
static int byDataset(const Request *p, int *ratingT, int *num, int *rating, int max) {
  const char *cab[4];
  char key2[160], url[256];
  char *body_text = NULL;
  int n = 0;
  if (!imdb_ds_ensure()) {
    printf("[imdb_ep] %s s%d: IMDb ratings file unavailable\n", p->imdb, p->season);
    fflush(stdout);
    return 0;
  }
  *ratingT = imdb_ds_rating(p->imdb);
  if (p->season <= 0) return 0;
  if (trakt_headers_public(cab, key2, sizeof key2)) {
    snprintf(url, sizeof url, "https://api.trakt.tv/shows/%s/seasons/%d", p->imdb, p->season);
    body_text = net_download_with(url, 15, cab);
  }
  if (body_text) {
    const char *q = strchr(body_text, '[');
    q = q ? q + 1 : NULL;
    while (q && *q && *q != ']' && n < max) {
      const char *qf = js_end(q);
      int en = (int)js_num(q, qf, "number", -1.0);
      char tt[24] = "";
      const char *ids = findEm(q, qf, "\"ids\"");
      if (ids) js_text(ids, qf, "imdb", tt, sizeof tt);
      if (en > 0) {
        num[n] = en;
        rating[n] = tt[0] ? imdb_ds_rating(tt) : 0;
        n++;
      }
      q = js_next(qf);
    }
    free(body_text);
  }
  printf("[imdb_ep] %s s%d: IMDb file, rating %d, %d episodes\n", p->imdb,
         p->season, *ratingT, n);
  fflush(stdout);
  return n;
}

static void *fetch(void *arg) {
  Request ped = *(Request *)arg;
  int num[IE_EP_MAX], rating[IE_EP_MAX], n = 0, ratingT = 0, i, hasRating = 0;
  Entry *e;
  free(arg);
  n = byDataset(&ped, &ratingT, num, rating, IE_EP_MAX);
  for (i = 0; i < n; i++) hasRating |= rating[i] > 0;
  if (!hasRating && !ratingT) n = 0;
  lock();
  nFlight--;
  e = reserve(ped.imdb, ped.season);
  if (e) {
    e->emFlight = 0;
    e->when = (long)time(NULL);
    e->ok = (ratingT > 0 || n > 0);
    if (e->ok || !e->n) {
      int i;
      e->ratingTitle = ratingT;
      e->n = n;
      for (i = 0; i < n; i++) { e->num[i] = (short)num[i]; e->rating[i] = (unsigned char)rating[i]; }
    }
    if (e->ok) writeDisk(e);
  }
  unlock();
  return NULL;
}

// Returns the entry for the key (locked by the caller), starting its request
// when it is missing or stale.
static Entry *get(const char *imdb, int temp) {
  Entry *e = find(imdb, temp);
  long now = (long)time(NULL);
  if (!e) {
    e = reserve(imdb, temp);
    if (!e) return NULL;
    readDisk(e);
  }
  e->use = SDL_GetTicks();
  if (!e->emFlight && nFlight < IE_FLIGHT_MAX &&
      now - e->when > (e->ok ? IE_VALID : IE_CRASH)) {
    Request *p = malloc(sizeof *p);
    pthread_t f;
    if (p) {
      snprintf(p->imdb, sizeof p->imdb, "%s", imdb);
      p->season = temp;
      e->emFlight = 1; nFlight++;
      if (pthread_create(&f, NULL, fetch, p) == 0) pthread_detach(f);
      else { free(p); e->emFlight = 0; nFlight--; e->when = now; }
    }
  }
  return e;
}

int imdb_ep_rating(const char *series2, int season, int episode2) {
  char id[16];
  Entry *e;
  int r = 0, i;
  if (season <= 0 || episode2 <= 0 || !soImdb(series2, id, sizeof id)) return 0;
  lock();
  e = get(id, season);
  if (e) for (i = 0; i < e->n; i++) if (e->num[i] == episode2) { r = e->rating[i]; break; }
  unlock();
  return r;
}

int imdb_ep_loading(const char *series2, int season) {
  char id[16];
  Entry *e;
  int r = 0;
  if (season < 0 || !soImdb(series2, id, sizeof id)) return 0;
  lock();
  e = find(id, season);
  r = !e || e->emFlight || !e->when;
  unlock();
  return r;
}

int imdb_ep_rating_title(const char *imdb) {
  char id[16];
  if (!soImdb(imdb, id, sizeof id)) return 0;
  return imdb_ds_rating(id);
}

int imdb_ep_rating_item(const CatItem *ci) {
  int r;
  if (!ci) return 0;
  r = imdb_ep_rating_title(ci->imdb);
  if (!r && ci->imdbSource[0]) r = imdb_ep_rating_title(ci->imdbSource);
  return r > 0 ? r : ci->rating;
}
