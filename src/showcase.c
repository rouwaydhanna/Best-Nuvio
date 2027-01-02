// Discover: rows and categories instead of a filter + grid.
//
// WHY (Roro, 2026-12-07): the old Explore tab was a grid with Type / Catalog /
// Genre filters over the same addon catalogs the Home already shows, with no
// hint of where anything came from, "so why would I use it?". Modern clients
// (Netflix, Apple TV, Google TV, Plex Discover) make Discover a page of rows:
// what's trending, what's new, what's on each streaming service, and genre
// shortcuts. This screen does that, and every row names its source.
//
// SOURCES. TMDB for the title rows (trending/popular/top rated/now playing/on
// the air, and /discover with genre or watch provider filters). Streaming
// availability on TMDB is JustWatch data, per region, so the services row and
// the service pages are per region; the region is detected from the system
// locale and can be changed from the last tile of the services row (saved in
// NUVIO_DADOS/vitrine-regiao.txt). Without a TMDB key the page shows the
// catalogs of the person's own addons instead.
//
// PAGES. Level 0 is the main page. A service or genre tile pushes level 1, a
// page of rows filtered by that service/genre. BACK pops it, keeping the
// focus where it was on the main page.
//
// THREADING. URLs are built on the UI thread. One worker downloads and parses
// rows, nearest to the focused row first, and hands the result over in
// `pend*`; the UI thread adopts it in showcase_update. Drawing never touches
// a buffer the worker writes.
//
// LOOK. Same rules as the Home (see ui-smoothness notes): focus is a spring,
// never a flag; a row shows its posters with one fade once the row is there
// (no per-card pop-in); text colours are fixed rasters crossfaded by alpha.
#include "skeleton.h"
#include "showcase.h"
#include "eyes.h"
#include "missing_art.h"
#include "settings.h"
#include "catalog.h"
#include "discovery.h"
#include "addons.h"
#include "net.h"
#include "js.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "layout.h"
#include "settings.h"
#include "lang.h"
#include "data.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include "card_label.h"
#include "new_episode.h"
#include "available.h"
#include "trakt.h"
#include "imdb_ep.h"
#include "badges.h"
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <time.h>

#ifndef VT_TMDB
#define VT_TMDB "https://api.themoviedb.org/3"
#endif
#ifndef VT_TMDB_IMG
#define VT_TMDB_IMG "https://image.tmdb.org/t/p/"
#endif

#define VT_ITEMS     40    // two TMDB pages; watched titles are dropped
#define VT_TOP       10
#define VT_ROW_MAX   24
#define VT_X         NV_CONTENT_PAD
#define VT_LINES_Y  520.0f   // top of the focused row
#define VT_POSTER_W  176.0f
#define VT_POSTER_H  264.0f
#define VT_TILE_W    300.0f
#define VT_TILE_H    168.0f
#define VT_SERV_W    176.0f
#define VT_GAP       22.0f
#define VT_TITLE_H  52.0f
#define VT_BETWEEN     40.0f

typedef ShowcaseItem VItem;

enum { ROW_POSTER, ROW_SERVICES, ROW_GENRES };
enum { MODE_TMDB, MODE_ADDON, MODE_PROVIDERS, MODE_CHOICES, MODE_BECAUSE };
enum { E_EMPTY, E_LOADING, E_READY, E_ERROR };

typedef struct {
  int kind, mode;
  int pages;          // TMDB pages to fetch (1 or 2)
  int top;              // Top 10: rank numerals, nothing filtered out
  int seed;          // MODE_BECAUSE: 0 = latest movie, 1 = latest show
  char title_text[96], source2[96], url[900], kindDefault[8];
  char pendTitle[96];  // worker -> UI: a title known only after the fetch
  Uint32 availReady, availConf;   // availability badges: row-level fade-in
  int state;
  VItem *it; int n;
  VItem *pend; int pendN, pendReady;   // worker -> UI handoff
  int col;
  float scrollX, velX, alpha;
  float focus[VT_ITEMS + 24];
} VRow;

typedef struct {
  char eyebrow[96];
  char title_text[96];         // level 1 only: "Netflix", "Comedy"
  VRow row_i[VT_ROW_MAX];
  int n, line;
  float scrollY, velY;
} VPage;

static VPage page2[2];
static int level;
static float levelAlpha = 1.0f;   // fade-in when a page is pushed/popped
static int quit, request = -1, started;
static unsigned gen;                   // bumps when pages are rebuilt
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  signal_ = PTHREAD_COND_INITIALIZER;
static int threadLive;

// ---- region -----------------------------------------------------------------
static char region[3] = "US";
static const struct { const char *cod, *name_str; } REGIONS[] = {
  {"US","United States"}, {"GB","United Kingdom"}, {"CA","Canada"},
  {"AU","Australia"}, {"IE","Ireland"}, {"SE","Sweden"}, {"NO","Norway"},
  {"DK","Denmark"}, {"FI","Finland"}, {"DE","Germany"},
  {"NL","Netherlands"}, {"BE","Belgium"}, {"FR","France"}, {"ES","Spain"},
  {"IT","Italy"}, {"PT","Portugal"}, {"BR","Brazil"}, {"MX","Mexico"},
  {"IN","India"}, {"JP","Japan"},
};
#define N_REGIONS ((int)(sizeof REGIONS / sizeof REGIONS[0]))
static int listRegion, cursorRegion;
static float listAlpha;

void showcase_region_of_locale(const char *loc, char out[3]) {
  out[0] = 'U'; out[1] = 'S'; out[2] = 0;
  if (!loc) return;
  // "sv_SE", "en-US", "pt_BR.UTF-8": the country is the two letters after
  // the first '_' or '-'.
  const char *p = loc;
  while (*p && *p != '_' && *p != '-') p++;
  if (!*p || !isalpha((unsigned char)p[1]) || !isalpha((unsigned char)p[2])) return;
  if (p[3] && isalpha((unsigned char)p[3])) return;   // "zh-Hans": script, not country
  out[0] = (char)toupper((unsigned char)p[1]);
  out[1] = (char)toupper((unsigned char)p[2]);
}

static const char *nameRegion(const char *cod) {
  for (int i = 0; i < N_REGIONS; i++)
    if (!strcmp(REGIONS[i].cod, cod)) return REGIONS[i].name_str;
  return cod;
}

int showcase_region_chosen(char out[3]) {
  char *s = data_read("vitrine-regiao.txt");
  int ok = s && isalpha((unsigned char)s[0]) && isalpha((unsigned char)s[1]);
  if (ok) {
    out[0] = (char)toupper((unsigned char)s[0]);
    out[1] = (char)toupper((unsigned char)s[1]);
    out[2] = 0;
  }
  free(s);
  return ok;
}

void showcase_region_read(char region[3]) {
  if (showcase_region_chosen(region)) return;
  region[0] = 'U'; region[1] = 'S'; region[2] = 0;
  // Override for testing: NV_REGIAO=SE.
  const char *env = getenv("NV_REGIAO");
  if (env && strlen(env) == 2) {
    region[0] = (char)toupper((unsigned char)env[0]);
    region[1] = (char)toupper((unsigned char)env[1]);
    return;
  }
#if SDL_VERSION_ATLEAST(2, 0, 14)
  SDL_Locale *l = SDL_GetPreferredLocales();
  if (l) {
    for (SDL_Locale *q = l; q->language; q++)
      if (q->country && strlen(q->country) == 2) {
        region[0] = (char)toupper((unsigned char)q->country[0]);
        region[1] = (char)toupper((unsigned char)q->country[1]);
        region[2] = 0;
        SDL_free(l);
        return;
      }
    SDL_free(l);
  }
#endif
  showcase_region_of_locale(getenv("LANG"), region);
}

static void readRegion(void) { showcase_region_read(region); }

// ---- static categories -------------------------------------------------------
// Movie genre id, TV genre id (0 = TMDB has no TV genre for it), colour.
static const struct { const char *name_str; int movie, series2; float r, g, b; } GENRES[] = {
  {"Action",              28, 10759, .78f, .22f, .18f},
  {"Comedy",           35,    35, .93f, .62f, .16f},
  {"Drama",             18,    18, .36f, .27f, .62f},
  {"Science Fiction", 878, 10765, .16f, .48f, .80f},
  {"Horror",            27,     0, .45f, .08f, .10f},
  {"Thriller",          53,     0, .24f, .30f, .36f},
  {"Crime",             80,    80, .30f, .30f, .30f},
  {"Animation",          16,    16, .12f, .68f, .62f},
  {"Family",        10751, 10751, .36f, .66f, .28f},
  {"Documentary",      99,    99, .52f, .44f, .30f},
  {"Romance",        10749,     0, .82f, .30f, .48f},
  {"Mystery",        9648,  9648, .20f, .22f, .44f},
  {"Fantasy",          14, 10765, .55f, .30f, .70f},
  {"Adventure",          12, 10759, .14f, .56f, .40f},
  {"War",         10752, 10768, .40f, .42f, .26f},
  {"Western",          37,    37, .66f, .40f, .20f},
};
#define N_GENRES ((int)(sizeof GENRES / sizeof GENRES[0]))

// Subscription services we show (TMDB watch provider ids). The order and
// which ones appear come from TMDB's per-region list; this is the filter
// that leaves out rent/buy stores. Names are only the fallback when the list
// can't be fetched.
static const struct { int id; const char *name_str; float r, g, b; } SERVICES_KNOWN[] = {
  {8, "Netflix", .70f, .04f, .08f}, {9, "Prime Video", .00f, .45f, .80f},
  {119, "Prime Video", .00f, .45f, .80f}, {337, "Disney+", .05f, .20f, .55f},
  {1899, "Max", .00f, .18f, .85f}, {350, "Apple TV+", .12f, .12f, .12f},
  {15, "Hulu", .10f, .70f, .40f}, {531, "Paramount+", .00f, .38f, .95f},
  {386, "Peacock", .15f, .15f, .15f}, {76, "Viaplay", .20f, .10f, .45f},
  {1773, "SkyShowtime", .10f, .10f, .40f}, {283, "Crunchyroll", .95f, .45f, .05f},
  {2303, "Paramount+", .00f, .38f, .95f}, {39, "NOW", .12f, .12f, .12f},
  {29, "Sky Go", .10f, .25f, .60f}, {381, "Canal+", .10f, .10f, .10f},
  {167, "Claro video", .80f, .10f, .10f}, {307, "Globoplay", .90f, .30f, .10f},
  {122, "Hotstar", .05f, .10f, .30f}, {84, "U-NEXT", .10f, .10f, .10f},
};
#define N_SERV_KNOWN ((int)(sizeof SERVICES_KNOWN / sizeof SERVICES_KNOWN[0]))
static int serviceKnown(int id) {
  for (int i = 0; i < N_SERV_KNOWN; i++)
    if (SERVICES_KNOWN[i].id == id) return i;
  return -1;
}

// ---- my services -----------------------------------------------------------
// The services Roro actually pays for (Roro, 2026-12-09: "New on your
// services"). Marked by HOLDING OK on a tile of the services row; saved as
// TMDB provider ids in NUVIO_DADOS/vitrine-meus-servicos.txt. With none
// marked the "new on your services" rows don't exist, so they are opt-in.
//
// LEAVING SOON was asked too and is left out on purpose: TMDB's provider data
// (JustWatch) says where a title IS, never until when, and JustWatch has no
// public API for expiry dates. A row built on a guess would be wrong.
#define VT_MY_MAX 16
#define VT_MY_FILE "vitrine-meus-servicos.txt"
static long my[VT_MY_MAX];
static int nMy, myRead;
static int rowNewF = -1, rowNewS = -1;   // rows on the main page
static Uint32 okSince;                      // OK held on a service tile
static int okConsumed;

static void readMy(void) {
  if (myRead) return;
  myRead = 1;
  char *t = data_read(VT_MY_FILE), *p = t;
  while (p && *p && nMy < VT_MY_MAX) {
    long id = strtol(p, &p, 10);
    if (id > 0) my[nMy++] = id;
    while (*p && (*p < '0' || *p > '9')) p++;
  }
  free(t);
}
static void writeMy(void) {
  char t[VT_MY_MAX * 12 + 4] = "";
  size_t k = 0;
  for (int i = 0; i < nMy; i++)
    k += (size_t)snprintf(t + k, sizeof t - k, "%s%ld", i ? "," : "", my[i]);
  if (nMy) data_write(VT_MY_FILE, t); else data_erase(VT_MY_FILE);
}
static int ehMy(long id) {
  for (int i = 0; i < nMy; i++) if (my[i] == id) return 1;
  return 0;
}

// ---- parsing -----------------------------------------------------------------
// What the first `"key": {` or `"key": [` opens; `f` is its end.
static const char *insideOf(const char *p, const char *end_pos, const char *key2, const char **f) {
  char needle[48];
  size_t n = (size_t)snprintf(needle, sizeof needle, "\"%s\"", key2);
  while (p && (p = strstr(p, needle)) != NULL && (!end_pos || p < end_pos)) {
    p += n;
    p += strspn(p, " :\n");
    if (*p == '{' || *p == '[') { *f = js_end(p); return p; }
  }
  return NULL;
}
int showcase_tmdb_item(const char *p, const char *f, const char *kindDefault, VItem *d) {
  char v[400], mt[12] = "";
  memset(d, 0, sizeof *d);
  js_text(p, f, "media_type", mt, sizeof mt);
  if (mt[0] && strcmp(mt, "movie") && strcmp(mt, "tv")) return 0;   // people
  long id = (long)js_num(p, f, "id", 0.0);
  if (id <= 0) return 0;
  if (!js_text(p, f, "title", d->title_text, sizeof d->title_text) &&
      !js_text(p, f, "name", d->title_text, sizeof d->title_text)) return 0;
  if (!js_text(p, f, "poster_path", v, sizeof v) || v[0] != '/') return 0;
  snprintf(d->poster, sizeof d->poster, VT_TMDB_IMG "w342%s", v);
  if (js_text(p, f, "backdrop_path", v, sizeof v) && v[0] == '/')
    snprintf(d->bg, sizeof d->bg, VT_TMDB_IMG "w1280%s", v);
  snprintf(d->kind, sizeof d->kind, "%s",
           !strcmp(mt, "tv") ? "series" : !strcmp(mt, "movie") ? "movie" : kindDefault);
  d->tmdb = id;
  snprintf(d->id, sizeof d->id, "tmdb:%ld", id);
  char dt[16] = "";
  if (!js_text(p, f, "release_date", dt, sizeof dt))
    js_text(p, f, "first_air_date", dt, sizeof dt);
  snprintf(d->year, sizeof d->year, "%.4s", dt);
  snprintf(d->date, sizeof d->date, "%.10s", dt);
  d->rating = (int)(js_num(p, f, "vote_average", 0.0) * 10.0 + 0.5);
  js_text(p, f, "overview", d->synopsis, sizeof d->synopsis);
  { const char *end_ids, *g = insideOf(p, f, "genre_ids", &end_ids);      // [18,9648]
    int shows = !strcmp(d->kind, "series");
    if (g)
      while (g < end_ids && *g != ']') {
        int k = (int)strtol(++g, (char **)&g, 10);
        for (int i = 0; k > 0 && i < N_GENRES; i++)
          if ((shows ? GENRES[i].series2 : GENRES[i].movie) == k) d->genres |= 1u << i;
        if (*g != ',') break;
      } }
  return 1;
}

static int ofAddon(const char *p, const char *f, const char *kindDefault, VItem *d) {
  char v[32] = "";
  memset(d, 0, sizeof *d);
  if (!js_text(p, f, "id", d->id, sizeof d->id) || !d->id[0]) return 0;
  if (!js_text(p, f, "name", d->title_text, sizeof d->title_text)) return 0;
  js_text(p, f, "poster", d->poster, sizeof d->poster);
  if (!d->poster[0]) return 0;
  js_text(p, f, "background", d->bg, sizeof d->bg);
  if (!js_text(p, f, "type", d->kind, sizeof d->kind))
    snprintf(d->kind, sizeof d->kind, "%s", kindDefault);
  js_text(p, f, "releaseInfo", d->year, sizeof d->year);
  js_text(p, f, "description", d->synopsis, sizeof d->synopsis);
  // "genres":["Sci-Fi","Drama"] as "Sci-Fi, Drama", for the wall's filter.
  { const char *g = js_array(p, f, "genres");
    size_t k = 0;
    if (g) for (const char *e = strchr(g, ']'); e && g < e && g < f && k + 1 < sizeof d->genre_name; g++) {
      if (*g == '[' || *g == '"') continue;
      d->genre_name[k++] = *g;
    }
    d->genre_name[k] = 0; }
  if (js_text(p, f, "imdbRating", v, sizeof v)) d->rating = (int)(atof(v) * 10 + .5);
  return 1;
}

static int ofProvider(const char *p, const char *f, VItem *d) {
  char v[300] = "";
  memset(d, 0, sizeof *d);
  long id = (long)js_num(p, f, "provider_id", 0.0);
  if (id <= 0 || serviceKnown((int)id) < 0) return 0;
  d->tmdb = id;
  js_text(p, f, "provider_name", d->title_text, sizeof d->title_text);
  if (js_text(p, f, "logo_path", v, sizeof v) && v[0] == '/')
    snprintf(d->poster, sizeof d->poster, VT_TMDB_IMG "w300%s", v);
  d->rating = (int)js_num(p, f, "display_priority", 999.0);
  return 1;
}

static int byPriority(const void *a, const void *b) {
  return ((const VItem *)a)->rating - ((const VItem *)b)->rating;
}

// Parses a body, appending to v[n..max); returns the new count. Titles already
// in the array (same TMDB id, or same addon id) are skipped: page 2 of a TMDB
// list can repeat page 1's tail.
static int parseEm(int mode, const char *kindDefault, const char *body_text,
                      VItem *v, int n, int max) {
  if (!body_text) return n;
  const char *p = js_array(body_text, NULL, mode == MODE_ADDON ? "metas" : "results");
  for (; p && n < max; p = js_next(js_end(p))) {
    const char *f = js_end(p);
    int ok = mode == MODE_ADDON ? ofAddon(p, f, kindDefault, &v[n])
           : mode == MODE_PROVIDERS ? ofProvider(p, f, &v[n])
           : showcase_tmdb_item(p, f, kindDefault, &v[n]);
    if (!ok) continue;
    int dup = 0;
    for (int j = 0; j < n && !dup; j++)
      dup = mode == MODE_PROVIDERS ? !strcmp(v[j].title_text, v[n].title_text)   // Prime: ids 9 and 119
          : mode == MODE_ADDON ? !strcmp(v[j].id, v[n].id)
          : (v[j].tmdb == v[n].tmdb && !strcmp(v[j].kind, v[n].kind));
    if (dup) continue;
    n++;
  }
  return n;
}

// Parses a body into a new array; returns the count (0 = nothing usable).
static int parse(int mode, const char *kindDefault, const char *body_text, VItem **out) {
  *out = NULL;
  if (!body_text) return 0;
  VItem *v = calloc(VT_ITEMS, sizeof *v);
  if (!v) return 0;
  int n = parseEm(mode, kindDefault, body_text, v, 0, VT_ITEMS);
  if (mode == MODE_PROVIDERS && n > 1) qsort(v, (size_t)n, sizeof *v, byPriority);
  if (mode == MODE_PROVIDERS && n > 10) n = 10;
  if (!n) { free(v); return 0; }
  *out = v;
  return n;
}

// ---- TMDB -> IMDb ids -----------------------------------------------------------
// WHY (Roro, 2026-12-11: "the labels and score don't work well, not like they
// do on the home screen"). TMDB lists carry only TMDB ids, so every Discover
// card was "tmdb:<n>". The Home's labels all key on the IMDb id: the source
// addons are asked "tt123" (most answer nothing for "tmdb:<n>", so the
// availability pill was missing or wrong), the IMDb rating comes from the
// dataset by "tt", and the new-episode tag follows "tt" too. So each title's
// IMDb id is looked up once (/movie|tv/<id>/external_ids), in parallel, before
// its row is shown, and kept on disk for good (ids never change).
typedef struct { long tmdb; char series2; char imdb[13]; } MapId;   // imdb "-" = none
static MapId *map;
static int nMap, capMap, mapRead, mapDirty;
static pthread_mutex_t mapLock = PTHREAD_MUTEX_INITIALIZER;
#define VT_MAP_FILE "vitrine-imdb.txt"

static MapId *mapFind(long tmdb, int series2) {
  for (int i = nMap - 1; i >= 0; i--)
    if (map[i].tmdb == tmdb && map[i].series2 == series2) return &map[i];
  return NULL;
}
static void mapBy(long tmdb, int series2, const char *imdb) {
  MapId *m = mapFind(tmdb, series2);
  if (!m) {
    if (nMap >= capMap) {
      int cap = capMap ? capMap * 2 : 1024;
      MapId *nv = realloc(map, (size_t)cap * sizeof *nv);
      if (!nv) return;
      map = nv; capMap = cap;
    }
    m = &map[nMap++];
    m->tmdb = tmdb; m->series2 = (char)series2;
  }
  snprintf(m->imdb, sizeof m->imdb, "%s", imdb && imdb[0] ? imdb : "-");
  mapDirty = 1;
}
// Under mapLock.
static void mapRead2(void) {
  if (mapRead) return;
  mapRead = 1;
  char *t = data_read(VT_MAP_FILE);
  if (!t) return;
  for (char *l = t; l && *l;) {
    char *end_pos = strchr(l, '\n');
    if (end_pos) *end_pos = 0;
    char tp = 0, id[16] = ""; long tm = 0;
    if (sscanf(l, "%c %ld %15s", &tp, &tm, id) == 3 && tm > 0)
      mapBy(tm, tp == 's', id);
    l = end_pos ? end_pos + 1 : NULL;
  }
  free(t);
  mapDirty = 0;
}
static void mapWrite(void) {
  if (!mapDirty) return;
  size_t cap = (size_t)nMap * 32 + 16, k = 0;
  char *t = malloc(cap);
  if (!t) return;
  for (int i = 0; i < nMap; i++)
    k += (size_t)snprintf(t + k, cap - k, "%c %ld %s\n", map[i].series2 ? 's' : 'm',
                          map[i].tmdb, map[i].imdb);
  t[k] = 0;
  data_write_light(VT_MAP_FILE, t);
  free(t);
  mapDirty = 0;
}

// An actor's titles (people.c) are there without a TMDB key of the person's own too.
static const char *keyIds(void) {
  const char *k = desc_key_tmdb();
  return k && k[0] ? k : desc_key_tmdb_fallback();
}
typedef struct { VItem *v; int n; int next; pthread_mutex_t *tr; } BatchIds;
static void *threadIds(void *u) {
  BatchIds *l = u;
  for (;;) {
    pthread_mutex_lock(l->tr);
    int i = l->next++;
    pthread_mutex_unlock(l->tr);
    if (i >= l->n) return NULL;
    VItem *v = &l->v[i];
    if (v->imdb[0] || v->tmdb <= 0) continue;
    char url[300], id[24] = "";
    snprintf(url, sizeof url, VT_TMDB "/%s/%ld/external_ids?api_key=%s",
             strcmp(v->kind, "series") ? "movie" : "tv", v->tmdb, keyIds());
    char *c = net_download(url, 10);
    if (!c) continue;                    // network: ask again next time
    js_text(c, NULL, "imdb_id", id, sizeof id);
    free(c);
    pthread_mutex_lock(&mapLock);
    mapBy(v->tmdb, !strcmp(v->kind, "series"), id[0] == 't' ? id : "-");
    pthread_mutex_unlock(&mapLock);
    if (id[0] == 't') snprintf(v->imdb, sizeof v->imdb, "%s", id);
  }
}

// Fills v[].imdb from the map, then asks TMDB for the rest, 8 at a time.
void showcase_resolve(ShowcaseItem *v, int n) {
  int missing = 0;
  pthread_mutex_lock(&mapLock);
  mapRead2();
  for (int i = 0; i < n; i++) {
    if (v[i].tmdb <= 0 || !strncmp(v[i].id, "tt", 2)) {
      if (!strncmp(v[i].id, "tt", 2)) snprintf(v[i].imdb, sizeof v[i].imdb, "%s", v[i].id);
      continue;
    }
    MapId *m = mapFind(v[i].tmdb, !strcmp(v[i].kind, "series"));
    if (m) { if (m->imdb[0] == 't') snprintf(v[i].imdb, sizeof v[i].imdb, "%s", m->imdb); }
    else missing++;
  }
  pthread_mutex_unlock(&mapLock);
  if (missing && keyIds()[0]) {
    pthread_mutex_t tr = PTHREAD_MUTEX_INITIALIZER;
    BatchIds l = { v, n, 0, &tr };
    pthread_t t[8]; int nt = 0;
    for (int k = 0; k < 8 && k < missing; k++)
      if (pthread_create(&t[nt], NULL, threadIds, &l) == 0) nt++;
    if (!nt) threadIds(&l);
    for (int k = 0; k < nt; k++) pthread_join(t[k], NULL);
    pthread_mutex_lock(&mapLock);
    mapWrite();
    pthread_mutex_unlock(&mapLock);
  }
}

// ---- personal rows -----------------------------------------------------------------
// WHY (Roro, 2026-12-11: "I don't find myself using it ... I want nice and
// relevant content there"). Netflix, Prime and Plex all open discovery with
// rows built from what you watched ("Top picks for you", "Because you watched
// X"); a page of the same global charts for everyone is what nobody opens.
// Seeds = the latest distinct titles in the person's Trakt history
// (/sync/history, the account's own token). TMDB's /recommendations of each
// seed then make the rows: "Because you watched <movie>", "Because you watched
// <show>", and "Top picks for you", the titles recommended by several of the
// recent seeds at once, ranked by how many and how high. No Trakt link = the
// rows stay hidden.
#define VT_SEEDS 8
typedef struct { long tmdb; int series2; char title_text[96]; } Seed;
static Seed seeds[VT_SEEDS];
static int nSeeds = -1;          // -1 = not read yet
static time_t seedsWhen;
static pthread_mutex_t seedsLock = PTHREAD_MUTEX_INITIALIZER;   // several workers ask at once

static void readSeeds(void) {    // with seedsLock held
  if (nSeeds >= 0 && time(NULL) - seedsWhen < 30 * 60) return;
  const char *cab[4];
  char aut[600], key2[160];
  nSeeds = 0;
  seedsWhen = time(NULL);
  if (!trakt_headers(cab, aut, sizeof aut, key2, sizeof key2)) return;
  char *body_text = net_download_with("https://api.trakt.tv/sync/history?limit=80", 12, cab);
  if (!body_text) { seedsWhen = time(NULL) - 29 * 60; return; }   // retry in a minute
  for (const char *p = js_root_array(body_text); p && nSeeds < VT_SEEDS; p = js_next(js_end(p))) {
    const char *f = js_end(p);
    char tp[12] = "";
    js_text(p, f, "type", tp, sizeof tp);
    int series2 = !strcmp(tp, "episode");
    const char *o = strstr(p, series2 ? "\"show\"" : "\"movie\"");
    if (!o || o > f || !(o = strchr(o, '{')) || o > f) continue;
    const char *of = js_end(o);
    Seed s; memset(&s, 0, sizeof s);
    s.series2 = series2;
    s.tmdb = (long)js_num(o, of, "tmdb", 0.0);
    js_text(o, of, "title", s.title_text, sizeof s.title_text);
    if (s.tmdb <= 0 || !s.title_text[0]) continue;
    int dup = 0;
    for (int j = 0; j < nSeeds; j++)
      if (seeds[j].tmdb == s.tmdb && seeds[j].series2 == s.series2) dup = 1;
    if (!dup) seeds[nSeeds++] = s;
  }
  free(body_text);
}

static int seedsCopy(Seed out[VT_SEEDS]) {
  int n;
  pthread_mutex_lock(&seedsLock);
  readSeeds();
  n = nSeeds > 0 ? nSeeds : 0;
  memcpy(out, seeds, sizeof seeds);
  pthread_mutex_unlock(&seedsLock);
  return n;
}

static int recommendations(const Seed *s, VItem *v, int max) {
  char url[400];
  snprintf(url, sizeof url, VT_TMDB "/%s/%ld/recommendations?api_key=%s&language=%s",
           s->series2 ? "tv" : "movie", s->tmdb, desc_key_tmdb(), desc_tmdb_lang());
  char *c = net_download(url, 12);
  int n = parseEm(MODE_TMDB, s->series2 ? "series" : "movie", c, v, 0, max);
  free(c);
  return n;
}

// "Because you watched": the latest movie (semente 0) or show (1).
static int because(int which, VItem **out, char *title_text, size_t nt) {
  *out = NULL;
  Seed latest[VT_SEEDS];
  int nLatest = seedsCopy(latest);
  const Seed *s = NULL;
  for (int i = 0; i < nLatest && !s; i++)
    if (latest[i].series2 == which) s = &latest[i];
  if (!s) return 0;
  VItem *v = calloc(VT_ITEMS, sizeof *v);
  if (!v) return 0;
  int n = recommendations(s, v, VT_ITEMS);
  if (!n) { free(v); return 0; }
  snprintf(title_text, nt, i18n("Because you watched %s"), s->title_text);
  *out = v;
  return n;
}

// "Top picks for you": recommendations of up to 6 recent seeds, merged. A
// title scores (21 - its rank) per seed that recommends it, so one that comes
// up for several of the things you watched lately wins. `kind` (0 both, 1 movies,
// 2 shows) and `genre` (a bit, 0 = any) leave the others out before the cut.
static int choicesOf(int kind, unsigned genre, VItem **out) {
  Seed latest[VT_SEEDS];
  int nLatest = seedsCopy(latest);
  *out = NULL;
  if (nLatest <= 0) return 0;
  int cap = 6 * 20;
  VItem *all = calloc((size_t)cap, sizeof *all), *one = calloc(20, sizeof *one);
  int *pts = calloc((size_t)cap, sizeof *pts), n = 0;
  if (!all || !one || !pts) { free(all); free(one); free(pts); return 0; }
  for (int s = 0; s < nLatest && s < 6; s++) {
    int k = recommendations(&latest[s], one, 20);
    for (int i = 0; i < k; i++) {
      int j = 0;
      while (j < n && !(all[j].tmdb == one[i].tmdb && !strcmp(all[j].kind, one[i].kind))) j++;
      int seed = 0;   // never recommend a seed back
      for (int q = 0; q < nLatest; q++)
        if (latest[q].tmdb == one[i].tmdb && latest[q].series2 == !strcmp(one[i].kind, "series")) seed = 1;
      if (seed) continue;
      if (kind && kind != (strcmp(one[i].kind, "series") ? 1 : 2)) continue;
      if (genre && !(one[i].genres & genre)) continue;
      if (j == n) {
        if (n >= cap) continue;
        all[n] = one[i]; pts[n] = 0;
        snprintf(all[n].because, sizeof all[n].because, "%s", latest[s].title_text);
        n++;
      }
      pts[j] += 21 - i;
    }
  }
  free(one);
  // Highest score first; ties keep the order they came in (the earlier seed).
  VItem *out2 = calloc(VT_ITEMS, sizeof *out2);
  int m = 0;
  while (out2 && m < VT_ITEMS) {
    int best = -1;
    for (int i = 0; i < n; i++)
      if (pts[i] > 0 && (best < 0 || pts[i] > pts[best])) best = i;
    if (best < 0) break;
    out2[m++] = all[best];
    pts[best] = 0;
  }
  free(all); free(pts);
  if (!m) { free(out2); return 0; }
  *out = out2;
  return m;
}
static int choices(VItem **out) { return choicesOf(0, 0, out); }

// ---- worker ------------------------------------------------------------------
static void *thread(void *u) {
  (void)u;
  pthread_mutex_lock(&lock);
  for (;;) {
    // Nearest unloaded row of the page on screen.
    VPage *pg = &page2[level];
    int best = -1, dist = 1 << 30;
    for (int i = 0; i < pg->n; i++) {
      VRow *fl = &pg->row_i[i];
      if (fl->state != E_EMPTY || (!fl->url[0] && fl->mode != MODE_CHOICES &&
                                    fl->mode != MODE_BECAUSE)) continue;
      int d = i - pg->line; if (d < 0) d = -d * 2;  // rows below first
      if (d < dist) { dist = d; best = i; }
    }
    if (best < 0) { pthread_cond_wait(&signal_, &lock); continue; }
    VRow *fl = &pg->row_i[best];
    fl->state = E_LOADING;
    char url[900], kindDefault[8], title_text[96] = "";
    int mode = fl->mode, niv = level, pages = fl->pages, seed = fl->seed;
    unsigned ger = gen;
    snprintf(url, sizeof url, "%s", fl->url);
    snprintf(kindDefault, sizeof kindDefault, "%s", fl->kindDefault);
    pthread_mutex_unlock(&lock);

    VItem *v = NULL;
    int n = 0;
    if (mode == MODE_CHOICES) n = choices(&v);
    else if (mode == MODE_BECAUSE) n = because(seed, &v, title_text, sizeof title_text);
    else {
      char *body_text = net_download(url, 12);
      n = parse(mode, kindDefault, body_text, &v);
      free(body_text);
      if (v && mode == MODE_TMDB && pages > 1 && n >= 15) {
        // Page 2: room for the titles you've already watched to drop out.
        char u2[920];
        snprintf(u2, sizeof u2, "%s&page=2", url);
        body_text = net_download(u2, 12);
        n = parseEm(mode, kindDefault, body_text, v, n, VT_ITEMS);
        free(body_text);
      }
    }
    if (v && mode != MODE_PROVIDERS) showcase_resolve(v, n);

    pthread_mutex_lock(&lock);
    if (ger == gen && niv == level && best < page2[niv].n &&
        page2[niv].row_i[best].state == E_LOADING) {
      VRow *target = &page2[niv].row_i[best];
      target->pend = v; target->pendN = n; target->pendReady = 1;
      snprintf(target->pendTitle, sizeof target->pendTitle, "%s", title_text);
    } else free(v);
  }
  return NULL;
}

static void wake(void) {
  if (!threadLive) {
    pthread_t t;
    if (pthread_create(&t, NULL, thread, NULL) == 0) { pthread_detach(t); threadLive = 1; }
  }
  pthread_cond_signal(&signal_);
}

// ---- page building (UI thread, under the lock) ---------------------------------
static void clearPage(VPage *pg) {
  for (int i = 0; i < pg->n; i++) {
    free(pg->row_i[i].it); free(pg->row_i[i].pend);
  }
  memset(pg, 0, sizeof *pg);
}

static VRow *newQueue(VPage *pg, int kind, const char *title_text, const char *source2) {
  if (pg->n >= VT_ROW_MAX) return NULL;
  VRow *f = &pg->row_i[pg->n++];
  memset(f, 0, sizeof *f);
  f->kind = kind;
  snprintf(f->title_text, sizeof f->title_text, "%s", title_text);
  snprintf(f->source2, sizeof f->source2, "%s", source2);
  if (kind != ROW_POSTER) f->state = kind == ROW_GENRES ? E_READY : E_EMPTY;
  return f;
}

static void queueTmdb(VPage *pg, const char *title_text, const char *kind,
                     const char *path_str, const char *extra) {
  const char *key2 = desc_key_tmdb();
  VRow *f = newQueue(pg, ROW_POSTER, title_text, "TMDB");
  if (!f) return;
  f->mode = MODE_TMDB;
  f->pages = 2;
  snprintf(f->kindDefault, sizeof f->kindDefault, "%s", kind);
  snprintf(f->url, sizeof f->url, VT_TMDB "%s?api_key=%s&language=%s%s",
           path_str, key2, desc_tmdb_lang(), extra ? extra : "");
}

static void today(char *dst, size_t n) {
  time_t t = time(NULL); struct tm tmv;
  if (localtime_r(&t, &tmv))
    snprintf(dst, n, "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
  else snprintf(dst, n, "2099-12-31");
}

static int hasKey(void) {
  const char *c = desc_key_tmdb();
  return c && c[0];
}

// Points the two "new on your services" rows at the marked services (or hides
// them when none is marked). Under the lock.
static void pointNew(void) {
  VPage *pg = &page2[0];
  char ids[VT_MY_MAX * 12 + 4] = "", d[16], ini[24], ini7[24];
  size_t k = 0;
  for (int i = 0; i < nMy; i++)
    k += (size_t)snprintf(ids + k, sizeof ids - k, "%s%ld", i ? "%7C" : "", my[i]);
  today(d, sizeof d);
  { time_t t = time(NULL) - 90 * 86400; struct tm tmv;
    localtime_r(&t, &tmv);
    snprintf(ini, sizeof ini, "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
    t = time(NULL) - 7 * 86400;
    localtime_r(&t, &tmv);
    snprintf(ini7, sizeof ini7, "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday); }
  for (int q = 0; q < 2; q++) {
    int i = q ? rowNewS : rowNewF;
    if (i < 0 || i >= pg->n) continue;
    VRow *f = &pg->row_i[i];
    free(f->it); f->it = NULL; f->n = 0;
    free(f->pend); f->pend = NULL; f->pendN = 0; f->pendReady = 0;
    f->col = 0; f->scrollX = 0; f->alpha = 0;
    if (!nMy) { f->url[0] = 0; f->state = E_READY; continue; }
    snprintf(f->source2, sizeof f->source2, "JustWatch via TMDB · %s", region);
    if (!q)
      // Digital release (type 4, any country) in the last 90 days AND on one
      // of my services in my region now: what just arrived for streaming.
      snprintf(f->url, sizeof f->url, VT_TMDB "/discover/movie?api_key=%s&language=%s"
               "&watch_region=%s&with_watch_providers=%s&with_watch_monetization_types=flatrate"
               "&with_release_type=4&release_date.gte=%s&release_date.lte=%s"
               "&sort_by=popularity.desc",
               desc_key_tmdb(), desc_tmdb_lang(), region, ids, ini, d);
    else
      // Shows with an episode out in the last week on one of my services.
      snprintf(f->url, sizeof f->url, VT_TMDB "/discover/tv?api_key=%s&language=%s"
               "&watch_region=%s&with_watch_providers=%s&with_watch_monetization_types=flatrate"
               "&air_date.gte=%s&air_date.lte=%s&sort_by=popularity.desc",
               desc_key_tmdb(), desc_tmdb_lang(), region, ids, ini7, d);
    f->state = E_EMPTY;
  }
}

static void buildMain(void) {
  VPage *pg = &page2[0];
  clearPage(pg);
  rowNewF = rowNewS = -1;
  char reg[48];
  snprintf(reg, sizeof reg, "&region=%s", region);
  if (hasKey()) {
    snprintf(pg->eyebrow, sizeof pg->eyebrow, "%s", "DISCOVER");
    // Top 10 today, ranked like the Home's Top 10 row (big numerals).
    queueTmdb(pg, "Top 10 today", "movie", "/trending/all/day", NULL);
    if (pg->n) { pg->row_i[pg->n - 1].pages = 1; pg->row_i[pg->n - 1].top = 1; }
    // Personal rows from the Trakt history (hidden without a Trakt link).
    { VRow *e = newQueue(pg, ROW_POSTER, "Top picks for you", "Trakt + TMDB");
      if (e) { e->mode = MODE_CHOICES; snprintf(e->kindDefault, sizeof e->kindDefault, "movie"); } }
    VRow *s = newQueue(pg, ROW_SERVICES, "Streaming services", "JustWatch via TMDB");
    if (s) {
      s->mode = MODE_PROVIDERS;
      snprintf(s->url, sizeof s->url,
               VT_TMDB "/watch/providers/movie?api_key=%s&language=%s&watch_region=%s",
               desc_key_tmdb(), desc_tmdb_lang(), region);
    }
    readMy();
    rowNewF = pg->n;
    queueTmdb(pg, "New movies on your services", "movie", "/discover/movie", NULL);
    rowNewS = pg->n;
    queueTmdb(pg, "New episodes on your services", "series", "/discover/tv", NULL);
    pointNew();
    for (int q = 0; q < 2; q++) {
      VRow *b = newQueue(pg, ROW_POSTER, q ? "Because you watched a show" : "Because you watched a movie",
                         "Trakt + TMDB");
      if (b) { b->mode = MODE_BECAUSE; b->seed = q;
               snprintf(b->kindDefault, sizeof b->kindDefault, "%s", q ? "series" : "movie"); }
    }
    queueTmdb(pg, "Popular movies", "movie", "/movie/popular", reg);
    queueTmdb(pg, "Popular shows", "series", "/tv/popular", NULL);
    queueTmdb(pg, "In cinemas now", "movie", "/movie/now_playing", reg);
    queueTmdb(pg, "Shows on the air", "series", "/tv/on_the_air", NULL);
    newQueue(pg, ROW_GENRES, "Genres", "TMDB");
    queueTmdb(pg, "Top rated movies", "movie", "/movie/top_rated", reg);
    queueTmdb(pg, "Top rated shows", "series", "/tv/top_rated", NULL);
    queueTmdb(pg, "Coming soon to cinemas", "movie", "/movie/upcoming", reg);
    // Hidden gems: well rated, few votes, recent.
    char extra[200], d[16];
    today(d, sizeof d);
    snprintf(extra, sizeof extra,
             "&sort_by=vote_average.desc&vote_count.gte=150&vote_count.lte=1500"
             "&primary_release_date.gte=2015-01-01&primary_release_date.lte=%s", d);
    queueTmdb(pg, "Hidden gems", "movie", "/discover/movie", extra);
  } else {
    // No TMDB key: the person's own addon catalogs, named by addon.
    snprintf(pg->eyebrow, sizeof pg->eyebrow, "%s", "DISCOVER");
    const char *kinds[2] = {"movie", "series"};
    for (int k = 0; k < 2; k++)
      for (int i = 0; i < desc_discover_n(kinds[k]) && pg->n < VT_ROW_MAX; i++) {
        DescCatalog c;
        if (!desc_discover_item(kinds[k], i, &c)) continue;
        const char *base = addons_base(c.addon);
        if (!base || !base[0]) continue;
        VRow *f = newQueue(pg, ROW_POSTER, c.name_str, c.nameAddon);
        if (!f) break;
        f->mode = MODE_ADDON;
        snprintf(f->kindDefault, sizeof f->kindDefault, "%s", kinds[k]);
        snprintf(f->url, sizeof f->url, "%s/catalog/%s/%s.json", base, kinds[k], c.id);
      }
  }
}

// Level 1 page for a streaming service or a genre.
static void buildService(const VItem *s) {
  VPage *pg = &page2[1];
  clearPage(pg);
  snprintf(pg->title_text, sizeof pg->title_text, "%s", s->title_text);
  snprintf(pg->eyebrow, sizeof pg->eyebrow, "%s", "STREAMING SERVICE");
  char base[160], extra[400], d[16];
  today(d, sizeof d);
  snprintf(base, sizeof base, "&watch_region=%s&with_watch_providers=%ld"
           "&with_watch_monetization_types=flatrate", region, s->tmdb);
  snprintf(extra, sizeof extra, "%s&sort_by=popularity.desc", base);
  queueTmdb(pg, "Popular movies", "movie", "/discover/movie", extra);
  queueTmdb(pg, "Popular shows", "series", "/discover/tv", extra);
  snprintf(extra, sizeof extra, "%s&sort_by=primary_release_date.desc"
           "&vote_count.gte=20&primary_release_date.lte=%s", base, d);
  queueTmdb(pg, "New movies", "movie", "/discover/movie", extra);
  snprintf(extra, sizeof extra, "%s&sort_by=first_air_date.desc"
           "&vote_count.gte=10&first_air_date.lte=%s", base, d);
  queueTmdb(pg, "New shows", "series", "/discover/tv", extra);
  snprintf(extra, sizeof extra, "%s&sort_by=vote_average.desc&vote_count.gte=500", base);
  queueTmdb(pg, "Top rated movies", "movie", "/discover/movie", extra);
  snprintf(extra, sizeof extra, "%s&sort_by=vote_average.desc&vote_count.gte=200", base);
  queueTmdb(pg, "Top rated shows", "series", "/discover/tv", extra);
  for (int i = 0; i < pg->n; i++)
    snprintf(pg->row_i[i].source2, sizeof pg->row_i[i].source2, "TMDB · %s · %s", s->title_text, region);
}

static void buildGenre(int g) {
  VPage *pg = &page2[1];
  clearPage(pg);
  snprintf(pg->title_text, sizeof pg->title_text, "%s", GENRES[g].name_str);
  snprintf(pg->eyebrow, sizeof pg->eyebrow, "%s", "GENRE");
  char extra[300], d[16];
  today(d, sizeof d);
  int f = GENRES[g].movie, s = GENRES[g].series2;
  snprintf(extra, sizeof extra, "&with_genres=%d&sort_by=popularity.desc", f);
  queueTmdb(pg, "Popular movies", "movie", "/discover/movie", extra);
  if (s) {
    snprintf(extra, sizeof extra, "&with_genres=%d&sort_by=popularity.desc", s);
    queueTmdb(pg, "Popular shows", "series", "/discover/tv", extra);
  }
  snprintf(extra, sizeof extra, "&with_genres=%d&sort_by=primary_release_date.desc"
           "&vote_count.gte=50&primary_release_date.lte=%s", f, d);
  queueTmdb(pg, "New movies", "movie", "/discover/movie", extra);
  snprintf(extra, sizeof extra, "&with_genres=%d&sort_by=vote_average.desc&vote_count.gte=1000", f);
  queueTmdb(pg, "Top rated movies", "movie", "/discover/movie", extra);
  if (s) {
    snprintf(extra, sizeof extra, "&with_genres=%d&sort_by=vote_average.desc&vote_count.gte=300", s);
    queueTmdb(pg, "Top rated shows", "series", "/discover/tv", extra);
  }
}

// ---- row helpers ---------------------------------------------------------------
// Rows that failed or came back empty disappear from the page.
static int rowVisible(const VRow *f) {
  if (f->kind == ROW_GENRES) return 1;
  if (f->state == E_ERROR) return 0;
  if (f->state == E_READY && f->n == 0 && f->kind != ROW_SERVICES) return 0;
  return 1;
}
static int nServices(const VRow *f) { return f->n + 1; }   // + region tile
static int rowN(const VRow *f) {
  return f->kind == ROW_GENRES ? N_GENRES
       : f->kind == ROW_SERVICES ? nServices(f) : f->n;
}
static float cardW(const VRow *f) {
  return f->kind == ROW_GENRES ? VT_TILE_W : f->kind == ROW_SERVICES ? VT_SERV_W : VT_POSTER_W;
}
static float cardH(const VRow *f) {
  return f->kind == ROW_GENRES ? VT_TILE_H : f->kind == ROW_SERVICES ? VT_SERV_W : VT_POSTER_H;
}
static float rowHeight(const VRow *f) { return VT_TITLE_H + cardH(f) + VT_BETWEEN; }

static void ensureLineVisible(VPage *pg, int dir) {
  if (!pg->n) return;
  if (pg->line >= pg->n) pg->line = pg->n - 1;
  if (pg->line < 0) pg->line = 0;
  int l = pg->line;
  while (l >= 0 && l < pg->n && !rowVisible(&pg->row_i[l])) l += dir ? dir : 1;
  if (l < 0 || l >= pg->n) {
    l = pg->line;
    while (l >= 0 && l < pg->n && !rowVisible(&pg->row_i[l])) l -= dir ? dir : 1;
  }
  if (l >= 0 && l < pg->n) pg->line = l;
}

// ---- public -------------------------------------------------------------------
void showcase_start(void) {
  quit = 0; request = -1;
  listRegion = 0;
  pthread_mutex_lock(&lock);
  if (!started) {
    readRegion();
    gen++;
    level = 0;
    buildMain();
    started = 1;
  } else if (page2[0].n == 0 || (!hasKey() && page2[0].n < 2)) {
    // Addon catalogs may have arrived since the last visit.
    gen++;
    level = 0;
    buildMain();
  }
  // Coming back to the tab lands on the main page, where you left it.
  if (level == 1) { level = 0; gen++; clearPage(&page2[1]); }
  for (int i = 0; i < page2[0].n; i++)
    if (page2[0].row_i[i].state == E_LOADING) page2[0].row_i[i].state = E_EMPTY;
  levelAlpha = 0.0f;
  pthread_mutex_unlock(&lock);
  wake();
}

int showcase_wants_quit(void) { int v = quit; quit = 0; return v; }
int showcase_asked_open(int *idx_) {
  if (request < 0) return 0;
  if (idx_) *idx_ = request;
  request = -1;
  return 1;
}

int showcase_item_index(const ShowcaseItem *v) {
  CatItem c;
  memset(&c, 0, sizeof c);
  // The IMDb id when known: the title opens like a Home card (addons, Cinemeta
  // and the watched/rating lookups all key on it) instead of via tmdb:<n>.
  snprintf(c.imdb, sizeof c.imdb, "%s", v->imdb[0] ? v->imdb : v->id);
  c.tmdb = v->tmdb;
  snprintf(c.kind, sizeof c.kind, "%s", v->kind);
  snprintf(c.title_text, sizeof c.title_text, "%s", v->title_text);
  snprintf(c.poster, sizeof c.poster, "%s", v->poster);
  snprintf(c.backdrop, sizeof c.backdrop, "%s", v->bg[0] ? v->bg : v->poster);
  if (v->bg[0] && v->tmdb) snprintf(c.backdropTmdb, sizeof c.backdropTmdb, "%s", v->bg);
  snprintf(c.meta, sizeof c.meta, "%s", v->year);
  snprintf(c.synopsis, sizeof c.synopsis, "%s", v->synopsis);
  snprintf(c.genre_name, sizeof c.genre_name, "%s%s%s",
           i18n(!strcmp(v->kind, "series") ? "TV Show" : "Movie"),
           v->genre_name[0] ? " \xc2\xb7 " : "", v->genre_name);
  c.rating = v->rating;
  int idx = cat_index_by_imdb(c.imdb);
  if (idx < 0) idx = cat_append(&c);
  return idx;
}
static void openItem(const VItem *v) {
  int idx = showcase_item_index(v);
  if (idx >= 0) request = idx;
}

static void swapRegion(int i) {
  if (i < 0 || i >= N_REGIONS) return;
  snprintf(region, sizeof region, "%s", REGIONS[i].cod);
  data_write("vitrine-regiao.txt", region);
  pthread_mutex_lock(&lock);
  int line = page2[0].line, col[VT_ROW_MAX];
  for (int k = 0; k < VT_ROW_MAX; k++) col[k] = k < page2[0].n ? page2[0].row_i[k].col : 0;
  gen++;
  buildMain();
  page2[0].line = line;
  for (int k = 0; k < page2[0].n; k++) page2[0].row_i[k].col = col[k];
  pthread_mutex_unlock(&lock);
  wake();
}

static void enter(void) {
  VPage *pg = &page2[level];
  if (!pg->n) return;
  VRow *f = &pg->row_i[pg->line];
  int c = f->col;
  if (f->kind == ROW_POSTER) {
    if (c < f->n) openItem(&f->it[c]);
    return;
  }
  if (level != 0) return;
  if (f->kind == ROW_SERVICES && c == f->n) {
    listRegion = 1;
    cursorRegion = 0;
    for (int i = 0; i < N_REGIONS; i++) if (!strcmp(REGIONS[i].cod, region)) cursorRegion = i;
    return;
  }
  pthread_mutex_lock(&lock);
  gen++;
  if (f->kind == ROW_SERVICES && c < f->n) buildService(&f->it[c]);
  else if (f->kind == ROW_GENRES) buildGenre(c);
  else { pthread_mutex_unlock(&lock); return; }
  level = 1;
  levelAlpha = 0.0f;
  pthread_mutex_unlock(&lock);
  wake();
}

static void go_back(void) {
  pthread_mutex_lock(&lock);
  gen++;
  clearPage(&page2[1]);
  level = 0;
  levelAlpha = 0.0f;
  // Rows of the main page that were mid-download when we left get asked again.
  for (int i = 0; i < page2[0].n; i++)
    if (page2[0].row_i[i].state == E_LOADING) page2[0].row_i[i].state = E_EMPTY;
  pthread_mutex_unlock(&lock);
  wake();
}

static int focusEmService(void) {
  if (level || listRegion || !page2[0].n) return 0;
  const VRow *f = &page2[0].row_i[page2[0].line];
  return f->kind == ROW_SERVICES && f->col < f->n;
}

static void toggleMy(void) {
  const VRow *f = &page2[0].row_i[page2[0].line];
  long id = f->it[f->col].tmdb;
  int i;
  for (i = 0; i < nMy && my[i] != id; i++) {}
  if (i < nMy) { memmove(&my[i], &my[i + 1], sizeof my[0] * (size_t)(nMy - i - 1)); nMy--; }
  else if (nMy < VT_MY_MAX) my[nMy++] = id;
  writeMy();
  pthread_mutex_lock(&lock);
  pointNew();
  pthread_mutex_unlock(&lock);
  wake();
}

void showcase_event(const SDL_Event *e) {
  // OK on a service tile acts on RELEASE: a short press opens the service,
  // holding it (NV_HOLD_MS, checked in showcase_update) marks it as mine.
  if (e->type == SDL_KEYUP &&
      (e->key.keysym.sym == SDLK_RETURN || e->key.keysym.sym == SDLK_KP_ENTER)) {
    if (okSince) {
      int consumed = okConsumed;
      okSince = 0; okConsumed = 0;
      if (!consumed && focusEmService()) enter();
    }
    return;
  }
  if (e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;
  if (k != SDLK_RETURN && k != SDLK_KP_ENTER) { okSince = 0; okConsumed = 0; }
  int back = k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
             e->key.keysym.scancode == NV_SCANCODE_BACK;
  if (listRegion) {
    if (back) listRegion = 0;
    else if (k == SDLK_UP && cursorRegion > 0) cursorRegion--;
    else if (k == SDLK_DOWN && cursorRegion + 1 < N_REGIONS) cursorRegion++;
    else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      listRegion = 0;
      if (strcmp(REGIONS[cursorRegion].cod, region)) swapRegion(cursorRegion);
    }
    return;
  }
  VPage *pg = &page2[level];
  if (back) { if (level) go_back(); else quit = 1; return; }
  if (!pg->n) { if (k == SDLK_UP) quit = 1; return; }
  VRow *f = &pg->row_i[pg->line];
  if (k == SDLK_LEFT && f->col > 0) f->col--;
  else if (k == SDLK_RIGHT && f->col + 1 < rowN(f)) f->col++;
  else if (k == SDLK_DOWN || k == SDLK_UP) {
    int d = k == SDLK_DOWN ? 1 : -1, l = pg->line + d;
    while (l >= 0 && l < pg->n && !rowVisible(&pg->row_i[l])) l += d;
    if (l >= 0 && l < pg->n) {
      pthread_mutex_lock(&lock);
      pg->line = l;
      pthread_mutex_unlock(&lock);
      wake();
    } else if (d < 0) quit = 1;   // UP on the first row: the top bar
  } else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    if (focusEmService()) {
      if (!okSince) { okSince = SDL_GetTicks(); if (!okSince) okSince = 1; okConsumed = 0; }
    } else if (!e->key.repeat) enter();
  }
}

static void howItem(const VItem *v, CatItem *c);
void showcase_update(float dt, Uint32 now) {
  VPage *pg = &page2[level];
  if (okSince && !okConsumed && now - okSince >= NV_HOLD_MS) {
    okConsumed = 1;
    if (focusEmService()) toggleMy();
  }
  // Adopt finished downloads.
  pthread_mutex_lock(&lock);
  for (int i = 0; i < pg->n; i++) {
    VRow *f = &pg->row_i[i];
    if (!f->pendReady) continue;
    free(f->it);
    f->it = f->pend; f->n = f->pendN;
    f->pend = NULL; f->pendN = 0; f->pendReady = 0;
    if (f->pendTitle[0]) snprintf(f->title_text, sizeof f->title_text, "%s", f->pendTitle);
    f->availReady = f->availConf = 0;
    if (f->kind == ROW_POSTER && f->it && !f->top) {
      // Discovery is for what you haven't seen (Netflix, Reelgood, JustWatch
      // all drop or bury watched titles): fully watched ones leave the row.
      static CatItem ci;
      int m = 0;
      for (int c = 0; c < f->n; c++) {
        howItem(&f->it[c], &ci);
        if (cat_item_watched(&ci)) continue;
        if (m != c) f->it[m] = f->it[c];
        m++;
      }
      f->n = m > VT_ITEMS / 2 ? VT_ITEMS / 2 : m;   // 20 cards a row, as before
      if (!f->n) { free(f->it); f->it = NULL; }
    } else if (f->top && f->n > VT_TOP) f->n = VT_TOP;
    f->state = f->it || f->kind == ROW_SERVICES ? E_READY : E_ERROR;
    if (f->col >= rowN(f)) f->col = rowN(f) ? rowN(f) - 1 : 0;
  }
  pthread_mutex_unlock(&lock);
  // The focused row may just have vanished (no results).
  if (pg->n && !rowVisible(&pg->row_i[pg->line])) ensureLineVisible(pg, 1);

  // Availability preload, as on the Home: every card of the focused row and
  // of the two rows below / one above, nearest to the focus first.
  if (pg->n && pg->line < pg->n &&
      avail_wants_candidates(now, 800000 + level * 50000 + pg->line * 500 + pg->row_i[pg->line].col)) {
    static CatItem ci;
    for (int i = pg->line - 1; i <= pg->line + 2; i++) {
      if (i < 0 || i >= pg->n) continue;
      VRow *f = &pg->row_i[i];
      if (f->kind != ROW_POSTER || f->state != E_READY || !f->it) continue;
      int dr = i > pg->line ? i - pg->line : (pg->line - i) * 2;
      for (int c = 0; c < f->n; c++) {
        int dc = i == pg->line ? (c > f->col ? c - f->col : f->col - c) : c;
        howItem(&f->it[c], &ci);
        avail_candidate(&ci, dr * 100 + dc);
      }
    }
    avail_step();
  }
  levelAlpha = anim_spring(levelAlpha, 1.0f, dt, 14.0f);
  listAlpha = anim_spring(listAlpha, listRegion ? 1.0f : 0.0f, dt, 24.0f);
  // Vertical: the focused row sits at VT_LINES_Y.
  float y = 0, targetY = 0;
  for (int i = 0; i < pg->n; i++) {
    if (!rowVisible(&pg->row_i[i])) continue;
    if (i == pg->line) targetY = y;
    y += rowHeight(&pg->row_i[i]);
  }
  pg->scrollY = anim_spring2(&pg->velY, pg->scrollY, targetY, dt, NV_SPRING2_SCROLL);
  for (int i = 0; i < pg->n; i++) {
    VRow *f = &pg->row_i[i];
    int n = rowN(f);
    // Horizontal: Netflix-anchored, the focused card stays in the first slot
    // (same as Home rows) until the row runs out.
    float step = cardW(f) + VT_GAP;
    float maxX = n * step - VT_GAP - (NV_SCREEN_W - 2 * VT_X);
    if (maxX < 0) maxX = 0;
    float target = f->col * step;
    if (target > maxX) target = maxX;
    f->scrollX = anim_spring2(&f->velX, f->scrollX, target, dt, NV_SPRING2_SCROLL);
    int ready = f->state == E_READY;
    f->alpha = anim_spring(f->alpha, ready ? 1.0f : 0.0f, dt, 10.0f);
    int nf = n < (int)(sizeof f->focus / sizeof f->focus[0]) ? n : (int)(sizeof f->focus / sizeof f->focus[0]);
    for (int c = 0; c < nf; c++) {
      int foc = i == pg->line && c == f->col && !listRegion;
      f->focus[c] = anim_spring(f->focus[c], foc ? 1.0f : 0.0f, dt,
                             foc ? NV_SPRING_FOCUS : 18.0f);
    }
  }
}

// ---- drawing ------------------------------------------------------------------
static void text(TxtStyle e, const char *s, float x, float y, float maxW,
                  int color, float a) {
  if (!s || !s[0] || a <= .01f) return;
  TxtLine t = txt_line_cut(e, s, color, color, color, 255, maxW);
  txt_draw_alpha(t, x, y, a);
}

// Big art behind the info block: the focused title's backdrop, crossfaded.
static char bgCurrent[300], bgPrev[300];
static float bgMix = 1.0f;
static void drawBg(const char *url, float dt) {
  if (strcmp(url ? url : "", bgCurrent)) {
    snprintf(bgPrev, sizeof bgPrev, "%s", bgCurrent);
    snprintf(bgCurrent, sizeof bgCurrent, "%s", url ? url : "");
    bgMix = 0.0f;
  }
  GLuint ta = bgCurrent[0] ? tex_get_larg(bgCurrent, 1280) : 0;
  // No art to show (a service or genre tile): the old one fades out.
  if (ta || !bgCurrent[0]) bgMix = anim_spring(bgMix, 1.0f, dt, 7.0f);
  GfxRect r = {NV_SCREEN_W - 1280.0f, 0, 1280.0f, 720.0f};
  GLuint tb = bgPrev[0] ? tex_get_larg(bgPrev, 1280) : 0;
  if (tb && bgMix < .99f) gfx_rect(r, tb, GFX_HERO, 0, 0, 0, 0, 0, 0, 0, 1.0f - bgMix);
  if (ta) gfx_rect(r, ta, GFX_HERO, 0, 0, 0, 0, 0, 0, 0, bgMix);
  // Left and bottom fades into the page colour so text always sits on dark.
  gfx_rect((GfxRect){0, 0, NV_SCREEN_W, 760}, 0, GFX_VEIL, 0, 0, 0, 0, .028f, .028f, .03f, .55f);
  gfx_rect((GfxRect){0, 380, NV_SCREEN_W, 360}, 0, GFX_VEIL_LOW, 0, 0, 0, 0,
           .028f, .028f, .03f, 1);
  gfx_color((GfxRect){0, 738, NV_SCREEN_W, NV_SCREEN_H - 738}, 0, .028f, .028f, .03f, 1);
}

static const char *labelKind(const char *t) {
  return !strcmp(t, "series") ? "TV Show" : "Movie";
}

static void drawInfo(const VPage *pg, float a) {
  float x = VT_X, y = 150;
  char under[160];
  if (level) snprintf(under, sizeof under, "%s  ·  %s", i18n(pg->eyebrow), i18n(pg->title_text));
  else snprintf(under, sizeof under, "%s", i18n(pg->eyebrow));
  float ar, ag, ab; settings_accent(&ar, &ag, &ab);
  {
    TxtLine t = txt_line(TXT_CAPTION2, under, 255, 255, 255, 255);
    gfx_color((GfxRect){x, y + (t.h - 22) * .5f, 5, 22}, 0, ar, ag, ab, a);
    txt_draw_alpha(t, x + 16, y, a * .8f);
  }
  y += 44;
  if (!pg->n) return;
  const VRow *f = &pg->row_i[pg->line];
  char meta[200] = "", synopsis[520] = "", source2[200] = "";
  const char *title_text = "";
  int ratingImdb = 0;
  if (f->kind == ROW_POSTER && f->col < f->n && f->it) {
    const VItem *v = &f->it[f->col];
    static CatItem ci;
    title_text = v->title_text;
    snprintf(meta, sizeof meta, "%s", i18n(labelKind(v->kind)));
    if (v->year[0]) snprintf(meta + strlen(meta), sizeof meta - strlen(meta), "  ·  %s", v->year);
    // The IMDb badge, from the same dataset as the Home hero (imdbep), once
    // the card's IMDb id is known. TMDB's own score only when IMDb has none.
    howItem(v, &ci);
    if (f->mode == MODE_ADDON) ci.rating = v->rating;   // an addon's imdbRating
    if (badge_imdb_visible() && !strncmp(ci.imdb, "tt", 2)) ratingImdb = imdb_ep_rating_item(&ci);
    if (ratingImdb <= 0 && v->rating > 0 && f->mode != MODE_ADDON)
      snprintf(meta + strlen(meta), sizeof meta - strlen(meta), "  ·  TMDB %.1f", v->rating / 10.0);
    snprintf(synopsis, sizeof synopsis, "%s", v->synopsis);
  } else if (f->kind == ROW_SERVICES) {
    if (f->col < f->n && f->it) {
      title_text = f->it[f->col].title_text;
      snprintf(meta, sizeof meta, i18n("Streaming service  ·  %s"), i18n(nameRegion(region)));
      snprintf(synopsis, sizeof synopsis, i18n("Popular, new and top rated movies and shows included with %s in %s."),
               title_text, i18n(nameRegion(region)));
    } else {
      title_text = i18n("Region");
      snprintf(meta, sizeof meta, "%s (%s)", i18n(nameRegion(region)), region);
      snprintf(synopsis, sizeof synopsis, "%s",
               i18n("Services and what they carry change from country to country. OK to pick another region."));
    }
  } else if (f->kind == ROW_GENRES) {
    title_text = i18n(GENRES[f->col].name_str);
    snprintf(meta, sizeof meta, "%s", i18n(GENRES[f->col].series2 ? "Movies and shows" : "Movies"));
    snprintf(synopsis, sizeof synopsis, "%s", i18n("Popular, new and top rated in this genre."));
  } else if (f->state != E_READY) {
    title_text = i18n(f->title_text);
  }
  snprintf(source2, sizeof source2, i18n("Source: %s"), f->source2);
  text(TXT_TITLE2, title_text, x, y, 1000, 250, a);
  y += 74;
  if (meta[0] && a > .01f) {
    TxtLine ml = txt_line_cut(TXT_HERO_META, meta, 200, 200, 200, 255, 1000);
    txt_draw_alpha(ml, x, y, a);
    if (ratingImdb > 0) badge_imdb(x + ml.w + 18, y + (ml.h - BADGE_H) * .5f, ratingImdb, 0, a);
  }
  y += 40;
  if (synopsis[0])
    txt_block(TXT_DET_SIN, synopsis, 214, 216, 220, x, y, 820, 36, a * .92f, 3);
  // Source chip, bottom of the block.
  TxtLine fl = txt_line(TXT_CAPTION2, source2, 255, 255, 255, 255);
  GfxRect chip = {x, 432, fl.w + 28, fl.h + 12};
  gfx_color(chip, .5f, 1, 1, 1, .10f * a);
  txt_draw_alpha(fl, x + 14, 438, a * .78f);
}

// The card as a catalogue item, for the shared labels (watched check,
// availability badge, new episode): the same ids Home's TMDB rows use.
static void howItem(const VItem *v, CatItem *c) {
  memset(c, 0, sizeof *c);
  snprintf(c->imdb, sizeof c->imdb, "%s", v->imdb[0] ? v->imdb : v->id);
  c->tmdb = v->tmdb;
  snprintf(c->kind, sizeof c->kind, "%s", v->kind);
  snprintf(c->title_text, sizeof c->title_text, "%s", v->title_text);
  snprintf(c->meta, sizeof c->meta, "%s", v->year);
}

// Availability badges show for a whole row at once, once every card of it has
// an answer, with one 320 ms fade (Home's lineAvailAlpha: no label pop-in).
static float rowAvailAlpha(VRow *f, Uint32 now) {
  if (f->kind != ROW_POSTER || f->state != E_READY || !f->it) return 0.0f;
  if (!f->availReady && (!f->availConf || now - f->availConf >= 300u)) {
    static CatItem ci;
    int all = f->n > 0;
    f->availConf = now | 1u;
    for (int c = 0; c < f->n && all; c++) {
      howItem(&f->it[c], &ci);
      all = avail_answered(&ci);
    }
    if (all) f->availReady = now ? now : 1u;
  }
  if (!f->availReady) return 0.0f;
  float t = (float)(now - f->availReady) / 320.0f;
  return t >= 1.0f ? 1.0f : t < 0.0f ? 0.0f : t * t * (3.0f - 2.0f * t);
}

static void drawPoster(const VRow *f, int c, GfxRect r, float alpha, float focus, float availA) {
  const VItem *v = &f->it[c];
  static CatItem ci;   // big: not on the stack every card
  GLuint t = v->poster[0] ? tex_get_larg(v->poster, r.w * 1.1f) : 0;
  if (t) {
    gfx_tex_aspect_current = tex_aspect(v->poster);
    gfx_rect(r, t, GFX_CARD, focus, 0, 0, .06f, 0, 0, 0, alpha);
    gfx_tex_aspect_current = 0;
  } else if (v->poster[0] && !tex_failed(v->poster)) {
    // Still on its way: the shimmering skeleton, not a "missing" tile.
    gfx_skeleton(r, .06f, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G, NV_COLOR_SKELETON_B, alpha);
  } else if (settings_style16()) {
    art_missing_draw(r, .06f, v->title_text, 1, alpha);
  } else {
    gfx_color(r, .06f, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G, NV_COLOR_SKELETON_B, alpha);
    txt_block(TXT_CAPTION, v->title_text, 230, 230, 232, r.x + 14, r.y + r.h - 70, r.w - 28, 28, alpha, 2);
  }
  // Same labels as the Home cards: watched check, availability (row fade),
  // new episode.
  howItem(v, &ci);
  card_watched_draw(&ci, r.x, r.y, r.w, alpha);
  avail_draw(&ci, r.x, r.y, r.w, focus, alpha * availA);
  new_episode_draw(&ci, r.x, r.y, r.w, r.h, alpha);
  if (f->top) {   // Top 10: the Home's outlined rank numeral
    char rank[8];
    snprintf(rank, sizeof rank, "%d", c + 1);
    TxtLine num = txt_line(TXT_RANK, rank, 240, 241, 245, 255);
    TxtLine ink = txt_line(TXT_RANK, rank, 16, 17, 20, 255);
    float nx = r.x - 12, ny = r.y + r.h - num.h - 8;
    for (int dx = -2; dx <= 2; dx += 2)
      for (int dy = -2; dy <= 2; dy += 2) txt_draw_alpha(num, nx + dx, ny + dy, alpha);
    txt_draw_alpha(ink, nx, ny, alpha);
  }
}

static void drawService(const VRow *f, int c, GfxRect r, float alpha) {
  if (c >= f->n) {   // region tile
    gfx_color(r, .12f, .16f, .16f, .18f, alpha);
    gfx_ring(r, .12f, 1.0f, 1, 1, 1, .14f * alpha);
    TxtLine a = txt_line(TXT_HEADLINE, region, 255, 255, 255, 255);
    txt_draw_alpha(a, r.x + (r.w - a.w) * .5f, r.y + r.h * .5f - a.h + 4, alpha);
    TxtLine b = txt_line(TXT_CAPTION2, "Region", 190, 192, 196, 255);
    txt_draw_alpha(b, r.x + (r.w - b.w) * .5f, r.y + r.h * .5f + 10, alpha);
    return;
  }
  const VItem *v = &f->it[c];
  GLuint t = v->poster[0] ? tex_get_larg(v->poster, r.w) : 0;
  if (t) {
    gfx_tex_aspect_current = 1.0f;
    gfx_rect(r, t, GFX_CARD, 0, 0, 0, .12f, 0, 0, 0, alpha);
    gfx_tex_aspect_current = 0;
  } else {
    int k = serviceKnown((int)v->tmdb);
    float cr = k >= 0 ? SERVICES_KNOWN[k].r : .2f;
    float cg = k >= 0 ? SERVICES_KNOWN[k].g : .2f;
    float cb = k >= 0 ? SERVICES_KNOWN[k].b : .2f;
    gfx_color(r, .12f, cr, cg, cb, alpha);
    txt_block(TXT_BODY, v->title_text, 255, 255, 255, r.x + 16, r.y + r.h * .5f - 16,
              r.w - 32, 30, alpha, 2);
  }
  if (ehMy(v->tmdb)) {   // one of my services: accent disc with a check
    float ar, ag, ab, d = 34.0f;
    settings_accent(&ar, &ag, &ab);
    GfxRect b = {r.x + r.w - d - 10, r.y + 10, d, d};
    gfx_color(b, .5f, ar, ag, ab, alpha);
    float ink = settings_accent_ink(NULL, NULL, NULL);
    gfx_icon((GfxRect){b.x + 5, b.y + 5, d - 10, d - 10}, "check", ink, ink, ink, alpha);
  }
}

static void drawGenre(int g, GfxRect r, float alpha) {
  gfx_color(r, .08f, GENRES[g].r * .85f, GENRES[g].g * .85f, GENRES[g].b * .85f, alpha);
  // Soft dark ramp at the bottom so the label reads on any colour.
  gfx_rect(r, 0, GFX_VEIL_LOW, 0, 0, 0, .08f, 0, 0, 0, .55f * alpha);
  TxtLine t = txt_line(TXT_HEADLINE, GENRES[g].name_str, 255, 255, 255, 255);
  txt_draw_alpha(t, r.x + 22, r.y + r.h - t.h - 18, alpha);
}

void showcase_draw(Uint32 now) {
  static Uint32 before;
  float dt = before ? (now - before) / 1000.0f : 0.016f;
  if (dt > .1f) dt = .1f;
  before = now;
  VPage *pg = &page2[level];
  gfx_color((GfxRect){0, 0, NV_SCREEN_W, NV_SCREEN_H}, 0, .028f, .028f, .03f, 1);

  // Backdrop of what's focused (titles only).
  const char *bg = "";
  if (pg->n) {
    const VRow *f = &pg->row_i[pg->line];
    if (f->kind == ROW_POSTER && f->col < f->n && f->it)
      bg = f->it[f->col].bg[0] ? f->it[f->col].bg : "";
  }
  drawBg(bg, dt);

  float a = levelAlpha;
  drawInfo(pg, a);

  if (!pg->n) {
    if (hasKey() && settings_style16()) {
      left_row(VT_X, VT_LINES_Y, 190.0f, 285.0f, 24.0f, 10, 12.0f, a * 0.9f);
      left_row(VT_X, VT_LINES_Y + 400.0f, 190.0f, 285.0f, 24.0f, 10, 12.0f, a * 0.6f);
    } else
    text(TXT_CALLOUT, hasKey() ? "Loading…" : "Waiting for the addons' catalogs…",
          VT_X, VT_LINES_Y + 40, 1200, 190, a);
  }

  // Rows. Rows above the focused one slide up and fade out under the info.
  float y = VT_LINES_Y - pg->scrollY;
  gfx_crop(0, VT_LINES_Y - 60, NV_SCREEN_W, NV_SCREEN_H - VT_LINES_Y + 60);
  int focusAfter = -1;
  GfxRect focusR = {0}; float focusF = 0;
  for (int i = 0; i < pg->n; i++) {
    VRow *f = &pg->row_i[i];
    if (!rowVisible(f)) continue;
    float h = rowHeight(f);
    if (y > NV_SCREEN_H) break;
    if (y + h < VT_LINES_Y - 80) { y += h; continue; }
    float rowA = a;
    if (y < VT_LINES_Y - 2) {
      float t = (VT_LINES_Y - y) / 120.0f;
      rowA *= t > 1 ? 0 : 1 - t;
    }
    if (rowA <= .01f) { y += h; continue; }
    int focused = i == pg->line;
    // Row title + source tag.
    TxtLine tt = txt_line(TXT_ROW_TITLE, f->title_text, 255, 255, 255, 255);
    txt_draw_alpha(tt, VT_X, y, rowA * (focused ? 1.0f : .78f));
    TxtLine ft = txt_line(TXT_CAPTION2, f->source2, 255, 255, 255, 255);
    txt_draw_alpha(ft, VT_X + tt.w + 18, y + tt.h - ft.h - 3, rowA * .45f);
    if (focused && f->kind == ROW_SERVICES && f->col < f->n && hasKey()) {
      const char *hint = ehMy(f->it[f->col].tmdb) ? "Hold OK to remove from your services"
                                                   : "Hold OK to mark as your service";
      TxtLine dt2 = txt_line(TXT_CAPTION2, hint, 255, 255, 255, 255);
      txt_draw_alpha(dt2, VT_X + tt.w + 18 + ft.w + 28, y + tt.h - dt2.h - 3, rowA * .70f);
    }

    float cw = cardW(f), ch = cardH(f), cy = y + VT_TITLE_H;
    int n = rowN(f);
    if (f->kind == ROW_POSTER && f->state != E_READY) {
      // Skeleton while it loads; the row's posters then fade in together.
      for (int c = 0; c < 10; c++) {
        GfxRect r = {VT_X + c * (cw + VT_GAP), cy, cw, ch};
        gfx_color(r, .06f, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G, NV_COLOR_SKELETON_B,
                rowA * .55f);
      }
    } else if (f->kind == ROW_SERVICES && f->state != E_READY) {
      for (int c = 0; c < 8; c++) {
        GfxRect r = {VT_X + c * (cw + VT_GAP), cy, cw, ch};
        gfx_color(r, .12f, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G, NV_COLOR_SKELETON_B,
                rowA * .55f);
      }
    }
    if (f->state == E_READY || f->kind == ROW_GENRES) {
      float availA = rowAvailAlpha(f, now);
      float ca = rowA * (f->kind == ROW_GENRES ? 1.0f : f->alpha);
      int nf = (int)(sizeof f->focus / sizeof f->focus[0]);
      for (int c = 0; c < n; c++) {
        float x = VT_X + c * (cw + VT_GAP) - f->scrollX;
        if (x > NV_SCREEN_W || x + cw < -40) continue;
        float fo = c < nf ? f->focus[c] : 0;
        float esc = 1.0f + .06f * fo;
        GfxRect r = {x - cw * (esc - 1) * .5f, cy - ch * (esc - 1) * .5f, cw * esc, ch * esc};
        if (focused && c == f->col) { focusAfter = i; focusR = r; focusF = fo; continue; }
        float dim = focused ? 1.0f : .86f;
        // Cards scrolled past the left margin fade out instead of hanging
        // half-cut at the screen edge.
        if (x < VT_X - 4) {
          float t = (x - (VT_X - cw)) / cw;
          dim *= t < 0 ? 0 : t * t;
          if (dim <= .01f) continue;
        }
        if (f->kind == ROW_POSTER) drawPoster(f, c, r, ca * dim, 0, availA);
        else if (f->kind == ROW_SERVICES) drawService(f, c, r, ca * dim);
        else drawGenre(c, r, ca * dim);
      }
    }
    y += h;
  }
  // The focused card last, so its ring and scale sit over the neighbours.
  if (focusAfter >= 0) {
    VRow *f = &pg->row_i[focusAfter];
    float ca = a * (f->kind == ROW_GENRES ? 1.0f : f->alpha);
    float radius = f->kind == ROW_POSTER ? .06f : f->kind == ROW_SERVICES ? .12f : .08f;
    if (focusF > .01f)
      gfx_rect((GfxRect){focusR.x - 18, focusR.y - 10, focusR.w + 36, focusR.h + 40}, 0,
               GFX_SHADOW, .6f * focusF, 0, 0, .2f, 0, 0, 0, .7f * focusF * ca);
    if (f->kind == ROW_POSTER) drawPoster(f, f->col, focusR, ca, focusF, rowAvailAlpha(f, now));
    else if (f->kind == ROW_SERVICES) drawService(f, f->col, focusR, ca);
    else drawGenre(f->col, focusR, ca);
    if (focusF > .01f && !eyes_card(focusR, radius, focusF, ca))
      gfx_ring((GfxRect){focusR.x - 6, focusR.y - 6, focusR.w + 12, focusR.h + 12},
               radius, 4.0f, 1, 1, 1, focusF * ca);
  }
  gfx_no_crop();

  // Region picker.
  if (listAlpha > .01f) {
    float la = listAlpha;
    gfx_color((GfxRect){0, 0, NV_SCREEN_W, NV_SCREEN_H}, 0, 0, 0, 0, .55f * la);
    float w = 520, lh = 58, vis = 11;
    float h = vis * lh + 100, x = (NV_SCREEN_W - w) * .5f, y0 = (NV_SCREEN_H - h) * .5f;
    gfx_color((GfxRect){x, y0, w, h}, .06f, .10f, .10f, .11f, .98f * la);
    gfx_ring((GfxRect){x, y0, w, h}, .06f, 1.0f, 1, 1, 1, .10f * la);
    text(TXT_HEADLINE, "Streaming region", x + 30, y0 + 24, w - 60, 245, la);
    int ini = cursorRegion - 5; if (ini < 0) ini = 0;
    if (ini + (int)vis > N_REGIONS) ini = N_REGIONS - (int)vis;
    if (ini < 0) ini = 0;
    float ar, ag, ab; settings_accent(&ar, &ag, &ab);
    for (int j = 0; j < (int)vis && ini + j < N_REGIONS; j++) {
      int i = ini + j;
      float ry = y0 + 84 + j * lh;
      int sel = i == cursorRegion;
      if (sel) gfx_color((GfxRect){x + 12, ry, w - 24, lh - 6}, .3f, 1, 1, 1, .95f * la);
      int color = sel ? 20 : 232;
      char line[96];
      snprintf(line, sizeof line, "%s", i18n(REGIONS[i].name_str));
      TxtLine t = txt_line_cut(TXT_BODY, line, color, color, color, 255, w - 140);
      txt_draw_alpha(t, x + 34, ry + (lh - 6 - t.h) * .5f, la);
      TxtLine c = txt_line(TXT_CAPTION2, REGIONS[i].cod, sel ? 60 : 160, sel ? 60 : 160, sel ? 60 : 160, 255);
      txt_draw_alpha(c, x + w - 34 - c.w, ry + (lh - 6 - c.h) * .5f, la);
      if (!strcmp(REGIONS[i].cod, region))
        gfx_color((GfxRect){x + 20, ry + 16, 4, lh - 38}, .5f, ar, ag, ab, la);
    }
  }
}

// ---------------------------------------------------------------------------
// THE WALL (see showcase.h)
// ---------------------------------------------------------------------------
int showcase_has_key(void) { return hasKey(); }
const char *showcase_genre(int i) { return i >= 0 && i < N_GENRES ? GENRES[i].name_str : NULL; }
void showcase_genre_color(int i, float *r, float *g, float *b) {
  if (i < 0 || i >= N_GENRES) return;
  *r = GENRES[i].r; *g = GENRES[i].g; *b = GENRES[i].b;
}
int showcase_genre_shows(int i) { return i >= 0 && i < N_GENRES && GENRES[i].series2; }
int showcase_genre_of(int i, const char *text) {
  const char *name_str = showcase_genre(i), *other = NULL;
  if (!name_str || !text) return 0;
  // The addons' names for the ones TMDB spells differently.
  if (!strcmp(name_str, "Science Fiction")) other = "Sci-Fi";
  for (const char *p = text; *p; p++)
    if (!strncasecmp(p, name_str, strlen(name_str)) ||
        (other && !strncasecmp(p, other, strlen(other)))) return 1;
  return 0;
}

// The region and the own services belong to the drawing thread, but the wall's
// thread reads them when it builds a URL.
static pthread_mutex_t wallLock = PTHREAD_MUTEX_INITIALIZER;
static void wallReady(void) {
  static int ready;
  if (ready) return;
  ready = 1;
  if (!started) readRegion();
  readMy();
}
int showcase_my(long id)  { wallReady(); return ehMy(id); }
int showcase_my_n(void)   { wallReady(); return nMy; }
void showcase_my_toggle(long id) {
  int i;
  wallReady();
  pthread_mutex_lock(&wallLock);
  for (i = 0; i < nMy && my[i] != id; i++) {}
  if (i < nMy) { memmove(&my[i], &my[i + 1], sizeof my[0] * (size_t)(nMy - i - 1)); nMy--; }
  else if (nMy < VT_MY_MAX) my[nMy++] = id;
  pthread_mutex_unlock(&wallLock);
  writeMy();
}
const char *showcase_region_name(int i) { return i >= 0 && i < N_REGIONS ? REGIONS[i].name_str : NULL; }
int showcase_region_index(void) {
  wallReady();
  for (int i = 0; i < N_REGIONS; i++) if (!strcmp(REGIONS[i].cod, region)) return i;
  return -1;
}
void showcase_region_choose(int i) {
  wallReady();
  if (i < 0 || i >= N_REGIONS) return;
  pthread_mutex_lock(&wallLock);
  snprintf(region, sizeof region, "%s", REGIONS[i].cod);
  pthread_mutex_unlock(&wallLock);
  data_write("vitrine-regiao.txt", region);
  if (started) swapRegion(i);    // Discover, if it was opened before
}

int showcase_services(ShowcaseItem **out) {
  char url[400], reg[3];
  *out = NULL;
  if (!hasKey()) return 0;
  pthread_mutex_lock(&wallLock);
  snprintf(reg, sizeof reg, "%s", region);
  pthread_mutex_unlock(&wallLock);
  snprintf(url, sizeof url, VT_TMDB "/watch/providers/movie?api_key=%s&language=%s&watch_region=%s",
           desc_key_tmdb(), desc_tmdb_lang(), reg);
  { char *body_text = net_download(url, 12);
    int n = parse(MODE_PROVIDERS, "movie", body_text, out);
    free(body_text);
    return n; }
}

// One page of one kind from the addons: page N is the N-th catalog of that kind.
static int wallAddon(const char *kind, int page, VItem *v, int max) {
  DescCatalog c;
  char url[900];
  const char *base;
  int n;
  if (page < 1 || page > desc_discover_n(kind) || !desc_discover_item(kind, page - 1, &c)) return 0;
  base = addons_base(c.addon);
  if (!base || !base[0]) return 0;
  snprintf(url, sizeof url, "%s/catalog/%s/%s.json", base, kind, c.id);
  { char *body_text = net_download(url, 12);
    n = parseEm(MODE_ADDON, kind, body_text, v, 0, max);
    free(body_text); }
  return n;
}

// One page of TMDB's /discover for one kind, narrowed by genre and service; `extra`
// is the rest of the question (order, dates, votes).
static int discoverPage(int shows, int genre, long service, int page, const char *extra,
                        VItem *v, int max) {
  char url[1400], ids[VT_MY_MAX * 12 + 4] = "", reg[3];
  size_t k;
  int g = genre >= 0 && genre < N_GENRES ? (shows ? GENRES[genre].series2 : GENRES[genre].movie) : 0;
  if (genre >= 0 && !g) return 0;                    // this genre has no shows
  pthread_mutex_lock(&wallLock);
  snprintf(reg, sizeof reg, "%s", region);
  if (service == WALL_MY_SERVICES)
    for (int i = 0; i < nMy; i++)
      snprintf(ids + strlen(ids), sizeof ids - strlen(ids), "%s%ld", i ? "%7C" : "", my[i]);
  else if (service > 0) snprintf(ids, sizeof ids, "%ld", service);
  pthread_mutex_unlock(&wallLock);
  if (service == WALL_MY_SERVICES && !ids[0]) return 0;
  k = (size_t)snprintf(url, sizeof url, VT_TMDB "/discover/%s?api_key=%s&language=%s&page=%d",
                       shows ? "tv" : "movie", desc_key_tmdb(), desc_tmdb_lang(), page);
#define WALL_ADD(...) do { if (k < sizeof url) k += (size_t)snprintf(url + k, sizeof url - k, __VA_ARGS__); } while (0)
  if (g) WALL_ADD("&with_genres=%d", g);
  if (ids[0]) WALL_ADD("&watch_region=%s&with_watch_providers=%s&with_watch_monetization_types=flatrate", reg, ids);
  WALL_ADD("%s", extra);
#undef WALL_ADD
  { char *body_text = net_download(url, 12);
    int n = parseEm(MODE_TMDB, shows ? "series" : "movie", body_text, v, 0, max);
    free(body_text);
    return n; }
}

static int wallTmdb(const ShowcaseAsk *q, int shows, VItem *v, int max) {
  char extra[400], d[16];
  const char *date = shows ? "first_air_date" : "primary_release_date";
  int narrow = q->genre_name >= 0 || q->service;
  today(d, sizeof d);
#define WALL_IS(...) snprintf(extra, sizeof extra, __VA_ARGS__)
  switch (q->order) {
    case WALL_NEW:
      WALL_IS("&sort_by=%s.desc&vote_count.gte=%d&%s.lte=%s", date, shows ? 10 : 30, date, d); break;
    case WALL_TOP:
      WALL_IS("&sort_by=vote_average.desc&vote_count.gte=%d", narrow ? 300 : 1500); break;
    case WALL_GEMS:
      WALL_IS("&sort_by=vote_average.desc&vote_count.gte=150&vote_count.lte=1500&%s.gte=2010-01-01&%s.lte=%s",
               date, date, d); break;
    case WALL_SOON:
      WALL_IS("&sort_by=popularity.desc&%s.gte=%s", date, d); break;
    default:
      WALL_IS("&sort_by=popularity.desc"); break;
  }
#undef WALL_IS
  return discoverPage(shows, q->genre_name, q->service, q->page, extra, v, max);
}

// Movies and shows take turns: each list is ranked on its own. Frees the halves.
static VItem *takeTurns(VItem *half[2], const int n[2], int *m) {
  VItem *v = calloc((size_t)(n[0] + n[1] ? n[0] + n[1] : 1), sizeof *v);
  *m = 0;
  for (int i = 0; v && (i < n[0] || i < n[1]); i++)
    for (int s = 0; s < 2; s++) if (i < n[s]) v[(*m)++] = half[s][i];
  free(half[0]); free(half[1]);
  return v;
}

int showcase_wall(const ShowcaseAsk *q, ShowcaseItem **out) {
  VItem *half[2] = { NULL, NULL }, *v = NULL;
  int n[2] = { 0, 0 }, m = 0;
  *out = NULL;
  if (!q || q->page < 1) return 0;
  if (hasKey() && q->order == WALL_FOR_YOU) {
    // Already one ranked list, with no pages and nothing to narrow it by but the
    // kind (the filters switch to Popular when a genre or a service is chosen).
    if (q->page > 1) return 0;
    m = choices(&v);
    if (q->kind) {
      int w = 0;
      for (int i = 0; i < m; i++)
        if (!strcmp(v[i].kind, "series") == (q->kind == 2)) { if (w != i) v[w] = v[i]; w++; }
      m = w;
    }
  } else {
    for (int s = 0; s < 2; s++) {
      if (q->kind && q->kind != s + 1) continue;
      half[s] = calloc(VT_ITEMS, sizeof *half[s]);
      if (!half[s]) continue;
      n[s] = hasKey() ? wallTmdb(q, s, half[s], VT_ITEMS)
                      : wallAddon(s ? "series" : "movie", q->page, half[s], VT_ITEMS);
    }
    v = takeTurns(half, n, &m);
  }
  if (!v || !m) { free(v); return 0; }
  showcase_resolve(v, m);
  *out = v;
  return m;
}

// ---------------------------------------------------------------------------
// THE ROWS OF THE BROWSING PAGE (see showcase.h)
// ---------------------------------------------------------------------------
// Angles that a genre does not give. The keyword ids are TMDB's own
// (themoviedb.org/keyword/<id>). NULL = it has nothing of that kind.
#define THEME_USUAL "&sort_by=popularity.desc"
#define THEME_KNOWN "&sort_by=vote_count.desc&vote_average.gte=7"
static const struct { const char *name_str, *movie, *series2; } THEMES[] = {
  {"Based on a true story",      THEME_USUAL "&with_keywords=9672",  THEME_USUAL "&with_keywords=9672"},
  {"Psychological thrillers",    THEME_USUAL "&with_keywords=12565", THEME_USUAL "&with_keywords=12565"},
  {"Best of the 90s", THEME_KNOWN "&primary_release_date.gte=1990-01-01&primary_release_date.lte=1999-12-31",
                      THEME_KNOWN "&first_air_date.gte=1990-01-01&first_air_date.lte=1999-12-31"},
  {"Time travel",                THEME_USUAL "&with_keywords=4379",  THEME_USUAL "&with_keywords=4379"},
  {"One season and done",        NULL,                               THEME_USUAL "&with_keywords=11162"},
  {"Whodunits",                  THEME_USUAL "&with_keywords=12570", THEME_USUAL "&with_keywords=12570"},
  {"From Korea",       THEME_USUAL "&with_original_language=ko", THEME_USUAL "&with_original_language=ko"},
  {"Survival against the odds",  THEME_USUAL "&with_keywords=10349", THEME_USUAL "&with_keywords=10349"},
  {"Under 95 minutes", THEME_USUAL "&with_runtime.gte=60&with_runtime.lte=95", NULL},
  {"After the end of the world", THEME_USUAL "&with_keywords=4458",  THEME_USUAL "&with_keywords=4458"},
  {"Best of the 80s", THEME_KNOWN "&primary_release_date.gte=1980-01-01&primary_release_date.lte=1989-12-31",
                      THEME_KNOWN "&first_air_date.gte=1980-01-01&first_air_date.lte=1989-12-31"},
  {"Coming of age",              THEME_USUAL "&with_keywords=10683", THEME_USUAL "&with_keywords=10683"},
  {"From France",      THEME_USUAL "&with_original_language=fr", THEME_USUAL "&with_original_language=fr"},
  {"Machines that think",        THEME_USUAL "&with_keywords=310",   THEME_USUAL "&with_keywords=310"},
  {"Best of the 2000s", THEME_KNOWN "&primary_release_date.gte=2000-01-01&primary_release_date.lte=2009-12-31",
                        THEME_KNOWN "&first_air_date.gte=2000-01-01&first_air_date.lte=2009-12-31"},
  {"On the trail of a killer",   THEME_USUAL "&with_keywords=10714", THEME_USUAL "&with_keywords=10714"},
  {"From Japan",       THEME_USUAL "&with_original_language=ja", THEME_USUAL "&with_original_language=ja"},
  {"A future gone wrong",        THEME_USUAL "&with_keywords=4565",  THEME_USUAL "&with_keywords=4565"},
};
#define N_THEMES ((int)(sizeof THEMES / sizeof THEMES[0]))
const char *showcase_theme(int i) { return i >= 0 && i < N_THEMES ? THEMES[i].name_str : NULL; }
int showcase_theme_fits(int i, int kind) {
  return i >= 0 && i < N_THEMES && ((kind != 2 && THEMES[i].movie) || (kind != 1 && THEMES[i].series2));
}

static void daysFromNow(int days, char *dst, size_t n) {
  time_t t = time(NULL) + (time_t)days * 86400;
  struct tm tmv;
  if (localtime_r(&t, &tmv))
    snprintf(dst, n, "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
  else snprintf(dst, n, "2099-12-31");
}

// One page of one kind of a /discover row. Fewer votes are enough once a genre or a
// service has narrowed it.
static int feedHalf(const ShowcaseFeed *q, int shows, VItem *v, int max) {
  const char *date = shows ? "first_air_date" : "primary_release_date";
  int narrow = q->genre_name >= 0 || q->service;
  long service = q->service;
  char extra[400] = "", from[16], to[16];
  daysFromNow(0, to, sizeof to);
  switch (q->feed) {
    case FEED_MINE:
      // Movies: out for streaming in the last 90 days AND on one of the services
      // now. Shows: an episode in the last week.
      daysFromNow(shows ? -7 : -90, from, sizeof from);
      snprintf(extra, sizeof extra, "&sort_by=popularity.desc%s&%s.gte=%s&%s.lte=%s",
               shows ? "" : "&with_release_type=4", shows ? "air_date" : "release_date", from,
               shows ? "air_date" : "release_date", to);
      service = WALL_MY_SERVICES;
      break;
    case FEED_NEW:
      daysFromNow(-150, from, sizeof from);
      snprintf(extra, sizeof extra, "&sort_by=popularity.desc&vote_count.gte=%d&%s.gte=%s&%s.lte=%s",
               narrow ? 5 : 20, date, from, date, to);
      break;
    case FEED_GEMS:
      snprintf(extra, sizeof extra, "&sort_by=vote_average.desc&vote_count.gte=%d&vote_count.lte=1500"
               "&%s.gte=2005-01-01&%s.lte=%s", shows ? 80 : 150, date, date, to);
      break;
    case FEED_TOP:
      snprintf(extra, sizeof extra, "&sort_by=vote_average.desc&vote_count.gte=%d",
               narrow ? 300 : shows ? 1000 : 3000);
      break;
    case FEED_SOON:
      daysFromNow(1, from, sizeof from);
      snprintf(extra, sizeof extra, "&sort_by=popularity.desc&%s.gte=%s", date, from);
      break;
    case FEED_THEME: {
      const char *t = q->arg >= 0 && q->arg < N_THEMES ? (shows ? THEMES[q->arg].series2 : THEMES[q->arg].movie) : NULL;
      if (!t) return 0;
      snprintf(extra, sizeof extra, "%s&vote_count.gte=%d%s", t, narrow ? 30 : shows ? 80 : 250,
               strstr(t, "vote_average") ? "" : "&vote_average.gte=6.2");
      break; }
    default:
      snprintf(extra, sizeof extra, "&sort_by=popularity.desc&vote_count.gte=%d", narrow ? 20 : 60);
      break;
  }
  return discoverPage(shows, q->genre_name, service, q->page, extra, v, max);
}

int showcase_feed(const ShowcaseFeed *q, ShowcaseItem **out) {
  VItem *half[2] = { NULL, NULL }, *v = NULL;
  int n[2] = { 0, 0 }, m = 0;
  unsigned genre;
  *out = NULL;
  if (!q || q->page < 1) return 0;
  genre = q->genre_name >= 0 ? 1u << q->genre_name : 0u;
  if (q->feed == FEED_ADDON) {
    // Page 1 is the whole catalog the addon gives.
    if (q->page > 1 || !(v = calloc(VT_ITEMS, sizeof *v))) return 0;
    m = wallAddon(q->kind == 2 ? "series" : "movie", q->arg + 1, v, VT_ITEMS);
    if (genre) {
      int w = 0;
      for (int i = 0; i < m; i++)
        if (showcase_genre_of(q->genre_name, v[i].genre_name)) { if (w != i) v[w] = v[i]; w++; }
      m = w;
    }
  } else if (!hasKey()) return 0;
  else if (q->feed == FEED_PICKS) {
    // Nobody says on which service a recommendation is.
    if (q->page > 1 || q->service) return 0;
    m = choicesOf(q->kind, genre, &v);
  } else if (q->feed == FEED_BECAUSE) {
    Seed latest[VT_SEEDS];
    int k = 0, i, c = seedsCopy(latest);
    if (q->page > 1 || q->service) return 0;
    for (i = 0; i < c; i++)
      if ((!q->kind || q->kind == latest[i].series2 + 1) && k++ == q->arg) break;
    if (i >= c || !(v = calloc(VT_ITEMS, sizeof *v))) return 0;
    m = recommendations(&latest[i], v, VT_ITEMS);
    { int w = 0;
      for (int j = 0; j < m; j++) {
        if (genre && !(v[j].genres & genre)) continue;
        if (w != j) v[w] = v[j];
        snprintf(v[w++].because, sizeof v[0].because, "%s", latest[i].title_text);
      }
      m = w; }
  } else if (q->feed == FEED_TODAY) {
    char url[400], *body_text;
    if (q->page > 1 || q->service || genre || !(v = calloc(VT_ITEMS, sizeof *v))) return 0;
    snprintf(url, sizeof url, VT_TMDB "/trending/%s/day?api_key=%s&language=%s",
             q->kind == 1 ? "movie" : q->kind == 2 ? "tv" : "all", desc_key_tmdb(), desc_tmdb_lang());
    body_text = net_download(url, 12);
    m = parseEm(MODE_TMDB, q->kind == 2 ? "series" : "movie", body_text, v, 0, VT_TOP);
    free(body_text);
  } else {
    for (int s = 0; s < 2; s++) {
      if (q->kind && q->kind != s + 1) continue;
      if ((half[s] = calloc(VT_ITEMS, sizeof *half[s])) != NULL) n[s] = feedHalf(q, s, half[s], VT_ITEMS);
    }
    v = takeTurns(half, n, &m);
  }
  if (!v || !m) { free(v); return 0; }
  if (!q->plain) showcase_resolve(v, m);
  *out = v;
  return m;
}

// ---- the title in focus --------------------------------------------------------
static void join(char *dst, size_t size, const char *s) {
  size_t k = strlen(dst);
  if (s[0] && k + strlen(s) + 3 < size) snprintf(dst + k, size - k, "%s%s", k ? ", " : "", s);
}

int showcase_details_read(const char *body_text, int shows, const char *country, ShowcaseDetails *d) {
  const char *p, *f = NULL, *o, *of = NULL;
  char s[200];
  int k;
  memset(d, 0, sizeof *d);
  if (!body_text || *body_text != '{') return 0;
  for (k = 0, p = js_array(body_text, NULL, "genres"); p && k < 3; p = js_next(js_end(p)), k++)
    if (js_text(p, js_end(p), "name", s, sizeof s)) join(d->genres, sizeof d->genres, s);
  js_text(body_text, NULL, "tagline", d->tagline, sizeof d->tagline);
  if (shows) d->seasons = (int)js_num(body_text, NULL, "number_of_seasons", 0);
  else d->minutes = (int)js_num(body_text, NULL, "runtime", 0);
  if ((o = insideOf(body_text, NULL, "credits", &of)) != NULL)
    for (k = 0, p = js_array(o, of, "cast"); p && p < of && k < 4; p = js_next(js_end(p)), k++)
      if (js_text(p, js_end(p), "name", s, sizeof s)) join(d->cast, sizeof d->cast, s);
  // Age rating: the American one, as on the title page, or the country's own.
  if ((o = insideOf(body_text, NULL, shows ? "content_ratings" : "release_dates", &of)) != NULL)
    for (int pass = 0; pass < 2 && !d->age[0]; pass++)
      for (p = js_array(o, of, "results"); p && p < of && !d->age[0]; p = js_next(js_end(p))) {
        char c[8] = "";
        const char *e = js_end(p), *r;
        js_text(p, e, "iso_3166_1", c, sizeof c);
        if (strcmp(c, pass ? country : "US")) continue;
        if (shows) js_text(p, e, "rating", d->age, sizeof d->age);
        else for (r = js_array(p, e, "release_dates"); r && r < e && !d->age[0]; r = js_next(js_end(r)))
          js_text(r, js_end(r), "certification", d->age, sizeof d->age);
      }
  if ((o = insideOf(body_text, NULL, "watch/providers", &of)) != NULL &&
      (o = insideOf(o, of, country, &f)) != NULL && f <= of)
    for (int mine = 1; mine >= 0; mine--)            // the person's own first
      for (p = js_array(o, f, "flatrate"); p && p < f && d->nServices < SHOWCASE_SERVICES; p = js_next(js_end(p))) {
        const char *e = js_end(p);
        char name[48] = "", logo[100] = "";
        long id = (long)js_num(p, e, "provider_id", 0.0);
        if (!js_text(p, e, "provider_name", name, sizeof name) || ehMy(id) != mine) continue;
        // The same service again, sold inside another store or with adverts.
        if (strstr(name, "Channel") || strstr(name, "with Ads")) continue;
        for (k = 0; k < d->nServices && strcmp(d->service[k], name); k++) {}
        if (k < d->nServices) continue;
        snprintf(d->service[k], sizeof d->service[k], "%s", name);
        if (js_text(p, e, "logo_path", logo, sizeof logo) && logo[0] == '/')
          snprintf(d->logo[k], sizeof d->logo[k], VT_TMDB_IMG "w92%s", logo);
        d->nServices++;
      }
  return 1;
}

int showcase_details(const ShowcaseItem *v, ShowcaseDetails *d) {
  char url[400], reg[3], *body_text;
  int shows = !strcmp(v->kind, "series"), ok;
  memset(d, 0, sizeof *d);
  if (v->tmdb <= 0 || !hasKey()) return 0;
  pthread_mutex_lock(&wallLock);
  snprintf(reg, sizeof reg, "%s", region);
  pthread_mutex_unlock(&wallLock);
  snprintf(url, sizeof url, VT_TMDB "/%s/%ld?api_key=%s&language=%s&append_to_response=credits,watch/providers,%s",
           shows ? "tv" : "movie", v->tmdb, desc_key_tmdb(), desc_tmdb_lang(),
           shows ? "content_ratings" : "release_dates");
  body_text = net_download(url, 10);
  ok = showcase_details_read(body_text, shows, reg, d);
  free(body_text);
  return ok;
}
