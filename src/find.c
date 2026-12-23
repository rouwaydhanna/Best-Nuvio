// "Find": see find.h.
//
// Who does what: the drawing thread owns everything on screen. One worker thread
// runs the blocking requests of showcase.h (a page of the wall, the list of
// services) and leaves the answer in `job`; find_update takes it from there. What
// is typed goes through desc_fetch, which has its own threads.
#include "find.h"
#include "app.h"
#include "showcase.h"
#include "search.h"
#include "discovery.h"
#include "recent_searches.h"
#include "keyboard.h"
#include "field.h"
#include "catalog.h"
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
#include "available.h"
#include "card_label.h"
#include "new_episode.h"
#include "missing_art.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FI_MAX       400
#define FI_QUERY      64
#define FI_QUERY_Y   142.0f   // the line with what was typed (or chosen)
#define FI_TOP       244.0f   // where the column and the wall begin
// The keyboard heads the column: the TV's own, six rows of six, and the words.
#define FI_KCOLS       6
#define FI_KROWS       6
#define FI_KEY_W      57.0f
#define FI_KEY_H      52.0f
#define FI_KEY_GAP     6.0f
#define FI_KEY_STEP  (FI_KEY_H + FI_KEY_GAP)
#define FI_PILL_H     60.0f
#define FI_GRID_Y    (FI_PILL_H + 14.0f)          // from FI_TOP
#define FI_KB_H      (FI_GRID_Y + (FI_KROWS + 1) * FI_KEY_STEP + 8.0f)
#define FI_COL_W     (FI_KCOLS * FI_KEY_W + (FI_KCOLS - 1) * FI_KEY_GAP)   // 372
#define FI_LINE       58.0f
#define FI_HEAD       60.0f
#define FI_COLS        6
#define FI_TILE_W    194.0f
#define FI_TILE_H    291.0f
#define FI_STEP_X    218.0f
#define FI_STEP_Y    348.0f
#define FI_RADIUS     17.0f
#define FI_WALL_X    (settings_content_x() + FI_COL_W + 48.0f)

enum { Z_KEYS, Z_COL, Z_WALL };
// The keys: the 36 of keyboard_alphabet(), then these.
enum { K_SPACE = FI_KCOLS * FI_KROWS, K_DELETE, K_CLEAR, K_TV, K_N };

// --- What is on the wall -----------------------------------------------------
static ShowcaseItem *items;
static int nItems, endReached, pageNext, waitingPage;
static unsigned char known[FI_MAX];      // already seen by the person: shown dimmer
static RevealArt rev[FI_MAX];
static RevealSweep sweep = { -1, 0, 0 };
static float focusA[FI_MAX];
static Uint32 arrivedAt;                 // for the wall's entrance

// --- What was chosen ---------------------------------------------------------
static int  order, kindOnly, genre_name = -1, regionList;
static long service;
static char query[FI_QUERY], term[FI_QUERY * 2];   // as typed, and as it is searched
static int  nQuery;
static Uint32 termEm;                    // when the search last changed
static int  noneNow;                     // there is nothing, and it was said

// --- Where the focus is ------------------------------------------------------
static int zone, keyAt, colAt, wallAt;
static int leftZone;                     // Left from the wall goes back to it
static int keyCol;                       // the letter's column, kept over a wide key
static int goWall;                       // Enter came before the answer did
static float keyA[K_N], colA[64], scrollCol, velCol, scrollY, velY, zoneWall, tvA, emptyA;
static int  quit, started, asked;
static HomeItem askedItem;
static GfxRect rectFocus;
static Uint32 restSince;
static int restAt = -1;
static Uint32 okSince;
static int okDone;

// --- The worker --------------------------------------------------------------
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  signal_ = PTHREAD_COND_INITIALIZER;
static struct {
  int live;
  int want, ready, n;                    // a page of the wall
  unsigned gen;                          // of the choice the page belongs to
  ShowcaseAsk ask;
  ShowcaseItem *v;
  int wantServ, readyServ, nServ;        // the services of the region
  ShowcaseItem *serv;
} job;
static unsigned gen;
static ShowcaseItem *serv;
static int nServ, servAsked;

static void *worker(void *u) {
  (void)u;
  pthread_mutex_lock(&lock);
  for (;;) {
    if (job.want) {
      ShowcaseAsk q = job.ask;
      unsigned g = job.gen;
      ShowcaseItem *v = NULL;
      int n;
      job.want = 0;
      pthread_mutex_unlock(&lock);
      n = showcase_wall(&q, &v);
      pthread_mutex_lock(&lock);
      if (g == job.gen && !job.want) { free(job.v); job.v = v; job.n = n; job.ready = 1; }
      else free(v);
    } else if (job.wantServ) {
      ShowcaseItem *v = NULL;
      int n;
      job.wantServ = 0;
      pthread_mutex_unlock(&lock);
      n = showcase_services(&v);
      pthread_mutex_lock(&lock);
      free(job.serv); job.serv = v; job.nServ = n; job.readyServ = 1;
    } else pthread_cond_wait(&signal_, &lock);
  }
  return NULL;
}
static void wake(void) {                 // with the lock held
  if (!job.live) {
    pthread_t t;
    if (pthread_create(&t, NULL, worker, NULL) == 0) { pthread_detach(t); job.live = 1; }
  }
  pthread_cond_signal(&signal_);
}

// ---------------------------------------------------------------------------
// The column: a flat list of choices, rebuilt when something changes it.
// ---------------------------------------------------------------------------
enum { E_HEAD, E_RECENT, E_ORDER, E_KIND, E_GENRE, E_MY, E_SERVICE, E_REGION, E_COUNTRY };
typedef struct { int type, value; long id; char label2[64]; } Entry;
#define FI_ENTRIES 64
static Entry entry[FI_ENTRIES];
static int nEntry;

// What is searched: no case, no accents, and nothing left over at the end, such as
// the space before the next word or the full stop of a spoken title.
static void setTerm(void) {
  size_t n;
  search_normalize(query, term, sizeof term);
  for (n = strlen(term); n && strchr(" .,?!", term[n - 1]); n--) term[n - 1] = 0;
}
static int typed(void) { return term[0] && term[1]; }

static void add(int type, int value, long id, const char *label2) {
  Entry *e;
  if (nEntry >= FI_ENTRIES) return;
  e = &entry[nEntry++];
  e->type = type; e->value = value; e->id = id;
  snprintf(e->label2, sizeof e->label2, "%s", label2);
}
static const char *orderName(int o) {
  static const char *const N[WALL_ORDERS] = {
    "Popular", "For you", "New", "Top rated", "Hidden gems", "Coming soon" };
  return o >= 0 && o < WALL_ORDERS ? N[o] : "";
}
static void buildColumn(void) {
  int i, key2 = showcase_has_key();
  const char *s;
  nEntry = 0;
  if (regionList) {
    add(E_HEAD, 0, 0, i18n("Country"));
    for (i = 0; (s = showcase_region_name(i)) != NULL; i++) add(E_COUNTRY, i, 0, i18n(s));
    return;
  }
  if (!typed() && key2) {
    add(E_HEAD, 0, 0, i18n("Show"));
    for (i = 0; i < WALL_ORDERS; i++) add(E_ORDER, i, 0, i18n(orderName(i)));
  }
  add(E_HEAD, 0, 0, i18n("Kind"));
  add(E_KIND, 1, 0, i18n("Movies"));
  add(E_KIND, 2, 0, i18n("TV Shows"));
  if (typed()) return;
  if (recent_searches_n() > 0) {
    add(E_HEAD, 0, 0, i18n("Recent searches"));
    for (i = 0; i < recent_searches_n() && i < 4; i++) add(E_RECENT, i, 0, recent_searches_term(i));
  }
  add(E_HEAD, 0, 0, i18n("Genre"));
  for (i = 0; (s = showcase_genre(i)) != NULL; i++) add(E_GENRE, i, 0, i18n(s));
  if (!key2) return;
  add(E_HEAD, 0, 0, i18n("Streaming on"));
  if (showcase_my_n() > 0) add(E_MY, 0, WALL_MY_SERVICES, i18n("My services"));
  for (i = 0; i < nServ; i++) add(E_SERVICE, i, serv[i].tmdb, serv[i].title_text);
  i = showcase_region_index();
  { char t[64];
    snprintf(t, sizeof t, i18n("Country: %s"), i >= 0 ? i18n(showcase_region_name(i)) : "?");
    add(E_REGION, 0, 0, t); }
}
static int chosen(const Entry *e) {
  switch (e->type) {
    case E_ORDER:   return order == e->value;
    case E_KIND:    return kindOnly == e->value;
    case E_GENRE:   return genre_name == e->value;
    case E_MY: case E_SERVICE: return service == e->id;
    case E_COUNTRY: return showcase_region_index() == e->value;
    default:        return 0;
  }
}
static float entryH(int i) { return entry[i].type == E_HEAD ? FI_HEAD : FI_LINE; }
static float entryY(int i) {
  float y = 0.0f;
  for (int k = 0; k < i; k++) y += entryH(k);
  return y;
}
// The entry `d` steps away that takes the focus, or -1.
static int entryStep(int i, int d) {
  for (i += d; i >= 0 && i < nEntry; i += d) if (entry[i].type != E_HEAD) return i;
  return -1;
}
static void columnFix(void) {
  if (colAt >= nEntry) colAt = nEntry - 1;
  if (colAt < 0) colAt = 0;
  if (nEntry && entry[colAt].type == E_HEAD) {
    int n = entryStep(colAt, 1);
    colAt = n >= 0 ? n : entryStep(colAt, -1);
  }
  if (colAt < 0) colAt = 0;
}

// ---------------------------------------------------------------------------
// The wall
// ---------------------------------------------------------------------------
static void askPage(void) {
  if (waitingPage || endReached || typed()) return;
  waitingPage = 1;
  pthread_mutex_lock(&lock);
  job.want = 1; job.ready = 0;
  job.gen = gen;
  job.ask.order = order; job.ask.kind = kindOnly;
  job.ask.genre_name = genre_name; job.ask.service = service;
  job.ask.page = pageNext;
  wake();
  pthread_mutex_unlock(&lock);
}
// THE WALL THAT LEAVES FADES OUT OVER THE ONE THAT COMES. A letter or a choice used
// to empty it in one frame. Nothing else on the page is in the photograph.
static Uint32 drawnEm;
static int    faded;          // the wall is coming in under a photograph
static void snapWall(void) {
  faded = drawnEm && SDL_GetTicks() - drawnEm < 100u &&
          app_snap_area(FI_WALL_X - 30.0f, FI_TOP - 30.0f, NV_SCREEN_W - FI_WALL_X + 30.0f,
                        NV_SCREEN_H - FI_TOP + 30.0f);
}
// The staggered entrance is for the first time: under a photograph it is all there.
static Uint32 entersAt(Uint32 now) { return faded ? now - 60000u : now; }
static void emptyWall(void) {
  nItems = 0; endReached = 0; pageNext = 1; waitingPage = 0;
  wallAt = 0; scrollY = velY = 0.0f;
  memset(focusA, 0, sizeof focusA);
  memset(rev, 0, sizeof rev);
  arrivedAt = 0; restAt = -1;
  gen++;
  if (zone == Z_WALL) zone = Z_KEYS;
}
static int itemHas(const ShowcaseItem *v) {
  for (int i = 0; i < nItems; i++) {
    if (v->imdb[0] && !strcmp(items[i].imdb, v->imdb)) return 1;
    if (v->tmdb > 0 && items[i].tmdb == v->tmdb && !strcmp(items[i].kind, v->kind)) return 1;
    if (!strcmp(items[i].id, v->id) && !strcmp(items[i].kind, v->kind)) return 1;
  }
  return 0;
}
static void howItem(const ShowcaseItem *v, CatItem *c) {   // enough for the badges
  memset(c, 0, sizeof *c);
  snprintf(c->imdb, sizeof c->imdb, "%s", v->imdb[0] ? v->imdb : v->id);
  c->tmdb = v->tmdb;
  snprintf(c->kind, sizeof c->kind, "%s", v->kind);
  snprintf(c->title_text, sizeof c->title_text, "%s", v->title_text);
  snprintf(c->meta, sizeof c->meta, "%s", v->year);
}
static int addItem(const ShowcaseItem *v) {
  static CatItem ci;
  if (nItems >= FI_MAX || itemHas(v)) return 0;
  if (!items) items = calloc(FI_MAX, sizeof *items);
  if (!items) return 0;
  items[nItems] = *v;
  howItem(v, &ci);
  known[nItems] = (unsigned char)cat_item_watched(&ci);
  nItems++;
  return 1;
}

// How well a title answers what was typed: 0 is best.
static int rankOf(const char *title_text) {
  char t[256];
  const char *p;
  search_normalize(title_text, t, sizeof t);
  if (!strcmp(t, term)) return 0;
  if (!strncmp(t, term, strlen(term))) return 1;
  for (p = t; (p = strstr(p, term)) != NULL; p++) if (p == t || p[-1] == ' ') return 2;
  return 3;
}
// The results of every catalog in ONE list: the first of each, then the second of
// each... and, over that order, the titles that match best.
static void takeTyped(const CatItem *c) {
  ShowcaseItem v;
  if (kindOnly && !strcmp(c->kind, "series") != (kindOnly == 2)) return;
  memset(&v, 0, sizeof v);
  snprintf(v.id, sizeof v.id, "%.39s", c->imdb);
  if (!strncmp(c->imdb, "tt", 2)) snprintf(v.imdb, sizeof v.imdb, "%.15s", c->imdb);
  v.tmdb = c->tmdb; v.rating = c->rating;
  snprintf(v.kind, sizeof v.kind, "%s", c->kind);
  snprintf(v.title_text, sizeof v.title_text, "%.127s", c->title_text);
  snprintf(v.poster, sizeof v.poster, "%.299s", c->poster[0] ? c->poster : c->backdrop);
  snprintf(v.bg, sizeof v.bg, "%.299s", c->backdrop);
  snprintf(v.year, sizeof v.year, "%.4s", c->meta);
  addItem(&v);
}
// What the app already has with that name (its rows, what was saved, what was
// started) answers at once, before any addon does. Kept per text: going through
// the catalog on every batch that arrives would cost more than it gives.
#define FI_HERE 60
static struct { char term[FI_QUERY * 2]; int n, idx[FI_HERE]; char rank[FI_HERE]; } here;
static void findHere(void) {
  if (!strcmp(here.term, term) && here.n) {
    int i, still = 1;                    // the catalog may have been swapped
    for (i = 0; i < here.n && still; i++) {
      const CatItem *c = cat_item(here.idx[i]);
      still = c && rankOf(c->title_text) == here.rank[i];
    }
    if (still) return;
  }
  snprintf(here.term, sizeof here.term, "%s", term);
  here.n = 0;
  for (int i = 0; i < cat_n() && here.n < FI_HERE; i++) {
    const CatItem *c = cat_item(i);
    int r;
    if (!c || !c->imdb[0] || !c->title_text[0] || (strcmp(c->kind, "movie") && strcmp(c->kind, "series")) ||
        strchr(c->imdb, ':')) continue;
    if ((r = rankOf(c->title_text)) > 2) continue;
    here.idx[here.n] = i; here.rank[here.n++] = (char)r;
  }
}
static void refillTyped(void) {
  static CatItem ci;
  int nT, r, i, t, more;
  char keep[48] = "";
  desc_fetch(term);
  nT = desc_search_n_targets();
  if (zone == Z_WALL && wallAt < nItems) snprintf(keep, sizeof keep, "%s", items[wallAt].id);
  nItems = 0;
  findHere();
  for (r = 0; r < 4; r++) {
    for (i = 0; i < here.n; i++) if (here.rank[i] == r) takeTyped(cat_item(here.idx[i]));
    for (i = 0, more = 1; more && i < 60; i++)
      for (more = 0, t = 0; t < nT; t++) {
        if (i >= desc_search_target_n(t, term)) continue;
        more = 1;
        if (desc_search_target_item(t, i, &ci) && ci.title_text[0] && rankOf(ci.title_text) == r)
          takeTyped(&ci);
      }
  }
  endReached = 1; waitingPage = 0;
  if (!arrivedAt && nItems) arrivedAt = entersAt(SDL_GetTicks());
  if (keep[0]) for (i = 0; i < nItems; i++) if (!strcmp(items[i].id, keep)) { wallAt = i; return; }
  if (wallAt >= nItems) wallAt = nItems ? nItems - 1 : 0;
  if (!nItems && zone == Z_WALL) zone = Z_KEYS;
}

// Is there still something to wait for? "Nothing" is not said in the first moments:
// a spoken title arrives whole, before the addons have even been asked.
static int waiting(Uint32 now) {
  if (typed()) return desc_search_loading() || now - termEm < 700u;
  return waitingPage || !endReached;
}

static void changed(void) {              // a choice or the text changed
  snapWall();
  emptyWall();
  buildColumn();
  columnFix();
  if (typed()) refillTyped(); else askPage();
}
static void queryChanged(void) {
  int before = typed();
  char was[sizeof term];
  memcpy(was, term, sizeof was);
  query[nQuery] = 0;
  setTerm();
  if (strcmp(was, term)) termEm = SDL_GetTicks();
  if ((typed() || before) && strcmp(was, term)) changed();
}
static void setQuery(const char *s) {
  snprintf(query, sizeof query, "%s", s ? s : "");
  nQuery = (int)strlen(query);
  queryChanged();
}

void find_start(void) {
  quit = asked = 0;
  regionList = 0;
  zone = leftZone = Z_KEYS; keyAt = keyCol = 0; colAt = 0; goWall = 0;
  scrollCol = velCol = 0.0f; zoneWall = tvA = 0.0f; emptyA = 1.0f; noneNow = 0;
  okSince = 0; okDone = 0;
  memset(keyA, 0, sizeof keyA); memset(colA, 0, sizeof colA);
  query[0] = term[0] = 0; nQuery = 0;
  if (!started) { started = 1; pageNext = 1; }
  buildColumn();
  { int i;                               // the focus of the column starts on what is chosen
    for (i = 0; i < nEntry; i++) if (chosen(&entry[i])) { colAt = i; break; } }
  columnFix();
  changed();
}

int find_wants_quit(void) { int v = quit; quit = 0; return v; }
int find_asked_open(HomeItem *out) {
  if (!asked) return 0;
  asked = 0;
  if (out) *out = askedItem;
  return 1;
}

static void openAt(int i) {
  const CatItem *c;
  int idx = -1;
  if (i < 0 || i >= nItems) return;
  if (typed()) {
    // The whole result, not the short copy the wall keeps.
    static CatItem ci;
    int t, k;
    for (t = 0; t < desc_search_n_targets() && idx < 0; t++)
      for (k = 0; k < desc_search_target_n(t, term) && idx < 0; k++)
        if (desc_search_target_item(t, k, &ci) && !strncmp(ci.imdb, items[i].id, sizeof items[i].id - 1)) {
          idx = cat_index_by_imdb(ci.imdb);
          if (idx < 0) idx = cat_append(&ci);
        }
    recent_searches_register(query);
  }
  if (idx < 0) idx = showcase_item_index(&items[i]);
  c = cat_item(idx);
  if (!c) return;
  askedItem.idx_ = idx;
  askedItem.rect = rectFocus;
  askedItem.art_img = c->backdrop[0] ? c->backdrop : c->poster;
  askedItem.title_text = c->title_text;
  askedItem.genre_name = c->genre_name;
  askedItem.meta = c->meta;
  asked = 1;
}

// ---------------------------------------------------------------------------
// Keys
// ---------------------------------------------------------------------------
static GfxRect keyRect(int i) {          // on the screen, as the column scrolls
  float x = settings_content_x(), y = FI_TOP - scrollCol, w;
  if (i == K_TV) return (GfxRect){ x, y, FI_COL_W, FI_PILL_H };
  y += FI_GRID_Y;
  if (i < K_SPACE) return (GfxRect){ x + (float)(i % FI_KCOLS) * (FI_KEY_W + FI_KEY_GAP),
                                     y + (float)(i / FI_KCOLS) * FI_KEY_STEP, FI_KEY_W, FI_KEY_H };
  w = (FI_COL_W - 2.0f * FI_KEY_GAP) / 3.0f;
  return (GfxRect){ x + (float)(i - K_SPACE) * (w + FI_KEY_GAP), y + FI_KROWS * FI_KEY_STEP, w, FI_KEY_H };
}
static void type(char c) {
  if (nQuery + 1 >= FI_QUERY || (c == ' ' && !nQuery)) return;
  query[nQuery++] = c;
  queryChanged();
}
static void erase(void) {                // a whole letter, also one with an accent
  if (nQuery <= 0) return;
  while (nQuery > 1 && ((unsigned char)query[nQuery - 1] & 0xC0) == 0x80) nQuery--;
  nQuery--;
  queryChanged();
}
static void clearAll(void) {
  if (typed()) recent_searches_register(query);
  setQuery("");
}

// THE TV'S OWN KEYBOARD, with its microphone. It covers the bottom third of the
// screen; the line with the text and the first row of the wall stay in view.
static void openTv(void) {
  zone = leftZone = Z_KEYS; keyAt = K_TV;
  field_open_on_page((SDL_Rect){ (int)settings_content_x(), (int)FI_QUERY_Y,
                                 (int)(NV_SCREEN_W - NV_CONTENT_PAD - settings_content_x()), 72 },
                     query, FI_QUERY - 1);
}
void find_search_open(int tvKeyboard) {
  zone = leftZone = Z_KEYS; keyAt = keyCol = 0;
  if (tvKeyboard) openTv();
}
static void toWall(void) {
  if (nItems) { zone = Z_WALL; wallAt = 0; goWall = 0; }
  else goWall = typed() && waiting(SDL_GetTicks());
}
// 1 when the key still has to do its usual work: the TV's keyboard was already gone.
static int tvEvent(const SDL_Event *e) {
  int r, back;
  field_event(e);
  if (strcmp(field_live(), query)) setQuery(field_live());
  if (field_is_open()) return 0;
  r = field_result();
  if (r == FIELD_READY) { toWall(); return 0; }
  back = e->key.keysym.sym == SDLK_AC_BACK || e->key.keysym.sym == SDLK_ESCAPE;
  return !back;                          // Back only puts the keyboard away
}

static void pressKey(int i, int repeat) {
  if (i == K_DELETE) { erase(); return; }              // held, it goes on
  if (repeat) return;
  if (i == K_TV)         openTv();
  else if (i == K_CLEAR) clearAll();
  else                   type(i == K_SPACE ? ' ' : keyboard_alphabet()[i]);
}
// One step on the keyboard; what is past its edge is another part of the page.
static void moveKey(SDL_Keycode k) {
  int row = keyAt / FI_KCOLS, c = keyAt % FI_KCOLS;
  if (keyAt == K_TV) {
    if (k == SDLK_UP) quit = 1;
    else if (k == SDLK_DOWN) keyAt = keyCol;
    else if (k == SDLK_RIGHT && nItems) { zone = Z_WALL; }
    return;
  }
  if (keyAt >= K_SPACE) {
    c = keyAt - K_SPACE;
    if (k == SDLK_LEFT && c > 0) { keyAt--; keyCol = (c - 1) * 2 + 1; }
    else if (k == SDLK_RIGHT) {
      if (c < 2) { keyAt++; keyCol = (c + 1) * 2; }
      else if (nItems) zone = Z_WALL;
    } else if (k == SDLK_UP) keyAt = (FI_KROWS - 1) * FI_KCOLS + keyCol;
    else if (k == SDLK_DOWN) { int n = entryStep(-1, 1); if (n >= 0) { zone = Z_COL; colAt = n; } }
    return;
  }
  if (k == SDLK_LEFT && c > 0) keyAt--;
  else if (k == SDLK_RIGHT) { if (c < FI_KCOLS - 1) keyAt++; else if (nItems) zone = Z_WALL; }
  else if (k == SDLK_UP)   { if (row > 0) keyAt -= FI_KCOLS; else keyAt = K_TV; }
  else if (k == SDLK_DOWN) { if (row < FI_KROWS - 1) keyAt += FI_KCOLS; else keyAt = K_SPACE + c / 2; }
  if (keyAt < K_SPACE) keyCol = keyAt % FI_KCOLS; else keyCol = c;
}

static void choose(int i) {
  Entry e;
  if (i < 0 || i >= nEntry) return;
  e = entry[i];
  switch (e.type) {
    case E_RECENT: setQuery(recent_searches_term(e.value)); return;
    case E_ORDER:
      order = e.value;
      if (order == WALL_FOR_YOU) { genre_name = -1; service = 0; }   // it has nothing to narrow by
      break;
    case E_KIND:  kindOnly = kindOnly == e.value ? 0 : e.value; break;
    case E_GENRE:
      genre_name = genre_name == e.value ? -1 : e.value;
      if (genre_name >= 0 && order == WALL_FOR_YOU) order = WALL_POPULAR;
      break;
    case E_MY: case E_SERVICE:
      service = service == e.id ? 0 : e.id;
      if (service && order == WALL_FOR_YOU) order = WALL_POPULAR;
      break;
    case E_REGION:
      regionList = 1;
      buildColumn();
      colAt = showcase_region_index() + 1;
      columnFix();
      memset(colA, 0, sizeof colA);
      return;
    case E_COUNTRY:
      showcase_region_choose(e.value);
      regionList = 0;
      service = 0; nServ = 0; servAsked = 0;
      changed();
      colAt = nEntry - 1;                // back on "Country"
      columnFix();
      memset(colA, 0, sizeof colA);
      return;
    default: return;
  }
  { int z = zone, c = colAt;
    changed();
    zone = z; colAt = c;
    columnFix(); }
}

static void leaveRegion(void) {
  regionList = 0;
  buildColumn();
  colAt = nEntry - 1;
  columnFix();
  memset(colA, 0, sizeof colA);
}

void find_event(const SDL_Event *e) {
  SDL_Keycode k = e->key.keysym.sym;
  int back, ok = k == SDLK_RETURN || k == SDLK_KP_ENTER;
  if (e->type == SDL_QUIT) { quit = 1; return; }
  if (e->type == SDL_KEYDOWN || e->type == SDL_TEXTINPUT) goWall = 0;
  if (field_is_open() && !tvEvent(e)) return;
  // The column acts on the way up: held, OK marks a service as the person's own
  // or forgets a recent search.
  if (ok && zone == Z_COL) {
    if (e->type == SDL_KEYDOWN && !okSince && !e->key.repeat) {
      okSince = SDL_GetTicks(); if (!okSince) okSince = 1;
      okDone = 0;
    } else if (e->type == SDL_KEYUP && okSince) {
      int done = okDone;
      okSince = 0; okDone = 0;
      if (!done) choose(colAt);
    }
    return;
  }
  if (e->type != SDL_KEYDOWN) return;
  okSince = 0; okDone = 0;
  // A real keyboard types from anywhere.
  if (!(e->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)) &&
      ((k >= SDLK_a && k <= SDLK_z) || (k >= SDLK_0 && k <= SDLK_9) || k == SDLK_SPACE)) {
    zone = leftZone = Z_KEYS;
    type((char)k);
    return;
  }
  if (k == SDLK_BACKSPACE && zone == Z_KEYS && nQuery > 0) { erase(); return; }
  back = k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
         e->key.keysym.scancode == NV_SCANCODE_BACK;
  if (back) {
    // One step at a time: out of the countries, to the top of the wall, out of
    // what was typed, and only then out of the page.
    if (regionList) leaveRegion();
    else if (zone == Z_WALL && wallAt >= FI_COLS) wallAt = 0;
    else if (nQuery) { zone = leftZone = Z_KEYS; clearAll(); }
    else quit = 1;
    return;
  }
  switch (zone) {
    case Z_KEYS:
      if (ok) pressKey(keyAt, e->key.repeat);
      else {
        moveKey(k);
        if (zone == Z_WALL && wallAt >= nItems) wallAt = nItems - 1;
      }
      break;
    case Z_COL: {
      int n;
      if (k == SDLK_UP) { n = entryStep(colAt, -1); if (n >= 0) colAt = n; else { zone = Z_KEYS; keyAt = K_SPACE + keyCol / 2; } }
      else if (k == SDLK_DOWN) { n = entryStep(colAt, 1); if (n >= 0) colAt = n; }
      else if (k == SDLK_RIGHT && nItems) {
        int row = (int)((scrollY + FI_STEP_Y * 0.4f) / FI_STEP_Y);
        zone = Z_WALL;
        wallAt = row * FI_COLS;
        if (wallAt >= nItems) wallAt = (nItems - 1) / FI_COLS * FI_COLS;
      }
      break; }
    default:
      if (k == SDLK_LEFT)  { if (wallAt % FI_COLS) wallAt--; else zone = leftZone; }
      else if (k == SDLK_RIGHT) { if (wallAt % FI_COLS < FI_COLS - 1 && wallAt + 1 < nItems) wallAt++; }
      else if (k == SDLK_UP) { if (wallAt >= FI_COLS) wallAt -= FI_COLS; else quit = 1; }
      else if (k == SDLK_DOWN) {
        if (wallAt + FI_COLS < nItems) wallAt += FI_COLS;
        else if (wallAt / FI_COLS < (nItems - 1) / FI_COLS) wallAt = nItems - 1;
      } else if (ok && !e->key.repeat) openAt(wallAt);
      break;
  }
  if (zone != Z_WALL) leftZone = zone;
}

static void okHeld(void) {
  const Entry *e = &entry[colAt];
  if (e->type == E_SERVICE) {
    showcase_my_toggle(e->id);
    if (service == WALL_MY_SERVICES || !showcase_my_n()) {
      if (!showcase_my_n() && service == WALL_MY_SERVICES) service = 0;
    }
    { long id = e->id;                   // "My services" may come or go above it
      buildColumn();
      for (int i = 0; i < nEntry; i++) if (entry[i].type == E_SERVICE && entry[i].id == id) colAt = i; }
  } else if (e->type == E_RECENT) {
    recent_searches_remove(e->value);
    buildColumn();
    columnFix();
  } else okDone = 0;                     // nothing to hold for: the release chooses
}

void find_update(float dt, Uint32 now) {
  static int seenRemote, seenGen, seenCatalogs;
  int i;
  if (okSince && !okDone && now - okSince >= NV_HOLD_MS && zone == Z_COL && colAt < nEntry) {
    okDone = 1;
    okHeld();
  }
  // What arrived for what was typed.
  if (typed()) {
    int n, g;
    n = desc_search_n(term); g = desc_search_gen();
    if (n != seenRemote || g != seenGen) { seenRemote = n; snapWall(); refillTyped(); seenGen = desc_search_gen(); }
    if (goWall && (nItems || !waiting(now))) toWall();
  } else seenRemote = seenGen = -1;
  // What arrived from the worker.
  { ShowcaseItem *v = NULL;
    int n = 0, got = 0;
    pthread_mutex_lock(&lock);
    if (job.ready) {
      job.ready = 0;
      if (job.gen == gen) { v = job.v; n = job.n; job.v = NULL; got = 1; }
      else { free(job.v); job.v = NULL; }
    }
    if (job.readyServ) {
      job.readyServ = 0;
      free(serv); serv = job.serv; nServ = job.nServ; job.serv = NULL;
      if (!regionList) {
        Entry was = colAt < nEntry ? entry[colAt] : (Entry){ 0 };
        buildColumn();
        for (i = 0; i < nEntry; i++)
          if (entry[i].type == was.type && entry[i].value == was.value) { colAt = i; break; }
        columnFix();
      }
    }
    pthread_mutex_unlock(&lock);
    if (got && !typed()) {
      int key2 = showcase_has_key();
      waitingPage = 0;
      if (!nItems) snapWall();
      for (i = 0; i < n; i++)
        if (key2 || genre_name < 0 || showcase_genre_of(genre_name, v[i].genre_name)) addItem(&v[i]);
      if (!n || nItems >= FI_MAX || (key2 && pageNext >= 30)) endReached = 1; else pageNext++;
      if (nItems && !arrivedAt) arrivedAt = entersAt(now);
      // The addons' catalogs may still be arriving when the page opens.
      if (!key2) seenCatalogs = desc_discover_n("movie") + desc_discover_n("series");
    }
    free(v); }
  if (!typed() && endReached && !showcase_has_key() &&
      desc_discover_n("movie") + desc_discover_n("series") > seenCatalogs) {
    seenCatalogs = desc_discover_n("movie") + desc_discover_n("series");
    endReached = 0;
  }
  if (!typed() && !endReached &&
      (nItems < FI_COLS * 4 || (wallAt / FI_COLS + 3) * FI_COLS >= nItems)) askPage();
  if (!servAsked && showcase_has_key()) {
    servAsked = 1;
    pthread_mutex_lock(&lock); job.wantServ = 1; wake(); pthread_mutex_unlock(&lock);
  }

  { int none = !nItems && !waiting(now);
    if (none && !noneNow) snapWall();    // the waiting tiles fade into the sentence
    noneNow = none; }

  // Focus, on springs.
  emptyA = nQuery ? 0.0f : anim_spring(emptyA, 1.0f, dt, NV_SPRING_BLUR);   // the hint comes back softly
  field_update(dt);
  tvA = anim_spring(tvA, field_is_open() ? 1.0f : 0.0f, dt, NV_SPRING_BLUR);
  for (i = 0; i < K_N; i++) {
    float t = zone == Z_KEYS && i == keyAt ? 1.0f : 0.0f;
    keyA[i] = anim_spring(keyA[i], t, dt, NV_SPRING_FOCUS);
  }
  for (i = 0; i < nEntry; i++) {
    float t = zone == Z_COL && i == colAt ? 1.0f : 0.0f;
    colA[i] = anim_spring(colA[i], t, dt, NV_SPRING_FOCUS);
  }
  for (i = 0; i < nItems; i++) {
    float t = zone == Z_WALL && i == wallAt ? 1.0f : 0.0f;
    if (focusA[i] != t) focusA[i] = anim_spring(focusA[i], t, dt, NV_SPRING_FOCUS);
  }
  zoneWall = anim_spring(zoneWall, zone == Z_WALL ? 1.0f : 0.0f, dt, NV_SPRING_BLUR);
  // The keyboard and the lists are one column: it moves only once the focus is low.
  { float t, view = NV_SCREEN_H - FI_TOP - 40.0f, end = FI_KB_H + entryY(nEntry);
    t = leftZone == Z_COL ? FI_KB_H + entryY(colAt) - view * 0.66f : 0.0f;
    if (t > end - view) t = end - view;
    if (t < 0.0f) t = 0.0f;
    scrollCol = anim_spring2(&velCol, scrollCol, t, dt, NV_SPRING2_SCROLL); }
  { float t = (float)(wallAt / FI_COLS) * FI_STEP_Y;
    int rows2 = (nItems + FI_COLS - 1) / FI_COLS;
    float end = (float)rows2 * FI_STEP_Y - (NV_SCREEN_H - FI_TOP - 20.0f);
    if (t > end) t = end;
    if (t < 0.0f) t = 0.0f;
    scrollY = anim_spring2(&velY, scrollY, t, dt, NV_SPRING2_SCROLL); }

  // Quality badges for what is near the focus, like every other poster.
  if (nItems && avail_wants_candidates(now, 900000 + (int)(gen % 100) * 1000 + wallAt)) {
    static CatItem ci;
    int first = wallAt / FI_COLS * FI_COLS;
    for (i = first; i < first + FI_COLS * 2 && i < nItems; i++) {
      int d = i > wallAt ? i - wallAt : wallAt - i;
      howItem(&items[i], &ci);
      avail_candidate(&ci, d);
    }
    avail_step();
  }
  // A poster the focus rests on gives the page its color. It also means that the
  // picture is already here when the title opens.
  { int at = zone == Z_WALL && wallAt < nItems ? wallAt : -1;
    if (at != restAt) { restAt = at; restSince = now; } }
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------
// WITH THE TV'S KEYBOARD UP the pointer crosses the page on its way to it: that
// must not take the focus. Only a click does, and it does what it says.
static void pointerAway(int i, int z) {
  field_dismiss();
  zone = z; if (z != Z_WALL) leftZone = z;
  if (z == Z_KEYS)      { keyAt = i; pressKey(i, 0); }
  else if (z == Z_COL)  { if (i < nEntry) { colAt = i; choose(i); } }
  else if (i < nItems)  { wallAt = i; openAt(i); }
}
static void target(GfxRect r, PointerFn hover, int i, int z) {
  int tv = field_is_open();
  pointer_target(r.x, r.y, r.w, r.h, tv ? NULL : hover, tv ? pointerAway : NULL, i, tv ? z : 0);
}
static void pointerKey(int i, int b)  { (void)b; zone = leftZone = Z_KEYS; keyAt = i; }
static void pointerCol(int i, int b)  { (void)b; if (i < nEntry) { zone = leftZone = Z_COL; colAt = i; } }
static void pointerTile(int i, int b) { (void)b; if (i < nItems) { zone = Z_WALL; wallAt = i; } }

static void drawQuery(Uint32 now) {
  float x = settings_content_x(), w = 0.0f, right = NV_SCREEN_W - NV_CONTENT_PAD;
  float ar, ag, ab;
  char t[200];
  TxtLine l;
  // How many there are, on the right. A wall that still has pages says "+".
  if (nItems) {
    snprintf(t, sizeof t, endReached || nItems >= FI_MAX ? i18n(nItems == 1 ? "%d title" : "%d titles")
                                                         : i18n("%d+ titles"), nItems);
    l = txt_line(TXT_COND_HERO_META, t, 170, 173, 181, 255);
    txt_draw(l, right - l.w, FI_QUERY_Y + 26.0f);
    right -= l.w + 40.0f;
  }
  if (nQuery) {
    l = txt_line_cut(TXT_COND_TITLE2, query, 255, 255, 255, 255, right - x - 20.0f);
    w = l.w;
    // Selected: what is typed or said next takes its place.
    if (field_selected()) {
      settings_accent(&ar, &ag, &ab);
      gfx_color((GfxRect){ x - 8.0f, FI_QUERY_Y + 2.0f, w + 16.0f, l.h - 4.0f }, 0.14f, ar, ag, ab, 0.42f * tvA);
    }
    txt_draw(l, x, FI_QUERY_Y);
  } else {
    // Nothing typed: the line says what the wall is showing.
    size_t k = 0;
    t[0] = 0;
#define FI_ADD(s) do { const char *s_ = (s); if (s_ && s_[0] && k < sizeof t) \
      k += (size_t)snprintf(t + k, sizeof t - k, "%s%s", k ? "  \xc2\xb7  " : "", s_); } while (0)
    if (order != WALL_POPULAR && showcase_has_key()) FI_ADD(i18n(orderName(order)));
    if (kindOnly) FI_ADD(i18n(kindOnly == 2 ? "TV Shows" : "Movies"));
    if (genre_name >= 0) FI_ADD(i18n(showcase_genre(genre_name)));
    if (service == WALL_MY_SERVICES) FI_ADD(i18n("My services"));
    else if (service)
      for (int i = 0; i < nServ; i++) if (serv[i].tmdb == service) { FI_ADD(serv[i].title_text); break; }
#undef FI_ADD
    if (!t[0]) snprintf(t, sizeof t, "%s", i18n("Type, or just narrow it down"));
    l = txt_line_cut(TXT_COND_TITLE2, t, 150, 153, 162, 255, right - x - 20.0f);
    if (tvA < 0.99f) txt_draw_alpha(l, x, FI_QUERY_Y, emptyA * (1.0f - tvA));
    w = l.w;
    if (tvA > 0.01f) {
      TxtLine v = txt_line_cut(TXT_COND_TITLE2, i18n("Type, or pick the microphone and say it"),
                               150, 153, 162, 255, right - x - 20.0f);
      txt_draw_alpha(v, x, FI_QUERY_Y, emptyA * tvA);
      w += (v.w - w) * tvA;
    }
  }
  if (zone == Z_KEYS && ((now / 530) % 2 == 0 || settings_animations_reduced())) {
    settings_accent(&ar, &ag, &ab);
    gfx_color((GfxRect){ x + w + 10.0f, FI_QUERY_Y + 8.0f, 4.0f, l.h - 16.0f }, 2.0f / (l.h - 16.0f), ar, ag, ab, 1.0f);
  }
}

// How much of something at `y` in the column is seen: it fades before the line above.
static float topFade(float y) {
  return y < FI_TOP - 4.0f ? anim_clamp(1.0f - (FI_TOP - 4.0f - y) / 44.0f, 0.0f, 1.0f) : 1.0f;
}
static void drawKeys(void) {             // inside the column's crop
  float ar, ag, ab;
  int ink = settings_ink_focus();
  settings_accent(&ar, &ag, &ab);
  for (int pass = 0; pass < 2; pass++)   // the one in focus grows over its neighbours
    for (int i = 0; i < K_N; i++) {
      char s[32];
      float f = keyA[i], a, esc = 1.0f + (i < K_SPACE ? 0.12f : 0.03f) * f, tx, iw = 0.0f;
      GfxRect r = keyRect(i), g;
      TxtStyle est = i < K_SPACE ? TXT_COND_PLR_BODY : i == K_TV ? TXT_COND_CALLOUT : TXT_COND_HERO_META;
      TxtLine l;
      if ((pass == 1) != (f > 0.01f)) continue;
      if ((a = topFade(r.y)) <= 0.01f) continue;
      if (i != K_TV) a *= 1.0f - 0.6f * tvA;            // the other keyboard is the one in use
      if (i < K_SPACE) { s[0] = keyboard_alphabet()[i]; s[1] = 0; }
      else snprintf(s, sizeof s, "%s", i18n(i == K_SPACE ? "space" : i == K_DELETE ? "delete" :
                                            i == K_CLEAR ? "clear" : "TV keyboard and voice"));
      g = (GfxRect){ r.x - r.w * (esc - 1.0f) * 0.5f, r.y - r.h * (esc - 1.0f) * 0.5f, r.w * esc, r.h * esc };
      { float radius = i == K_TV ? NV_RADIUS_PILL : 13.0f / FI_KEY_H;
        gfx_color(g, radius, 1, 1, 1, (i == K_TV ? 0.13f : 0.075f) * a * (1.0f - f));
        if (f > 0.01f) gfx_color(g, radius, ar, ag, ab, f * a); }
      if (i == K_TV) iw = 38.0f;
      l = txt_line_cut(est, s, 216, 218, 224, 255, r.w - iw - 12.0f);
      tx = r.x + (r.w - l.w - iw) * 0.5f;
      if (i == K_TV) {
        float c = (216.0f + ((float)ink - 216.0f) * f) / 255.0f;
        gfx_icon((GfxRect){ tx - 2.0f, r.y + (r.h - 28.0f) * 0.5f, 28.0f, 28.0f }, "aj_mic", c, c, c, a);
      }
      txt_draw_ink(est, s, r.w - iw - 12.0f, 216, ink, f, tx + iw, r.y + (r.h - l.h) * 0.5f, a);
      if (r.y >= FI_TOP - 4.0f) target(r, pointerKey, i, Z_KEYS);
    }
}

static void drawColumn(void) {
  float x = settings_content_x(), y = FI_TOP + FI_KB_H - scrollCol, ar, ag, ab;
  int ink = settings_ink_focus();
  settings_accent(&ar, &ag, &ab);
  gfx_crop(0, FI_TOP - 16.0f, FI_WALL_X - 16.0f, NV_SCREEN_H - FI_TOP + 16.0f);
  drawKeys();
  for (int i = 0; i < nEntry; i++) {
    const Entry *e = &entry[i];
    float h = entryH(i), a = 1.0f, f = colA[i];
    int on = chosen(e);
    if (y > NV_SCREEN_H) break;
    if (y + h < FI_TOP - 20.0f) { y += h; continue; }
    a = topFade(y);
    if (y > NV_SCREEN_H - 90.0f) a = anim_clamp((NV_SCREEN_H - 20.0f - y) / 70.0f, 0.0f, 1.0f);
    if (e->type == E_HEAD) {
      TxtLine l = txt_line(TXT_COND_CAPTION2, e->label2, 150, 153, 162, 255);
      txt_draw_alpha(l, x, y + h - l.h - 10.0f, a * 0.9f);
    } else {
      float w;
      TxtLine l = txt_line_cut(TXT_COND_CALLOUT, e->label2, 255, 255, 255, 255, FI_COL_W - 76.0f);
      int mine = e->type == E_SERVICE && showcase_my(e->id);
      GfxRect r;
      w = l.w + 36.0f + (on || mine ? 32.0f : 0.0f);
      r = (GfxRect){ x - 18.0f, y + 4.0f, w, h - 8.0f };
      if (on) gfx_color(r, NV_RADIUS_PILL, 1, 1, 1, 0.13f * a * (1.0f - f));
      if (f > 0.01f) gfx_color(r, NV_RADIUS_PILL, ar, ag, ab, f * a);
      txt_draw_ink(TXT_COND_CALLOUT, e->label2, FI_COL_W - 76.0f, on ? 255 : 196, ink, f,
                   x, y + (h - l.h) * 0.5f, a);
      if (on || mine) {
        float c = f > 0.5f ? ink / 255.0f : on ? 1.0f : 0.6f;
        gfx_icon((GfxRect){ x + l.w + 12.0f, y + (h - 20.0f) * 0.5f, 20.0f, 20.0f },
                 on ? "check" : "aj_star", c, c, c, a);
      }
      if (y >= FI_TOP - 4.0f) target(r, pointerCol, i, Z_COL);
    }
    y += h;
  }
  gfx_no_crop();
  // What holding OK does here, where it does something.
  if (zone == Z_COL && colAt < nEntry && (entry[colAt].type == E_SERVICE || entry[colAt].type == E_RECENT)) {
    const char *s = entry[colAt].type == E_RECENT ? "Hold OK to remove"
                  : showcase_my(entry[colAt].id) ? "Hold OK to remove from your services"
                                                 : "Hold OK to mark as your service";
    TxtLine l = txt_line(TXT_COND_CAPTION2, i18n(s), 200, 203, 210, 255);
    GfxRect r = { FI_WALL_X, NV_SCREEN_H - 78.0f, l.w + 40.0f, 46.0f };
    gfx_color(r, NV_RADIUS_PILL, 0.07f, 0.075f, 0.09f, 0.92f * colA[colAt]);
    txt_draw_alpha(l, r.x + 20.0f, r.y + (r.h - l.h) * 0.5f, colA[colAt]);
  }
}

static void drawTile(int i, float x, float y, float a, Uint32 now, float sweepNow) {
  const ShowcaseItem *v = &items[i];
  static CatItem ci;
  float f = focusA[i], esc = 1.0f + 0.05f * f, radius = FI_RADIUS / FI_TILE_H, ar, ag, ab;
  GfxRect r = { x - FI_TILE_W * (esc - 1.0f) * 0.5f, y - FI_TILE_H * (esc - 1.0f) * 0.5f,
                FI_TILE_W * esc, FI_TILE_H * esc };
  GLuint t = v->poster[0] ? tex_get_larg(v->poster, FI_TILE_W) : 0;
  float aArt = reveal_art(&rev[i], t != 0, now);
  // While the wall has the focus the other tiles step back a little.
  a *= 1.0f - 0.26f * zoneWall * (1.0f - f);
  if (f > 0.01f) {
    settings_accent(&ar, &ag, &ab);
    if (settings_focus_glow())
      gfx_rect((GfxRect){ r.x - 24.0f, r.y - 24.0f, r.w + 48.0f, r.h + 48.0f }, 0, GFX_SHADOW,
               1.0f, 0, 0, 0.5f, ar, ag, ab, 0.24f * f * a);
    gfx_ring_outside(r, radius, 3.0f, 4.0f, ar, ag, ab, f * a);
  }
  if (t) {
    if (aArt < 0.999f)
      gfx_color(r, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G, NV_COLOR_SKELETON_B, a);
    gfx_tex_aspect_current = tex_aspect(v->poster);
    if (zone == Z_WALL && i == wallAt) gfx_sweep_current = sweepNow;
    gfx_rect(r, t, GFX_CARD, f, 0, 0, radius, 0, 0, 0, a * aArt);
    gfx_sweep_current = 0.0f;
    gfx_tex_aspect_current = 0.0f;
  } else if (v->poster[0] && !tex_failed(v->poster))
    gfx_skeleton(r, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G, NV_COLOR_SKELETON_B, a);
  else art_missing_draw(r, radius, v->title_text, 1, a);
  howItem(v, &ci);
  card_labels(&ci, r.x, r.y, r.w, r.h, f, a * aArt);
  if (f > 0.01f) {                       // its name, only for the one in focus
    char s[180];
    TxtLine l;
    if (v->year[0]) snprintf(s, sizeof s, "%s  \xc2\xb7  %s", v->title_text, v->year);
    else snprintf(s, sizeof s, "%s", v->title_text);
    l = txt_line_cut(TXT_COND_CAPTION, s, 238, 239, 243, 255, FI_TILE_W + 16.0f);
    txt_draw_alpha(l, x + (FI_TILE_W - l.w) * 0.5f, y + FI_TILE_H + 18.0f, f);
  }
  if (zone == Z_WALL && i == wallAt) rectFocus = r;
  if (y > FI_TOP - 120.0f) target(r, pointerTile, i, Z_WALL);
}

static void drawWall(Uint32 now) {
  float x0 = FI_WALL_X, sweepNow = reveal_sweep(&sweep, zone == Z_WALL ? wallAt : -1, now);
  int pass, i;
  if (!nItems) {
    if (!noneNow) {
      if (faded) app_snap_wait();   // most answers come before the old wall has to go
      for (i = 0; i < FI_COLS * 3; i++)
        gfx_skeleton((GfxRect){ x0 + (float)(i % FI_COLS) * FI_STEP_X, FI_TOP + (float)(i / FI_COLS) * FI_STEP_Y,
                                FI_TILE_W, FI_TILE_H }, FI_RADIUS / FI_TILE_H,
                     NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G, NV_COLOR_SKELETON_B,
                     i < FI_COLS ? 0.9f : i < FI_COLS * 2 ? 0.5f : 0.25f);
    } else {
      const char *t1 = typed() ? "Nothing with that name" : "Nothing fits all of that";
      const char *t2 = typed() ? "Check the spelling, or try fewer letters."
                               : "Take one of the choices on the left off.";
      TxtLine l = txt_line(TXT_COND_TITLE3, i18n(t1), 255, 255, 255, 255);
      txt_draw(l, x0, FI_TOP + 90.0f);
      l = txt_line(TXT_COND_DET_META, i18n(t2), 179, 182, 190, 255);
      txt_draw(l, x0, FI_TOP + 160.0f);
    }
    return;
  }
  gfx_crop(x0 - 40.0f, FI_TOP - 30.0f, NV_SCREEN_W - x0 + 40.0f, NV_SCREEN_H - FI_TOP + 30.0f);
  for (pass = 0; pass < 2; pass++)       // the one in focus on top of its neighbours
    for (i = 0; i < nItems; i++) {
      float y = FI_TOP + (float)(i / FI_COLS) * FI_STEP_Y - scrollY, a, in;
      if ((pass == 1) != (focusA[i] > 0.01f)) continue;
      if (y > NV_SCREEN_H + 20.0f || y + FI_STEP_Y < FI_TOP - 60.0f) continue;
      a = y < FI_TOP - 6.0f ? anim_clamp(1.0f - (FI_TOP - 6.0f - y) / 200.0f, 0.0f, 1.0f) : 1.0f;
      in = reveal_enters(arrivedAt, (float)(i % FI_COLS + i / FI_COLS) * 28.0f, now);
      if (a * in <= 0.01f) continue;
      drawTile(i, x0 + (float)(i % FI_COLS) * FI_STEP_X, y + (1.0f - in) * 26.0f, a * in, now, sweepNow);
    }
  gfx_no_crop();
}

void find_draw(Uint32 now) {
  drawnEm = now ? now : 1u;
  if (restAt >= 0 && restAt < nItems && settings_color_live() != LIVE_COLOR_OFF &&
      items[restAt].bg[0] && now - restSince > 420u) {
    (void)tex_get_hero(items[restAt].bg);
    live_color_set(items[restAt].bg, LIVE_COLOR_HOME);
  }
  drawQuery(now);
  drawColumn();
  drawWall(now);
}
