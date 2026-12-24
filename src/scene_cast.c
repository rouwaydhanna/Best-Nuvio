#define _GNU_SOURCE 1          // strcasestr
#include "scene_cast.h"
#include "catalog.h"
#include "data.h"
#include "faces.h"
#include "guests.h"
#include "net.h"
#include "seekr.h"
#include "settings.h"
#include <SDL2/SDL_image.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/resource.h>

#define LEARN_AFTER_MS 20000u   // the film first: it is still filling its buffer
#define LOOK_AFTER_MS    500u   // paused this long: not just a slip of the thumb
#define LOOK_BACK       32.0    // seconds of the scene that count
#define LOOK_AHEAD       3.0
#define FACE_LEAST        20    // pixels: smaller ones look like anybody
#define FACES_PER_PICTURE  5       // the largest
#define PEOPLE_MAX (CAT_CAST_MAX + GUESTS_MAX)
_Static_assert(PEOPLE_MAX <= FACES_PEOPLE && SEEKR_PICTURES * FACES_PER_PICTURE <= FACES_SEEN, "faces_decide has no room");
#define KNOWN_MAX  96
#define TRY_AGAIN_MS 60000u

enum { UNKNOWN, KNOWN, NO_FACE, NO_PHOTO };
typedef struct { unsigned photo, use; int state; Uint32 when; float v[FACE_NUMBERS]; } Known;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static SceneFace people[PEOPLE_MAX];         // of the title that plays
static int nPeople, working, lookWanted;
static double lookAt;
static unsigned gen;                         // which title
static unsigned looks;                       // which pause
static Known known[KNOWN_MAX];
static unsigned uses;
static SceneFace found[SCENE_CAST_MAX];
static int nFound;
// Of the draw thread alone.
static struct { int idx, season, episode2; } title = { -1, 0, 0 };
static Uint32 onSince, stillSince, listAt;
static double lookedAt = -1;

static unsigned hashOf(const char *s) { unsigned h = 2166136261u; for (; *s; s++) { h ^= (unsigned char)*s; h *= 16777619u; } return h ? h : 1u; }

static SDL_Surface *readable(SDL_Surface *s) {
  SDL_Surface *c;
  if (!s || s->format->format == SDL_PIXELFORMAT_ABGR8888) return s;
  c = SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_ABGR8888, 0);
  SDL_FreeSurface(s);
  return c;
}

// With the lock held. The slot of a photo, or the one to put it in.
static Known *slotOf(unsigned photo) {
  Known *old = &known[0];
  for (int i = 0; i < KNOWN_MAX; i++) {
    if (known[i].photo == photo) { known[i].use = ++uses; return &known[i]; }
    if (known[i].use < old->use) old = &known[i];
  }
  *old = (Known){ .photo = photo, .use = ++uses };
  return old;
}
static int missing(const Known *k) { return k->state == UNKNOWN || (k->state == NO_PHOTO && SDL_GetTicks() - k->when > TRY_AGAIN_MS); }

// One person of the cast, from the photo. 0 = everybody has been looked at.
static int learnOne(unsigned g) {
  char url[512] = "", name[64];
  unsigned photo = 0;
  float v[FACE_NUMBERS];
  int state = NO_PHOTO;
  long n = 0;
  char *jpg;
  pthread_mutex_lock(&lock);
  for (int i = 0; g == gen && i < nPeople && !url[0]; i++) {
    unsigned h = hashOf(people[i].photo);
    if (!missing(slotOf(h))) continue;
    photo = h; snprintf(url, sizeof url, "%s", people[i].photo); snprintf(name, sizeof name, "%s", people[i].name_str);
  }
  pthread_mutex_unlock(&lock);
  if (!url[0]) return 0;
  if ((jpg = net_download_bin(url, 10, &n))) {
    SDL_RWops *rw = SDL_RWFromConstMem(jpg, (int)n);
    SDL_Surface *s = readable(rw ? IMG_Load_RW(rw, 1) : NULL);
    Face f;
    if (s) {
      state = faces_find(s->pixels, s->w, s->h, s->pitch, 1, &f, 1) && faces_describe(s->pixels, s->w, s->h, s->pitch, &f, v) ? KNOWN : NO_FACE;
      if (state == NO_FACE) { printf("[scene] no face in the photo of %s\n", name); fflush(stdout); }
      SDL_FreeSurface(s);
    }
    free(jpg);
  }
  pthread_mutex_lock(&lock);
  { Known *k = slotOf(photo);
    k->state = state; k->when = SDL_GetTicks();
    if (state == KNOWN) memcpy(k->v, v, sizeof v); }
  pthread_mutex_unlock(&lock);
  return 1;
}

typedef struct { float v[FACE_NUMBERS]; int picture, tall; } Seen;

// Compares what was seen with whoever is known by now, and hands it to the pause screen.
static void tell(unsigned g, unsigned look, const Seen *seen, int nSeen, int log) {
  float *score = malloc((size_t)(nSeen ? nSeen : 1) * PEOPLE_MAX * sizeof *score);
  int in[SEEKR_PICTURES * FACES_PER_PICTURE], who[SCENE_CAST_MAX], n = 0;
  if (!score) return;
  pthread_mutex_lock(&lock);
  if (g == gen && look == looks) {
    for (int f = 0; f < nSeen; f++) {
      in[f] = seen[f].picture;
      for (int p = 0; p < nPeople; p++) {
        const Known *k = slotOf(hashOf(people[p].photo));
        score[f * nPeople + p] = k->state == KNOWN ? faces_alike(seen[f].v, k->v) : -1;
      }
    }
    n = nPeople ? faces_decide(score, in, nSeen, nPeople, who, SCENE_CAST_MAX) : 0;
    for (int i = 0; i < n; i++) found[i] = people[who[i]];
    nFound = n;
    for (int f = 0; log && f < nSeen; f++) {
      int b = 0;
      for (int p = 1; p < nPeople; p++) if (score[f * nPeople + p] > score[f * nPeople + b]) b = p;
      if (nPeople) printf("[scene] picture %d, face of %d px: most like %s, %.2f\n", seen[f].picture, seen[f].tall, people[b].name_str, score[f * nPeople + b]);
    }
    if (log) { printf("[scene] in this scene: %d", n); for (int i = 0; i < n; i++) printf("%s%s", i ? ", " : " · ", found[i].name_str); printf("\n"); fflush(stdout); }
  }
  pthread_mutex_unlock(&lock);
  free(score);
}

static int stillThis(unsigned g, unsigned look) {
  int same;
  pthread_mutex_lock(&lock); same = g == gen && look == looks; pthread_mutex_unlock(&lock);
  return same;
}

static void lookNow(unsigned g, unsigned look, double pos) {
  SeekrPicture pic[SEEKR_PICTURES];
  Uint32 t0 = SDL_GetTicks(), t1, t2;
  int n = seekr_pictures(pos, LOOK_BACK, LOOK_AHEAD, pic, SEEKR_PICTURES), nSeen = 0, all = 0;
  Seen *seen = malloc(SEEKR_PICTURES * FACES_PER_PICTURE * sizeof *seen);
  t1 = SDL_GetTicks();
  for (int i = 0; i < n; i++) {
    Face f[FACES_PER_PICTURE];
    SDL_Surface *s = pic[i].picture;
    int m = seen && stillThis(g, look) ? faces_find(s->pixels, s->w, s->h, s->pitch, s->w < 480 ? 2 : 1, f, FACES_PER_PICTURE) : 0;
    all += m;
    for (int k = 0; k < m; k++) {
      if (f[k].h < FACE_LEAST || !faces_describe(s->pixels, s->w, s->h, s->pitch, &f[k], seen[nSeen].v)) continue;
      seen[nSeen].picture = i; seen[nSeen++].tall = (int)f[k].h;
    }
    SDL_FreeSurface(s);
    if (m) tell(g, look, seen, nSeen, 0);      // whoever is known already, without waiting for the rest
  }
  t2 = SDL_GetTicks();
  printf("[scene] at %.0f s: %d pictures in %u ms, %d faces (%d large enough) in %u ms\n", pos, n, t1 - t0, all, nSeen, t2 - t1); fflush(stdout);
  if (nSeen) {
    // Paused before the cast was learned: a name appears as soon as its photo is known.
    while (stillThis(g, look) && learnOne(g)) tell(g, look, seen, nSeen, 0);
    tell(g, look, seen, nSeen, 1);
  }
  free(seen);
}

static void *work(void *arg) {
  Uint32 t = SDL_GetTicks();
  int learned = 0;
  (void)arg;
#ifdef __linux__
  setpriority(PRIO_PROCESS, 0, 10);          // of this thread alone on Linux: the film and the screen first
#endif
  for (;;) {
    unsigned g, look;
    double pos;
    int wanted;
    pthread_mutex_lock(&lock);
    g = gen; look = looks; wanted = lookWanted; pos = lookAt; lookWanted = 0;
    pthread_mutex_unlock(&lock);
    if (wanted) { lookNow(g, look, pos); continue; }
    if (learnOne(g)) { learned++; continue; }
    pthread_mutex_lock(&lock);
    if (lookWanted || g != gen) { pthread_mutex_unlock(&lock); continue; }
    working = 0;
    pthread_mutex_unlock(&lock);
    break;
  }
  if (learned) { printf("[scene] looked at %d photos of the cast in %u ms\n", learned, SDL_GetTicks() - t); fflush(stdout); }
  return NULL;
}
static void startWork(void) {
  pthread_t t;
  int go;
  pthread_mutex_lock(&lock); go = !working; working = 1; pthread_mutex_unlock(&lock);
  if (!go) return;
  if (!pthread_create(&t, NULL, work, NULL)) pthread_detach(t);
  else { pthread_mutex_lock(&lock); working = 0; pthread_mutex_unlock(&lock); }
}

int scene_cast_drawn_title(int idx) {
  const CatItem *c = cat_item(idx);
  return c && strcasestr(c->genre_name, "anim") != NULL;      // Animation, Animação, Anime
}

void scene_cast_reset(void) {
  title.idx = -1; onSince = stillSince = listAt = 0; lookedAt = -1;
  pthread_mutex_lock(&lock);
  gen++; looks++; nPeople = nFound = lookWanted = 0;
  pthread_mutex_unlock(&lock);
}

// Who can be in it: the cast, and the guests of the episode. Both arrive when they
// arrive, so the list is made again every second. 1 = somebody has not been learned.
static int listPeople(int idx, int season, int episode2) {
  static Guest guest[GUESTS_MAX];
  const CatItem *c = cat_item(idx);
  int n = 0, m = c && season > 0 ? guests_copy(c->imdb, season, episode2, guest, GUESTS_MAX) : 0, left = 0;
  if (!c) return 0;
  pthread_mutex_lock(&lock);
  for (int i = 0; i < c->nCast + m && n < PEOPLE_MAX; i++) {
    int own = i < c->nCast, twice = 0;
    const char *photo = own ? c->cast[i].photo : guest[i - c->nCast].photo, *name = own ? c->cast[i].name_str : guest[i - c->nCast].name_str;
    const char *role = own ? c->cast[i].role : guest[i - c->nCast].role;
    for (int k = 0; k < n && !twice; k++) twice = !strcmp(people[k].photo, photo) || !strcasecmp(people[k].name_str, name);
    if (strncmp(photo, "http", 4) || !name[0] || twice) continue;
    snprintf(people[n].name_str, sizeof people[n].name_str, "%s", name);
    snprintf(people[n].role, sizeof people[n].role, "%s", role);
    snprintf(people[n].photo, sizeof people[n].photo, "%s", photo);
    people[n].tmdb = own ? c->cast[i].tmdb : guest[i - c->nCast].tmdb;
    left |= missing(slotOf(hashOf(photo)));
    n++;
  }
  nPeople = n;
  pthread_mutex_unlock(&lock);
  return left;
}

void scene_cast_step(Uint32 now, int on, int still, int idx, int season, int episode2, double pos) {
  static int cleaned;
  if (!cleaned) { cleaned = 1; data_erase("tv-remote-key.txt"); data_erase("scene-test.txt"); }   // left by the test in 2.1.5
  if (idx != title.idx || season != title.season || episode2 != title.episode2) {
    scene_cast_reset();
    title.idx = idx; title.season = season; title.episode2 = episode2;
  }
  if (!on || !settings_scene_cast() || !settings_pause_overlay() || !seekr_has_pictures() ||
      scene_cast_drawn_title(idx) || !faces_ready()) { onSince = stillSince = 0; return; }
  if (!onSince) onSince = now ? now : 1;
  if (!listAt || now - listAt >= 1000) {
    int left = listPeople(idx, season, episode2);
    listAt = now ? now : 1;
    if (left && now - onSince >= LEARN_AFTER_MS) startWork();
  }
  if (!still) { stillSince = 0; return; }
  if (!stillSince) stillSince = now ? now : 1;
  if (now - stillSince < LOOK_AFTER_MS || (lookedAt >= 0 && pos > lookedAt - 1 && pos < lookedAt + 1)) return;
  lookedAt = pos;
  pthread_mutex_lock(&lock);
  looks++; nFound = 0; lookAt = pos; lookWanted = 1;
  pthread_mutex_unlock(&lock);
  startWork();
}

int scene_cast_found(SceneFace out[SCENE_CAST_MAX]) {
  int n;
  pthread_mutex_lock(&lock);
  n = nFound; memcpy(out, found, (size_t)n * sizeof *out);
  pthread_mutex_unlock(&lock);
  return n;
}
