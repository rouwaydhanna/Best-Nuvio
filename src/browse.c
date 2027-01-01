// Browsing: see browse.h.
//
// Who does what: the drawing thread owns everything on screen. Three workers run the
// blocking requests of showcase.h (a page of a row, the details of a title, the list
// of services) and leave the answers in `job`; browse_update takes them from there.
#include "browse.h"
#include "app.h"
#include "eyes.h"
#include "showcase.h"
#include "discovery.h"
#include "schedule.h"
#include "catalog.h"
#include "ctxmenu.h"
#include "card_open.h"
#include "hero_art.h"
#include "art_stack.h"
#include "badges.h"
#include "imdb_ep.h"
#include "settings.h"
#include "live_color.h"
#include "lang.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "reveal.h"
#include "layout.h"
#include "pointer.h"
#include "page_trailer.h"
#include "available.h"
#include "card_label.h"
#include "missing_art.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define BR_ROWS        20
#define BR_ITEMS      120     // a row stops growing here
#define BR_FEW          4     // fewer titles than this are not a row
#define BR_AHEAD       10     // the next page is asked for this many cards before the end
// The cards follow Settings > Card size, as on Home; everything above them goes up
// by what they grow, and the logo takes what is left under the line of filters.
#define BR_CARD_H   (276.0f + settings_one_lift())
#define BR_CARD_W   (BR_CARD_H * (2.0f / 3.0f))
#define BR_STEP     (BR_CARD_W + NV_CARD_GAP)
#define BR_CARDS_Y  (1000.0f - BR_CARD_H)
#define BR_ROW_Y    (BR_CARDS_Y - 62.0f)   // the title of the row in focus. The cards' names are above, in the texts
#define BR_PITCH    (BR_CARD_H + 94.0f)
#define BR_LINE_Y   118.0f    // the line with the search and the filters
#define BR_CHIP_H    50.0f
#define BR_TEXT_Y   (BR_ROW_Y - 260.0f)
#define BR_LOGO_BASE (BR_TEXT_Y - 20.0f)
#define BR_LOGO_H   (BR_LOGO_BASE - 188.0f > 176.0f ? 176.0f : BR_LOGO_BASE - 188.0f)
#define BR_REST_MS    110     // the picture follows a focus that stopped
#define BR_WAIT_MS    650     // and the texts do not wait for it longer than this
#define BR_OLD_MS  (30u * 60u * 1000u)   // rows older than this are asked for again

// ---------------------------------------------------------------------------
// The rows
// ---------------------------------------------------------------------------
enum { R_WAITING, R_ASKED, R_READY, R_GONE };   // gone: it has nothing, it is not drawn
typedef struct {
  ShowcaseFeed ask;
  char  name[96];              // already in the language of the interface
  int   state, asking, end, page;
  ShowcaseItem *v;
  int   n, col;
  float scrollX, velX, nameA;
  float openA;                 // 1 = has its place on the page; a row with nothing to show closes
  float focusA[BR_ITEMS];
  RevealArt rev[BR_ITEMS];
  Uint32 cameAt;
} Row;
static Row rows[BR_ROWS];
static int nRows;

static int  kind, genre = -1;
static long service;
static unsigned gen;                     // of the choice the rows belong to
static Uint32 builtAt;
static int   builtDay;

enum { Z_LINE, Z_ROWS, Z_PICK };
static int   zone, row, chip;
static float rowPos, velRow, lineA = 1.0f, darkA;
static float hasA = 1.0f;                // 0 = nothing to show: the title of before is gone too
static RevealSweep sweep = { -1, 0, 0 };
static int   quit, asked, askedSearch;
static HomeItem askedItem;
static GfxRect rectFocus;
static Uint32 okSince, drawnEm;
static int   okDone;

// ---------------------------------------------------------------------------
// The workers
// ---------------------------------------------------------------------------
enum { J_ROW, J_DETAILS, J_SERVICES, J_GENRE };
enum { J_FREE, J_WANTED, J_RUNNING, J_DONE };
#define BR_JOBS 16
#define BR_WORKERS 3
typedef struct {
  int state, type, prio, at;             // at: the row, or the place in `detail`
  unsigned gen;
  ShowcaseFeed ask;
  ShowcaseItem item, *v;
  ShowcaseDetails d;
  int n;
} Job;
static Job job[BR_JOBS];
static int nWorkers;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  signal_ = PTHREAD_COND_INITIALIZER;

static void *worker(void *u) {
  (void)u;
  pthread_mutex_lock(&lock);
  for (;;) {
    int i, best = -1;
    for (i = 0; i < BR_JOBS; i++)
      if (job[i].state == J_WANTED && (best < 0 || job[i].prio < job[best].prio)) best = i;
    if (best < 0) { pthread_cond_wait(&signal_, &lock); continue; }
    { Job *j = &job[best];               // running: nobody else touches it
      j->state = J_RUNNING;
      pthread_mutex_unlock(&lock);
      j->v = NULL; j->n = 0;
      if (j->type == J_ROW || j->type == J_GENRE) j->n = showcase_feed(&j->ask, &j->v);
      else if (j->type == J_DETAILS) j->n = showcase_details(&j->item, &j->d);
      else                           j->n = showcase_services(&j->v);
      pthread_mutex_lock(&lock);
      j->state = J_DONE; }
  }
  return NULL;
}
// A free place for a job, with the lock held. The details of a title nobody is
// looking at any more give theirs up.
static Job *freeJob(int type) {
  int i;
  for (i = 0; i < BR_JOBS; i++) if (job[i].state == J_FREE) return &job[i];
  if (type == J_ROW)
    for (i = 0; i < BR_JOBS; i++)
      if (job[i].state == J_WANTED && job[i].type == J_DETAILS) { job[i].state = J_DONE; job[i].n = -1; }
  return NULL;
}
static void post(Job *j, int type, int prio, int at) {
  j->type = type; j->prio = prio; j->at = at; j->gen = gen;
  j->state = J_WANTED;
  while (nWorkers < BR_WORKERS) {
    pthread_t t;
    if (pthread_create(&t, NULL, worker, NULL)) break;
    pthread_detach(t);
    nWorkers++;
  }
  pthread_cond_signal(&signal_);
}

// ---------------------------------------------------------------------------
// The details of a title, kept for a while
// ---------------------------------------------------------------------------
enum { D_NONE, D_ASKED, D_HAS, D_NOT };
#define BR_DETAILS 96
static struct { int state; long tmdb; int shows; Uint32 used; ShowcaseDetails d; } detail[BR_DETAILS];

// The details of `v`, asked for if nobody did. `prio` 0 = the title in focus.
static int detailsOf(const ShowcaseItem *v, int prio, const ShowcaseDetails **d) {
  int i, shows = !strcmp(v->kind, "series"), old = -1;
  Job *j;
  *d = NULL;
  if (v->tmdb <= 0 || !showcase_has_key()) return D_NOT;
  for (i = 0; i < BR_DETAILS; i++) {
    if (detail[i].state == D_NONE || detail[i].tmdb != v->tmdb || detail[i].shows != shows) continue;
    if (!prio) detail[i].used = SDL_GetTicks();
    if (detail[i].state == D_HAS) *d = &detail[i].d;
    return detail[i].state;
  }
  for (i = 0; i < BR_DETAILS; i++) {     // a free place, or the one looked at longest ago
    if (detail[i].state == D_NONE) { old = i; break; }
    if (detail[i].state != D_ASKED && (old < 0 || detail[i].used < detail[old].used)) old = i;
  }
  if (old < 0) return D_ASKED;
  pthread_mutex_lock(&lock);
  if ((j = freeJob(J_DETAILS)) != NULL) {
    detail[old].state = D_ASKED;
    detail[old].tmdb = v->tmdb; detail[old].shows = shows;
    detail[old].used = SDL_GetTicks();
    j->item = *v;
    post(j, J_DETAILS, prio, old);
  }
  pthread_mutex_unlock(&lock);
  return D_ASKED;
}

// ---------------------------------------------------------------------------
// Which rows there are
// ---------------------------------------------------------------------------
static int dayNow(void) {
  time_t t = time(NULL);
  struct tm lt;
  return localtime_r(&t, &lt) ? lt.tm_year * 366 + lt.tm_yday : 0;
}
static void addRow(int feed, int arg, const char *name) {
  Row *r;
  if (nRows >= BR_ROWS) return;
  r = &rows[nRows++];
  memset(r, 0, sizeof *r);
  r->ask.feed = feed; r->ask.arg = arg;
  r->ask.kind = kind; r->ask.genre_name = genre; r->ask.service = service;
  r->page = 1;
  r->openA = 1.0f;
  snprintf(r->name, sizeof r->name, "%s", name);
}
// The themes take turns: every day opens on others.
static int themeAt;
static void addTheme(void) {
  int n = 0, tries;
  while (showcase_theme(n)) n++;
  for (tries = 0; n && tries < n; tries++) {
    int i = themeAt++ % n;
    if (!showcase_theme_fits(i, kind)) continue;
    addRow(FEED_THEME, i, i18n(showcase_theme(i)));
    return;
  }
}
static void build(void) {
  int i, k, plain = genre < 0 && !service;
  for (i = 0; i < nRows; i++) free(rows[i].v);
  nRows = 0;
  gen++;
  builtAt = SDL_GetTicks();
  builtDay = dayNow();
  if (!showcase_has_key()) {             // the catalogs of the person's own addons
    for (k = 1; k <= 2; k++)
      for (i = 0; i < desc_discover_n(k == 2 ? "series" : "movie") && nRows < BR_ROWS; i++) {
        DescCatalog c;
        if ((kind && kind != k) || !desc_discover_item(k == 2 ? "series" : "movie", i, &c)) continue;
        addRow(FEED_ADDON, i, c.name_str);
        rows[nRows - 1].ask.kind = k;
      }
  } else {
    themeAt = builtDay * 5;
    addRow(FEED_PICKS, 0, i18n("Top picks for you"));
    if (plain) {
      addRow(FEED_TODAY, 0, i18n("Top 10 today"));
      addRow(FEED_BECAUSE, 0, "");
      if (showcase_my_n() > 0) addRow(FEED_MINE, 0, i18n("Just in on your services"));
      addTheme();
      addRow(FEED_BECAUSE, 1, "");
      addRow(FEED_NEW, 0, i18n("New releases"));
      addTheme();
      addRow(FEED_GEMS, 0, i18n("Hidden gems"));
      addRow(FEED_BECAUSE, 2, "");
      addTheme();
      addRow(FEED_POPULAR, 0, i18n("Popular"));
      addTheme();
      addRow(FEED_TOP, 0, i18n("Top rated"));
      addTheme();
      addRow(FEED_SOON, 0, i18n("Coming soon"));
    } else {
      addRow(FEED_POPULAR, 0, i18n("Popular"));
      addRow(FEED_NEW, 0, i18n("New releases"));
      addTheme();
      addRow(FEED_GEMS, 0, i18n("Hidden gems"));
      addTheme();
      addRow(FEED_TOP, 0, i18n("Top rated"));
      addTheme();
      if (!service) addRow(FEED_SOON, 0, i18n("Coming soon"));
      addTheme();
    }
  }
  row = 0; rowPos = velRow = 0.0f;
}

static int shown(int r) { return rows[r].state != R_GONE; }
static int rowStep(int from, int dir) {
  int r;
  for (r = from + dir; r >= 0 && r < nRows; r += dir) if (shown(r)) return r;
  return -1;
}
// The place of a row among the ones that are drawn.
static float placeOf(int r) {            // once the rows that went away have closed
  int i, p = 0;
  for (i = 0; i < r; i++) p += shown(i);
  return (float)p;
}
static void leaveGone(void) {            // the focus never stays on a row that went away
  int r;
  if (row >= nRows || shown(row)) return;
  if ((r = rowStep(row, 1)) < 0) r = rowStep(row, -1);
  if (r >= 0) row = r;
}

static void askRow(int r, int prio) {
  Row *q = &rows[r];
  Job *j;
  if (q->asking || q->end || q->state == R_GONE) return;
  pthread_mutex_lock(&lock);
  if ((j = freeJob(J_ROW)) != NULL) {
    j->ask = q->ask;
    j->ask.page = q->page;
    post(j, J_ROW, prio, r);
    q->asking = 1;
    if (q->state == R_WAITING) q->state = R_ASKED;
  }
  pthread_mutex_unlock(&lock);
}

static void howItem(const ShowcaseItem *v, CatItem *c) {   // enough for badges, art and logo
  memset(c, 0, sizeof *c);
  snprintf(c->imdb, sizeof c->imdb, "%s", v->imdb[0] ? v->imdb : v->id);
  c->tmdb = v->tmdb;
  snprintf(c->kind, sizeof c->kind, "%s", v->kind);
  snprintf(c->title_text, sizeof c->title_text, "%s", v->title_text);
  snprintf(c->meta, sizeof c->meta, "%s", v->year);
  snprintf(c->poster, sizeof c->poster, "%s", v->poster);
  snprintf(c->backdrop, sizeof c->backdrop, "%s", v->bg);
  if (v->tmdb > 0) snprintf(c->backdropTmdb, sizeof c->backdropTmdb, "%s", v->bg);
  if (!strncmp(c->imdb, "tt", 2))
    snprintf(c->logo, sizeof c->logo, "https://images.metahub.space/logo/medium/%.15s/img", c->imdb);
}
static int same(const ShowcaseItem *a, const ShowcaseItem *b) {
  if (a->tmdb > 0 && b->tmdb > 0) return a->tmdb == b->tmdb && !strcmp(a->kind, b->kind);
  return !strcmp(a->id, b->id);
}
// A title is on the page once: the first row that brings it keeps it. The day's ten
// are a list of their own, whole.
static int wanted(int r, const ShowcaseItem *v) {
  static CatItem ci;
  int i, k;
  for (i = 0; i < rows[r].n; i++) if (same(&rows[r].v[i], v)) return 0;
  if (rows[r].ask.feed == FEED_TODAY || rows[r].ask.feed == FEED_ADDON) return 1;
  if (!v->bg[0]) return 0;
  for (k = 0; k < nRows; k++) {
    if (k == r || rows[k].ask.feed == FEED_TODAY) continue;
    for (i = 0; i < rows[k].n; i++) if (same(&rows[k].v[i], v)) return 0;
  }
  howItem(v, &ci);
  return !cat_item_watched(&ci);
}
static void takeRow(int r, ShowcaseItem *v, int n, Uint32 now) {
  Row *q = &rows[r];
  // Narrowed down to a few titles, "Popular" still shows them.
  int i, few = q->ask.feed == FEED_ADDON || q->ask.feed == FEED_POPULAR ? 1 : BR_FEW;
  q->asking = 0;
  if (n > 0 && !q->v) q->v = calloc(BR_ITEMS, sizeof *q->v);
  for (i = 0; q->v && i < n && q->n < BR_ITEMS; i++) if (wanted(r, &v[i])) q->v[q->n++] = v[i];
  q->page++;
  // Themes and lists go on; the personal ones and the day's ten are one page.
  if (n <= 0 || q->n >= BR_ITEMS || q->page > 12 || q->ask.feed <= FEED_TODAY || q->ask.feed == FEED_ADDON) q->end = 1;
  if (q->state == R_READY) return;
  if (q->n < BR_FEW && !q->end) { askRow(r, 1); return; }    // mostly seen already: more
  if (q->n < few) {
    // Below the focus it closes in front of the person; above, nobody sees it go.
    q->state = R_GONE;
    if (r < row) { rowPos -= q->openA; q->openA = 0.0f; }
    if (row == r) leaveGone();
    return;
  }
  if (q->ask.feed == FEED_BECAUSE)
    snprintf(q->name, sizeof q->name, i18n("Because you watched %s"), q->v[0].because);
  q->state = R_READY;
  q->cameAt = now;
}

// ---------------------------------------------------------------------------
// The choices: genre, service, country
// ---------------------------------------------------------------------------
enum { P_GENRE, P_SERVICE, P_COUNTRY };
enum { T_ANY, T_GENRE, T_MINE, T_SERVICE, T_REGION, T_COUNTRY };
typedef struct { int type, value; long id; char name[64], logo[300]; } Tile;
#define BR_TILES 40
#define BR_TILE_COLS 5
static Tile  tile[BR_TILES];
static int   nTile, tileAt, pick;
static float pickA, tileA[BR_TILES];
static ShowcaseItem *serv;
static int   nServ, servState;           // 0 never asked, 1 asked, 2 here

static void addTile(int type, int value, long id, const char *name, const char *logo) {
  Tile *t;
  if (nTile >= BR_TILES) return;
  t = &tile[nTile++];
  t->type = type; t->value = value; t->id = id;
  snprintf(t->name, sizeof t->name, "%s", name);
  snprintf(t->logo, sizeof t->logo, "%s", logo);
}
static int chosen(const Tile *t) {
  switch (t->type) {
    case T_ANY:     return pick == P_GENRE ? genre < 0 : !service;
    case T_GENRE:   return genre == t->value;
    case T_MINE: case T_SERVICE: return service == t->id;
    case T_COUNTRY: return showcase_region_index() == t->value;
    default:        return 0;
  }
}
static void buildTiles(void) {
  const char *s;
  int i;
  nTile = 0;
  if (pick == P_GENRE) {
    addTile(T_ANY, 0, 0, i18n("Any genre"), "");
    for (i = 0; (s = showcase_genre(i)) != NULL; i++)
      if (kind != 2 || showcase_genre_shows(i) || !showcase_has_key()) addTile(T_GENRE, i, 0, i18n(s), "");
  } else if (pick == P_SERVICE) {
    addTile(T_ANY, 0, 0, i18n("Any service"), "");
    addTile(T_MINE, 0, WALL_MY_SERVICES, i18n("My services"), "");
    for (i = 0; i < nServ; i++) addTile(T_SERVICE, i, serv[i].tmdb, serv[i].title_text, serv[i].poster);
    i = showcase_region_index();
    { char t[64];
      snprintf(t, sizeof t, i18n("Country: %s"), i >= 0 ? i18n(showcase_region_name(i)) : "?");
      addTile(T_REGION, 0, 0, t, ""); }
  } else
    for (i = 0; (s = showcase_region_name(i)) != NULL; i++) addTile(T_COUNTRY, i, 0, i18n(s), "");
  if (tileAt >= nTile) tileAt = nTile - 1;
  if (tileAt < 0) tileAt = 0;
}
static void genrePictures(void);
static void openPick(int p) {
  int i;
  pick = p; zone = Z_PICK;
  tileAt = 0;
  if (p == P_SERVICE && !servState) {
    Job *j;
    pthread_mutex_lock(&lock);
    if ((j = freeJob(J_ROW)) != NULL) { post(j, J_SERVICES, 0, 0); servState = 1; }
    pthread_mutex_unlock(&lock);
  }
  if (p == P_GENRE) genrePictures();
  buildTiles();
  for (i = 0; i < nTile; i++) if (chosen(&tile[i])) { tileAt = i; break; }
  memset(tileA, 0, sizeof tileA);
}
// A PICTURE FOR EACH GENRE (2.26), from a title of it: one Find already has on its rows,
// and only for a genre none of them is of, one that is asked for. It stays for as long as
// the app is open, and no title stands for two genres.
#define BR_GENRES 32
static struct { char url[300]; int asked; RevealArt rev; } genrePic[BR_GENRES];
static int genreTaken(const char *bg) {
  const char *name = strrchr(bg, '/'), *u;       // the same picture in any size
  for (int i = 0; name && i < BR_GENRES; i++)
    if ((u = strrchr(genrePic[i].url, '/')) != NULL && !strcmp(u, name)) return 1;
  return 0;
}
static int genreHas(int g, const ShowcaseItem *v) {
  return v->genres ? (v->genres >> g) & 1u : showcase_genre_of(g, v->genre_name);
}
// The title that is of the fewest other genres speaks best for this one.
static void genreTake(int g, const ShowcaseItem *v, int n, int *best, const char **bg) {
  for (int i = 0; i < n; i++) {
    int many = v[i].genres ? __builtin_popcount(v[i].genres) : 4;
    if (!v[i].bg[0] || many >= *best || !genreHas(g, &v[i]) || genreTaken(v[i].bg)) continue;
    *best = many; *bg = v[i].bg;
  }
}
static void genreSet(int g, const char *bg) {
  const char *big = bg ? strstr(bg, "/t/p/w1280/") : NULL;      // a small tile, a small file
  if (big) snprintf(genrePic[g].url, sizeof genrePic[g].url, "%.*s/t/p/w780/%s", (int)(big - bg), bg, big + 11);
  else if (bg) snprintf(genrePic[g].url, sizeof genrePic[g].url, "%s", bg);
}
static void genrePictures(void) {        // as the panel opens
  int count[BR_GENRES] = { 0 }, done[BR_GENRES] = { 0 }, g, i, r, k;
  for (g = 0; g < BR_GENRES && showcase_genre(g); g++)
    for (r = 0; r < nRows; r++)
      for (i = 0; i < rows[r].n; i++) count[g] += genreHas(g, &rows[r].v[i]);
  for (k = 0; k < BR_GENRES; k++) {      // the ones with the least to pick from first
    int best = 99;
    const char *bg = NULL;
    for (g = 0, i = -1; g < BR_GENRES && showcase_genre(g); g++)
      if (!done[g] && (i < 0 || count[g] < count[i])) i = g;
    if (i < 0) break;
    done[i] = 1;
    if (genrePic[i].url[0]) continue;
    for (r = 0; r < nRows; r++) genreTake(i, rows[r].v, rows[r].n, &best, &bg);
    genreSet(i, bg);
  }
}
static void genreAsk(void) {             // every frame while the panel is open
  if (!showcase_has_key()) return;
  for (int g = 0; g < BR_GENRES && showcase_genre(g); g++) {
    Job *j;
    if (genrePic[g].url[0] || genrePic[g].asked) continue;
    pthread_mutex_lock(&lock);
    if ((j = freeJob(J_GENRE)) != NULL) {
      memset(&j->ask, 0, sizeof j->ask);
      j->ask.feed = FEED_POPULAR; j->ask.kind = 1; j->ask.genre_name = g; j->ask.page = 1; j->ask.plain = 1;
      post(j, J_GENRE, 1, g);
      genrePic[g].asked = 1;
    }
    pthread_mutex_unlock(&lock);
    if (!j) return;
  }
}
static int mineNew;                      // the person's services changed: "Just in" is another row
static void narrow(int k, int g, long s);
static void closePick(void) {
  zone = Z_LINE; okSince = 0;
  if (mineNew) { narrow(kind, genre, service); pickA = 0.0f; }
}

// The page of the new choice comes under a photograph of the one that was there.
static void narrow(int k, int g, long s) {
  page_trailer_close();
  if (drawnEm && SDL_GetTicks() - drawnEm < 100u) app_snap_area(0, 0, NV_SCREEN_W, NV_SCREEN_H);
  kind = k; genre = g; service = s;
  mineNew = 0;
  build();
}
static void choose(int i) {
  Tile t;
  if (i < 0 || i >= nTile) return;
  t = tile[i];
  if (t.type == T_REGION) { openPick(P_COUNTRY); return; }
  if (t.type == T_COUNTRY) {
    if (showcase_region_index() != t.value) {
      showcase_region_choose(t.value);
      service = 0; nServ = 0; servState = 0;
      memset(detail, 0, sizeof detail);  // where each title streams is another list there
      gen++;
      build();
    }
    openPick(P_SERVICE);
    return;
  }
  if (t.type == T_MINE && !showcase_my_n()) return;    // its line below says how
  { int g = pick == P_GENRE ? (t.type == T_ANY ? -1 : t.value) : genre;
    long s = pick == P_GENRE ? service : t.type == T_ANY ? 0 : t.id;
    if (g != genre || s != service) { narrow(kind, g, s); pickA = 0.0f; }
    closePick(); }
}

// ---------------------------------------------------------------------------
// The line at the top
// ---------------------------------------------------------------------------
enum { C_SEARCH, C_VOICE, C_ALL, C_MOVIES, C_SHOWS, C_GENRE, C_SERVICE, N_CHIPS };
static float chipA[N_CHIPS];

static int chipShown(int c) { return c != C_SERVICE || showcase_has_key(); }
static int chipOn(int c) {
  switch (c) {
    case C_ALL:     return kind == 0;
    case C_MOVIES:  return kind == 1;
    case C_SHOWS:   return kind == 2;
    case C_GENRE:   return genre >= 0;
    case C_SERVICE: return service != 0;
    default:        return 0;
  }
}
static const char *chipName(int c) {
  int i;
  switch (c) {
    case C_SEARCH: return i18n("Search");
    case C_ALL:    return i18n("Everything");
    case C_MOVIES: return i18n("Movies");
    case C_SHOWS:  return i18n("TV Shows");
    case C_GENRE:  return i18n(genre >= 0 ? showcase_genre(genre) : "Genre");
    case C_SERVICE:
      if (service == WALL_MY_SERVICES) return i18n("My services");
      for (i = 0; i < nServ; i++) if (service && serv[i].tmdb == service) return serv[i].title_text;
      return i18n("Streaming on");
    default: return "";
  }
}
static const char *chipIcon(int c) {
  return c == C_SEARCH ? "nav_search" : c == C_VOICE ? "aj_mic" : NULL;
}
static int chipMenu(int c) { return c == C_GENRE || c == C_SERVICE; }   // opens a list
static float chipW(int c) {
  float w = 44.0f;
  const char *s = chipName(c);
  if (s[0]) w += txt_line(TXT_COND_CALLOUT, s, 255, 255, 255, 255).w;
  if (chipIcon(c)) w += s[0] ? 36.0f : 10.0f;
  if (chipMenu(c)) w += 30.0f;
  return w;
}
static float chipX(int c) {
  float x = settings_content_x();
  int i;
  for (i = 0; i < c; i++)
    if (chipShown(i)) x += chipW(i) + (i == C_VOICE || i == C_SHOWS ? 40.0f : 12.0f);
  return x;
}
static int chipStep(int c, int d) {
  for (c += d; c >= 0 && c < N_CHIPS; c += d) if (chipShown(c)) return c;
  return -1;
}
static void press(int c) {
  if (c == C_SEARCH || c == C_VOICE) askedSearch = c == C_VOICE ? 2 : 1;
  else if (c == C_GENRE) openPick(P_GENRE);
  else if (c == C_SERVICE) openPick(P_SERVICE);
  else if (kind != c - C_ALL) {
    int k = c - C_ALL;
    narrow(k, k == 2 && genre >= 0 && showcase_has_key() && !showcase_genre_shows(genre) ? -1 : genre, service);
  }
}

// ---------------------------------------------------------------------------
// In and out
// ---------------------------------------------------------------------------
void browse_start(void) {
  int r, any = 0;
  quit = asked = askedSearch = 0;
  okSince = 0; okDone = 0;
  zone = Z_LINE; chip = C_SEARCH;
  pickA = 0.0f;
  memset(chipA, 0, sizeof chipA);
  for (r = 0; r < nRows; r++) any += shown(r);
  if (!any || SDL_GetTicks() - builtAt > BR_OLD_MS || builtDay != dayNow()) { build(); return; }
  // The same rows as before, from the top.
  row = shown(0) ? 0 : rowStep(0, 1);
  rowPos = velRow = 0.0f;
  for (r = 0; r < nRows; r++) {
    rows[r].col = 0; rows[r].scrollX = rows[r].velX = 0.0f;
    memset(rows[r].focusA, 0, sizeof rows[r].focusA);
  }
}
int browse_wants_quit(void) { int v = quit; quit = 0; return v; }
int browse_asked_search(void) { int v = askedSearch; askedSearch = 0; return v; }
int browse_asked_open(HomeItem *out) {
  if (!asked) return 0;
  asked = 0;
  if (out) *out = askedItem;
  return 1;
}

static const ShowcaseItem *focused(void) {
  const Row *q = row < nRows ? &rows[row] : NULL;
  return q && q->state == R_READY && q->col < q->n ? &q->v[q->col] : NULL;
}
static void open_(int menu) {
  const ShowcaseItem *v = focused();
  const CatItem *c;
  int idx = v ? showcase_item_index(v) : -1;
  if (!(c = cat_item(idx))) return;
  if (menu) { card_open_from(rectFocus, v->poster, 18.0f / BR_CARD_H * BR_CARD_W); ctx_open(idx); return; }
  page_trailer_close();                  // the title page fades in from the picture
  memset(&askedItem, 0, sizeof askedItem);
  askedItem.idx_ = idx;
  askedItem.rect = rectFocus;
  askedItem.art_img = c->backdrop[0] ? c->backdrop : c->poster;
  askedItem.title_text = c->title_text;
  askedItem.genre_name = c->genre_name;
  askedItem.meta = c->meta;
  asked = 1;
}

static void goBack(void) {
  int top = rowStep(-1, 1);
  if (zone == Z_PICK) {
    if (pick == P_COUNTRY) { openPick(P_SERVICE); tileAt = nTile - 1; }
    else closePick();
  } else if (zone == Z_ROWS && top >= 0 && (row != top || rows[row].col)) {
    if (row == top) rows[row].col = 0;
    row = top;
  } else if (kind || genre >= 0 || service) {      // out of what was chosen
    narrow(0, -1, 0);
    zone = Z_LINE;
  } else quit = 1;
}

static void pickHeld(void) {             // held on a service: it is one of the person's own
  long id;
  if (tileAt >= nTile || tile[tileAt].type != T_SERVICE) { okDone = 0; return; }
  id = tile[tileAt].id;
  showcase_my_toggle(id);
  mineNew = 1;
  if (service == WALL_MY_SERVICES && !showcase_my_n()) service = 0;
}

void browse_event(const SDL_Event *e) {
  SDL_Keycode k = e->key.keysym.sym;
  int ok = k == SDLK_RETURN || k == SDLK_KP_ENTER, n;
  if (e->type == SDL_QUIT) { quit = 1; return; }
  if (page_trailer_event(e)) return;
  if (ok) {                              // acts on release: held, it does something else
    if (e->type == SDL_KEYDOWN) {
      if (!e->key.repeat && !okSince) { okSince = SDL_GetTicks(); if (!okSince) okSince = 1; okDone = 0; }
    } else if (e->type == SDL_KEYUP && okSince) {
      int done = okDone;
      okSince = 0; okDone = 0;
      if (done) return;
      if (zone == Z_ROWS) open_(0);
      else if (zone == Z_PICK) choose(tileAt);
      else press(chip);
    }
    return;
  }
  if (e->type != SDL_KEYDOWN) return;
  okSince = 0; okDone = 0;
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) { goBack(); return; }
  switch (zone) {
    case Z_PICK:
      if (k == SDLK_LEFT && tileAt % BR_TILE_COLS) tileAt--;
      else if (k == SDLK_RIGHT && tileAt % BR_TILE_COLS < BR_TILE_COLS - 1 && tileAt + 1 < nTile) tileAt++;
      else if (k == SDLK_UP && tileAt >= BR_TILE_COLS) tileAt -= BR_TILE_COLS;
      else if (k == SDLK_DOWN) {
        if (tileAt + BR_TILE_COLS < nTile) tileAt += BR_TILE_COLS;
        else if (tileAt / BR_TILE_COLS < (nTile - 1) / BR_TILE_COLS) tileAt = nTile - 1;
      }
      break;
    case Z_LINE:
      if (k == SDLK_UP) quit = 1;        // the top bar
      else if (k == SDLK_LEFT)  { if ((n = chipStep(chip, -1)) >= 0) chip = n; }
      else if (k == SDLK_RIGHT) { if ((n = chipStep(chip, 1)) >= 0) chip = n; }
      else if (k == SDLK_DOWN && row < nRows && shown(row)) zone = Z_ROWS;
      break;
    default: {
      Row *q = &rows[row];
      if (k == SDLK_LEFT)       { if (q->col > 0) q->col--; }
      else if (k == SDLK_RIGHT) { if (q->col + 1 < q->n) q->col++; }
      else if (k == SDLK_DOWN)  { if ((n = rowStep(row, 1)) >= 0) row = n; }
      else if (k == SDLK_UP)    { if ((n = rowStep(row, -1)) >= 0) row = n; else zone = Z_LINE; }
      break; }
  }
}

// ---------------------------------------------------------------------------
// The title in focus: its picture and its texts
// ---------------------------------------------------------------------------
enum { CP_LOGO, CP_WHY, CP_FACTS, CP_SIN, CP_MORE, CP_N };
#define BR_COPY_MS   200.0f
#define BR_COPY_WAIT 12         // frames the old text waits for the new one
typedef struct {
  char logo[512], name[128], why[180], facts[220], age[12], sin[480], cast[200];
  char service[SHOWCASE_SERVICES][160];
  int  nService, rating;
  float y[CP_N];
  unsigned long says[CP_N];     // content and place: equal = nothing to change
  float a, logoA;
  int  waited;
} Copy;
static Copy copyL[3];           // 0 = the newest
static int  nCopyL;
static struct { int has; ShowcaseItem v; int feed, row, place; char art[512]; } stage;
static Uint32 restSince;
static int   restRow = -1, restCol = -1;
static unsigned restGen;

static unsigned long hashOf(unsigned long h, const char *s) {
  for (; *s; s++) { h ^= (unsigned char)*s; h *= 1099511628211UL; }
  return (h ^ 0xff) * 1099511628211UL;
}

// Why the title is here, in the accent color. What the title says of itself when the
// row already says everything.
static void whyOf(const ShowcaseDetails *d, char *dst, size_t size) {
  char when[64];
  dst[0] = 0;
  if (stage.feed == FEED_PICKS && stage.v.because[0])
    snprintf(dst, size, i18n("Because you watched %s"), stage.v.because);
  else if (stage.feed == FEED_TODAY)
    snprintf(dst, size, i18n("Number %d today"), stage.place + 1);
  else if (stage.feed == FEED_MINE && d && d->nServices)
    snprintf(dst, size, i18n("New on %s"), d->service[0]);
  else if (stage.feed == FEED_SOON && stage.v.date[0]) {
    schedule_when(stage.v.date, when, sizeof when);
    if (when[0]) snprintf(dst, size, i18n("Out %s"), when);
  }
  if (!dst[0] && d && d->tagline[0]) snprintf(dst, size, "%s", d->tagline);
}

static void copyOf(Copy *c) {
  static CatItem ci;
  const ShowcaseItem *v = &stage.v;
  const ShowcaseDetails *d = NULL;
  const char *u;
  size_t k = 0;
  float y = BR_TEXT_Y;
  int i;
  memset(c, 0, sizeof *c);
  detailsOf(v, 0, &d);
  howItem(v, &ci);
  u = hero_art_logo_session_observe(&ci);
  if (u && !tex_failed(u)) snprintf(c->logo, sizeof c->logo, "%s", u);
  snprintf(c->name, sizeof c->name, "%s", v->title_text);
  whyOf(d, c->why, sizeof c->why);
#define BR_ADD(...) do { char s_[120]; snprintf(s_, sizeof s_, __VA_ARGS__); \
    if (s_[0] && k < sizeof c->facts) \
      k += (size_t)snprintf(c->facts + k, sizeof c->facts - k, "%s%s", k ? "  \xc2\xb7  " : "", s_); } while (0)
  BR_ADD("%s", i18n(!strcmp(v->kind, "series") ? "TV Show" : "Movie"));
  BR_ADD("%s", v->year);
  if (d && d->seasons > 0) BR_ADD(i18n(d->seasons == 1 ? "%d season" : "%d seasons"), d->seasons);
  if (d && d->minutes >= 60 && d->minutes % 60) BR_ADD("%dh %dmin", d->minutes / 60, d->minutes % 60);
  else if (d && d->minutes >= 60) BR_ADD("%dh", d->minutes / 60);
  else if (d && d->minutes > 0) BR_ADD("%d min", d->minutes);
  BR_ADD("%s", d && d->genres[0] ? d->genres : v->genre_name);
  c->rating = badge_imdb_visible() && !strncmp(ci.imdb, "tt", 2) ? imdb_ep_rating_item(&ci) : 0;
  if (c->rating <= 0 && v->tmdb <= 0) c->rating = v->rating;            // the addon's is IMDb's
  if (c->rating <= 0 && v->tmdb > 0 && v->rating > 0) BR_ADD("TMDB %.1f", v->rating / 10.0);
#undef BR_ADD
  if (d) {
    snprintf(c->age, sizeof c->age, "%s", d->age);
    if (d->cast[0]) snprintf(c->cast, sizeof c->cast, i18n("With %s"), d->cast);
    for (i = 0; i < d->nServices; i++)
      if (d->logo[i][0]) snprintf(c->service[c->nService++], sizeof c->service[0], "%s", d->logo[i]);
  }
  snprintf(c->sin, sizeof c->sin, "%s", v->synopsis);

  c->y[CP_LOGO] = BR_LOGO_BASE;
  c->y[CP_WHY] = y;   if (c->why[0]) y += 42.0f;
  c->y[CP_FACTS] = y; y += 46.0f;
  c->y[CP_SIN] = y;
  if (c->sin[0]) y += txt_block(TXT_COND_HERO_SIN, c->sin, 236, 237, 241, -1, 0, NV_ONE_SIN_W, NV_ONE_LD_SIN, 0.0f, 3) + 12.0f;
  c->y[CP_MORE] = y;
  { const unsigned long s0 = 1469598103934665603UL;
    char num[64];
    c->says[CP_LOGO] = hashOf(hashOf(s0, c->logo), c->logo[0] ? "" : c->name);
    c->says[CP_WHY] = hashOf(s0, c->why);
    snprintf(num, sizeof num, "%d %d", (int)c->y[CP_FACTS], c->rating);
    c->says[CP_FACTS] = hashOf(hashOf(hashOf(s0, c->facts), c->age), num);
    snprintf(num, sizeof num, "%d", (int)c->y[CP_SIN]);
    c->says[CP_SIN] = hashOf(hashOf(s0, c->sin), num);
    snprintf(num, sizeof num, "%d", (int)c->y[CP_MORE]);
    c->says[CP_MORE] = hashOf(hashOf(s0, c->cast), num);
    for (i = 0; i < c->nService; i++) c->says[CP_MORE] = hashOf(c->says[CP_MORE], c->service[i]); }
}

static void copyPart(Copy *c, int part, float a) {
  const float x = settings_content_x();
  float y = c->y[part];
  TxtLine l;
  if (part == CP_LOGO) {
    GLuint t = c->logo[0] ? tex_get_larg_any(c->logo, NV_ONE_LOGO_W) : 0;
    if (t) {
      float ap = tex_aspect(c->logo), h, w;
      if (ap <= 0.0f) ap = 4.0f;
      h = BR_LOGO_H; w = h * ap;
      if (w > NV_ONE_LOGO_W) { w = NV_ONE_LOGO_W; h = w / ap; }
      gfx_tex_aspect_current = 0.0f;
      gfx_rect((GfxRect){ x, y - h, w, h }, t, tex_brand_dark(c->logo) ? GFX_BRAND : GFX_TEXT,
               0, 0, 0, 0.0f, 1, 1, 1, a * anim_smooth(c->logoA));
    } else if (!c->logo[0] || tex_failed(c->logo)) {
      l = txt_line(TXT_COND_TITLE1, c->name[0] ? c->name : " ", 255, 255, 255, 255);
      if (l.w <= 1000.0f) txt_draw_alpha(l, x, y - (float)l.h, a);
      else {
        float h = txt_block(TXT_COND_TITLE2, c->name, 255, 255, 255, -1, 0, 1000.0f, 64, 0.0f, 2);
        txt_block(TXT_COND_TITLE2, c->name, 255, 255, 255, x, y - h, 1000.0f, 64, a, 2);
      }
    }
  } else if (part == CP_WHY && c->why[0]) {
    int ir, ig, ib;                      // one white raster, colored when drawn (home.c)
    l = txt_line_cut(TXT_COND_CALLOUT, c->why, 255, 255, 255, 255, NV_ONE_SIN_W + 60.0f);
    settings_accent_text(&ir, &ig, &ib);
    if (l.tex)
      gfx_rect((GfxRect){ (float)(int)(x + 0.5f), (float)(int)(y + 0.5f), (float)l.w, (float)l.h },
               l.tex, GFX_BRAND, 0, 0, 0, 0.0f, ir / 255.0f, ig / 255.0f, ib / 255.0f, a);
  } else if (part == CP_FACTS) {
    float cx = x, by, room = NV_ONE_SIN_W + 160.0f;
    if (c->age[0]) room -= badge_width(c->age) + 14.0f;
    if (c->rating > 0) room -= badge_imdb_width(c->rating) + 14.0f;
    l = txt_line_cut(TXT_COND_HERO_META, c->facts, 205, 207, 212, 255, room);
    txt_draw_alpha(l, x, y, a);
    cx += l.w + 22.0f;
    by = y + ((l.h > 0 ? l.h : 28.0f) - BADGE_H) * 0.5f;
    if (c->age[0]) cx += badge_draw(cx, by, c->age, BADGE_NEUTRAL, a) + 14.0f;
    if (c->rating > 0) badge_imdb(cx, by, c->rating, 0, a);
  } else if (part == CP_SIN && c->sin[0])
    txt_block(TXT_COND_HERO_SIN, c->sin, 236, 237, 241, x, y, NV_ONE_SIN_W, NV_ONE_LD_SIN, a, 3);
  else if (part == CP_MORE) {
    float cx = x;
    for (int i = 0; i < c->nService; i++) {
      GLuint t = tex_get_larg(c->service[i], 60.0f);
      if (t) gfx_rect((GfxRect){ cx, y - 2.0f, 34.0f, 34.0f }, t, GFX_ART, 0, 0, 0, 0.22f, 1, 1, 1, a);
      cx += 44.0f;
    }
    if (c->nService) cx += 8.0f;
    if (c->cast[0]) {
      l = txt_line_cut(TXT_COND_HERO_META, c->cast, 178, 181, 189, 255, NV_ONE_SIN_W - (cx - x));
      txt_draw_alpha(l, cx, y, a);
    }
  }
}

// The picture goes with the cards from the press on; the texts follow once the focus
// rests, and step aside meanwhile.
static ArtStack behind;
static char behindPath[512];
static float sayA = 1.0f;

static void artOf(const ShowcaseItem *v, char *dst, size_t size) {
  static CatItem ci;
  const char *u;
  howItem(v, &ci);
  u = hero_art_url_highlight(&ci, settings_hero_source(), settings_hero_art_different());
  snprintf(dst, size, "%s", u ? u : "");
}
static void artStep(float dt, Uint32 now) {
  static char kept[6][512];
  static unsigned seen;
  const char *path[6];
  const ShowcaseItem *v = focused();
  int n = 0, i, d = behind.dx < 0 ? -1 : 1;
  if (!v) return;                        // still coming: what was there stays
  // Another choice above brings other rows: nobody walked to them.
  art_stack_place(&behind, seen == (unsigned)gen, row, rows[row].col, dt);
  seen = (unsigned)gen;
  artOf(v, behindPath, sizeof behindPath);
  sayA = anim_ramp(sayA, stage.has && !same(v, &stage.v) && now - restSince > 60u ? 0.0f : 1.0f, dt, 160.0f);
  for (i = 0; i < 6; i++) {
    //                  next, below, other side, above, then on along the row
    static const int STEP[6] = { 1, 0, -1, 0, 2, 3 }, DOWN[6] = { 0, 1, 0, -1, 0, 0 };
    int r = DOWN[i] ? rowStep(row, DOWN[i]) : row, c;
    if (r < 0 || r >= nRows || !rows[r].n) continue;
    c = rows[r].col + STEP[i] * d;
    if (c < 0 || c >= rows[r].n) continue;
    artOf(&rows[r].v[c], kept[n], sizeof kept[n]);
    path[n] = kept[n]; n++;
  }
  art_ahead(&behind, path, n, 3, now - restSince > 450u);
}

static void stageStep(Uint32 now) {
  static char art[512];
  static CatItem ci;
  const ShowcaseItem *v = focused();
  const ShowcaseDetails *d;
  const char *u;
  int ready;
  if (!v) return;                        // still coming: what was there stays
  if (restRow != row || restCol != rows[row].col || restGen != gen) {
    restRow = row; restCol = rows[row].col; restGen = gen; restSince = now;
  }
  if (stage.has && same(v, &stage.v) && stage.feed == rows[row].ask.feed) return;
  if (stage.has && now - restSince < BR_REST_MS) return;
  howItem(v, &ci);
  u = hero_art_url_highlight(&ci, settings_hero_source(), settings_hero_art_different());
  snprintf(art, sizeof art, "%s", u ? u : "");
  ready = !art[0] || tex_failed(art) || tex_get_hero_half(art, 1) != 0;
  u = hero_art_logo_session_observe(&ci);
  if (u && !tex_failed(u) && !tex_get_larg_any(u, NV_ONE_LOGO_W)) ready = 0;
  if (detailsOf(v, 0, &d) == D_ASKED) ready = 0;
  if (!ready && now - restSince < BR_WAIT_MS) return;
  stage.has = 1;
  stage.v = *v;
  stage.feed = rows[row].ask.feed;
  stage.row = row;
  stage.place = rows[row].col;
  snprintf(stage.art, sizeof stage.art, "%s", art);
}

static void drawPicture(const ArtLayer *l, float a, void *ctx) {
  GLuint t;
  (void)ctx;
  if (l->glow || !(t = art_layer_tex(l))) return;
  gfx_tex_aspect_current = tex_aspect(l->path);
  gfx_drift(settings_art_drift());
  gfx_rect((GfxRect){ 0, 0, NV_SCREEN_W, NV_HERO_FULL_H }, t, GFX_HERO_FULL, 0, 0, 1.0f, 0, 0, 0, 0, a);
  gfx_drift(0);
  gfx_tex_aspect_current = 0.0f;
}

// The texts fade into each other part by part, as on Home: the new ones wait, unseen,
// until they are rasterized, and what both say does not move.
static void drawCopies(Uint32 now) {
  static Copy c;
  float ms = drawnEm && now - drawnEm < 200u ? (float)(now - drawnEm) : 16.0f;
  unsigned long before;
  int i, k, p, ready;
  Copy *n = &copyL[0];
  if (!stage.has) return;
  if (ms > 33.0f) ms = 33.0f;
  copyOf(&c);
  if (c.logo[0]) live_color_set_logo(c.logo, LIVE_COLOR_HOME);
  if (nCopyL < 1 || memcmp(copyL[0].says, c.says, sizeof c.says)) {
    for (i = 0; i < nCopyL; i++) copyL[i].a = art_words_left(copyL[i].a, sayA);
    sayA = 1.0f;
    // One that nobody saw yet is replaced, not pushed down.
    if (nCopyL > 1 && copyL[0].a <= 0.0f) c.waited = copyL[0].waited;
    else {
      for (i = 2; i > 0; i--) copyL[i] = copyL[i - 1];
      if (nCopyL < 3) nCopyL++;
    }
    c.logoA = nCopyL > 1 && copyL[1].says[CP_LOGO] == c.says[CP_LOGO] ? copyL[1].logoA : 0.0f;
    copyL[0] = c;
  }
  before = txt_refused;
  if (n->a < 1.0f) txt_boost(6);
  if (n->a <= 0.0f) for (p = 0; p < CP_N; p++) copyPart(n, p, 0.0f);
  ready = txt_refused == before || ++n->waited > BR_COPY_WAIT;
  if (anim_policy_reduced) { n->a = n->logoA = 1.0f; nCopyL = 1; }
  else if (n->a > 0.0f || ready) {
    n->a = anim_clamp(n->a + ms / BR_COPY_MS, 0.0f, 1.0f);
    for (i = 1; i < nCopyL; i++) copyL[i].a -= ms / BR_COPY_MS;
    while (nCopyL > 1 && copyL[nCopyL - 1].a <= 0.0f) nCopyL--;
  }
  for (i = 0; i < nCopyL; i++)
    if (copyL[i].logoA < 1.0f && copyL[i].logo[0] && tex_get_larg_any(copyL[i].logo, NV_ONE_LOGO_W))
      copyL[i].logoA = anim_clamp(copyL[i].logoA + ms / BR_COPY_MS, 0.0f, 1.0f);
  for (i = nCopyL - 1; i >= 0; i--)
    for (p = 0; p < CP_N; p++) {
      float al = anim_smooth(copyL[i].a);
      for (k = 0; k < i; k++) if (copyL[k].says[p] == copyL[i].says[p]) break;
      if (k < i) continue;
      for (k = i + 1; k < nCopyL; k++)
        if (copyL[k].says[p] == copyL[i].says[p]) al += anim_smooth(copyL[k].a);
      al = (al > 1.0f ? 1.0f : al) * anim_smooth(hasA) * anim_smooth(sayA);
      if (al > 0.003f) copyPart(&copyL[i], p, al);
    }
}

// ---------------------------------------------------------------------------
// Every frame
// ---------------------------------------------------------------------------
static void takeJobs(Uint32 now) {
  int i;
  for (i = 0; i < BR_JOBS; i++) {
    Job *j = &job[i];
    ShowcaseItem *v;
    int n, type, at, mine;
    pthread_mutex_lock(&lock);
    if (j->state != J_DONE) { pthread_mutex_unlock(&lock); continue; }
    v = j->v; n = j->n; type = j->type; at = j->at; mine = j->gen == gen;
    if (type == J_DETAILS && detail[at].state == D_ASKED && detail[at].tmdb == j->item.tmdb) {
      detail[at].state = n > 0 ? D_HAS : n < 0 ? D_NONE : D_NOT;   // -1: given up, ask again if needed
      if (n > 0) detail[at].d = j->d;
    }
    j->v = NULL;
    j->state = J_FREE;
    pthread_mutex_unlock(&lock);
    if (type == J_ROW && mine) takeRow(at, v, n, now);
    if (type == J_GENRE) {
      int best = 99;
      const char *bg = NULL;
      genreTake(at, v, n, &best, &bg);
      genreSet(at, bg);
    }
    if (type == J_SERVICES && servState == 1) {
      long id = tileAt < nTile ? tile[tileAt].id : 0;
      int was = tileAt < nTile ? tile[tileAt].type : T_ANY, k;
      free(serv); serv = v; nServ = n; v = NULL;
      servState = n > 0 ? 2 : 0;
      if (zone == Z_PICK && pick == P_SERVICE) {
        buildTiles();
        for (k = 0; k < nTile; k++) if (tile[k].type == was && tile[k].id == id) { tileAt = k; break; }
      }
    }
    free(v);
  }
}

static float scrollOf(const Row *q) {
  float util = NV_SCREEN_W - settings_content_x() - NV_HOME_SAFE_RIGHT, slack = 12.0f;
  float t = (float)q->col * BR_STEP - (q->col ? slack : 0.0f);
  float end = (float)(q->n - 1) * BR_STEP + BR_CARD_W + slack - util;
  if (q->end && t > end) t = end;        // a row that goes on has no last card yet
  return t > 0.0f ? t : 0.0f;
}

void browse_update(float dt, Uint32 now) {
  int r, c, step;
  takeJobs(now);
  if (okSince && !okDone && now - okSince >= NV_HOLD_MS) {
    if (zone == Z_PICK) { okDone = 1; pickHeld(); }
    else if (zone == Z_ROWS) { okSince = 0; open_(1); }     // the menu takes the keys from here
  }
  // The addons' catalogs may still be arriving when the page opens.
  if (!nRows && !showcase_has_key() && now - builtAt > 1000u) build();

  // The row in focus first, then the ones under it.
  for (r = row, step = 0; r >= 0 && r < nRows && step < 4; r = rowStep(r, 1), step++)
    if (rows[r].state == R_WAITING) askRow(r, 2 + step);
  if (row < nRows && rows[row].state == R_READY && rows[row].col + BR_AHEAD >= rows[row].n) askRow(row, 1);

  for (r = 0; r < nRows; r++) {
    Row *q = &rows[r];
    for (c = 0; c < q->n; c++) {
      float t = zone == Z_ROWS && r == row && c == q->col ? 1.0f : 0.0f;
      if (q->focusA[c] != t) q->focusA[c] = anim_spring(q->focusA[c], t, dt, NV_SPRING_FOCUS);
    }
    if (q->n) q->scrollX = anim_spring2(&q->velX, q->scrollX, scrollOf(q), dt, NV_SPRING2_SCROLL);
    q->nameA = anim_ramp(q->nameA, q->name[0] ? 1.0f : 0.0f, dt, 200.0f);
    if (!shown(r)) q->openA = anim_ramp(q->openA, 0.0f, dt, 260.0f);
  }
  rowPos = anim_spring2(&velRow, rowPos, placeOf(row), dt, NV_SPRING2_SCROLL);
  for (r = 0, c = 0; r < nRows; r++) c += shown(r);
  if (!c && zone == Z_ROWS) zone = Z_LINE;
  hasA = anim_ramp(hasA, c ? 1.0f : 0.0f, dt, 260.0f);
  if (hasA <= 0.0f && !c) { stage.has = 0; stage.art[0] = 0; nCopyL = 0; }
  darkA = anim_spring(darkA, zone == Z_ROWS && settings_focus_darkens() ? 1.0f : 0.0f, dt, NV_SPRING_BLUR);
  for (c = 0; c < N_CHIPS; c++) chipA[c] = anim_spring(chipA[c], zone == Z_LINE && c == chip ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
  for (c = 0; c < nTile; c++) tileA[c] = anim_spring(tileA[c], zone == Z_PICK && c == tileAt ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
  pickA = anim_ramp(pickA, zone == Z_PICK ? 1.0f : 0.0f, dt, 240.0f);
  if (zone == Z_PICK && pick == P_GENRE) genreAsk();
  lineA = anim_spring(lineA, zone == Z_ROWS ? 0.0f : 1.0f, dt, NV_SPRING_BLUR);
  stageStep(now);
  artStep(dt, now);
  if (stage.has) {
    static CatItem ci;
    howItem(&stage.v, &ci);
    page_trailer_want(ci.imdb, ci.kind, ci.title_text, ci.meta,
                      zone == Z_PICK ? -1 : focused() && same(focused(), &stage.v));
  }

  // Resting: what the neighbours will need, and the quality badges of what is near.
  if (row < nRows && rows[row].state == R_READY && stage.has && now - restSince > 350u) {
    const Row *q = &rows[row];
    const ShowcaseDetails *d;
    static CatItem ci;
    if (q->col + 1 < q->n) (void)detailsOf(&q->v[q->col + 1], 8, &d);
    if (q->col > 0) (void)detailsOf(&q->v[q->col - 1], 9, &d);
    if (avail_wants_candidates(now, 950000 + (int)(gen % 100) * 10000 + row * 200 + q->col)) {
      for (step = 0, r = row; r >= 0 && step < 2; r = rowStep(r, 1), step++) {
        int first = rows[r].col > 1 ? rows[r].col - 1 : 0;
        for (c = first; c < first + 10 && c < rows[r].n; c++) {
          howItem(&rows[r].v[c], &ci);
          avail_candidate(&ci, step * 20 + (c > rows[r].col ? c - rows[r].col : rows[r].col - c));
        }
      }
      avail_step();
    }
  }
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------
static void pointerCard(int r, int c) { if (r < nRows && c < rows[r].n) { zone = Z_ROWS; row = r; rows[r].col = c; } }
static void pointerChip(int c, int b) { (void)b; zone = Z_LINE; chip = c; }
static void pointerTile(int i, int b) { (void)b; if (i < nTile) tileAt = i; }

static void ring(GfxRect r, float radius, float f, float a) {
  float ar, ag, ab;
  if (f <= 0.01f || eyes_card(r, radius, f, a)) return;
  settings_accent(&ar, &ag, &ab);
  if (settings_focus_glow())
    gfx_rect((GfxRect){ r.x - 24.0f, r.y - 24.0f, r.w + 48.0f, r.h + 48.0f }, 0, GFX_SHADOW,
             1.0f, 0, 0, 0.5f, ar, ag, ab, 0.24f * f * a);
  gfx_ring_outside(r, radius, 3.0f, 4.0f, ar, ag, ab, f * a);
}

static void drawLine(void) {
  float ar, ag, ab;
  int c, ink = settings_ink_focus();
  settings_accent(&ar, &ag, &ab);
  for (c = 0; c < N_CHIPS; c++) {
    const char *s = chipName(c), *icon = chipIcon(c);
    float f = chipA[c], x, w, a = 0.80f + 0.20f * lineA, cx;
    int on = chipOn(c) || (c == chip && pickA > 0.0f);   // its panel hangs from it
    GfxRect r;
    if (!chipShown(c)) continue;
    x = chipX(c); w = chipW(c);
    r = (GfxRect){ x, BR_LINE_Y, w, BR_CHIP_H };
    gfx_color(r, NV_RADIUS_PILL, 0.05f, 0.052f, 0.06f, (on ? 0.0f : 0.50f) * a * (1.0f - f));
    if (on) gfx_color(r, NV_RADIUS_PILL, 1, 1, 1, 0.24f * a * (1.0f - f));
    if (f > 0.01f) gfx_color(r, NV_RADIUS_PILL, ar, ag, ab, f);
    if (f > 0.5f) eyes_watch(x + w * 0.5f, r.y);
    cx = x + 22.0f;
    if (icon) {
      float g = (on ? 1.0f : 0.86f) * (1.0f - f) + ink / 255.0f * f;
      gfx_icon((GfxRect){ s[0] ? cx : x + (w - 26.0f) * 0.5f, r.y + (r.h - 26.0f) * 0.5f, 26.0f, 26.0f }, icon, g, g, g, a + (1.0f - a) * f);
      cx += 36.0f;
    }
    if (s[0]) {
      TxtLine l = txt_line(TXT_COND_CALLOUT, s, 255, 255, 255, 255);
      txt_draw_ink(TXT_COND_CALLOUT, s, 0.0f, on ? 255 : 218, ink, f, cx, r.y + (r.h - l.h) * 0.5f, a + (1.0f - a) * f);
      cx += l.w;
    }
    if (chipMenu(c)) {
      float g = 0.8f * (1.0f - f) + ink / 255.0f * f;
      gfx_icon((GfxRect){ cx + 10.0f, r.y + (r.h - 20.0f) * 0.5f + 1.0f, 20.0f, 20.0f }, "aj_chevron-down", g, g, g, a + (1.0f - a) * f);
    }
    pointer_target(r.x, r.y, r.w, r.h, pointerChip, NULL, c, 0);
  }
}

static void drawRank(int n, GfxRect k, float a) {        // outlined
  char s[8];
  TxtLine l, o;
  float x = k.x - 12.0f, y;
  int dx, dy;
  snprintf(s, sizeof s, "%d", n);
  l = txt_line(TXT_RANK, s, 240, 241, 245, 255);
  o = txt_line(TXT_RANK, s, 16, 17, 20, 255);
  y = k.y + k.h - l.h - 8.0f;
  for (dx = -2; dx <= 2; dx += 2) for (dy = -2; dy <= 2; dy += 2) txt_draw_alpha(l, x + dx, y + dy, a);
  txt_draw_alpha(o, x, y, a);
}

static void drawCard(Row *q, int r, int c, float x, float y, float a, Uint32 now, float shine) {
  const ShowcaseItem *v = &q->v[c];
  static CatItem ci;
  float f = q->focusA[c], esc = 1.0f + 0.05f * f, radius = 18.0f / BR_CARD_H, in, ink = 1.0f - 0.32f * darkA * (1.0f - f);
  GfxRect k = { x - BR_CARD_W * (esc - 1.0f) * 0.5f, y - BR_CARD_H * (esc - 1.0f) * 0.5f, BR_CARD_W * esc, BR_CARD_H * esc };
  GLuint t = v->poster[0] ? tex_get_larg(v->poster, BR_CARD_W) : 0;
  in = reveal_art(&q->rev[c], t != 0, now);
  ring(k, radius, f, a);
  if (t) {
    if (in < 0.999f)
      gfx_color(k, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G, NV_COLOR_SKELETON_B, a);
    gfx_tex_aspect_current = tex_aspect(v->poster);
    gfx_sweep_current = shine;
    gfx_rect(k, t, GFX_CARD, f, 0, 0, radius, ink, ink, ink, a * in);
    gfx_sweep_current = 0.0f;
    gfx_tex_aspect_current = 0.0f;
  } else if (v->poster[0] && !tex_failed(v->poster))
    gfx_skeleton(k, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G, NV_COLOR_SKELETON_B, a);
  else art_missing_draw(k, radius, v->title_text, 1, a);
  howItem(v, &ci);
  card_labels(&ci, k.x, k.y, k.w, k.h, f, a * in);
  if (q->ask.feed == FEED_TODAY) drawRank(c + 1, k, a);
  if (r == row && c == q->col) rectFocus = k;
  if (a > 0.5f && r == row) pointer_target(k.x, k.y, k.w, k.h, pointerCard, NULL, r, c);
}

static void drawRows(Uint32 now) {
  float x0 = settings_content_x(), shine = reveal_sweep(&sweep, zone == Z_ROWS ? row * 200 + rows[row].col : -1, now);
  float place = 0.0f;
  int r, c, pass;
  for (r = 0; r < nRows; r++) {
    Row *q = &rows[r];
    float off, dy, a;
    if (q->openA <= 0.001f) continue;
    off = place - rowPos;
    place += q->openA;
    // The posters of the rows beside this one and of the first stay at hand: Up, Down and
    // Back find them there.
    if ((off < -2.2f || off > 2.2f) && r > 0) continue;
    if (off < -1.0f || off > 1.6f) {
      if (q->state == R_READY)
        for (c = q->col > 0 ? q->col - 1 : 0; c < q->col + 9 && c < q->n; c++)
          if (q->v[c].poster[0]) (void)tex_get_larg(q->v[c].poster, BR_CARD_W);
      continue;
    }
    dy = off * BR_PITCH;
    a = off < 0.0f ? anim_clamp(1.0f + off * 4.0f, 0.0f, 1.0f) : 1.0f;   // gone before it reaches the texts
    a *= anim_smooth(q->openA);
    if (a <= 0.01f) continue;
    if (q->name[0]) {
      TxtLine l = txt_line_cut(TXT_COND_ROW_TITLE, q->name, 245, 246, 249, 255, 1200.0f);
      txt_draw_alpha(l, x0, BR_ROW_Y + dy, q->nameA * a * (0.45f + 0.55f * anim_clamp(1.0f - (off < 0.0f ? -off : off), 0.0f, 1.0f)));
    }
    if (BR_CARDS_Y + dy > NV_SCREEN_H + 20.0f) continue;
    if (q->state != R_READY) {
      for (c = 0; x0 + (float)c * BR_STEP < NV_SCREEN_W; c++)
        gfx_skeleton((GfxRect){ x0 + (float)c * BR_STEP, BR_CARDS_Y + dy, BR_CARD_W, BR_CARD_H }, 18.0f / BR_CARD_H,
                     NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G, NV_COLOR_SKELETON_B, a * 0.8f);
      continue;
    }
    for (pass = 0; pass < 2; pass++)     // the one in focus over its neighbours
      for (c = 0; c < q->n; c++) {
        float x = x0 + (float)c * BR_STEP - q->scrollX + (r == row ? card_open_shift(c - q->col) : 0.0f), in;
        if ((pass == 1) != (q->focusA[c] > 0.01f)) continue;
        if (x > NV_SCREEN_W + 20.0f || x < -BR_CARD_W - 20.0f) continue;
        in = reveal_enters(q->cameAt, (x - x0) / BR_STEP * 30.0f, now);
        if (in < 1.0f)
          gfx_skeleton((GfxRect){ x, BR_CARDS_Y + dy, BR_CARD_W, BR_CARD_H }, 18.0f / BR_CARD_H,
                       NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G, NV_COLOR_SKELETON_B, a * 0.8f * (1.0f - in));
        if (in > 0.01f) drawCard(q, r, c, x, BR_CARDS_Y + dy, a * in, now, r == row && c == q->col ? shine : 0.0f);
      }
    // The places the waiting row held past its last title leave the same way
    for (c = q->n; x0 + (float)c * BR_STEP - q->scrollX < NV_SCREEN_W; c++) {
      float x = x0 + (float)c * BR_STEP - q->scrollX, in = reveal_enters(q->cameAt, (x - x0) / BR_STEP * 30.0f, now);
      if (in >= 1.0f) continue;
      gfx_skeleton((GfxRect){ x, BR_CARDS_Y + dy, BR_CARD_W, BR_CARD_H }, 18.0f / BR_CARD_H,
                   NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G, NV_COLOR_SKELETON_B, a * 0.8f * (1.0f - in));
    }
  }
}

// THE CHOICES, IN A PANEL OF THEIR OWN under their word (2.26): Find stays where it is
// behind it, and nothing of it changes before one is chosen. Each genre has the picture of
// a title in its color, which clears up in focus.
#define BR_GP_W   288.0f
#define BR_GP_GAP  14.0f
#define BR_GP_PAD  22.0f
static void drawPick(Uint32 now) {
  float a = anim_smooth(pickA), ca = anim_clamp(a * 2.0f - 1.0f, 0.0f, 1.0f);
  float th = pick == P_GENRE ? 138.0f : pick == P_SERVICE ? 96.0f : 70.0f, radius = 18.0f / th;
  float w = 2.0f * BR_GP_PAD + BR_TILE_COLS * (BR_GP_W + BR_GP_GAP) - BR_GP_GAP, h, x;
  float bg[3] = { nv_color_bg_live[0], nv_color_bg_live[1], nv_color_bg_live[2] };
  int waits = pick == P_SERVICE && servState == 1, n = waits ? 10 : nTile, i, pass;
  GfxRect p;
  TxtLine l;
  if (a <= 0.003f) return;
  if (zone == Z_PICK) pointer_layer();
  h = 2.0f * BR_GP_PAD + (float)((n + BR_TILE_COLS - 1) / BR_TILE_COLS) * (th + BR_GP_GAP) - BR_GP_GAP
    + (pick == P_SERVICE ? 46.0f : 0.0f);
  x = chipX(chip) + chipW(chip) * 0.5f - w * 0.5f;
  if (x + w > NV_SCREEN_W - NV_CONTENT_PAD) x = NV_SCREEN_W - NV_CONTENT_PAD - w;
  if (x < settings_content_x()) x = settings_content_x();
  // It comes down out of the chip.
  p = (GfxRect){ x, BR_LINE_Y + BR_CHIP_H + 14.0f, w, h * (0.45f + 0.55f * a) };
  gfx_rect((GfxRect){ p.x - 50.0f, p.y - 30.0f, p.w + 100.0f, p.h + 90.0f }, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, 0, 0, 0, 0.55f * a);
  gfx_color(p, 30.0f / p.h, 0.055f + bg[0] * 0.35f, 0.057f + bg[1] * 0.35f, 0.066f + bg[2] * 0.35f, 0.985f * a);
  gfx_crop(p.x, p.y, p.w, p.h);
  for (pass = 0; pass < 2; pass++)       // the one in focus over its neighbours
    for (i = 0; i < n; i++) {
      const Tile *t = &tile[i];
      float f = i < nTile ? tileA[i] : 0.0f, esc = 1.0f + 0.04f * f, cr = 0.20f, cg = 0.205f, cb = 0.23f, in = 0.0f;
      float tx = x + BR_GP_PAD + (float)(i % BR_TILE_COLS) * (BR_GP_W + BR_GP_GAP), ty, sx, mark;
      GfxRect r;
      int on, mine;
      ty = p.y + BR_GP_PAD + (float)(i / BR_TILE_COLS) * (th + BR_GP_GAP) - (1.0f - a) * 24.0f;
      r = (GfxRect){ tx - BR_GP_W * (esc - 1.0f) * 0.5f, ty - th * (esc - 1.0f) * 0.5f, BR_GP_W * esc, th * esc };
      if ((pass == 1) != (f > 0.01f)) continue;
      if (i >= nTile) {                  // the services are on their way
        gfx_skeleton(r, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G, NV_COLOR_SKELETON_B, 0.8f * ca);
        continue;
      }
      on = chosen(t); mine = t->type == T_SERVICE && showcase_my(t->id);
      if (t->type == T_GENRE) showcase_genre_color(t->value, &cr, &cg, &cb);
      ring(r, radius, f, ca);
      gfx_color(r, radius, cr * 0.72f, cg * 0.72f, cb * 0.72f, ca);
      if (t->type == T_GENRE && t->value < BR_GENRES && genrePic[t->value].url[0]) {
        const char *u = genrePic[t->value].url;
        GLuint tex = tex_get_larg(u, BR_GP_W);
        in = reveal_art(&genrePic[t->value].rev, tex != 0, now);
        if (tex) {
          gfx_tex_aspect_current = tex_aspect(u);
          gfx_rect(r, tex, GFX_CARD, f, 0, 0, radius, 1, 1, 1, ca * in);
          gfx_tex_aspect_current = 0.0f;
          gfx_color(r, radius, cr * 0.72f, cg * 0.72f, cb * 0.72f, (0.60f - 0.36f * f) * ca * in);
          gfx_rect(r, 0, GFX_VEIL_CARD, 1.0f, 0, 0, radius, 0, 0, 0, 0.62f * ca * in);
        }
      }
      if (f > 0.01f && in < 1.0f) gfx_color(r, radius, 1, 1, 1, 0.10f * f * ca * (1.0f - in));
      sx = r.x + 18.0f;
      if (t->logo[0]) {
        GLuint tex = tex_get_larg(t->logo, 100.0f);
        if (tex) gfx_rect((GfxRect){ r.x + 16.0f, r.y + (r.h - 54.0f) * 0.5f, 54.0f, 54.0f }, tex, GFX_ART, 0, 0, 0, 0.22f, 1, 1, 1, ca);
        sx = r.x + 84.0f;
      }
      l = txt_line_cut(t->type == T_REGION ? TXT_COND_CAPTION2 : t->type == T_COUNTRY ? TXT_COND_HERO_META : TXT_COND_CALLOUT, t->name,
                       252, 252, 254, 255, r.x + r.w - sx - (on || mine ? 46.0f : 14.0f));
      txt_draw_alpha(l, sx, pick == P_GENRE ? r.y + r.h - l.h - 13.0f : r.y + (r.h - l.h) * 0.5f,
                     ca * (t->type == T_MINE && !showcase_my_n() ? 0.5f : 1.0f));
      mark = pick == P_GENRE ? r.y + r.h - 39.0f : r.y + (r.h - 24.0f) * 0.5f;
      if (on || mine)
        gfx_icon((GfxRect){ r.x + r.w - 40.0f, mark, 24.0f, 24.0f }, on ? "check" : "aj_star", 1, 1, 1, ca);
      pointer_target(r.x, r.y, r.w, r.h, pointerTile, NULL, i, 0);
    }
  if (pick == P_SERVICE && tileAt < nTile && (tile[tileAt].type == T_SERVICE || (tile[tileAt].type == T_MINE && !showcase_my_n()))) {
    l = txt_line(TXT_COND_CAPTION2, i18n(tile[tileAt].type == T_MINE ? "Hold OK on a service to mark it as yours"
                                         : showcase_my(tile[tileAt].id) ? "Hold OK to remove from your services"
                                                                        : "Hold OK to mark as your service"), 190, 193, 201, 255);
    txt_draw_alpha(l, x + BR_GP_PAD + 6.0f, p.y + h - BR_GP_PAD - l.h - 2.0f, ca * tileA[tileAt]);
  }
  gfx_no_crop();
}

void browse_draw(Uint32 now) {
  int r, any = 0;
  for (r = 0; r < nRows; r++) any += shown(r);
  if (any && stage.art[0]) live_color_set(stage.art, LIVE_COLOR_HOME);
  { ArtLayer want;
    memset(&want, 0, sizeof want);
    snprintf(want.path, sizeof want.path, "%s", any ? behindPath : "");
    art_stack_draw(&behind, &want, page_trailer_draw(), anim_policy_reduced, drawPicture, NULL); }
  drawCopies(now);
  drawnEm = now ? now : 1u;
  drawRows(now);
  if (!any) {
    float a = 1.0f - hasA;
    int plain = !kind && genre < 0 && !service;
    TxtLine l = txt_line(TXT_COND_TITLE3, i18n(plain ? "Nothing to show yet" : "Nothing fits all of that"), 255, 255, 255, 255);
    // They look up at the choices that left nothing.
    if (a > 0.01f && eyes_quiet())
      eyes_nothing(settings_content_x() + 172.0f, BR_ROW_Y - 130.0f, 80.0f, a, -0.15f, -0.95f, now);
    txt_draw_alpha(l, settings_content_x(), BR_ROW_Y, a);
    txt_block(TXT_COND_HERO_SIN, i18n(plain ? "Check the connection and come back here." : "Take one of the choices above off."),
              200, 203, 210, settings_content_x(), BR_ROW_Y + 66.0f, NV_ONE_SIN_W, NV_ONE_LD_SIN, a, 2);
  }
  if (pickA > 0.0f)   // the page steps back, but it is there
    gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, 0, 0, 0, 0.42f * anim_smooth(pickA));
  drawLine();
  drawPick(now);
}
