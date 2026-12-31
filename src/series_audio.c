// Series audience. See series_audio.h for WHAT each panel says; here is
// HOW it is obtained and what it costs.
//
// --- THE NETWORK BUDGET, STATED IN FULL --------------------------------------
//
// This is a TV, not a browser. The cost of a panel that requests /stats per
// episode is the part that can ruin the whole page, so it is written
// here and not hidden in the code:
//
//   WHEN — only in series_audio_open(), which the detail calls when the person ENTERS
//     the section. Opening a series' page triggers nothing. Most
//     visits never scroll down to here and those pay ZERO.
//
//   HOW MUCH — 1 request to /shows/<id>/stats (the series' revisit index) +
//     1 request per episode, UP TO SA_EP_MAX (24). A 10-episode season:
//     11 requests. A 26-episode anime season: 25 requests, and the 26th episode stays
//     without data and the chart SAYS so, instead of pretending the season ends at
//     24 (see `truncada`).
//
//   IN WHAT ORDER — E1 FIRST, always, and then in episode order. It is not
//     arbitrary: E1 is the DENOMINATOR of retention, so without it no point
//     of the other two panels can be drawn; and episode order is
//     exactly the left-to-right order in the chart, so what arrives
//     first is what the eye looks for first. Each response is published
//     immediately, under the lock: the curve GROWS on screen instead of appearing whole
//     at the end.
//
//   WHERE — on its own thread (pthread), never in the draw loop. net_download_with
//     blocks.
//
//   UNTIL WHEN — series_audio_close() raises `abandonar`, checked BEFORE each
//     request. Leaving the page in the middle of a 24-episode season stops at
//     the next episode's boundary, instead of spending the 20 remaining trips
//     on a screen nobody is looking at.
//
//   AND ON THE SECOND VISIT — zero. The result goes to disk in
//     `serieaud-<imdb>-t<N>.txt` (~40 bytes per episode, ~1 KB per
//     season), and a cached season is read without touching the network. The file
//     is valid for SA_VALIDITY_DAYS; after that the season is fetched again, because
//     watchers of a new series still climbs fast.
//
// --- MEMORY ------------------------------------------------------------------
//
// STATIC fixed-size vectors (SA_EP_MAX), like the rest of this codebase. The
// Tizen target is a 256 MiB WebAssembly heap that has already blown up before
// (TIZEN-MEMORIA.md); a chart panel is no place for a malloc per
// episode. The only dynamic block is the response body, which net.c returns and
// this file frees in the same function.
//
// --- DRAWING -----------------------------------------------------------------
//
// Only gfx_* and text. No textures: the image budget
// (NV_TEX_BUDGET_MB = 96) already lives pressed against the ceiling on the reporter's TV, and
// a chart rasterized to a texture would be one more big-screen art
// competing for the same space for something that is pure geometry.
#include "series_audio.h"
#include "trakt.h"
#include "net.h"
#include "js.h"
#include "data.h"
#include "text.h"
#include "layout.h"
#include "lang.h"
#include <SDL2/SDL.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>

#define SA_VALIDITY_DAYS 14
#define SA_FILE_V "# nuvio serieaud v1"

// --- ESTADO ------------------------------------------------------------------

typedef struct {
  int  ep;          // numero do episodio
  int  rating;        // tenths, 0 = no rating
  int  has;         // 1 when /stats has responded
  long watchers;
  long plays;
  int  comments;
  int  votes;
} SaEp;

static SaEp eps[SA_EP_MAX];
static int  nEps;
static int  seasonCurrent;
static char imdbCurrent[24];
static long playsSeries = -1, watchersSeries = -1;
static int  selected;
// 1 when the season has MORE episodes than the request cap. The panel
// footer says so; without the mark, a 26-episode season would seem to have 24.
static int  truncated;
// When the open season last changed: the episode bars grow in from it.
static Uint32 tSeason;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static char imdbRequest[24], imdbEmProgress[24];
static int  tempRequested, tempEmProgress;
static int  threadLive, abandon;
static pthread_t thread;

// --- UTIL --------------------------------------------------------------------

// "tt1234567:2:4" -> "tt1234567". The episode list uses the composite key, and
// Trakt doesn't resolve it.
static void soImdb(char *dst, unsigned size, const char *s) {
  unsigned k = 0;
  if (!s) { if (size) dst[0] = 0; return; }
  while (s[k] && s[k] != ':' && k + 1 < size) { dst[k] = s[k]; k++; }
  dst[k] = 0;
}

static void nameFile(char *dst, unsigned size, const char *imdb, int temp) {
  char clean[24];
  unsigned k = 0, j = 0;
  // Only alphanumerics in the name: the imdb comes from outside and a '/' there
  // would become a write into another folder.
  while (imdb[k] && j + 1 < sizeof clean) {
    char c = imdb[k++];
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
      clean[j++] = c;
  }
  clean[j] = 0;
  snprintf(dst, size, "serieaud-%s-t%d.txt", clean, temp);
}

// --- CACHE EM DISCO ----------------------------------------------------------

static void writeCache(void) {
  char name_str[80];
  char buf[SA_EP_MAX * 48 + 160];
  size_t k = 0;
  int i;
  if (!imdbCurrent[0]) return;
  nameFile(name_str, sizeof name_str, imdbCurrent, seasonCurrent);
  k += (size_t)snprintf(buf + k, sizeof buf - k, "%s\n", SA_FILE_V);
  k += (size_t)snprintf(buf + k, sizeof buf - k, "%s\t%d\t%lld\t%ld\t%ld\n",
                        imdbCurrent, seasonCurrent, (long long)time(NULL),
                        playsSeries, watchersSeries);
  for (i = 0; i < nEps && k + 1 < sizeof buf; i++) {
    if (!eps[i].has) continue;
    k += (size_t)snprintf(buf + k, sizeof buf - k, "%d\t%ld\t%ld\t%d\t%d\n",
                          eps[i].ep, eps[i].watchers, eps[i].plays,
                          eps[i].comments, eps[i].votes);
  }
  // LIGHT, and not data_write: this is RE-OBTAINABLE content (data.h). Losing
  // the cache costs one season of requests; paying a synchronous IndexedDB
  // flush for it, on the TV, costs a stutter on screen.
  data_write_light(name_str, buf);
}

// Fills in what is already in `eps` from the file's CONTENT (which the
// caller read from disk). Returns how many episodes were filled; 0 when the
// cache is not valid.
//
// THE DISK READ STAYS OUTSIDE ON PURPOSE. It is done beforehand, WITHOUT the
// module lock: `data_read` takes the filesystem lock (on the Tizen target it
// is not optional — see data.h), and holding this lock during I/O would make
// the DRAW LOOP stop at series_audio_loading() on the next frame, waiting for
// a file. Once per opened section is little, but it is a screen stutter for a
// reason that doesn't need to exist.
static int applyCache(char *b, const char *imdb, int temp) {
  char *p;
  char imdbFile[24];
  int tempFile = 0, found = 0;
  long long when = 0;
  if (!b) return 0;
  if (strncmp(b, SA_FILE_V, strlen(SA_FILE_V))) return 0;
  p = strchr(b, '\n');
  if (!p) return 0;
  p++;
  { long pl = -1, wt = -1;
    imdbFile[0] = 0;
    if (sscanf(p, "%23[^\t]\t%d\t%lld\t%ld\t%ld", imdbFile, &tempFile, &when,
               &pl, &wt) < 3) return 0;
    // Checks the identity: a file from ANOTHER series in place of this one would be
    // a chart with the right look and another work's numbers.
    if (strcmp(imdbFile, imdb) || tempFile != temp) return 0;
    if ((long long)time(NULL) - when > (long long)SA_VALIDITY_DAYS * 86400)
      return 0;
    playsSeries = pl; watchersSeries = wt;
  }
  p = strchr(p, '\n');
  while (p) {
    int ep = 0, with = 0, vot = 0, i;
    long wt = 0, pl = 0;
    p++;
    if (!*p) break;
    if (sscanf(p, "%d\t%ld\t%ld\t%d\t%d", &ep, &wt, &pl, &with, &vot) == 5) {
      for (i = 0; i < nEps; i++) if (eps[i].ep == ep) {
        eps[i].has = 1; eps[i].watchers = wt; eps[i].plays = pl;
        eps[i].comments = with; eps[i].votes = vot;
        found++;
        break;
      }
    }
    p = strchr(p, '\n');
  }
  return found;
}

// --- READING A /stats --------------------------------------------------------
//
// The body is shallow and known:
//   {"watchers":387823,"plays":460619,"collectors":621573,
//    "comments":29,"lists":867,"votes":4935}
// `collectors` and `lists` are deliberately ignored: a collector is someone who has
// the file, not who watched, and using it as audience would be precisely the kind
// of generous label this module exists not to have.
static int readStats(const char *body_text, SaEp *d) {
  double w;
  if (!body_text) return 0;
  w = js_num(body_text, NULL, "watchers", -1.0);
  if (w < 0.0) return 0;
  d->watchers    = (long)w;
  d->plays       = (long)js_num(body_text, NULL, "plays", 0.0);
  d->comments = (int)js_num(body_text, NULL, "comments", 0.0);
  d->votes       = (int)js_num(body_text, NULL, "votes", 0.0);
  d->has         = 1;
  return 1;
}

// --- O FIO -------------------------------------------------------------------

// Ends the thread and, if the person switched season WHILE it was running,
// starts the new request right away.
//
// WITHOUT THIS THE NEXT SCREEN STAYS EMPTY FOREVER. The fetch loop notices that
// `imdbRequest` changed and exits — correct —, but series_audio_open only creates a thread when
// `threadLive` is 0, and at that instant it was still 1: the new request is never born.
// It is the same defect extras.c once had and documents in finalizarBusca().
static void *fetch(void *arg);
static void finalize(const char *imdb, int temp) {
  int resume = 0;
  pthread_mutex_lock(&lock);
  if (strcmp(imdbRequest, imdb) || tempRequested != temp) {
    snprintf(imdbEmProgress, sizeof imdbEmProgress, "%s", imdbRequest);
    tempEmProgress = tempRequested;
    abandon = 0;
    resume = 1;
  } else {
    threadLive = 0;
  }
  pthread_mutex_unlock(&lock);
  if (resume) {
    if (pthread_create(&thread, NULL, fetch, NULL) != 0) {
      pthread_mutex_lock(&lock); threadLive = 0; pthread_mutex_unlock(&lock);
    } else pthread_detach(thread);
  }
}

static int shouldStop(void) {
  int p;
  pthread_mutex_lock(&lock);
  p = abandon;
  pthread_mutex_unlock(&lock);
  return p;
}

static void *fetch(void *arg) {
  const char *cab[4];
  char aut[200], key2[140], url[220], imdb[24];
  int temp, i;
  (void)arg;

  pthread_mutex_lock(&lock);
  snprintf(imdb, sizeof imdb, "%s", imdbEmProgress);
  temp = tempEmProgress;
  pthread_mutex_unlock(&lock);

  // 1. THE CACHE FIRST. A season already seen spends no request at all.
  //
  // PARTIAL COVERAGE DOES NOT END THE FETCH. If the previous visit was
  // interrupted (the person left midway) or some /stats failed, the file
  // has ONLY part of the season. Leaving here would leave permanent holes for
  // SA_VALIDITY_DAYS, looking like "these episodes have no data" when what
  // happened was a network drop. So what already arrived is used (the curve appears
  // immediately) and the loop ahead SKIPS what is already in hand.
  { int found;
    char nameC[80], *raw;
    nameFile(nameC, sizeof nameC, imdb, temp);
    raw = data_read(nameC);            /* I/O OUTSIDE the module lock */
    pthread_mutex_lock(&lock);
    found = applyCache(raw, imdb, temp);
    pthread_mutex_unlock(&lock);
    free(raw);
    if (found >= nEps && found > 0) {
      printf("[series_audio] %s S%d: %d episodes from cache, 0 requests\n",
             imdb, temp, found);
      fflush(stdout);
      finalize(imdb, temp);
      return NULL;
    }
    if (found > 0) {
      printf("[series_audio] %s S%d: %d of %d episodes from cache; fetching the rest\n",
             imdb, temp, found, nEps);
      fflush(stdout);
    } }

  // 2. CREDENTIAL. MEASURED on 16/09/2026 against the api: /stats responds with
  // ONLY `trakt-api-key` + `trakt-api-version`, without Authorization — both
  // /stats here and the `seasons?extended=episodes,full` that gives the ratings
  // return 200 without a token, and 403 without any key.
  //
  // THE PREVIOUS NOTE HERE SAID the section depended on linked Trakt because the
  // only path to the application's key was trakt_headers(), which requires
  // a token. That is no longer true: trakt_headers_public() opens the
  // package's key by itself, and extras.c started requesting the per-episode ratings
  // through the same path — that is, nothing is left in these three panels that needs
  // an account. With a token the full header still wins: someone who is logged in
  // has no reason to request anonymously.
  if (!trakt_headers(cab, aut, sizeof aut, key2, sizeof key2) &&
      !trakt_headers_public(cab, key2, sizeof key2)) {
    printf("[series_audio] no Trakt key; the section stays empty\n");
    fflush(stdout);
    finalize(imdb, temp);
    return NULL;
  }

  // 3. THE WHOLE SERIES: one request, for the footer's revisit index. It
  // doesn't go out when the cache already brought the number.
  if (!shouldStop() && watchersSeries <= 0) {
    char *body_text;
    snprintf(url, sizeof url, "https://api.trakt.tv/shows/%s/stats", imdb);
    body_text = net_download_with(url, 15, cab);
    if (body_text) {
      long pl = (long)js_num(body_text, NULL, "plays", -1.0);
      long wt = (long)js_num(body_text, NULL, "watchers", -1.0);
      free(body_text);
      pthread_mutex_lock(&lock);
      if (!strcmp(imdb, imdbRequest) && temp == tempRequested) {
        playsSeries = pl; watchersSeries = wt;
      }
      pthread_mutex_unlock(&lock);
    }
  }

  // 4. EPISODE BY EPISODE, in the order the chart draws.
  for (i = 0; i < nEps; i++) {
    char *body_text;
    SaEp d;
    int ep;
    if (shouldStop()) break;
    pthread_mutex_lock(&lock);
    /* Already came from the cache: there is nothing to request. */
    ep = eps[i].has ? -1 : eps[i].ep;
    // Another title was opened while this one was running: the result no longer
    // belongs to the screen that is there.
    if (strcmp(imdb, imdbRequest) || temp != tempRequested) ep = -2;
    pthread_mutex_unlock(&lock);
    if (ep == -2) break;      /* switched title: the result no longer serves */
    if (ep < 0) continue;     /* this episode was already in the cache */
    memset(&d, 0, sizeof d);
    snprintf(url, sizeof url,
             "https://api.trakt.tv/shows/%s/seasons/%d/episodes/%d/stats",
             imdb, temp, ep);
    body_text = net_download_with(url, 12, cab);
    if (body_text) { readStats(body_text, &d); free(body_text); }
    pthread_mutex_lock(&lock);
    // Publishes RIGHT AWAY: the curve grows on screen instead of appearing all at once.
    if (!strcmp(imdb, imdbRequest) && temp == tempRequested && i < nEps && d.has) {
      eps[i].has = 1;
      eps[i].watchers = d.watchers;
      eps[i].plays = d.plays;
      eps[i].comments = d.comments;
      eps[i].votes = d.votes;
    }
    pthread_mutex_unlock(&lock);
  }

  // 5. SAVES WHAT IT GOT. Even an interrupted season is worth caching: on the
  // next visit the episodes that already arrived are not requested again.
  pthread_mutex_lock(&lock);
  if (!strcmp(imdb, imdbRequest) && temp == tempRequested) writeCache();
  pthread_mutex_unlock(&lock);
  finalize(imdb, temp);
  return NULL;
}

// Panel 1's source line follows Settings > Ratings > Chart ratings (1.5.67).
static int arcImdb;
// 1.6.10: 2 = Chart ratings says IMDb but IMDb had nothing (Trakt shown), 3 =
// IMDb still loading (Trakt shown meanwhile). Both are written in amber so the
// fallback can't pass for IMDb's numbers again (Roro's Severance S2 photo).
static const char *subArc(void) {
  switch (arcImdb) {
    case 1:  return "IMDb rating per episode";
    case 2:  return "IMDb ratings unavailable — showing Trakt's";
    case 3:  return "Loading IMDb ratings… showing Trakt's for now";
    default: return "Trakt rating per episode — not IMDb";
  }
}
static int sourceNotice;   // the next header() draws its source line in amber

void series_audio_ratings(int season, const int *ratingTenths, int n, int imdb) {
  int i;
  pthread_mutex_lock(&lock);
  arcImdb = imdb;
  if (season == seasonCurrent && ratingTenths) {
    if (n > nEps) n = nEps;
    for (i = 0; i < n; i++) eps[i].rating = ratingTenths[i];
  }
  pthread_mutex_unlock(&lock);
}

// --- API ---------------------------------------------------------------------

void series_audio_open(const char *imdb, int season, const int *epNum,
                    const int *ratingTenths, int n) {
  char id[24];
  int i, needs = 0;
  soImdb(id, sizeof id, imdb);
  if (!id[0] || n <= 0) return;

  pthread_mutex_lock(&lock);
  if (!strcmp(id, imdbCurrent) && season == seasonCurrent) {
    // Same season: redoes nothing (neither the request nor the selection).
    pthread_mutex_unlock(&lock);
    return;
  }
  truncated = n > SA_EP_MAX;
  if (n > SA_EP_MAX) n = SA_EP_MAX;
  memset(eps, 0, sizeof eps);
  for (i = 0; i < n; i++) {
    eps[i].ep   = epNum ? epNum[i] : i + 1;
    eps[i].rating = ratingTenths ? ratingTenths[i] : 0;
  }
  nEps = n;
  selected = 0;
  tSeason = SDL_GetTicks();
  playsSeries = watchersSeries = -1;
  snprintf(imdbCurrent, sizeof imdbCurrent, "%s", id);
  seasonCurrent = season;
  snprintf(imdbRequest, sizeof imdbRequest, "%s", id);
  tempRequested = season;
  abandon = 0;
  if (!threadLive) {
    snprintf(imdbEmProgress, sizeof imdbEmProgress, "%s", id);
    tempEmProgress = season;
    threadLive = 1;
    needs = 1;
  }
  pthread_mutex_unlock(&lock);

  if (needs) {
    if (pthread_create(&thread, NULL, fetch, NULL) != 0) {
      pthread_mutex_lock(&lock); threadLive = 0; pthread_mutex_unlock(&lock);
    } else pthread_detach(thread);
  }
}

void series_audio_close(void) {
  pthread_mutex_lock(&lock);
  abandon = 1;
  pthread_mutex_unlock(&lock);
}

int series_audio_loading(void) {
  int v;
  pthread_mutex_lock(&lock);
  v = threadLive;
  pthread_mutex_unlock(&lock);
  return v;
}

int series_audio_ready(void) {
  int v;
  pthread_mutex_lock(&lock);
  v = nEps > 0 && eps[0].has && eps[0].watchers > 0;
  pthread_mutex_unlock(&lock);
  return v;
}

int  series_audio_n(void)          { return nEps; }
int  series_audio_season(void)  { return seasonCurrent; }
static int inside(int i) { return i >= 0 && i < nEps; }
int  series_audio_ep(int i)        { return inside(i) ? eps[i].ep : 0; }
int  series_audio_rating(int i)      { return inside(i) ? eps[i].rating : 0; }
int  series_audio_has_stats(int i) { return inside(i) ? eps[i].has : 0; }
long series_audio_watchers(int i)  { return inside(i) ? eps[i].watchers : 0; }
long series_audio_plays(int i)     { return inside(i) ? eps[i].plays : 0; }
int  series_audio_comments(int i){ return inside(i) ? eps[i].comments : 0; }
int  series_audio_votes(int i)     { return inside(i) ? eps[i].votes : 0; }

int series_audio_retention(int i) {
  if (!inside(i) || !eps[i].has) return -1;
  if (!eps[0].has || eps[0].watchers <= 0) return -1;
  // NO CLAMP AT 1000. See the note in series_audio.h: E2 with more watchers than E1
  // is a real case and is precisely what is worth looking at.
  return (int)((eps[i].watchers * 1000 + eps[0].watchers / 2) / eps[0].watchers);
}

int series_audio_rewatch(int i) {
  if (!inside(i) || !eps[i].has || eps[i].watchers <= 0) return -1;
  return (int)((eps[i].plays * 100 + eps[i].watchers / 2) / eps[i].watchers);
}

int series_audio_rewatch_series(void) {
  if (playsSeries < 0 || watchersSeries <= 0) return -1;
  return (int)((playsSeries * 100 + watchersSeries / 2) / watchersSeries);
}

int series_audio_rating_media(void) {
  long sum = 0;
  int i, n = 0;
  for (i = 0; i < nEps; i++) if (eps[i].rating > 0) { sum += eps[i].rating; n++; }
  return n ? (int)((sum + n / 2) / n) : 0;
}

int series_audio_best(void) {
  int i, m = -1;
  for (i = 0; i < nEps; i++)
    if (eps[i].rating > 0 && (m < 0 || eps[i].rating > eps[m].rating)) m = i;
  return m;
}

int series_audio_worst(void) {
  int i, m = -1;
  for (i = 0; i < nEps; i++)
    if (eps[i].rating > 0 && (m < 0 || eps[i].rating < eps[m].rating)) m = i;
  return m;
}

void series_audio_select(int i) {
  if (i < 0) i = 0;
  if (i >= nEps) i = nEps - 1;
  selected = i < 0 ? 0 : i;
}
int series_audio_selected(void) { return selected; }

// --- CHART PRIMITIVES --------------------------------------------------------
//
// gfx only draws AXIS-ALIGNED QUADS — there is no rotation in the shader. A
// slanted polyline, then, is a sequence of vertical rectangles, and all
// the drawing of these three panels comes from here.
//
// THE DRAW BUDGET, because it decides the shape. gfx.h records the whole
// home frame at 123 draws and 1.9 ms of CPU — about 0.015 ms per
// draw. Sampling a curve per pixel column would give ~500 draws for it alone,
// 7.7 ms, and that by itself blows a 16 ms frame. MEASURED in this codebase
// before this pass: the screen with arc + radar cost 580 draws, almost
// all of them the arc (fixed 4 px step, one rectangle per sample).
//
// The way out was not sampling less — sparse sampling brings the steps back. It was
// separating SAMPLING from DRAWING: the curve is evaluated finely (3 px, zero cost in
// GL) and then neighboring samples are MERGED into a single rectangle as long as
// they fit in a band of SA_TOL px. A nearly horizontal stretch becomes one
// wide rectangle; a steep stretch keeps spending one per step. The retention
// curve, which is almost straight, drops from hundreds of draws to dozens.

// CORNER RADIUS IN PIXELS — and the trap it hides.
//
// gfx_color takes the radius as a FRACTION OF THE RECTANGLE'S HEIGHT, not of the
// shorter side. It is in the fragment's math (FS_SDF in gfx.c): it normalizes with
// `p = (uv - 0.5) * vec2(w/h, 1.0)`, so the VERTICAL half-extent is always
// 0.5 and the radius in pixels is `raio * h`, whatever the width.
//
// That is why the idiom "px / min(w,h)" does NOT give a constant pixel. On a
// bar 34 px wide by 76 tall, 6/34 asks for 0.18 OF THE HEIGHT — 13 px; on the
// short bar next to it the same math gives ~6. Same row of bars, two
// shapes: a capsule at one end, nearly square at the other. It is the defect that the
// owner photographed in the whatsnew11.c mini chart, and panel 3 here
// had its version of it (fixed radius 0.18 over bars of variable height).
//
// The two caps: 0.5 is the vertical capsule, above it the SDF degenerates; and
// 0.5*w/h keeps a rectangle wider than tall from ending up with a square
// horizontal corner while the vertical one is already rounded.
static float radiusPx(float w, float h, float px) {
  float t;
  if (h <= 0.0f) return 0.0f;
  t = px / h;
  if (t > 0.5f) t = 0.5f;
  if (w > 0.0f && t > 0.5f * w / h) t = 0.5f * w / h;
  return t;
}

// The straight `linha` that existed here is GONE. It was only used as a special case of
// two points of the curve; the monotone Hermite already handles n = 2 (with m0 = m1 =
// the secant, i.e. exactly the line), so keeping both was keeping two
// paths that had to agree. The gap between stretches, which was the other possible
// use, is now dotted on purpose — see `pontilhada`.

// THE SMOOTH CURVE — and why it stopped being Catmull-Rom.
//
// Uniform Catmull-Rom passes exactly through the points, and that is why it
// came in here. But it OVERSHOOTS between them: with the breaking-bad S2 ratings
// (8.4 on E2, 7.9 on E3, 7.8 on E4) the spline drops, between E3 and E4, BELOW
// 7.8 — deeper than any published rating of the season. That is
// in the /tmp/nuvio-serieaud-bb.bmp capture of this codebase as a wave that the
// data doesn't have, and it is exactly what series_audio.h forbids: invented
// metadata. Only invented by a spline, which is harder to see than invented
// by text.
//
// The swap is a MONOTONE CUBIC HERMITE (Fritsch-Carlson, 1980). The same two
// guarantees that held: it passes through the points and arrives at them with a tangent given
// by the neighbors. Plus one, which is the one that matters: between two episodes the curve
// NEVER leaves the interval [rating_i, rating_i+1]. Where the data rises it rises, where
// the data falls it falls, and where it turns it has zero tangent. The price is
// a curve a bit less "drawn" in the valleys — which is the right price.
//
// The algorithm: initial slope = mean of the neighboring secants; then each
// pair (m_i, m_i+1) is projected into the circle of radius 3 of the secant.
// Outside that circle is where the overshoot is born.
//
// THE HOLE STAYS A HOLE: the caller passes a CONTIGUOUS STRETCH of episodes
// with data. An episode without data cuts the stretch, and the gap between two stretches is
// BRIDGED BY DOTS, never by a curve — see `pontilhada`.
#define SA_STEP 3.0f
#define SA_TOL   1.5f
#define SA_SAMPLES 768

// Sample buffer. Static for the same reason as the rest of the file (the Tizen
// target has already blown the heap once) and because only the draw loop uses it, one
// panel at a time.
static float saY[SA_SAMPLES];

static void slopes(const float *ys, int n, float *m) {
  float d[SA_EP_MAX];
  int i;
  for (i = 0; i < n - 1; i++) d[i] = ys[i + 1] - ys[i];
  m[0] = d[0];
  m[n - 1] = d[n - 2];
  for (i = 1; i < n - 1; i++) m[i] = (d[i - 1] + d[i]) * 0.5f;
  for (i = 0; i < n - 1; i++) {
    float a, b, s;
    // Null secant: the stretch is flat, and both ends must be flat
    // too. Without this the curve makes an S between two episodes with the same rating.
    if (d[i] == 0.0f) { m[i] = 0.0f; m[i + 1] = 0.0f; continue; }
    a = m[i] / d[i];
    b = m[i + 1] / d[i];
    if (a < 0.0f) { m[i] = 0.0f; a = 0.0f; }     // extremo local: tangente 0
    if (b < 0.0f) { m[i + 1] = 0.0f; b = 0.0f; }
    s = a * a + b * b;
    if (s > 9.0f) {
      float f = 3.0f / sqrtf(s);
      m[i]     = f * a * d[i];
      m[i + 1] = f * b * d[i];
    }
  }
}

static float hermite(float y0, float y1, float m0, float m1, float t) {
  float t2 = t * t, t3 = t2 * t;
  return (2.0f * t3 - 3.0f * t2 + 1.0f) * y0 + (t3 - 2.0f * t2 + t) * m0 +
         (-2.0f * t3 + 3.0f * t2) * y1 + (t3 - t2) * m1;
}

// Evaluates the curve into saY[]. Returns the number of samples and writes the
// spacing between them in pixels to *dx. NO drawing happens here: sampling is
// free, drawing is what costs.
static int sample(float stepX, const float *ys, int n, float *dx) {
  float m[SA_EP_MAX];
  float width = stepX * (float)(n - 1);
  int samples, k;
  if (n < 2 || width <= 0.0f) return 0;
  samples = (int)(width / SA_STEP) + 1;
  if (samples < 2) samples = 2;
  if (samples > SA_SAMPLES) samples = SA_SAMPLES;
  slopes(ys, n, m);
  for (k = 0; k < samples; k++) {
    float u = (float)k / (float)(samples - 1) * (float)(n - 1);
    int i = (int)u;
    float t;
    if (i > n - 2) { i = n - 2; t = 1.0f; } else t = u - (float)i;
    saY[k] = hermite(ys[i], ys[i + 1], m[i], m[i + 1], t);
  }
  *dx = width / (float)(samples - 1);
  return samples;
}

// Draws saY[0..n-1] as a stroke, merging neighboring samples as long as they
// fit in a band of SA_TOL px. The `j > i` guarantees that every rectangle
// advances at least one sample, so a vertical stretch doesn't hang the loop or
// open a hole: it becomes a tall rectangle, as in `linha`.
static void dash(float x0, float dx, int n, float esp,
                  float r, float g, float b, float a) {
  int i = 0;
  if (n < 2) return;
  while (i < n - 1) {
    float lo = saY[i], hi = saY[i];
    int j = i;
    while (j < n - 1) {
      float l = saY[j + 1] < lo ? saY[j + 1] : lo;
      float h = saY[j + 1] > hi ? saY[j + 1] : hi;
      if (j > i && h - l > SA_TOL) break;
      lo = l; hi = h; j++;
    }
    { GfxRect s = { x0 + dx * (float)i, lo - esp * 0.5f,
                    dx * (float)(j - i) + 1.0f, (hi - lo) + esp };
      gfx_color(s, 0.0f, r, g, b, a); }
    i = j;
  }
}

// THE AREA BETWEEN THE CURVE AND THE REFERENCE — and its return, now seamless.
//
// This area has existed before, became a STEM (one per episode) and came back. It is
// worth recording the whole path, because each turn fixed a different defect:
//
//   1. AREA DOWN TO THE BASE of the box. Rejected, and rightly: with the axis cut it
//      becomes a solid block the height of the panel, which reads as a bar.
//   2. AREA UP TO 100%, translucent. Right in idea — it is born at zero at E1
//      and grows exactly with those who left —, but neighboring rectangles
//      overlapped by 1 px and the veil painted twice left a LIGHT STRIPE
//      at every seam. A row of scored slabs.
//   3. Color already mixed with the surface, at alpha 1. Killed the stripe, but only
//      worked because there was an opaque box underneath to mix with. With the
//      transparent veil in place of the box there is no longer a known background color.
//   4. STEM per episode. No seam at all, but it is a strong vertical comb —
//      the opposite of "seamless" — and with the axis's proportional slack the drop
//      already reads on its own in the curve.
//
// The return is the area of case 2 with its defect fixed at the ROOT: the
// rectangles are fitted into WHOLE PIXEL COLUMNS. Each one starts where the
// previous one ends, exactly, without the `+1` overlap that the opaque stroke
// needs. Without overlap there is no double painting, and the translucent veil stays
// uniform — so the area can go back to being transparent and let the page's art
// show through underneath, which is what the whole panel came to do.
//
// `lado` +1 paints what is BELOW yRef on screen, -1 what is above. There are
// two because they mean opposite things in panel 2 (lost people / gained
// people) and take different colors.
// `tol` is the vertical slack with which neighboring samples are merged into a single
// rectangle. It is a PARAMETER and not a constant because the two bands in this file
// have naturally different precisions:
//
//   the radar's MASS (black 45%) has its bottom edge touching the curve, and a
//   step there shows under the 5 px stroke — 3.0 px is the limit;
//
//   the arc's INK (green 11%) has the same edge, only at 11% alpha: a
//   12 px step on an almost transparent boundary is not visible to the naked
//   eye, much less from three meters. With the mass's tolerance it cost
//   90 draws; with its own it costs a third of that, for the same image.
// `rampAlpha` > 0 makes each rectangle's alpha fall with its HEIGHT: full
// from `rampAlpha` px up, proportional below that. Zero = uniform alpha.
//
// It is the fix for "the ink ends in a sharp-cornered vertical wall", which the
// owner photographed. Two things produced the wall, and this ramp solves
// both:
//
//   1. where the curve CROSSES the reference, the last rectangle before the
//      crossing had the whole height of the merge tolerance and ended
//      in one stroke — a step of up to 12 px with a square corner;
//   2. a stretch that CROSSES the reference is drawn with the height of its
//      highest point along the whole width, so the ink still
//      went past the crossing before stopping.
//
// By tying alpha to height, both become the same thing: near the crossing the
// height tends to zero, so alpha tends to zero with it. The ink DIES WITH
// WHAT IT MEANS, and the shape of the fade is the slope of the curve itself
// at that point — a steep crossing fades fast, a shallow crossing fades
// slowly. A fixed-width ramp wouldn't have that property.
//
// As a bonus it says more than it did: the intensity becomes "how far above
// the mean", which is information and not decoration.
//
// THE RADAR'S BLACK MASS DOES NOT USE THIS (it passes 0). There the area means "these
// people left", and fading the edge where the drop is small would understate
// precisely the start of the season. Mass and ink are different things.
static void band(float x0, float dx, int n, float yRef, int side, float tol,
                  float rampAlpha, float r, float g, float b, float a) {
  int i = 0;
  if (n < 2) return;
  while (i < n - 1) {
    float lo = saY[i], hi = saY[i], top, alt;
    float xa, xb;
    int j = i;
    while (j < n - 1) {
      float l = saY[j + 1] < lo ? saY[j + 1] : lo;
      float h = saY[j + 1] > hi ? saY[j + 1] : hi;
      if (j > i && h - l > tol) break;
      lo = l; hi = h; j++;
    }
    // On the side that doesn't matter the curve is clamped AT the reference and the
    // rectangle comes out with zero height — the crossing doesn't leak to the other side.
    if (side > 0) { top = yRef; alt = (hi < yRef ? yRef : hi) - yRef; }
    else          { top = (lo > yRef ? yRef : lo); alt = yRef - top; }
    // HERE IS THE FIT: both vertical edges land on a whole pixel, and the
    // next column starts at the same integer where this one ended.
    xa = floorf(x0 + dx * (float)i + 0.5f);
    xb = floorf(x0 + dx * (float)j + 0.5f);
    if (alt > 0.5f && xb > xa) {
      GfxRect s = { xa, top, xb - xa, alt };
      float av = a;
      if (rampAlpha > 0.0f && alt < rampAlpha) av = a * (alt / rampAlpha);
      gfx_color(s, 0.0f, r, g, b, av);
    }
    i = j;
  }
}

static void point(float x, float y, float d, float r, float g, float b, float a) {
  GfxRect p = { x - d * 0.5f, y - d * 0.5f, d, d };
  gfx_color(p, 0.5f, r, g, b, a);
}

// DOTTED BRIDGE between two stretches of the curve.
//
// The gap between episodes without data used to be left EMPTY, and the result in the capture
// didn't read as "not published": it read as a drawing failure — two loose pieces of
// curve in the box. Dotted is the opposite: it is a deliberate mark,
// with its own vocabulary (thin, faded, round), which anyone reads as "here it is
// not known". And it asserts no value, because there is
// no continuous stroke at any height — only spaced-out dots.
//
// The column of the episode without data still gets its own veil in the panel, to
// say WHICH episode was missing, and not just that some was.
static void dotted(float x0, float y0, float x1, float y1, float d,
                       float r, float g, float b, float a) {
  float dx = x1 - x0, dy = y1 - y0;
  float comp = sqrtf(dx * dx + dy * dy);
  int n = (int)(comp / 20.0f), k;
  if (n < 2) n = 2;
  if (n > 40) n = 40;
  for (k = 1; k < n; k++) {
    float t = (float)k / (float)n;
    point(x0 + dx * t, y0 + dy * t, d, r, g, b, a);
  }
}

// Dashed horizontal line — the reference (mean, 100%) must not be read
// as one more data series.
static void dashed(float x, float y, float w, float r, float g, float b,
                      float a) {
  float step = 22.0f, k;
  for (k = 0; k < w; k += step) {
    float larg = step * 0.55f;
    GfxRect s;
    if (k + larg > w) larg = w - k;
    s.x = x + k; s.y = y; s.w = larg; s.h = 2.0f;
    gfx_color(s, 0.0f, r, g, b, a);
  }
}

// THE PANEL FLOOR — and why it stopped being a box.
//
// There used to be a BOX here: a rounded rectangle of #1B1C1F, opaque, behind
// each chart. It solved the right problem (the panel was "gray on
// gray, without style or hierarchy") and created another, which only appeared when the
// capture started painting this page's real floor.
//
// THE REAL FLOOR IS NOT FLAT BLACK. detail.c draws these sections over the
// WORK'S BACKDROP faded to 15% (measured: `.detail-scrolled` takes the backdrop to
// opacity 0.15 in the web sheet). Over art, an opaque rectangle doesn't read as
// "a layer above": it reads as a PLATE GLUED ON TOP OF THE ART, with the art
// showing around it and in the gap between the two panels. It was literally what the
// capture showed — two cards stuck to the screen —, and it is what the owner saw on the
// TV: "more seamless, more transparent background".
//
// The swap is a VEIL, not a box. Three properties, and each solves
// one thing:
//
//   TRANSPARENT — black at 55%, so the art stays visible through it. It is
//     the "more transparent background" requested, and not the absence of a background.
//
//   NO EDGE AT ALL — the ramp is vertical and per pixel (GFX_VEIL_LOW in the
//     top half, GFX_VEIL_TOP in the bottom, which is its pair), and the
//     width is the WHOLE SCREEN. With no side edge and no horizontal edge, there
//     is no rectangle for the eye to recognize. That is what "seamless" means.
//
//   AND IT HAS TO EXIST, it is not decoration: the ladder of grays in this codebase was
//     calibrated ONE BY ONE against #0D0D0D (it is written in layout.h and in
//     DESIGN.md). Over art at 15% the local luminance gets close to 0.3, and there
//     the #9699A2 of the provenance line drops to ~2:1. Without the veil I would have to
//     lighten every gray in this file and leave the ladder; with it the
//     calibration of the rest of the app keeps holding in here.
//
// COST: 2 draws per panel (it was 1) and ~0.3 screens of fill (it was
// ~0.15). It is the price of "seamless", and it fits: gfx.h measures the detail screen at
// 2.2-3.5 screens and this Mali's limit is at TWO stacked full
// screens.
//
// Going over in height costs nothing visibly, because the two ends of the
// veil are transparent — so the caller doesn't need to know the
// panel's exact height before drawing.
// THE RAMP IS LONG ON PURPOSE, and the requested height goes past on both sides.
//
// The three panels are independent: each draws its veil and none knows whether the
// neighbor is on screen. With a short ramp (72 px) and a tight height, there was left between
// one panel and the other a LIGHT STRIP of raw art — and two dark stretches
// separated by a light strip is "two cards" again, only with a
// blurred edge. With a 130 px ramp and the veil going ~90 px past the content on each
// side, one panel's ramp falls inside the other's ramp: what was a light
// strip becomes the sum of two half ramps, and the page is dark
// from end to end with smooth variation instead of a step.
//
// Going over never costs appearance, because the ends are transparent.
#define SA_FLOOR_RAMP 130.0f
#define SA_FLOOR_ALPHA   0.70f
// Reinforcement OVER the plot area, and its short ramps. See `chao`.
#define SA_FLOOR_PLOT   0.56f
// The reinforcement's ramp is LONG for the same reason as the envelope's, only between
// PANELS: with 44 px, the plot areas of the arc and the radar became two dark
// strips separated by a light one — "two cards" again, now as a
// gradient. The gap between the two plots is ~230 px, so 100 px of ramp on
// each side leaves only its middle at the envelope's level.
#define SA_FLOOR_PRAMPA 100.0f

// THE PANEL FLOOR — and why it has TWO levels.
//
// There used to be a BOX here: a rounded rectangle of #1B1C1F, opaque, behind
// each chart. It solved the right problem (the panel was "gray on
// gray, without style or hierarchy") and created another: this page's real floor
// IS NOT FLAT BLACK. detail.c draws these sections over the WORK'S BACKDROP
// faded to 15% (measured: `.detail-scrolled` takes the backdrop to opacity
// 0.15 in the web sheet). Over art, an opaque rectangle doesn't read as "a layer
// above": it reads as a PLATE GLUED ON TOP OF THE ART, with the art showing
// around it and in the gap between the panels. It was what the owner saw on the TV.
//
// The veil that came in its place got the form right — translucent black, per-pixel
// ramp, full screen width, so no edge at all for the eye to
// recognize. But it had ONE STRENGTH ONLY, and it was tuned against ONE art.
//
// WHAT THAT COST, measured: with 00.jpg (desert, dark and low contrast in the
// middle) the 0.62 veil was perfect. With 03.jpg a LIT FACE falls
// inside the plot area: the curve crosses the forehead, the dashed mean line
// crosses the hair, and the axis labels compete for space with eyebrow strokes.
// Same veil, same page, two readings — that is, tuning a
// constant against one image is the same class of error as judging the drawing in a
// harness cleared with black.
//
// IT IS NOT POSSIBLE TO ADAPT TO THE ART, and this was verified and not assumed:
//   - series_audio.c has no way of knowing WHICH art the page is drawing; nothing
//     in detail.h exposes the path, and detail.c is not mine.
//   - and even if it did, tex_luminance() returns the MEAN OF THE WHOLE
//     IMAGE. MEASURED on the three arts in the test: 151, 156 and 158 out of 255 — 4%
//     difference between the art the veil withstands and the one it doesn't. The
//     signal exists, and is blind to this problem: what breaks the panel is the
//     LOCAL luminance under the chart's box, and a light face in the middle
//     of a dark photo barely moves the mean.
//   - measuring the real local luminance would require reading the framebuffer per
//     frame, which is exactly the kind of per-pixel work that this file's
//     header rejects with a number.
//
// SO THE VEIL IS ROBUST BY CONSTRUCTION, on two levels:
//
//   ENVELOPE (SA_FLOOR_ALPHA) — covers the whole panel with a long ramp. It is
//     what makes the page continuous: the three panels are independent and
//     none knows whether the neighbor is on screen, so each goes ~110 px past the
//     content and one's ramp falls inside the other's. With a short ramp there was left
//     between them a strip of raw art and "two cards" came back, only with a
//     blurred edge.
//
//   REINFORCEMENT (SA_FLOOR_PLOT) — only over the PLOT AREA, where the curve, the
//     dashed line and the axis labels live. Here legibility is non-negotiable and
//     transparency is negotiable; above and below, where it is only decoration, the
//     weaker envelope keeps letting the art through. It is the opposite of
//     darkening everything: transparency survives where it decorates and reading
//     gains where it matters. Over the plot the two add up to ~0.78, which puts a
//     lit face at ~4% screen luminance.
//
//   The reinforcement's ramps are SHORT (44 px) on purpose: it lands on an
//     already dark envelope, so the step to hide is small and a long ramp
//     would only spend fill.
//
// COST: 6 draws per panel (it was 3) and ~0.6 screens of fill (it was
// ~0.3). It is expensive and counted: gfx.h measures the detail screen at 2.2-3.5 screens,
// but that peak is the HERO's — when the page has scrolled down to these sections
// detail.c has already removed the full-screen veil and the art is at 15%, so down
// here there is budget left. If it ever runs short, the place to cut is the reinforcement's
// width: it only needs to cover r.x to r.x+r.w, and not the whole screen.
static void floor_v(float top, float alt, float plotoTop, float plotoAlt) {
  float r = SA_FLOOR_RAMP, pr = SA_FLOOR_PRAMPA;
  if (alt <= 2.0f) return;
  if (alt < r * 2.0f + 2.0f) r = (alt - 2.0f) * 0.5f;
  { GfxRect up  = { 0.0f, top, NV_SCREEN_W, r };
    GfxRect middle  = { 0.0f, top + r, NV_SCREEN_W, alt - r * 2.0f };
    GfxRect low = { 0.0f, top + alt - r, NV_SCREEN_W, r };
    gfx_rect(up,  0, GFX_VEIL_LOW, 0, 0, 0, 0.0f, 0, 0, 0, SA_FLOOR_ALPHA);
    gfx_color(middle, 0.0f, 0.0f, 0.0f, 0.0f, SA_FLOOR_ALPHA);
    gfx_rect(low, 0, GFX_VEIL_TOP,  0, 0, 0, 0.0f, 0, 0, 0, SA_FLOOR_ALPHA); }
  if (plotoAlt <= 2.0f) return;
  { GfxRect pc = { 0.0f, plotoTop - pr, NV_SCREEN_W, pr };
    GfxRect pm = { 0.0f, plotoTop, NV_SCREEN_W, plotoAlt };
    GfxRect pb = { 0.0f, plotoTop + plotoAlt, NV_SCREEN_W, pr };
    gfx_rect(pc, 0, GFX_VEIL_LOW, 0, 0, 0, 0.0f, 0, 0, 0, SA_FLOOR_PLOT);
    gfx_color(pm, 0.0f, 0.0f, 0.0f, 0.0f, SA_FLOOR_PLOT);
    gfx_rect(pb, 0, GFX_VEIL_TOP,  0, 0, 0, 0.0f, 0, 0, 0, SA_FLOOR_PLOT); }
}

// PLATE BEHIND SMALL TEXT. Translucent black in a capsule, the same resource
// that already protects the labels of the two named episodes.
//
// The three smaller labels of the panel — the two axis ends and the reference
// line's value — are TXT_CAPTION, the 22 px floor, and are the first to
// lose when the art behind them has detail. They are also OUTSIDE the
// plot area, in the gutters, where only the weaker envelope reaches. Three
// draws per panel buy the guarantee that they never depend on the work.
static void plateText(float x, float y, float w, float h) {
  GfxRect c = { x - 12.0f, y - 4.0f, w + 24.0f, h + 8.0f };
  gfx_color(c, radiusPx(c.w, c.h, c.h * 0.5f), 0.0f, 0.0f, 0.0f, 0.42f);
}

// THE TWO GUTTERS, and why they are shared constants.
//
// The arc wrote the axis ends in a 78 px gutter and the radar in an 88 one;
// both wrote the reference line's value 18 px from the edge of a
// BOX that had its own width in each panel. Result: four different label
// positions in two charts that should be the same family — and without the
// box to disguise it, that becomes obvious.
//
// Now there are TWO positions, defined here and used identically by both:
// axis end in the left gutter, right-aligned; reference value in the
// right gutter, left-aligned, at the height of the dashed line itself. The
// two panels come to have the same margins and the same reading columns.
#define SA_GUTTER_LEFT  88.0f
#define SA_GUTTER_DIR 186.0f
#define SA_SLACK_ROT  18.0f

// Mark of the column without data, inside the box: says WHICH episode was
// missing, since the curve's dotted bridge only says that some was.
//
// IT IS A THREAD, and not a wide veil. The first version was a strip half a step
// wide with 4.5% white, and in the capture it became the lightest thing in the
// panel — more visible than the curve itself, and with the same "vertical slab
// with a gap beside it" look that the owner complained about in the old drawing.
// Absence of data cannot have more visual weight than data. Two pixels are enough
// to say where, and the curve's dotted bridge already says what.
static void columnEmpty(float cx, float y, float h) {
  GfxRect s = { cx - 1.0f, y, 2.0f, h };
  // 10% and not 13%: against the panel's dark veil the thread became more visible
  // than it was against the box, and started to read as a grid line — which is
  // the opposite of what it says. It marks ONE column, it doesn't divide the chart.
  gfx_color(s, 0.0f, 1.0f, 1.0f, 1.0f, 0.10f);
}

// Numero grande em forma curta. "388 mil", "24.1 mi".
static void short_(char *dst, unsigned size, long v) {
  if (v >= 1000000L) snprintf(dst, size, i18n("%.1fM"), v / 1000000.0);
  else if (v >= 10000L) snprintf(dst, size, i18n("%ldk"), (v + 500) / 1000);
  else snprintf(dst, size, "%ld", v);
}

// Header common to the three: big title and, RIGHT BELOW, the provenance of
// the number. The second line is not decoration — it is the only thing that keeps
// the chart from becoming an assertion without an owner.
//
// --- WHY THIS IS SPLIT INTO MEASURE AND DRAW ------------------------------
//
// The owner photographed the TV and said "the title came out dark, it has to be white
// like the others": "Arco de qualidade" came out gray next to the cast
// names, a few hundred pixels above, which are clean white.
//
// The ink was not the problem. The title was always txt_line(..., 255,255,255)
// at full alpha, the same thing detail.c uses in its headers. The DRAW ORDER
// was: `float y = r.y + header(...)` runs in the variable's initializer,
// that is BEFORE the function body — and `floor_v()`, the veil, was only
// called dozens of lines later. The veil was painted OVER the title.
//
// The math matches exactly what the photo shows: black at 0.62 over white
// 255 gives 255 * 0.38 = 97, which is #616161. Medium gray. Everything else in the panel —
// axis, footer, curve — is drawn AFTER the veil and so never had the problem;
// only the header was on the wrong side of the layer.
//
// Measuring first and drawing afterwards is what allows painting the veil in the middle: the
// header's height decides where the chart's box begins, and the box decides
// where the veil has to be reinforced. The two txt_line calls repeat,
// and that is free: text.c keeps the rasterized line by content and
// color key, so the second is a cache hit.
//
// THE RULE, so as not to get lost again: in any of these three panels,
// `floor_v()` comes before ANY text or geometry. Nothing is drawn before the
// floor.
static float headerHeight(GfxRect r, const char *title_text, const char *source2) {
  TxtLine t = txt_line(TXT_HEADLINE, i18n(title_text), 255, 255, 255, 255);
  TxtLine f = txt_line_cut(TXT_DET_META2, i18n(source2), 190, 192, 200, 255, r.w);
  return t.h + f.h + 30.0f;
}

static void header(GfxRect r, const char *title_text, const char *source2) {
  TxtLine t = txt_line(TXT_HEADLINE, i18n(title_text), 255, 255, 255, 255);
  TxtLine f = sourceNotice
    ? txt_line_cut(TXT_DET_META2, i18n(source2), 245, 190, 70, 255, r.w)
    : txt_line_cut(TXT_DET_META2, i18n(source2), 190, 192, 200, 255, r.w);
  sourceNotice = 0;
  txt_draw(t, r.x, r.y);
  txt_draw(f, r.x, r.y + t.h + 2.0f);
}

// Axis label in the LEFT gutter, right-aligned and centered at the given
// height. Right-aligning is what makes "105%" and "90%" form a column instead
// of two loose widths.
// RETURNS THE PLATE IT DREW. It is not a whim: the label of the named end
// ("E1 · 7.5") needs to know WHERE this one is so as not to land on top of it, and the
// only reliable measure is the one that was just used to draw. The width
// of "7.7", "101%" and "100.3%" is not the same, and no constant covers the three.
static GfxRect labelAxis(float dir, float ycenter, const char *s) {
  TxtLine l = txt_line(TXT_CAPTION, s, 190, 192, 200, 255);
  float x = dir - l.w, y = ycenter - l.h * 0.5f;
  GfxRect c = { x - 12.0f, y - 4.0f, l.w + 24.0f, l.h + 8.0f };
  plateText(x, y, l.w, l.h);
  txt_draw(l, x, y);
  return c;
}

// Reference line value, in the RIGHT gutter, at the height of the dashed line
// itself. It is the pair of labelAxis, and exists so that the two panels don't
// each write this line their own way — that is how four different label
// positions appeared in two charts of the same family.
static void labelRef(float left, float ycenter, const char *s) {
  TxtLine l = txt_line(TXT_CAPTION, s, 190, 192, 200, 255);
  plateText(left, ycenter - l.h * 0.5f, l.w, l.h);
  txt_draw(l, left, ycenter - l.h * 0.5f);
}

// Text for "hasn't arrived yet" / "there is none". Two different states, and saying one
// for the other makes the section look broken.
static float empty(GfxRect r, float y) {
  const char *s = series_audio_loading() ? "Loading…"
                                        : "No data for this season";
  TxtLine l = txt_line(TXT_BODY, i18n(s), 150, 153, 162, 255);
  txt_draw(l, r.x, y + 20.0f);
  return y - r.y + l.h + 20.0f;
}

// --- PANEL 1: EPISODE RATINGS (bars) -----------------------------------------
//
// 1.5.108 (Roro, 2026-12-09): the old "Quality arc" was a smooth white curve
// with only the best and worst episode written on it. On the TV it was
// "underwhelming", hard to read ("difficult to see actual numbers") and laggy.
// The lag was measured, not guessed: the curve was drawn as hundreds of thin
// rectangles (gfx has no rotated quads) and the arc's frame cost 723 draws
// and 3.2 screens of fill, against ~120 draws for the Home.
//
// Now it is ONE BAR PER EPISODE, colored with the same rating palette as the
// whole-show grid above it (series_audio_color_rating), with the rating written on top
// of every bar and the episode number under it. Three draws per episode, a few
// dozen for the panel. The bars grow in when the season changes (SA_GROWS_MS)
// so switching season with left/right reads as a change and not as a flicker.
//
// The scale still does not start at zero (episode ratings live between 7 and
// 9.5 and from zero every bar would look the same), but every bar now carries
// its own number, so the truncated axis can't mislead.

// The colors of a rating, shared by the bars here and the grid of the title page
// (rating_grid.c). Taken pixel by pixel from the picture of seriesgraph.com that Roro
// sent (2026-12-31), and so are the words. `ink` is the gray level of text on them.
static const struct { int from; const char *word; float r, g, b, ink; } LEVELS[SA_LEVELS] = {
  { 96, "Absolute Cinema", 0.114f, 0.620f, 0.937f, 1.00f },   // #1D9EEF
  { 90, "Excellent",       0.094f, 0.416f, 0.235f, 1.00f },   // #186A3C
  { 80, "Great",           0.153f, 0.714f, 0.392f, 0.04f },   // #27B664
  { 70, "Good",            0.957f, 0.816f, 0.275f, 0.04f },   // #F4D046
  { 60, "Passable",        0.949f, 0.616f, 0.059f, 0.04f },   // #F29D0F
  { 50, "Mid",             0.906f, 0.306f, 0.235f, 1.00f },   // #E74E3C
  { 40, "Bad",             0.388f, 0.231f, 0.467f, 1.00f },   // #633B77
  {  1, "Garbage",         0.290f, 0.235f, 0.200f, 1.00f },   // #4A3C33
};
int series_audio_level(int tenths) {
  int k;
  for (k = 0; k < SA_LEVELS; k++) if (tenths >= LEVELS[k].from) return k;
  return -1;
}
int series_audio_level_from(int k)     { return k >= 0 && k < SA_LEVELS ? LEVELS[k].from : 0; }
const char *series_audio_word(int k)   { return k >= 0 && k < SA_LEVELS ? LEVELS[k].word : ""; }
void series_audio_color_rating(int ratingDec, float *r, float *g, float *b, float *tx) {
  int k = series_audio_level(ratingDec);
  if (k < 0) { *r = 0.165f; *g = 0.169f; *b = 0.184f; *tx = 0.62f; return; }
  *r = LEVELS[k].r; *g = LEVELS[k].g; *b = LEVELS[k].b; *tx = LEVELS[k].ink;
}

#define SA_GROWS_MS 380.0f

float series_audio_arc(GfxRect r) {
  const char *source2 = subArc();
  char sub[200], txt[64];
  float y, gx, gw, gh = 236.0f, py, step, barW, base;
  int i, n = 0, noRating = 0, lo = 1000, hi = 0;
  int best = series_audio_best(), worst = series_audio_worst();
  int med = series_audio_rating_media();
  float grows;

  snprintf(sub, sizeof sub, "%s  ·  ", i18n(source2));
  snprintf(sub + strlen(sub), sizeof sub - strlen(sub), i18n("Season %d"),
           seasonCurrent);
  snprintf(sub + strlen(sub), sizeof sub - strlen(sub), "  ·  %s",
           i18n("left/right switches season"));
  y = r.y + headerHeight(r, "Episode ratings", sub);
  gx = r.x + 8.0f;
  gw = r.w - 8.0f - SA_GUTTER_DIR;
  py = y + 40.0f;                     // room for the value over the tallest bar

  for (i = 0; i < nEps; i++) if (eps[i].rating > 0) {
    if (eps[i].rating < lo) lo = eps[i].rating;
    if (eps[i].rating > hi) hi = eps[i].rating;
    n++;
  }
  noRating = nEps - n;

  // Floor first (see the note on cabecalho): one envelope, no plot
  // reinforcement — solid colored bars don't need the extra darkening, and it
  // was 0.3 screens of fill on its own.
  floor_v(r.y - 110.0f, (py - r.y) + gh + 250.0f, 0.0f, 0.0f);
  sourceNotice = arcImdb >= 2;
  header(r, "Episode ratings", sub);
  if (n < 1 || gw < 120.0f) return empty(r, y);

  // Scale: the lowest bar keeps a visible stub (lo - 0.6), the tallest fills.
  lo -= 6; if (lo < 0) lo = 0;
  if (hi <= lo) hi = lo + 1;

  { Uint32 dt = SDL_GetTicks() - tSeason;
    float u = (float)dt / SA_GROWS_MS;
    if (u > 1.0f) u = 1.0f;
    grows = 1.0f - (1.0f - u) * (1.0f - u) * (1.0f - u); }   // ease-out

  step = gw / (float)nEps;
  barW = step * 0.70f;
  if (barW > 72.0f) barW = 72.0f;
  if (barW < 6.0f) barW = 6.0f;
  base = py + gh;

  // Baseline.
  { GfxRect bl = { gx, base, gw, 2.0f };
    gfx_color(bl, 0.0f, 1.0f, 1.0f, 1.0f, 0.16f); }

  // Season average: ONE thin solid line (the dashed one was ~65 draws).
  if (med > 0) {
    float ym = base - 12.0f - (gh - 12.0f) * (float)(med - lo) / (float)(hi - lo);
    GfxRect ml = { gx, ym - 1.0f, gw, 2.0f };
    gfx_color(ml, 0.0f, 1.0f, 1.0f, 1.0f, 0.30f);
    snprintf(txt, sizeof txt, i18n("average %.1f"), med / 10.0);
    labelRef(gx + gw + SA_SLACK_ROT, ym, txt);
  }

  { // Which labels fit: every bar's value when the slot is wide enough; with
    // very long seasons only every k-th episode number (values always try).
    TxtStyle estVal = step >= 50.0f ? TXT_COND_PANEL_ITEM : TXT_COND_CW_BADGE;
    int stepRot = (int)ceilf(46.0f / step);
    int valAll = step >= 34.0f;
    if (stepRot < 1) stepRot = 1;
    for (i = 0; i < nEps; i++) {
      int nd = eps[i].rating;
      float cx = gx + step * ((float)i + 0.5f);
      float h, cr, cg, cb, tx;
      series_audio_color_rating(nd, &cr, &cg, &cb, &tx);
      if (nd > 0)
        h = 12.0f + (gh - 12.0f) * (float)(nd - lo) / (float)(hi - lo);
      else
        h = 8.0f;
      h *= grows;
      if (h < 2.0f) h = 2.0f;
      { GfxRect bar = { cx - barW * 0.5f, base - h, barW, h };
        gfx_color(bar, radiusPx(bar.w, bar.h, barW > 24.0f ? 9.0f : barW * 0.35f),
                cr, cg, cb, nd > 0 ? 1.0f : 0.55f); }
      if (nd > 0 && (valAll || i == best || i == worst)) {
        int c = (i == best || i == worst) ? 255 : 236;
        TxtLine lv;
        snprintf(txt, sizeof txt, "%.1f", nd / 10.0);
        lv = txt_line(estVal, txt, c, c, c, 255);
        txt_draw_alpha(lv, cx - lv.w * 0.5f, base - h - lv.h - 6.0f,
                           0.35f + 0.65f * grows);
      }
      if (i % stepRot == 0 || i == nEps - 1) {
        TxtLine le;
        int highlight = (i == best || i == worst);
        snprintf(txt, sizeof txt, "E%d", eps[i].ep);
        le = txt_line(TXT_COND_DET_META2, txt, highlight ? 235 : 150,
                       highlight ? 236 : 153, highlight ? 240 : 162, 255);
        txt_draw(le, cx - le.w * 0.5f, base + 10.0f);
      }
    }
  }

  y = base + 10.0f + 30.0f;
  // Footer: best and worst in words, and how many have no rating yet. Separate
  // pieces (the text renderer collapses runs of spaces).
  { float fx = r.x, fh = 0.0f;
    char q[96];
    int k;
    for (k = 0; k < 3; k++) {
      TxtLine l;
      q[0] = 0;
      if (k == 0 && best >= 0 && worst >= 0 && best != worst)
        snprintf(q, sizeof q, i18n("Best: E%d · %.1f"), eps[best].ep,
                 eps[best].rating / 10.0);
      if (k == 1 && best >= 0 && worst >= 0 && best != worst)
        snprintf(q, sizeof q, i18n("Worst: E%d · %.1f"), eps[worst].ep,
                 eps[worst].rating / 10.0);
      if (k == 2 && noRating == 1)
        snprintf(q, sizeof q, "%s", i18n("1 episode with no published rating"));
      if (k == 2 && noRating > 1)
        snprintf(q, sizeof q, i18n("%d episodes with no published rating"), noRating);
      if (!q[0]) continue;
      l = txt_line(TXT_CAPTION, q, 170, 173, 182, 255);
      txt_draw(l, fx, y + 8.0f);
      fx += l.w + 36.0f;
      if (l.h > fh) fh = l.h;
    }
    y += fh + 8.0f; }
  return y - r.y;
}

// --- PANEL 2: DROP-OFF RADAR -------------------------------------------------
//
// SHAPE: the same curve as panel 1 would be the same image twice, and the
// question is another. Here what matters is not the height of the line — it is its
// DISTANCE to 100%, because that distance IS the people who left.
// So the panel FILLS that distance, and the arc stays hollow: one measures
// episodes one by one, the other measures a quantity that accumulates. See the note on
// `banda` for the path that this area took until it stopped showing seams.

float series_audio_radar(GfxRect r) {
  float y = r.y + headerHeight(r, "Drop-off radar",
                                  "People who tracked the episode on Trakt, over those who tracked E1 — not the general audience");
  float gx = r.x + SA_GUTTER_LEFT, gw = r.w - SA_GUTTER_LEFT - SA_GUTTER_DIR;
  float gh = 200.0f;
  float py = y + 10.0f;
  int outside[SA_EP_MAX];
  int i, n = 0, top = 1000, floor_ = 1000, dropI = -1, drop = 0, nOutside = 0;
  float step, y100 = 0.0f;
  char txt[140];

  for (i = 0; i < nEps; i++) { outside[i] = 0; if (series_audio_retention(i) >= 0) n++; }

  // The floor before everything. See the note on `cabecalho`.
  floor_v(r.y - 110.0f, (py - r.y) + gh + 330.0f, py, gh);
  header(r, "Drop-off radar",
            "People who tracked the episode on Trakt, over those who tracked E1 — not the general audience");
  if (n < 2 || gw < 120.0f) return empty(r, y);

  // THE AXIS DOES NOT START AT ZERO, AND THAT NEEDS JUSTIFICATION — a retention
  // chart with a cut base is the oldest trick of bad statistics.
  //
  // The reason is MEASURED, not aesthetic: whoever marks an episode on Trakt keeps
  // marking. Breaking Bad S2 goes from 100% to 97% in thirteen episodes; DS9 S1, from
  // 100% to 93% in twelve. On a 0..100 axis the two curves are the SAME straight line glued
  // to the ceiling, and the panel doesn't answer the question it asks ("who dropped off?").
  //
  // What makes the cut honest is the label: the two axis ends are
  // WRITTEN at 22px in the gutter, and the footer brings the absolute numbers.
  //
  // --- THE DEFECT THAT THIS RULE DIDN'T COVER --------------------------------
  //
  // The cut was computed over the season's LOWEST value, and a single low value
  // undid it: with a newly released episode, which still has 3% of E1's
  // marks, the floor dropped to 0 and the ceiling went to 110, and the whole
  // season became a flat strip glued to the top — exactly the opposite of what
  // the cut exists to avoid. The panel whose job is to show a drop
  // showed a straight line. Reproduced in tests/series_audio_shot.c ("estreando").
  //
  // The new rule excludes THE OUTLIER POINT, and only it, by a criterion stated
  // in one line: the lowest value leaves the scale when its distance to the
  // SECOND lowest is greater than the whole range that remains. A season that really
  // collapses (100, 80, 60, 40, 30) triggers nothing, because there the second lowest
  // is near the lowest; a newly released episode always triggers, because it is alone
  // down there. The loop repeats while it holds, capped at a quarter of the episodes:
  // above that there is no outlier point, there is another season.
  //
  // Nothing is hidden. The excluded one gets an amber stroke below the axis, in its
  // column, and a line in the footer with the number.
  for (;;) {
    int lo1 = -1, lo2 = -1, high = -1;
    for (i = 0; i < nEps; i++) {
      int v = series_audio_retention(i);
      if (v < 0 || outside[i]) continue;
      if (high < 0 || v > high) high = v;
      if (lo1 < 0 || v < lo1) { lo2 = lo1; lo1 = v; }
      else if (lo2 < 0 || v < lo2) lo2 = v;
    }
    if (lo2 < 0 || high < 0) break;
    if (nOutside * 4 >= n) break;
    if (lo2 - lo1 <= high - lo2) { floor_ = lo1; top = high; break; }
    for (i = 0; i < nEps; i++)
      if (!outside[i] && series_audio_retention(i) == lo1) { outside[i] = 1; nOutside++; break; }
  }
  if (nOutside * 4 >= n) { /* no reliable outlier: uses everything */
    floor_ = 1000; top = 1000;
    for (i = 0; i < nEps; i++) {
      int v = series_audio_retention(i);
      if (v < 0) continue;
      outside[i] = 0;
      if (v > top) top = v;
      if (v < floor_) floor_ = v;
    }
    nOutside = 0;
  }

  // THE AXIS SLACK IS PROPORTIONAL TO THE RANGE, and not a fixed step of 5 pp with
  // a minimum of 10 pp as it was. MEASURED in the breaking-bad S2 capture: the real
  // range of the season is 96.9%-100%, the 10 pp minimum inflated the axis to
  // 95%-105%, and the curve occupied 31% of the box's height — two thirds of the panel
  // were empty, and the drop that the panel exists to show became a nearly
  // straight scratch in the middle of a big rectangle. The same defect that the owner
  // pointed out in the miniature version ("the short bar floating in the void").
  //
  // The two slacks are DIFFERENT on purpose. On top almost none is needed:
  // the highest value is almost always E1 itself, pinned at 100%, so 1
  // pp is enough for the point not to touch the edge. Below more is needed, because
  // that is where the curve descends and where the eye looks for its end.
  //
  // The floor of the total interval stays at 5 pp (and not the old 10 pp): below
  // that a variation of tenths would become a mountain. Above it, the real range
  // rules. The two ends are written in the gutter at 22 px, so the viewer reads
  // the real amplitude and not just the shape.
  { int track = top - floor_, topReal = top;
    int slackT = track / 14, slackP = track / 8;
    if (slackT < 10) slackT = 10;
    if (slackP < 10) slackP = 10;
    top += slackT;
    floor_ -= slackP;
    // Rounds to a full 1 pp on both sides: the label prints `piso / 10` and
    // `topo / 10` as an integer, so an end that doesn't land on an exact tenth
    // would make the label lie through rounding.
    top = ((top + 9) / 10) * 10;
    floor_ = (floor_ / 10) * 10;
    if (floor_ < 0) floor_ = 0;
    if (top - floor_ < 50) top = floor_ + 50;
    // A BIG DROP GOES ON A FULL SCALE. The cut exists so that a season that
    // loses 3 points doesn't become a straight line — and only for that. When the real range
    // exceeds 20 pp, the drop is already visible from 0 to 100, and the cut starts to
    // AMPLIFY: 103% -> 65% occupied the whole height and read as a
    // plunge, when 69% of those who marked E1 reached E10 — normal for
    // any series. The owner saw this on the TV on 19/09 ("the total drop is small
    // but on the chart it looks much bigger"). With the axis at 0..100 the curve stays
    // in the top third and the proportion is the true one; the ends are still
    // written in the gutter.
    if (top - floor_ >= 200) { floor_ = 0; top = topReal > 1000 ? ((topReal + 99) / 100) * 100 : 1000; } }
  step = nEps > 1 ? gw / (float)(nEps - 1) : gw;

#define SA_RAD_Y(v) (py + gh - gh * (float)((v) - floor_) / (float)(top - floor_))


  for (i = 0; i < nEps; i++)
    if (series_audio_retention(i) < 0)
      columnEmpty(gx + step * (float)i, py - 8.0f, gh + 16.0f);

  if (floor_ < 1000 && top >= 1000) y100 = SA_RAD_Y(1000);

  // THIS PANEL'S SHAPE IS DIFFERENT FROM THE ARC'S, and the difference is the question.
  //
  // The arc asks "which episodes were good?" — the answer is about INDIVIDUAL
  // episodes, so there it is a line and two named points, and nothing
  // filled. Here the question is "how many people left?" — the answer is a
  // QUANTITY that accumulates, and the area between the curve and 100% IS that
  // quantity, drawn. That is why one panel is hollow and the other is filled: it is not
  // a style variation, it is the shape following what each one measures.
  //
  // COLOR: the category's reflex here is "retention -> blue", and it was blue. Besides
  // being anyone's first guess, blue over this codebase's cold background is
  // the combination that separates least. The rule that stayed: the NORMAL side is a
  // near-white veil, without alarm, because losing 3% of those who marked E1 is not
  // an emergency; the only thing with color is the EXCEPTION — the stretch ABOVE 100%,
  // in green, which is the rare case (E2 with more people than E1) and which without this
  // is a three-pixel bump that nobody sees.
  //
  // The green is the same green as the arc's "best episode", on purpose: in
  // both panels it means the same thing — this point is better than the
  // reference. Changing the shade would make two color languages on the same screen.
  // THE CURVE, in contiguous stretches — same treatment of holes as panel 1.
  { float ys[SA_EP_MAX];
    int m = 0, start = 0, endAnt = -1;
    for (i = 0; i <= nEps; i++) {
      int v = i < nEps ? series_audio_retention(i) : -1;
      int uses = (i < nEps && v >= 0 && !outside[i]);
      if (uses) {
        if (!m) start = i;
        ys[m++] = SA_RAD_Y(v);
        continue;
      }
      if (m >= 1) {
        if (endAnt >= 0)
          dotted(gx + step * (float)endAnt,
                     SA_RAD_Y(series_audio_retention(endAnt)),
                     gx + step * (float)start, ys[0],
                     5.0f, 0.92f, 0.93f, 0.96f, 0.30f);
        if (m >= 2) {
          float dx;
          int in = sample(step, ys, m, &dx);
          float x0 = gx + step * (float)start;
          if (y100 > 0.0f) {
            // WHO LEFT IS DRAWN AS A SHADOW, and not as a light veil.
            //
            // First I tried white at 10%. Over the earlier dark background it
            // worked; over the page's art it became a PALE STAIN with a straight
            // edge on top of the photo — the same glued-plate defect
            // the box had, now in light. Black is the opposite: it
            // SINKS the region instead of covering it, and the art stays visible
            // through it, only darker. And the semantics match — what is there
            // is the audience that faded out.
            band(x0, dx, in, y100,  1, 3.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.34f);
            // THE EXCEPTION stays in color, and is the only color in this box: green,
            // the same as "best episode" in the arc, because it means the same
            // thing in both — this point is above the reference.
            band(x0, dx, in, y100, -1, 3.0f, 0.0f, 0.18f, 0.68f, 0.42f, 0.32f);
          }
          dash(x0, dx, in, 5.0f, 0.92f, 0.93f, 0.96f, 1.0f);
        }
        endAnt = start + m - 1;
      }
      m = 0;
    } }

  // THE 100% LINE: the reference of where the season started.
  if (y100 > 0.0f) {
    dashed(gx, y100, gw, 0.90f, 0.91f, 0.94f, 0.34f);
    labelRef(gx + gw + SA_SLACK_ROT, y100, "100%");
  }
  { GfxRect base = { gx, py + gh, gw, 1.0f };
    gfx_color(base, 0.0f, 1.0f, 1.0f, 1.0f, 0.15f); }
  snprintf(txt, sizeof txt, "%d%%", floor_ / 10);
  labelAxis(gx - SA_SLACK_ROT, py + gh, txt);
  snprintf(txt, sizeof txt, "%d%%", top / 10);
  labelAxis(gx - SA_SLACK_ROT, py, txt);

  // The points, and those excluded from the scale as an amber stroke below the axis.
  for (i = 0; i < nEps; i++) {
    int v = series_audio_retention(i);
    float x = gx + step * (float)i;
    if (v < 0) continue;
    if (outside[i]) {
      // HANGS BELOW THE AXIS on purpose: it is the way of saying "this point
      // continues downward, beyond what the box shows" without drawing a false
      // value inside it. The footer says the number.
      GfxRect t2 = { x - 2.5f, py + gh + 5.0f, 5.0f, 24.0f };
      gfx_color(t2, radiusPx(5.0f, 24.0f, 2.5f), 0.92f, 0.68f, 0.22f, 0.90f);
      continue;
    }
    // Same rule as the arc: only the episode that the line cannot show, that
    // is, the one ISOLATED between two holes. The others are already on the curve.
    { int ant = (i > 0) ? series_audio_retention(i - 1) : -1;
      int pro = (i < nEps - 1) ? series_audio_retention(i + 1) : -1;
      int soAnt = (i == 0) || ant < 0 || outside[i - 1];
      int soPro = (i == nEps - 1) || pro < 0 || outside[i + 1];
      if (soAnt && soPro) point(x, SA_RAD_Y(v), 13.0f, 0.92f, 0.93f, 0.96f, 1.0f);
    }
  }

  // THE BIGGEST DROP between two consecutive episodes. It is a FACT of the measured series, and
  // is the only reading this panel does on behalf of the viewer.
  //
  // THE TEXT LEFT THE INSIDE OF THE CHART. It was drawn over the plot area
  // and hit the curve — visible in the capture. Inside the box only the
  // MARK stays (the amber point and the thread down to the axis); the sentence goes to the footer, together
  // with the panel's other sentence, where it is read at three meters instead of
  // being deciphered on top of a line.
  { int ant = -1;
    for (i = 0; i < nEps; i++) {
      int v = series_audio_retention(i);
      if (v < 0 || outside[i]) { ant = -1; continue; }
      if (ant >= 0) {
        int d = series_audio_retention(ant) - v;
        if (d > drop) { drop = d; dropI = i; }
      }
      ant = i;
    } }
  if (dropI > 0 && drop >= 10) {
    float x = gx + step * (float)dropI;
    float yy = SA_RAD_Y(series_audio_retention(dropI));
    GfxRect thread = { x - 1.0f, yy, 2.0f, py + gh - yy };
    gfx_color(thread, 0.0f, 0.92f, 0.68f, 0.22f, 0.40f);
    point(x, yy, 20.0f, 0.92f, 0.68f, 0.22f, 1.0f);
  }

  y += 10.0f + gh + 40.0f;
  // THE FOOTER IS THE ANSWER IN ONE SENTENCE, and then the absolute numbers. With the
  // axis cut the nearly flat curve doesn't "tell" anything from a distance; the sentence
  // does. And without the absolutes "93%" doesn't say whether it is three hundred thousand people or
  // thirty — the difference between data and noise.
  if (eps[0].has && nEps > 0) {
    char a[32], b[32];
    int ult = -1;
    for (i = nEps - 1; i >= 0; i--) if (eps[i].has && !outside[i]) { ult = i; break; }
    short_(a, sizeof a, eps[0].watchers);
    if (ult > 0) {
      snprintf(txt, sizeof txt, i18n("%d%% of those who tracked E%d reached E%d"),
               series_audio_retention(ult) / 10, eps[0].ep, eps[ult].ep);
      { TxtLine l = txt_line(TXT_BODY, txt, 236, 238, 244, 255);
        txt_draw(l, r.x, y);
        y += l.h + 6.0f; }
      short_(b, sizeof b, eps[ult].watchers);
      snprintf(txt, sizeof txt, i18n("%s people on E%d  ·  %s on E%d"),
               a, eps[0].ep, b, eps[ult].ep);
    } else {
      snprintf(txt, sizeof txt, i18n("%s people on E%d"), a, eps[0].ep);
    }
    { TxtLine l = txt_line(TXT_CAPTION, txt, 150, 153, 162, 255);
      txt_draw(l, r.x, y);
      y += l.h + 4.0f; }
  }
  if (dropI > 0 && drop >= 10) {
    snprintf(txt, sizeof txt, i18n("biggest drop: E%d → E%d, -%.1f pp"),
             eps[dropI - 1].ep, eps[dropI].ep, drop / 10.0);
    { TxtLine l = txt_line(TXT_CAPTION, txt, 246, 200, 120, 255);
      txt_draw(l, r.x, y);
      y += l.h + 4.0f; }
  }
  if (nOutside > 0) {
    int first = -1;
    for (i = 0; i < nEps; i++) if (outside[i]) { first = i; break; }
    if (nOutside == 1 && first >= 0)
      snprintf(txt, sizeof txt, i18n("E%d came in at %d%% — off the axis scale"),
               eps[first].ep, series_audio_retention(first) / 10);
    else
      snprintf(txt, sizeof txt, i18n("%d episodes fell off the axis scale"),
               nOutside);
    { TxtLine l = txt_line(TXT_CAPTION, txt, 150, 153, 162, 255);
      txt_draw(l, r.x, y);
      y += l.h; }
  }
#undef SA_RAD_Y
  return y - r.y;
}

// --- PANEL 3: EPISODE FINGERPRINT --------------------------------------------
//
// THE SHAPE CHANGED, and the reason is one of reading, not taste.
//
// It was four STACKED bands per episode, one column per episode. What
// you saw on the TV was a broken stacked bar chart: four blocks of
// color touching, with a legend underneath, thirteen times. Stacking invites summing,
// and the sum of rating + retention + plays/person + comments means
// nothing. Worse: since nothing separated the bands, the eye read the whole stack
// as ONE bar of fixed height, and the information (where the colored band
// ends inside its own slice) was the part it didn't read.
//
// Now there are FOUR INDEPENDENT ROWS, one per quantity, each with its
// name on the left and the chosen episode's value on the right. Reading
// HORIZONTALLY gives the evolution of that quantity over the season; reading VERTICALLY, in the
// highlighted column, gives the episode's signature — which is what "fingerprint"
// meant from the start. The legend underneath stopped existing
// because each row is its own label.
//
// What did NOT change: each bar is still the episode's position WITHIN THE
// SEASON on that axis (0 = the lowest, 1 = the highest), and not an absolute value.
// Four quantities with different units can't be compared any other way without
// lying about one of them. The right column is what brings the raw number, with
// its unit — and now it brings all FOUR, and no longer a 160-character
// sentence that nobody reads from afar.

enum { SA_RATING, SA_RET, SA_REWATCH, SA_CONV, SA_NAXES };

static const struct { float r, g, b; const char *name_str; } AXIS[SA_NAXES] = {
  { 0.88f, 0.89f, 0.93f, "Rating" },
  { 0.20f, 0.72f, 0.45f, "Retention" },
  { 0.92f, 0.68f, 0.22f, "Rewatch" },
  { 0.48f, 0.58f, 0.90f, "Talk" }
};

// Raw axis value for an episode; -1 when there is no data.
static int axisRaw(int i, int axis) {
  switch (axis) {
    case SA_RATING:  return eps[i].rating > 0 ? eps[i].rating : -1;
    case SA_RET:   return series_audio_retention(i);
    case SA_REWATCH: return series_audio_rewatch(i);
    case SA_CONV:  return eps[i].has ? eps[i].comments + eps[i].votes : -1;
  }
  return -1;
}

// The raw axis value WITH ITS UNIT, for the right column. This is where
// "rever" goes back to being "1,19 reproducoes por pessoa" instead of a bar without
// a unit.
static void axisText(char *dst, unsigned size, int i, int axis) {
  int v = axisRaw(i, axis);
  if (v < 0) { snprintf(dst, size, "—"); return; }
  switch (axis) {
    case SA_RATING:  snprintf(dst, size, "%.1f", v / 10.0); return;
    case SA_RET:   snprintf(dst, size, "%.1f%%", v / 10.0); return;
    case SA_REWATCH: snprintf(dst, size, "%.2f×", v / 100.0); return;
    default:       short_(dst, size, v); return;
  }
}

float series_audio_digital(GfxRect r) {
  float y = r.y + headerHeight(r, "Episode fingerprint",
                                  "Rating, retention, plays per person and comments+votes — all from Trakt, relative to the season");
  // LEFT gutter for the quantity's name and RIGHT gutter for the chosen
  // episode's raw value. Both widths are fixed because the rows have to
  // start and end aligned — and alignment is what makes four rows
  // read as a table and not as four loose charts.
  float cLab = 176.0f, cVal = 168.0f;
  float bx = r.x, bw = r.w;
  float gx = bx + cLab, gw = bw - cLab - cVal;
  float row = 46.0f, slack = 16.0f;
  float gh = SA_NAXES * row + (SA_NAXES - 1) * slack;
  float py = y + 22.0f;
  int mini[SA_NAXES], maxi[SA_NAXES];
  int i, e, n = 0;
  float larg, step;
  char txt[160];

  for (e = 0; e < SA_NAXES; e++) { mini[e] = 0x7fffffff; maxi[e] = -1; }
  for (i = 0; i < nEps; i++) {
    int some = 0;
    for (e = 0; e < SA_NAXES; e++) {
      int v = axisRaw(i, e);
      if (v < 0) continue;
      some = 1;
      if (v < mini[e]) mini[e] = v;
      if (v > maxi[e]) maxi[e] = v;
    }
    if (some) n++;
  }
  // The floor before everything. See the note on `cabecalho`.
  floor_v(r.y - 110.0f, (py - r.y) + gh + 350.0f, py, gh);
  header(r, "Episode fingerprint",
            "Rating, retention, plays per person and comments+votes — all from Trakt, relative to the season");
  if (n < 1 || gw < 260.0f) return empty(r, y);

  // BAR WIDTH: two thirds of the step, with a cap. The cap exists for the
  // SHORT season, where the step is huge — with three episodes it exceeds
  // 400 px and a proportional bar would become a slab.
  //
  // The cap went from 44 to 72 after looking at the three-episode capture: at
  // 44 px the three bars were lost in a 1350 px row, and the panel
  // read as three loose marks instead of a series. At 72 the 13-episode season
  // also gains (the bar goes to 68 and only touches the cap from 8
  // episodes on); the 24 one doesn't change, because there the step rules.
  step = gw / (float)nEps;
  larg  = step * 0.66f;
  if (larg > 72.0f) larg = 72.0f;


  // THE CHOSEN EPISODE'S COLUMN, behind everything. It is what ties the four
  // rows into a vertical reading — without it each row is a separate
  // chart and the word "fingerprint" in the title has nothing to refer to.
  //
  // This codebase's focus vocabulary is a FILLED LIGHT SURFACE with DARK
  // text, without an outline (layout.h, NV_COR_FOCO). The numeral pill, below,
  // is what fulfills that contract; this veil is only its trail going up through
  // the rows, and that is why it is light and faint, never a ring.
  if (inside(selected)) {
    float cx = gx + step * ((float)selected + 0.5f);
    // It goes until AFTER the numerals line, enclosing the episode's pill.
    // With the veil stopping above the bars, pill and column read as two separate
    // highlights on the same screen — and this codebase's focus is ONE object.
    GfxRect col = { cx - larg * 0.5f - 9.0f, py - 12.0f,
                    larg + 18.0f, gh + 12.0f + 14.0f + 44.0f };
    gfx_color(col, radiusPx(col.w, col.h, 16.0f), 1.0f, 1.0f, 1.0f, 0.05f);
  }

  for (e = 0; e < SA_NAXES; e++) {
    float yb = py + (row + slack) * (float)e + row;  // row base
    TxtLine l;
    // Row baseline: thin, it is what says "the bars grow from here".
    { GfxRect base = { gx, yb, gw, 1.0f };
      gfx_color(base, 0.0f, 1.0f, 1.0f, 1.0f, 0.09f); }
    for (i = 0; i < nEps; i++) {
      float cx = gx + step * ((float)i + 0.5f);
      int v = axisRaw(i, e);
      int sel = (i == selected);
      float t, h;
      GfxRect bar;
      if (v < 0) {
        // ABSENCE HAS ITS OWN SHAPE: a gray stroke lying on the base, which
        // is not a low bar. Before, it was an empty dark gutter the size of the
        // slice, and in the capture it read as "the app didn't draw", not as
        // "Trakt didn't publish".
        GfxRect nd = { cx - larg * 0.5f, yb - 3.0f, larg, 3.0f };
        gfx_color(nd, radiusPx(larg, 3.0f, 1.5f), 1.0f, 1.0f, 1.0f, 0.20f);
        continue;
      }
      t = (maxi[e] > mini[e]) ? (float)(v - mini[e]) / (float)(maxi[e] - mini[e])
                              : 1.0f;
      // Visible floor: an episode that is the LOWEST of the season is not "zero", and
      // a bar of null height would read as absent data — which now has its
      // own mark and can't be confused with this one.
      h = 11.0f + (row - 11.0f) * t;
      bar.x = cx - larg * 0.5f; bar.w = larg;
      bar.h = h; bar.y = yb - h;
      // The radius comes from radiusPx: 6 px of corner on EVERY bar, tall or short. With
      // the fixed `0.18` that was here the tall bar came out with an 8 px corner and the
      // short one with 1 — same row, two shapes.
      gfx_color(bar, radiusPx(larg, h, 6.0f), AXIS[e].r, AXIS[e].g, AXIS[e].b,
              sel ? 1.0f : 0.66f);
    }
    // Quantity name, in the left gutter, right-aligned against the bars.
    l = txt_line(TXT_CAPTION, i18n(AXIS[e].name_str), 190, 192, 200, 255);
    txt_draw(l, gx - 22.0f - l.w, yb - l.h);
    // Raw value of the chosen episode, in the right gutter. The color is the row's:
    // it is what ties the number to the bar without needing a legend.
    if (inside(selected)) {
      axisText(txt, sizeof txt, selected, e);
      { TxtLine v = txt_line(TXT_BODY, txt,
                               (int)(AXIS[e].r * 255.0f),
                               (int)(AXIS[e].g * 255.0f),
                               (int)(AXIS[e].b * 255.0f), 255);
        txt_draw(v, gx + gw + 22.0f, yb - v.h); }
    }
  }

  // THE EPISODE AXIS, and the chosen one's pill.
  { float yn = py + gh + 14.0f;
    for (i = 0; i < nEps; i++) {
      float cx = gx + step * ((float)i + 0.5f);
      int sel = (i == selected);
      TxtLine l;
      snprintf(txt, sizeof txt, "%d", eps[i].ep);
      l = txt_line(TXT_CAPTION, txt, sel ? 13 : 150, sel ? 13 : 153,
                    sel ? 13 : 162, 255);
      if (sel) {
        GfxRect pil = { cx - larg * 0.5f, yn, larg, l.h + 10.0f };
        gfx_color(pil, radiusPx(pil.w, pil.h, pil.h * 0.5f),
                0.94f, 0.94f, 0.96f, 1.0f);
      }
      txt_draw(l, cx - l.w * 0.5f, yn + 5.0f);
    }
    y = yn + 30.0f + 38.0f; }

  // WHO THE CHOSEN EPISODE IS, in one short line. Its four numbers are already
  // in the right gutter; what is missing here is the size of the audience, which is not
  // one of the four quantities and without which the others have no human scale.
  if (inside(selected)) {
    int s = selected;
    TxtLine l;
    if (eps[s].has) {
      char a[32];
      short_(a, sizeof a, eps[s].watchers);
      snprintf(txt, sizeof txt, i18n("E%d · %s people tracked it on Trakt"),
               eps[s].ep, a);
    } else {
      snprintf(txt, sizeof txt, i18n("E%d · no audience data"), eps[s].ep);
    }
    l = txt_line_cut(TXT_BODY, txt, 236, 238, 244, 255, bw);
    txt_draw(l, bx, y);
    y += l.h + 6.0f;
  }

  // THE SERIES' INDEX, stated for what it is. The mockup wanted this broken down by year
  // ("1st year 68%, 2nd 54%"); there is no source for anything per year, and no calculation
  // with what we have that gets there — so what stays is the number that exists, with the unit
  // it has.
  if (series_audio_rewatch_series() > 0) {
    char a[32], b[32];
    TxtLine l;
    short_(a, sizeof a, playsSeries);
    short_(b, sizeof b, watchersSeries);
    snprintf(txt, sizeof txt,
             i18n("Whole show: %s plays for %s people — %.1f per viewer, across every episode"),
             a, b, series_audio_rewatch_series() / 100.0);
    l = txt_line_cut(TXT_CAPTION, txt, 150, 153, 162, 255, bw);
    txt_draw(l, bx, y);
    y += l.h;
  }
  if (truncated) {
    TxtLine l = txt_line(TXT_CAPTION,
                           i18n("Season longer than the cap: the first 24 episodes"),
                           150, 153, 162, 255);
    txt_draw(l, bx, y + 6.0f);
    y += l.h + 6.0f;
  }
  return y - r.y;
}
