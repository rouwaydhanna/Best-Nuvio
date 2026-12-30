#include "screensaver.h"
#include "eyes.h"
#include "screensaver_kb.h"
#include "screensaver_mix.h"
#include "data.h"
#include "settings.h"
#include "hero_art.h"
#include "catalog.h"
#include "gfx.h"
#include "home.h"
#include "badges.h"
#include "imdb_ep.h"
#include "layout.h"
#include "anim.h"
#include "tex_cache.h"
#include "text.h"
#include "trailer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#if !defined(__APPLE__) && !defined(__EMSCRIPTEN__)
#include <pthread.h>
#include <unistd.h>
#define PROT_WEBOS 1
#endif

// How long a picture fades into the next one, and how long a key is ignored
// right after "Show screensaver now" (the OK that asked for it is still
// bouncing, and the Magic Remote moves when it is pressed).
#define PROT_DEAF_MS     700u
// A picture that has not arrived this long after its turn is skipped.
#define PROT_PATIENCE_MS 12000u
#define PROT_MAX 160

typedef struct {
  uint64_t key;                       // the title in the memory (screensaver_mix.h)
  char imdb[64];
  char art_img[512];
  char logo[512];
  char title_text[160];
  char meta[96];
  char scoreId[64];                   // IMDb id its score is asked by, empty without one
  int  score;                         // IMDb score in tenths, 0 = unknown
  // Ken Burns: zoom and pan at the start and end of the picture's time.
  float z0, z1, px0, py0, px1, py1;
  // Where the text block sits for this picture (OLED: it never stays put).
  float dx, dy;
} Slide;

static Slide  list[PROT_MAX];
static int    n;
static int    current = -1, prev = -1;
static Uint32 sinceCurrent;           // when `atual` started to show (logic clock)
// MOTION CLOCK, separate from the logic one: high resolution, in ms. Each
// picture keeps ITS OWN start, so the outgoing one carries on exactly where it
// was during the crossfade instead of being recomputed from the new one's.
static double startCurrent, startPrev;
static Uint32 swapRequested;          // when `atual`'s time ran out (0 = not yet)
static Uint32 refillAsked;            // when the end of the list last asked for more
static int    active;
static float  alpha;                 // 0..1 of the whole layer
static Uint32 lastActivity;
static Uint32 enabledEm;
static Uint32 waitSince;         // waiting for the first picture
static int    forced;              // opened from Settings: ignores the idle rule once
static char   requestOpen[64];
static float  relX = 0.5f, relY = 0.5f, relAlpha = 1.0f;
static char   relHour[16], relData[96];   // shown text, frozen while it moves
static int    relMinute = -1;
static int    minuteCurrent(void);
static void   readHour(void);
static int    relChanging;

// cat_item() wraps around for circular lists; here an index out of range is
// simply nothing (same helper as home.c's).
static const CatItem *cat_item_exact(int i) {
  if (i < 0 || i >= cat_n()) return NULL;
  return cat_item(i);
}

static float rnd_(float lo, float hi) {
  return lo + (hi - lo) * (float)rand() / (float)RAND_MAX;
}

int screensaver_active(void) { return active; }

static double clockMs(void) {
  static double freq;
  if (freq <= 0.0) freq = (double)SDL_GetPerformanceFrequency();
  return (double)SDL_GetPerformanceCounter() * 1000.0 / freq;
}

// 1 once the screensaver hides the app completely: fully faded in and a
// picture (or the black clock screen) on top. The app then skips drawing the
// screens underneath, which nobody can see; drawing them cost the TV's GPU
// several full-screen layers per frame and made the slow zoom stutter.
int screensaver_covers(void) {
  if (!active || alpha < 0.995f) return 0;
  if (n <= 0 || current < 0) return 1;              // black clock screen
  return sinceCurrent != 0;                         // a picture is showing
}

const char *screensaver_asked_open(void) {
  static char b[64];
  if (!requestOpen[0]) return NULL;
  snprintf(b, sizeof b, "%s", requestOpen);
  requestOpen[0] = 0;
  return b;
}

// --- the TV's own screensaver (webOS) ---------------------------------------
//
// tvpower asks every few minutes ("timestamp") whether the foreground app
// minds the TV's screensaver starting; an app answers ack:false to hold it off
// (the same subscription Kodi's OSScreenSaverWebOS uses). Unanswered, the TV
// goes ahead. We hold it off only while our own screensaver is enabled, so ours
// is the one that shows; Off keeps the TV's.
//
// Through luna-send-pub in a thread, like plugins.c's ping: no LS2 handle of
// our own, and if this firmware refuses the public bus the log says so and
// nothing else changes.
#ifdef PROT_WEBOS
static void *threadTv(void *u) {
  const char *bin = "/usr/bin/luna-send-pub";
  char line[1024];
  int logged_in = 0;
  FILE *f;
  (void)u;
  if (access(bin, X_OK) != 0) return NULL;
  f = popen("/usr/bin/luna-send-pub -i "
            "luna://com.webos.service.tvpower/power/registerScreenSaverRequest "
            "'{\"subscribe\":true,\"clientName\":\"bestnuvio\"}' 2>&1", "r");
  if (!f) { printf("[screensaver] luna-send-pub didn't open\n"); fflush(stdout); return NULL; }
  while (fgets(line, sizeof line, f)) {
    const char *ts = strstr(line, "\"timestamp\"");
    if (logged_in < 6) {
      logged_in++;
      printf("[screensaver] tvpower: %.300s", line);
      if (!strchr(line, '\n')) printf("\n");
      fflush(stdout);
    }
    if (ts) {
      char value[64] = "", cmd[512];
      const char *p = strchr(ts + 11, ':');
      size_t k = 0;
      if (!p) continue;
      p++;
      while (*p == ' ') p++;
      while (*p && *p != ',' && *p != '}' && *p != '\n' && k + 1 < sizeof value) {
        if (*p == '\'' || *p == '\\') break;   // never let it break the shell quoting
        value[k++] = *p++;
      }
      value[k] = 0;
      if (!value[0]) continue;
      // ack:false = "not now". Only when ours is enabled.
      snprintf(cmd, sizeof cmd,
               "/usr/bin/luna-send-pub -n 1 "
               "luna://com.webos.service.tvpower/power/responseScreenSaverRequest "
               "'{\"clientName\":\"bestnuvio\",\"ack\":%s,\"timestamp\":%s}' >/dev/null 2>&1",
               settings_screensaver_minutes() > 0 ? "false" : "true", value);
      printf("[screensaver] tvpower asked for the TV screensaver: %s\n",
             settings_screensaver_minutes() > 0 ? "holds (ours is on)" : "allows");
      fflush(stdout);
      if (system(cmd) != 0) { /* the log above already says what was asked */ }
    }
  }
  pclose(f);
  printf("[screensaver] tvpower subscription ended\n");
  fflush(stdout);
  return NULL;
}
#endif

void screensaver_start(void) {
  lastActivity = SDL_GetTicks();
  srand((unsigned)time(NULL));
#ifdef PROT_WEBOS
  { pthread_t t;
    if (pthread_create(&t, NULL, threadTv, NULL) == 0) pthread_detach(t); }
#endif
}

// --- what to show --------------------------------------------------------------

static const char *artOf(const CatItem *c) {
  const char *u = hero_art_url_chosen(c);
  if (u && u[0]) return u;
  u = hero_art_url_highlight(c, settings_hero_source(), settings_hero_art_different());
  if (u && u[0]) return u;
  u = hero_art_url(c);
  if (u && u[0]) return u;
  return c->backdrop[0] ? c->backdrop : NULL;
}

// THE MEMORY of what was shown, oldest first, so that the next time starts where
// this one stopped (screensaver_mix.h says how it decides). One title a line.
#define SEEN_FILE "screensaver-seen.txt"
static uint64_t seen[CAT_MAX];
static int nSeen = -1;                // -1 = not read yet
// Pictures that did not come. They only count as shown once another one does:
// without network every picture fails, and that says nothing about the titles.
#define LOST_MAX 32
static uint64_t lost[LOST_MAX];
static int nLost;

static void readSeen(void) {
  char *text = data_read(SEEN_FILE), *p = text, *end;
  nSeen = 0;
  while (p && *p) {
    uint64_t k = strtoull(p, &end, 16);
    if (end == p) break;
    if (k) nSeen = mix_seen(seen, nSeen, CAT_MAX, k);
    p = end;
  }
  free(text);
}

static void saveSeen(void) {
  char *text = malloc((size_t)nSeen * 17 + 1), *p = text;
  int i;
  if (!text) return;
  *p = 0;
  for (i = 0; i < nSeen; i++) p += sprintf(p, "%016llx\n", (unsigned long long)seen[i]);
  data_write_light(SEEN_FILE, text);
  free(text);
}

static void pictureLost(const Slide *s) {
  if (s->key && nLost <= LOST_MAX) { if (nLost < LOST_MAX) lost[nLost] = s->key; nLost++; }
}

// Written at every picture and not when it closes: the TV is often switched off
// with the screensaver up, and then nothing closes it.
static void pictureShown(const Slide *s) {
  int i;
  if (!s->key) return;                // the bundled pictures have no title
  for (i = 0; nLost <= LOST_MAX && i < nLost; i++) nSeen = mix_seen(seen, nSeen, CAT_MAX, lost[i]);
  nLost = 0;
  nSeen = mix_seen(seen, nSeen, CAT_MAX, s->key);
  saveSeen();
}

// "2019 · Drama" is the year and this: the first genre, without the type word
// ("Programa de TV · Drama · ..." / "Movie · Drama").
static void firstGenre(const CatItem *c, char *g, size_t size) {
  const char *ini = c->genre_name, *sep = strstr(ini, " · ");
  if (sep && (!strncmp(ini, "Programa", 8) || !strncmp(ini, "Filme", 5) ||
              !strncmp(ini, "Movie", 5) || !strncmp(ini, "TV", 2) || !strncmp(ini, "Series", 6)))
    ini = sep + 3;
  sep = strstr(ini, " · ");
  snprintf(g, size, "%.*s", sep ? (int)(sep - ini) : (int)strlen(ini), ini);
}

// What there is to choose from; the pictures are only looked up for the chosen.
static MixItem pool[CAT_MAX];
static int nPool;

static void join(int i, int group) {
  const CatItem *c = cat_item_exact(i);
  char g[96];
  MixItem m;
  if (!c || !c->imdb[0]) return;
  if (c->kind[0] && strcmp(c->kind, "movie") && strcmp(c->kind, "series")) return;  // TV channels
  firstGenre(c, g, sizeof g);
  m.key = mix_key(c->title_text, c->kind, c->imdb);
  m.id = mix_id(c->imdb);
  m.imdb = !strncmp(c->imdb, "tt", 2);
  m.genre = mix_genre(g);
  m.group = group;
  m.ref = i;
  nPool = mix_add(pool, nPool, CAT_MAX, m);
}

// The IMDb score, asked while the picture is still to come and left alone from
// then on: a score never pops in or changes under a title on screen.
static void readScore(Slide *s) {
  int v = s->scoreId[0] ? imdb_ep_rating_title(s->scoreId) : 0;
  if (v > 0) s->score = v;
}

static void addSlide(const MixItem *m) {
  Slide *s;
  const char *a;
  const CatItem *c = cat_item_exact(m->ref);
  // The catalog may have been replaced in between: then the index is another's.
  if (!c || n >= PROT_MAX || mix_key(c->title_text, c->kind, c->imdb) != m->key) return;
  a = artOf(c);
  if (!a || !a[0]) return;
  s = &list[n++];
  memset(s, 0, sizeof *s);
  s->key = m->key;
  snprintf(s->imdb, sizeof s->imdb, "%s", c->imdb);
  snprintf(s->art_img, sizeof s->art_img, "%s", a);
  if (c->logo[0]) {
    const char *l = hero_art_url_logo_larg(c->logo, 560.0f);
    if (l) snprintf(s->logo, sizeof s->logo, "%s", l);
  }
  snprintf(s->title_text, sizeof s->title_text, "%s", c->title_text);
  // Without an IMDb id the catalog's score may be TMDB's, which the yellow mark
  // must not claim (same rule as home.c).
  { const char *id = cat_id_source(c);
    if (!strncmp(id, "tt", 2)) {
      snprintf(s->scoreId, sizeof s->scoreId, "%s", id);
      s->score = c->rating;
    } }
  // "2019 · Drama": the year from the meta line, then the first genre.
  if (c->meta[0] >= '0' && c->meta[0] <= '9') snprintf(s->meta, sizeof s->meta, "%.4s", c->meta);
  { char g[96];
    firstGenre(c, g, sizeof g);
    if (g[0]) {
      size_t k = strlen(s->meta);
      snprintf(s->meta + k, sizeof s->meta - k, "%s%s", k ? " · " : "", g);
    } }
}

static int rowCw(void) {
  int r, nf = cat_n_rows();
  for (r = 0; r < nf; r++) {
    const CatRow *f = cat_row(r);
    if (f && !strcmp(f->key2, "continue_watching")) return r;
  }
  return -1;
}

// Where a title comes from, so that two of the same place are not neighbors.
#define GROUP_CW   0
#define GROUP_LIST 1
#define GROUP_ROW  2                  // and one more for each Home row

static void joinRow(int r, int group) {
  const CatRow *f = cat_row(r);
  int i;
  if (!f) return;
  for (i = 0; i < f->n; i++) join(f->ini + i, group);
}

static void joinList(void) {
  int i, total = cat_n();
  for (i = 0; i < total; i++) {
    const CatItem *c = cat_item_exact(i);
    if (c && (c->inList || c->inCollection)) join(i, GROUP_LIST);
  }
}

static void joinHome(void) {
  int r, nf = cat_n_rows();
  for (r = 0; r < nf; r++) joinRow(r, GROUP_ROW + r);
}

// z1/px1/py1 are where the motion would END if a picture stayed forever
// (screensaver_kb_step never gets past 1): any value in between still covers
// the screen, because zoom >= 1 and |pan| <= 1. A picture on time travels 70%
// of the way.
static void draw(Slide *s) {
  int direction = rand() % 4;
  s->z0 = rnd_(1.03f, 1.06f);
  s->z1 = rnd_(1.18f, 1.24f);
  if (rand() % 2) { float t = s->z0; s->z0 = s->z1; s->z1 = t; }   // some zoom out
  s->px0 = rnd_(-0.7f, 0.7f); s->py0 = rnd_(-0.6f, 0.6f);
  s->px1 = (direction & 1) ? -s->px0 : rnd_(-0.9f, 0.9f);
  s->py1 = (direction & 2) ? -s->py0 : rnd_(-0.7f, 0.7f);
  s->dx = rnd_(-36.0f, 36.0f);
  s->dy = rnd_(-24.0f, 12.0f);
}

// The pictures in the order they will be shown. With `keep`, the one on screen
// stays as the first of the new list; 0 comes back when there is nothing else to
// show, and then the list is as it was.
static int build(const Slide *keep) {
  int source2 = settings_screensaver_source(), cw = rowCw(), i, first = keep ? 1 : 0;
  if (source2 >= SCREENSAVER_SO_CLOCK) { n = 0; return 0; }   // the clocks have no pictures
  if (nSeen < 0) readSeen();
  nPool = 0;
  // Mix is all of it. A title that is in several places counts for the first.
  if (cw >= 0 && (source2 == SCREENSAVER_MIX || source2 == SCREENSAVER_RESUME)) joinRow(cw, GROUP_CW);
  if (source2 == SCREENSAVER_MIX || source2 == SCREENSAVER_LIST) joinList();
  // An empty choice (nothing saved yet) falls back to the Home rows rather
  // than a black screen.
  if (source2 == SCREENSAVER_MIX || source2 == SCREENSAVER_HOME || !nPool) joinHome();
  if (keep) {
    for (i = 0; i < nPool; i++)
      if (pool[i].key == keep->key) { pool[i--] = pool[--nPool]; }
    if (!nPool) return 0;
    list[0] = *keep;
  }
  mix_order(pool, nPool, seen, nSeen);
  n = first;
  for (i = 0; i < nPool && n < PROT_MAX; i++) addSlide(&pool[i]);
  // No catalog at all (first start offline, or the preview): the Home's own
  // bundled backdrops, without names.
  if (!n && cat_n() == 0) {
    const char *a;
    for (i = 0; n < PROT_MAX && (a = home_art(i)) != NULL; i++) {
      memset(&list[n], 0, sizeof list[n]);
      snprintf(list[n].art_img, sizeof list[n].art_img, "%s", a);
      n++;
    }
    for (i = n - 1; i > 0; i--) {
      int j = rand() % (i + 1);
      Slide t = list[i]; list[i] = list[j]; list[j] = t;
    }
  }
  for (i = first; i < n; i++) draw(&list[i]);
  printf("[screensaver] %d images of %d titles, %d remembered (source %d, %d min, %d s each)\n", n,
         nPool, nSeen, source2, settings_screensaver_minutes(), settings_screensaver_swap_s());
  fflush(stdout);
  return 1;
}

static void enable(Uint32 now, int bySetting) {
  if (active) return;
  active = 1;
  forced = bySetting;
  enabledEm = now;
  nLost = 0;
  build(NULL);
  current = n ? 0 : -1;
  refillAsked = 0;
  prev = -1;
  sinceCurrent = 0;
  waitSince = 0;
  swapRequested = 0;
  startCurrent = startPrev = 0.0;
  relX = 0.5f; relY = 0.5f; relAlpha = 1.0f; relChanging = 0;
  readHour();
  // A background trailer (hero, poster, title page) ends here; their own
  // "ready" checks read screensaver_active and do not start another.
  if (trailer_is_open() && !trailer_full()) trailer_close();
  printf("[screensaver] turned on (%s)\n", bySetting ? "by settings" : "idle");
  fflush(stdout);
}

static void disable(Uint32 now) {
  if (!active) return;
  active = 0;
  forced = 0;
  lastActivity = now;
  printf("[screensaver] turned off\n");
  fflush(stdout);
}

void screensaver_show(void) { enable(SDL_GetTicks(), 1); }

int screensaver_event(const SDL_Event *e) {
  Uint32 now = SDL_GetTicks();
  int entry;
  if (!e) return 0;
  entry = e->type == SDL_KEYDOWN || e->type == SDL_KEYUP ||
            e->type == SDL_MOUSEMOTION || e->type == SDL_MOUSEBUTTONDOWN ||
            e->type == SDL_MOUSEBUTTONUP || e->type == SDL_MOUSEWHEEL ||
            e->type == SDL_CONTROLLERBUTTONDOWN || e->type == SDL_JOYBUTTONDOWN ||
            e->type == SDL_TEXTINPUT;
  if (!entry) return 0;
  if (!active) { lastActivity = now; return 0; }
  // Just opened from Settings: the OK that asked is still in flight.
  if (now - enabledEm < PROT_DEAF_MS) return 1;
  if (e->type == SDL_KEYDOWN) {
    SDL_Keycode k = e->key.keysym.sym;
    if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && current >= 0 && current < n &&
        list[current].imdb[0] && alpha > 0.5f)
      snprintf(requestOpen, sizeof requestOpen, "%s", list[current].imdb);
    disable(now);
    return 1;
  }
  if (e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEWHEEL) { disable(now); return 1; }
  if (e->type == SDL_MOUSEMOTION) {
    // The Magic Remote reports tiny jitters while lying still; a real move wakes.
    int d = abs(e->motion.xrel) + abs(e->motion.yrel);
    if (d >= 6) disable(now);
    return 1;
  }
  return 1;   // key ups and the rest: swallowed while it is up
}

void screensaver_update(float dt, Uint32 now, int blocked) {
  int min = settings_screensaver_minutes();
  int swapMs = settings_screensaver_swap_s() * 1000;
  if (blocked) {
    lastActivity = now;   // the idle time counts from when playback ends
    if (active) disable(now);
  } else if (!active && min > 0 && now - lastActivity >= (Uint32)min * 60000u) {
    enable(now, 0);
  }
  // Turned off in Settings while it was up from idle
  if (active && !forced && min <= 0) disable(now);

  alpha = anim_spring(alpha, active ? 1.0f : 0.0f, dt, active ? 2.2f : 14.0f);
  if (!active && alpha < 0.004f) { alpha = 0.0f; return; }
  if (!active) return;

  if (n > 0 && current >= 0) {
    Slide *s = &list[current];
    GLuint t = tex_get_hero(s->art_img);
    if (!t) {
      // The first picture, or one that failed: try the next.
      if (!waitSince) waitSince = now;
      if (tex_failed(s->art_img) || (sinceCurrent == 0 && now - waitSince > PROT_PATIENCE_MS)) {
        pictureLost(s);
        if (n > 1) { current = (current + 1) % n; waitSince = now; }
      }
      // Nothing arrived at all (offline?): the wandering clock on black
      // instead of a still clock on black.
      if (!sinceCurrent && now - enabledEm > 3u * PROT_PATIENCE_MS) {
        printf("[screensaver] no image arrived; clock only\n");
        fflush(stdout);
        n = 0; current = -1;
      }
    } else if (!sinceCurrent) {
      sinceCurrent = now;
      startCurrent = clockMs();
      waitSince = 0;
      readScore(s);
      printf("[screensaver] starts with %s, IMDb %d.%d\n", s->imdb[0] ? s->imdb : "a bundled picture",
             s->score / 10, s->score % 10);
      fflush(stdout);
      pictureShown(s);
    }
    // The last of the list: a new one is made while it is on screen, from what
    // is on Home by now. Without anything new the same list goes around.
    if (sinceCurrent && s->key && current == n - 1 && now - sinceCurrent >= (Uint32)swapMs / 2 &&
        (!refillAsked || now - refillAsked > PROT_PATIENCE_MS)) {
      Slide keep = *s;
      refillAsked = now;
      if (build(&keep)) { current = 0; prev = -1; }
    }
    if (sinceCurrent && n > 1) {
      int next = (current + 1) % n;
      Slide *p = &list[next];
      // preload the next one halfway through this one
      if (now - sinceCurrent >= (Uint32)swapMs / 2) {
        GLuint tp = tex_get_hero(p->art_img);
        readScore(p);                 // cheap: remembered per title
        if (now - sinceCurrent >= (Uint32)swapMs) {
          if (!swapRequested) swapRequested = now;
          if (tp) {
            prev = current;
            current = next;
            sinceCurrent = now;
            startPrev = startCurrent;
            startCurrent = clockMs();
            swapRequested = 0;
            pictureShown(p);
          } else if (tex_failed(p->art_img) || now - swapRequested > PROT_PATIENCE_MS) {
            // skip the one that does not come; keep showing this one
            // (failed for good: dropped; just slow: moved to the end of the line)
            Slide tmp = list[next];
            int k, failed = tex_failed(tmp.art_img);
            for (k = next; k + 1 < n; k++) list[k] = list[k + 1];
            list[n - 1] = tmp;
            if (next < current) current--;
            if (prev == next) prev = -1;
            else if (prev > next) prev--;
            if (failed) { n--; pictureLost(&tmp); }
            if (current >= n) current = 0;
            swapRequested = now;
          }
        }
      }
    }
  }
  // THE CLOCK MOVES once a minute (OLED), in both modes: fade out, jump,
  // fade in. Never a slow slide: text crawling by fractions of a pixel
  // shimmers, and two clocks crossfading read as a double image.
  {
    // It moves when the minute turns, the moment its digits change anyway;
    // the new time appears in the new place (the text is frozen meanwhile).
    if (!relChanging && minuteCurrent() != relMinute) relChanging = 1;
    if (relChanging) {
      relAlpha -= dt * 3.0f;
      if (relAlpha <= 0.0f) {
        relAlpha = 0.0f;
        relX = rnd_(0.25f, 0.75f);
        relY = rnd_(0.25f, 0.75f);
        relChanging = 0;
        readHour();
      }
    } else if (relAlpha < 1.0f) {
      relAlpha += dt * 2.0f;
      if (relAlpha > 1.0f) relAlpha = 1.0f;
    }
  }
}

// --- drawing -------------------------------------------------------------------

static int drawSlide(const Slide *s, double start, double nowMs, int swapMs, float a) {
  GLuint t;
  float kb[6], p;
  GfxRect r;
  if (a <= 0.004f || start <= 0.0) return 0;
  t = tex_get_hero(s->art_img);
  if (!t) return 0;
  if (settings_animations_reduced()) {
    kb[0] = kb[1] = 1.0f; kb[2] = kb[3] = kb[4] = kb[5] = 0.0f;
  } else {
    kb[0] = s->z0; kb[1] = s->z1; kb[2] = s->px0; kb[3] = s->px1;
    kb[4] = s->py0; kb[5] = s->py1;
  }
  p = screensaver_kb_step(nowMs - start, swapMs);
  screensaver_kb_rect(kb, p, tex_aspect(s->art_img), &r.x, &r.y, &r.w, &r.h);
#ifdef NV_SCREENSAVER_TRAIL
  printf("[kb] %.3f %s %.4f %.4f %.4f %.4f %.3f\n", nowMs, s->art_img, r.x, r.y, r.w, r.h, a);
#endif
  gfx_tex_aspect_current = 0.0f;
  gfx_rect(r, t, GFX_SNAP, 0, 0.0f, 0.0f, 0.0f, 0, 0, 0, a);
  return 1;
}

static const char *WEEK_EN[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static const char *MONTH_EN[] = { "January", "February", "March", "April", "May", "June", "July",
                                "August", "September", "October", "November", "December" };
static const char *WEEK_PT[] = { "domingo", "segunda-feira", "terça-feira", "quarta-feira",
                                   "quinta-feira", "sexta-feira", "sábado" };
static const char *MONTH_PT[] = { "janeiro", "fevereiro", "March", "abril", "maio", "junho", "julho",
                                "agosto", "setembro", "outubro", "novembro", "dezembro" };

// European order: "Sunday 6 December" / "domingo, 6 de dezembro"; 24-hour clock.
static void hourData(char *hour, size_t nh, char *data, size_t nd) {
  time_t t = time(NULL);
  struct tm lt;
  localtime_r(&t, &lt);
  strftime(hour, nh, "%H:%M", &lt);
  if (settings_lang_english())
    snprintf(data, nd, "%s %d %s", WEEK_EN[lt.tm_wday % 7], lt.tm_mday, MONTH_EN[lt.tm_mon % 12]);
  else
    snprintf(data, nd, "%s, %d de %s", WEEK_PT[lt.tm_wday % 7], lt.tm_mday, MONTH_PT[lt.tm_mon % 12]);
}

static int minuteCurrent(void) {
  time_t t = time(NULL);
  struct tm lt;
  localtime_r(&t, &lt);
  return lt.tm_yday * 1440 + lt.tm_hour * 60 + lt.tm_min;
}

static void readHour(void) {
  hourData(relHour, sizeof relHour, relData, sizeof relData);
  relMinute = minuteCurrent();
}

static void drawClock(float xDir, float yBase, float a, int alignCenter) {
  int mode = settings_screensaver_clock();
  TxtLine lh, ld;
  float x;
  if (mode == SCREENSAVER_CLOCK_NOT || a <= 0.004f || !relHour[0]) return;
  lh = txt_line(TXT_TITLE1, relHour, 255, 255, 255, 255);
  if (mode == SCREENSAVER_CLOCK_DATA) {
    ld = txt_line(TXT_CALLOUT, relData, 236, 238, 244, 255);
    x = roundf(alignCenter ? xDir - ld.w * 0.5f : xDir - ld.w);
    txt_draw_alpha(ld, x, yBase - ld.h, a * 0.86f);
    yBase -= ld.h + 2.0f;
  }
  x = roundf(alignCenter ? xDir - lh.w * 0.5f : xDir - lh.w);
  txt_draw_alpha(lh, x, yBase - lh.h, a);
}

// Title block of one picture, at whole pixels (text sampled at fractional
// positions softens and shimmers).
static void drawInfo(const Slide *s, float ta) {
  float xb = roundf(96.0f + s->dx), y = roundf(NV_SCREEN_H - 84.0f + s->dy);
  if (!settings_screensaver_info() || ta <= 0.004f) return;
  // "2019 · Drama  [IMDb] 8.7", the mark in the middle of the line's height.
  { float hText = 0.0f, hScore = badge_imdb_width(s->score) > 0.0f ? BADGE_H : 0.0f, h, x = xb;
    TxtLine lm = {0};
    if (s->meta[0]) { lm = txt_line(TXT_HERO_META, s->meta, 226, 228, 234, 255); hText = (float)lm.h; }
    h = hText > hScore ? hText : hScore;
    if (h > 0.0f) {
      y -= h;
      if (s->meta[0]) {
        txt_draw_alpha(lm, x, y + roundf((h - hText) * 0.5f), ta * 0.9f);
        x += (float)lm.w + 20.0f;
      }
      if (hScore > 0.0f) badge_imdb(x, y + roundf((h - hScore) * 0.5f), s->score, 0, ta);
      y -= 14.0f;
    } }
  { GLuint lg = s->logo[0] ? tex_get_larg_any(s->logo, 560.0f) : 0;
    if (lg) {
      float ar = tex_aspect(s->logo), lw = 460.0f, lhh;
      if (ar <= 0.0f) ar = 3.0f;
      lhh = lw / ar;
      if (lhh > 130.0f) { lhh = 130.0f; lw = lhh * ar; }
      y -= roundf(lhh);
      gfx_rect((GfxRect){ xb, y, roundf(lw), roundf(lhh) }, lg,
               tex_brand_dark(s->logo) ? GFX_BRAND : GFX_TEXT,
               0, 0, 0, 0, 1, 1, 1, ta);
    } else if (s->title_text[0]) {
      TxtLine lt = txt_line_cut(TXT_TITLE2, s->title_text, 255, 255, 255, 255, 1000.0f);
      y -= lt.h;
      txt_draw_alpha(lt, xb, y, ta);
    } }
}

void screensaver_draw(Uint32 now) {
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  int swapMs = settings_screensaver_swap_s() * 1000;
  float a = alpha;
  double ms = clockMs();
  if (a <= 0.004f) return;

  if (n > 0 && current >= 0 && current < n) {
    const Slide *s = &list[current];
    const Slide *ant = prev >= 0 && prev < n ? &list[prev] : NULL;
    float f = startCurrent > 0.0 ? (float)((ms - startCurrent) / SCREENSAVER_FADE_MS) : 0.0f;
    int covers;
    if (f < 0.0f) f = 0.0f;
    if (f > 1.0f) f = 1.0f;
    f = f * f * (3.0f - 2.0f * f);   // crossfade, not motion: eased is right here
    // The black base only where no opaque picture covers the screen: once
    // one does, it would be a full-screen layer drawn for nothing.
    covers = a >= 0.995f && tex_get_hero(s->art_img) &&
            (f >= 1.0f || (ant && tex_get_hero(ant->art_img)));
    if (!covers) gfx_color(screen, 0, 0.0f, 0.0f, 0.0f, a);
    if (ant && f < 1.0f) drawSlide(ant, startPrev, ms, swapMs, a);
    drawSlide(s, startCurrent, ms, swapMs, a * f);

    // Legibility: a soft dark ramp at the bottom, where the text sits.
    { GfxRect low = { 0, NV_SCREEN_H * 0.45f, NV_SCREEN_W, NV_SCREEN_H * 0.55f };
      gfx_rect(low, 0, GFX_VEIL_LOW, 0, 0, 0, 0, 0, 0, 0, 0.82f * a); }

    // Each picture's name crossfades with it, each in its own place.
    if (ant && f < 1.0f) drawInfo(ant, a * (1.0f - f));
    drawInfo(s, a * f);
    drawClock(roundf(NV_SCREEN_W - 96.0f + (relX - 0.5f) * 120.0f),
                    roundf(NV_SCREEN_H - 84.0f + (relY - 0.5f) * 60.0f), a * relAlpha, 0);
  } else {
    gfx_color(screen, 0, 0.0f, 0.0f, 0.0f, a);
    // The night clock changes place with its eyes shut, and has the time in small
    // digits below for a glance without the glasses.
    if (settings_screensaver_source() == SCREENSAVER_NIGHT_CLOCK) {
      float cx = roundf(NV_SCREEN_W * 0.5f + (relX - 0.5f) * 1100.0f), cy = roundf(480.0f + (relY - 0.5f) * 480.0f);
      eyes_clock(cx, cy, a, 1.0f - relAlpha, now);
      drawClock(cx, cy + 400.0f, a * relAlpha * 0.42f, 1);
      return;
    }
    // Clock only, on black, wandering.
    drawClock(roundf(NV_SCREEN_W * relX), roundf(NV_SCREEN_H * relY + 60.0f), a * relAlpha, 1);
  }
}
