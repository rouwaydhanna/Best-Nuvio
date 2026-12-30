// "Yours": see yours.h.
#include "yours.h"
#include "eyes.h"
#include "history.h"
#include "schedule.h"
#include "saved.h"
#include "progress.h"
#include "trakt.h"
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
#include "card_label.h"
#include "available.h"
#include "about.h"
#include "missing_art.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define YO_MAX        40       // cards in a row; past it, "See all"
#define YO_PAST       YOURS_PAST_MAX       // of the week, how many may be behind today
#define YO_PAST_DAYS  14
#define YO_CARD_H    NV_ONE_CARD_H
#define YO_CARD_W    (YO_CARD_H * (2.0f / 3.0f))
#define YO_STEP      (YO_CARD_W + NV_CARD_GAP)
#define YO_CARDS_Y   (NV_ONE_TOP + NV_ONE_HEAD)    // Home's: the cards of the row in focus start here
#define YO_WEEK_TITLE (NV_ONE_TOP - 50.0f)   // the week's title goes up, the days sit under it
#define YO_WEEK_DAYS (NV_ONE_TOP + 14.0f)
#define YO_NOW_GAP    44.0f    // between what was and what will be
#define YO_WEEK_BACK   2       // watched cards still in view when the focus is on today
#define YO_TILE_W    408.0f
#define YO_TILE_STEP (YO_TILE_W + NV_CARD_GAP)
#define YO_TILE_H    216.0f
#define YO_TILE_NAME 176.0f    // left of the posters
#define YO_REST_MS   110       // the picture follows a focus that stopped
#define YO_WAIT_MS   650       // and the text does not wait for it longer than this

enum { R_WEEK, R_SAVED, R_WATCHED, R_ALL, N_ROWS };

typedef struct {
  int  idx;                    // in the catalog; -1 = it is not there
  char imdb[24], kind[8];
  char title_text[160], poster[512];
  char meta[96];               // of the saved item, for a title out of the catalog
  int  season, epA, epB;       // epB > epA: several episodes watched on one day
  char nameEp[120];
  char day[12];
  long long whenMs, premiere;
  int  past, movie, lanc;
  int  page;                   // not a title: the way into this YoursPage
  int  duration;
  char net[64], synopsis[400];
} YoCard;

typedef struct { YoCard *v; int n, seeAll, start; } YoRow;
static YoRow rows[N_ROWS];
static YoCard *build_;           // where a rebuild is assembled before it takes over
static int  tiles[4], nTiles;    // YoursPage of each wide card of the last row

static int   row, col[N_ROWS];
static float rowPos, velRow, scrollX[N_ROWS], velX[N_ROWS];
static float focusA[N_ROWS][YO_MAX + 1];
static RevealArt rev[N_ROWS][YO_MAX + 1];
static RevealSweep sweep = { -1, 0, 0 };
static Uint32 enteredAt, okSince;
static int quit, asked, goingBack, moved, started;
static YoursPage askedPage, waitingPage;
static HomeItem askedItem;
static GfxRect rectFocus;
static char rectArt[512];         // the picture in it

// What is on the screen behind the row: the title the texts speak of and its
// picture. They change together, when the picture is ready.
typedef struct {
  int row, page;
  YoCard c;
  char art[512], logo[512];
  char genre[160], meta[96], synopsis[600];   // of the title, from the catalog or about.c
  int  rating;
} YoStage;
static YoStage stage;
// The texts fade into each other: the new ones wait, unseen, until they are
// rasterized, and only then do the old ones go. 0 = the newest.
static struct { YoStage s; float a; int waited; } copyL[3];
static int   nCopyL;
static Uint32 drawnEm;
static Uint32 restSince;
static int   restRow = -1, restCol = -1;

// ---------------------------------------------------------------------------
// Data
// ---------------------------------------------------------------------------
void yours_episodes(int season, int a, int b, char *dst, size_t size) {
  if (b > a) snprintf(dst, size, i18n("S%d E%d\xe2\x80\x93" "E%d"), season, a, b);
  else snprintf(dst, size, i18n("S%d E%d"), season, a);
}

static const CatItem *inCatalog(const YoCard *c) {
  const CatItem *ci;
  if (c->idx < 0 || c->idx >= cat_n()) return NULL;
  ci = cat_item(c->idx);
  return ci && saved_same_title(ci->imdb, c->imdb) ? ci : NULL;
}

static int cmpWhen(const void *a, const void *b) {
  long long x = ((const YoCard *)a)->whenMs, y = ((const YoCard *)b)->whenMs;
  return x < y ? 1 : x > y ? -1 : 0;
}

// The local day of an instant, "2026-12-22". The rule of the premiere is the one
// of the Schedule row on Home: an instant a day or more away from the announced
// date belongs to another episode.
static int dayOf(long long secs, char *day, size_t size) {
  time_t t = (time_t)secs;
  struct tm lt;
  if (secs <= 0 || !localtime_r(&t, &lt)) return 0;
  snprintf(day, size, "%04d-%02d-%02d", lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday);
  return 1;
}

static void takeHistory(YoCard *c, const HistItem *h) {
  memset(c, 0, sizeof *c);
  c->idx = -1;
  snprintf(c->imdb, sizeof c->imdb, "%s", h->imdb);
  snprintf(c->kind, sizeof c->kind, "%s", h->movie ? "movie" : "series");
  snprintf(c->title_text, sizeof c->title_text, "%s", h->title_text);
  snprintf(c->nameEp, sizeof c->nameEp, "%s", h->nameEp);
  snprintf(c->synopsis, sizeof c->synopsis, "%s", h->synopsis);
  snprintf(c->day, sizeof c->day, "%s", h->data);
  if (h->year) snprintf(c->meta, sizeof c->meta, "%d", h->year);
  c->season = h->season; c->epA = c->epB = h->episode2;
  c->movie = h->movie; c->whenMs = h->whenMs; c->duration = h->duration;
  c->past = 1;
}

// Everything watched, the latest first: Trakt's history or, without an account,
// what this TV finished playing.
static YoCard *watched(int *count) {
  YoCard *v = NULL;
  int n = 0, i;
  *count = 0;
  if (history_state() != HIST_NO_ACCOUNT) {
    HistItem *h = malloc(sizeof *h * HIST_MAX);
    if (!h) return NULL;
    n = history_copy(h, HIST_MAX);
    if (n > 0 && (v = malloc(sizeof *v * (size_t)n)) != NULL)
      for (i = 0; i < n; i++) takeHistory(&v[i], &h[i]);
    free(h);
  } else {
    ProgLog *p = malloc(sizeof *p * PROG_MAX);
    int m, k = 0;
    if (!p) return NULL;
    m = prog_read(p, PROG_MAX);
    for (i = 0; i < m; i++) n += prog_done(&p[i]) && !p[i].removed_one;
    if (n > 0 && (v = malloc(sizeof *v * (size_t)n)) != NULL) {
      for (i = 0; i < m && k < n; i++) {
        YoCard *c;
        if (!prog_done(&p[i]) || p[i].removed_one) continue;
        c = &v[k++];
        memset(c, 0, sizeof *c);
        c->idx = -1;
        saved_id_title(p[i].contentId, c->imdb, sizeof c->imdb);
        c->movie = !strcmp(p[i].kind, "movie");
        snprintf(c->kind, sizeof c->kind, "%s", c->movie ? "movie" : "series");
        snprintf(c->title_text, sizeof c->title_text, "%s", p[i].title_text);
        snprintf(c->poster, sizeof c->poster, "%s", p[i].poster);
        snprintf(c->nameEp, sizeof c->nameEp, "%s", p[i].nameEpisode);
        c->season = p[i].season; c->epA = c->epB = p[i].episode2;
        c->whenMs = p[i].lastWatchedMs;
        c->past = 1;
        dayOf(c->whenMs / 1000, c->day, sizeof c->day);
      }
      qsort(v, (size_t)k, sizeof *v, cmpWhen);
    }
    n = k;
    free(p);
  }
  *count = v ? n : 0;
  return v;
}

// Behind today. `w` goes from the latest back; the row goes the other way.
static int weekPast(const YoCard *w, int nW, YoCard *out) {
  int n = 0, i, k;
  for (i = 0; i < nW && n < YO_PAST; i++) {
    int d = schedule_days(w[i].day);
    if (d == AG_NO_DATA || d < -YO_PAST_DAYS) continue;
    // Several episodes of one show on the same day are one card.
    for (k = 0; k < n; k++)
      if (!w[i].movie && !strcmp(out[k].day, w[i].day) && !strcmp(out[k].imdb, w[i].imdb) &&
          out[k].season == w[i].season) break;
    if (k < n) {
      if (w[i].epA < out[k].epA) out[k].epA = w[i].epA;
      if (w[i].epA > out[k].epB) out[k].epB = w[i].epA;
      if (out[k].epB > out[k].epA) out[k].synopsis[0] = 0;   // of one of them: the show's instead
      continue;
    }
    out[n++] = w[i];
  }
  for (i = 0; i < n / 2; i++) { YoCard t = out[i]; out[i] = out[n - 1 - i]; out[n - 1 - i] = t; }
  return n;
}

// From today on: every followed title with a date, in the order they air.
static int weekNext(YoCard *out, int max) {
  long long order[YO_MAX];
  int n = 0, i, j;
  for (i = 0; i < schedule_n(); i++) {
    const AgItem *it = schedule_list(i);
    YoCard c;
    long long key;
    int d, min = 1500;                   // without a time it goes after the others of its day
    if (!it || !it->imdb[0] || !it->dataNext[0]) continue;
    memset(&c, 0, sizeof c);
    c.idx = -1;
    if (dayOf(it->premiere, c.day, sizeof c.day)) {
      int dd = schedule_days(c.day) - schedule_days(it->dataNext);
      if (dd >= -1 && dd <= 1) {
        time_t t = (time_t)it->premiere;
        struct tm lt;
        c.premiere = it->premiere;
        if (localtime_r(&t, &lt)) min = lt.tm_hour * 60 + lt.tm_min;
      } else c.day[0] = 0;
    }
    if (!c.day[0]) snprintf(c.day, sizeof c.day, "%s", it->dataNext);
    d = schedule_days(c.day);
    if (d == AG_NO_DATA || d < 0) continue;
    snprintf(c.imdb, sizeof c.imdb, "%s", it->imdb);
    snprintf(c.kind, sizeof c.kind, "%s", it->movie ? "movie" : "series");
    snprintf(c.title_text, sizeof c.title_text, "%s", it->title_text);
    snprintf(c.poster, sizeof c.poster, "%s", it->poster);
    snprintf(c.nameEp, sizeof c.nameEp, "%s", it->nameEp);
    snprintf(c.net, sizeof c.net, "%s", it->net);
    snprintf(c.synopsis, sizeof c.synopsis, "%s", it->synopsis);
    c.season = it->season; c.epA = c.epB = it->episode2;
    c.movie = it->movie; c.lanc = it->lanc; c.duration = it->duration;
    key = (long long)d * 2000 + min;
    for (j = n; j > 0 && (order[j - 1] > key ||
         (order[j - 1] == key && strcmp(out[j - 1].title_text, c.title_text) > 0)); j--) {
      if (j < max) { out[j] = out[j - 1]; order[j] = order[j - 1]; }
    }
    if (j >= max) continue;
    out[j] = c; order[j] = key;
    if (n < max) n++;
  }
  return n;
}

static int savedRow(YoCard *out, int *total) {
  static SavedEntry *u;
  YoCard *all;
  int i, n, k = 0;
  if (!u) u = malloc(sizeof *u * SAVED_MAX);
  *total = 0;
  if (!u || (n = saved_union(u, SAVED_MAX)) < 1) return 0;
  all = malloc(sizeof *all * (size_t)n);
  if (!all) return 0;
  for (i = 0; i < n; i++) {
    const CatItem *ci = u[i].cat >= 0 ? cat_item(u[i].cat) : NULL;
    const SavedItem *s = u[i].local >= 0 ? saved_item(u[i].local) : NULL;
    YoCard *c = &all[k];
    long long ms;
    if (!ci && !s) continue;
    memset(c, 0, sizeof *c);
    c->idx = ci ? u[i].cat : -1;
    saved_id_title(s ? s->id : ci->imdb, c->imdb, sizeof c->imdb);
    snprintf(c->kind, sizeof c->kind, "%s", s ? s->kind : ci->kind);
    c->movie = !strcmp(c->kind, "movie");
    // The Library's rule: a show that was watched to the end left the list.
    if (!c->movie && trakt_series_done(c->imdb)) continue;
    snprintf(c->title_text, sizeof c->title_text, "%s", s ? s->title_text : ci->title_text);
    snprintf(c->poster, sizeof c->poster, "%s", s && s->poster[0] ? s->poster : ci ? ci->poster : "");
    snprintf(c->meta, sizeof c->meta, "%s", s ? s->meta : ci->meta);
    c->whenMs = s ? s->whenS * 1000LL : 0;
    ms = trakt_watchlist_ms(c->imdb);
    if (ms > c->whenMs) c->whenMs = ms;
    if (!c->whenMs) c->whenMs = -(long long)k;      // nobody says when: the order it came in
    k++;
  }
  qsort(all, (size_t)k, sizeof *all, cmpWhen);
  *total = k;
  if (k > YO_MAX) k = YO_MAX;
  memcpy(out, all, sizeof *all * (size_t)k);
  free(all);
  return k;
}

static int watchedRow(const YoCard *w, int nW, YoCard *out, int *total) {
  int i, k, n = 0;
  *total = 0;
  for (i = 0; i < nW; i++) {
    for (k = 0; k < n; k++) if (!strcmp(out[k].imdb, w[i].imdb)) break;
    if (k < n) continue;
    if (n >= YO_MAX) { *total = n + 1; break; }
    out[n++] = w[i];
    *total = n;
  }
  return n;
}

// Ties every card to its title in the catalog, in ONE pass over it (a CatItem has
// 15 KB: asking for each card would read the whole catalog dozens of times), and
// puts in the ones it does not have, so that OK and the hold menu work on them as
// on any other card.
static void tie(YoCard *v[], const int *n) {
  static CatItem *newOnes;
  static YoCard *owner[N_ROWS * YO_MAX];
  YoCard *first[N_ROWS * YO_MAX];
  int r, i, k, nCards = 0, nNew = 0, at[N_ROWS * YO_MAX];
  for (r = 0; r < R_ALL; r++)
    for (i = 0; i < n[r]; i++) { if (v[r][i].idx < 0 && !v[r][i].page) owner[nCards++] = &v[r][i]; }
  if (!nCards) return;
  for (i = 0; i < cat_n(); i++) {
    const CatItem *c = cat_item(i);
    char id[24];
    if (!c || !c->imdb[0]) continue;
    saved_id_title(c->imdb, id, sizeof id);
    for (k = 0; k < nCards; k++)
      if (owner[k]->idx < 0 && !strcmp(owner[k]->imdb, id)) owner[k]->idx = i;
  }
  for (k = 0; k < nCards; k++) {
    if (owner[k]->idx >= 0) continue;
    for (i = 0; i < nNew; i++) if (!strcmp(first[i]->imdb, owner[k]->imdb)) break;
    if (i == nNew) first[nNew++] = owner[k];
  }
  if (!nNew) return;
  newOnes = calloc((size_t)nNew, sizeof *newOnes);
  if (!newOnes) return;
  for (i = 0; i < nNew; i++) {
    CatItem *c = &newOnes[i];
    const YoCard *y = first[i];
    snprintf(c->imdb, sizeof c->imdb, "%s", y->imdb);
    snprintf(c->kind, sizeof c->kind, "%s", y->kind);
    snprintf(c->title_text, sizeof c->title_text, "%s", y->title_text);
    snprintf(c->poster, sizeof c->poster, "%s", y->poster);
    snprintf(c->meta, sizeof c->meta, "%s", y->meta);
    if (!strncmp(c->imdb, "tt", 2)) {
      if (!c->poster[0])
        snprintf(c->poster, sizeof c->poster, "https://images.metahub.space/poster/medium/%.15s/img", c->imdb);
      snprintf(c->backdrop, sizeof c->backdrop, "https://images.metahub.space/background/medium/%.15s/img", c->imdb);
      snprintf(c->logo, sizeof c->logo, "https://images.metahub.space/logo/medium/%.15s/img", c->imdb);
    }
    about_fill(c);
  }
  k = cat_append_batch(newOnes, nNew, at);
  for (r = 0; r < nCards; r++)
    for (i = 0; i < k; i++)
      if (owner[r]->idx < 0 && !strcmp(owner[r]->imdb, first[i]->imdb)) owner[r]->idx = at[i];
  free(newOnes); newOnes = NULL;
}

// For Home (yours.h). The list is made again only when what it comes from changed, and Home
// builds its rows again only when the list itself did: the progress of a film that is playing
// moves every few seconds.
static YoCard *pastV;
static int     nPast;
static unsigned pastSig;
unsigned yours_past_signature(void) {
  static unsigned from;
  unsigned now = 2166136261u;
  const char *today = schedule_today(), *s;
  int nW, i;
  YoCard *w;
  now = (now ^ (unsigned)history_version()) * 16777619u;
  now = (now ^ (unsigned)history_state()) * 16777619u;
  if (history_state() == HIST_NO_ACCOUNT) now = (now ^ prog_revision()) * 16777619u;
  for (s = today; s && *s; s++) now = (now ^ (unsigned char)*s) * 16777619u;
  if (pastV && now == from) return pastSig;
  if (!pastV && !(pastV = calloc(YO_PAST, sizeof *pastV))) return 0;
  from = now;
  w = watched(&nW);
  nPast = weekPast(w, nW, pastV);
  free(w);
  pastSig = 2166136261u;
  for (i = 0; i < nPast; i++) {
    for (s = pastV[i].imdb; *s; s++) pastSig = (pastSig ^ (unsigned char)*s) * 16777619u;
    for (s = pastV[i].day; *s; s++) pastSig = (pastSig ^ (unsigned char)*s) * 16777619u;
    pastSig = (pastSig ^ (unsigned)(pastV[i].season * 10000 + pastV[i].epA)) * 16777619u;
    pastSig = (pastSig ^ (unsigned)pastV[i].epB) * 16777619u;
  }
  return pastSig;
}
int yours_past(YoursPast *out, int max) {
  YoCard *v[N_ROWS] = { 0 };
  int n[N_ROWS] = { 0 }, i, q = 0;
  yours_past_signature();
  if (!pastV || nPast < 1) return 0;
  for (i = 0; i < nPast; i++) pastV[i].idx = -1;       // the catalog may have moved since
  v[0] = pastV; n[0] = nPast;
  tie(v, n);
  for (i = nPast > max ? nPast - max : 0; i < nPast; i++) {
    const YoCard *c = &pastV[i];
    YoursPast *o = &out[q];
    if (c->idx < 0) continue;
    memset(o, 0, sizeof *o);
    o->idx = c->idx; o->movie = c->movie; o->season = c->season; o->epA = c->epA; o->epB = c->epB;
    snprintf(o->imdb, sizeof o->imdb, "%s", c->imdb);
    snprintf(o->day, sizeof o->day, "%s", c->day);
    q++;
  }
  return q;
}

static int count(int r) { return r == R_ALL ? nTiles : rows[r].n + rows[r].seeAll; }

static unsigned signature(void) {
  return (unsigned)history_version() * 2654435761u ^ (unsigned)schedule_version() * 40503u
       ^ schedule_list_revision() * 69069u ^ saved_revision() * 1664525u
       ^ (history_state() == HIST_NO_ACCOUNT ? prog_revision() * 22695477u : 0u)
       ^ cat_revision_items() * 134775813u ^ (unsigned)history_state();
}

static void rebuild(void) {
  YoCard was = { 0 }, *w, *v[N_ROWS];
  int nW, n[N_ROWS] = { 0 }, total[N_ROWS] = { 0 }, r, i, hadFocus = 0, atEnd;
  if (!build_) {
    build_ = calloc((size_t)R_ALL * 2 * YO_MAX, sizeof *build_);
    if (!build_) return;
    for (r = 0; r < R_ALL; r++) rows[r].v = build_ + (R_ALL + r) * YO_MAX;
  }
  for (r = 0; r < R_ALL; r++) v[r] = build_ + r * YO_MAX;
  if (row < R_ALL && col[row] < rows[row].n) { was = rows[row].v[col[row]]; hadFocus = 1; }
  atEnd = row < R_ALL && rows[row].seeAll && col[row] == rows[row].n;

  schedule_build();
  w = watched(&nW);
  // THE WEEK GOES ON AT BOTH ENDS (2.0.3, Roro: "no option from there to expand it
  // and see more, in either direction"): before its oldest card the whole watch
  // history, after the last one the whole schedule.
  if (history_state() != HIST_NO_ACCOUNT) {
    memset(v[R_WEEK], 0, sizeof *v[R_WEEK]);
    v[R_WEEK][0].idx = -1; v[R_WEEK][0].page = YOURS_HISTORY;
    n[R_WEEK] = 1;
  }
  n[R_WEEK] += weekPast(w, nW, v[R_WEEK] + n[R_WEEK]);
  rows[R_WEEK].start = n[R_WEEK];
  n[R_WEEK] += weekNext(v[R_WEEK] + n[R_WEEK], YO_MAX - n[R_WEEK]);
  if (n[R_WEEK] == 1 && v[R_WEEK][0].page) n[R_WEEK] = rows[R_WEEK].start = 0;   // nothing between them
  total[R_WEEK] = n[R_WEEK];
  n[R_SAVED] = savedRow(v[R_SAVED], &total[R_SAVED]);
  n[R_WATCHED] = watchedRow(w, nW, v[R_WATCHED], &total[R_WATCHED]);
  free(w);
  tie(v, n);

  for (r = 0; r < R_ALL; r++) {
    memcpy(rows[r].v, v[r], sizeof *v[r] * (size_t)n[r]);
    rows[r].n = n[r];
    rows[r].seeAll = total[r] > n[r] || (r == R_WEEK ? n[r] > 0 : n[r] > 8);
    if (r == R_WATCHED && history_state() == HIST_NO_ACCOUNT) rows[r].seeAll = 0;  // no page for it
  }
  nTiles = 0;
  tiles[nTiles++] = YOURS_LIBRARY;
  tiles[nTiles++] = YOURS_LISTS;
  tiles[nTiles++] = YOURS_SCHEDULE;
  if (history_state() != HIST_NO_ACCOUNT) tiles[nTiles++] = YOURS_HISTORY;

  // The focus stays on its title. Until the person moves, the week opens on today.
  if (hadFocus && moved)
    for (i = 0; i < rows[row].n; i++) {
      const YoCard *c = &rows[row].v[i];
      if (c->page == was.page && !strcmp(c->imdb, was.imdb) && (row != R_WEEK || (!strcmp(c->day, was.day) && c->epA == was.epA))) {
        if (i != col[row] && i <= YO_MAX) { focusA[row][i] = focusA[row][col[row]]; focusA[row][col[row]] = 0.0f; }
        col[row] = i;
        break;
      }
    }
  if (atEnd && moved && rows[row].seeAll && rows[row].n <= YO_MAX && col[row] != rows[row].n) {
    focusA[row][rows[row].n] = focusA[row][col[row]]; focusA[row][col[row]] = 0.0f;
    col[row] = rows[row].n;
  }
  for (r = 0; r < N_ROWS; r++) {
    if (r == R_WEEK && !moved) {
      col[r] = rows[r].start < rows[r].n ? rows[r].start : rows[r].n - 1;
    }
    if (col[r] >= count(r)) col[r] = count(r) - 1;
    if (col[r] < 0) col[r] = 0;
  }
  if (!count(row)) { for (r = 0; r < N_ROWS; r++) if (count(r)) { row = r; break; } }
  if (!moved) for (r = 0; r < N_ROWS; r++) if (count(r)) { row = r; break; }
}

// ---------------------------------------------------------------------------
// Focus
// ---------------------------------------------------------------------------
static int rowStep(int from, int dir) {
  int r;
  for (r = from + dir; r >= 0 && r < N_ROWS; r += dir) if (count(r)) return r;
  return -1;
}
static float cardX(int r, int c) {
  float x = (float)c * (r == R_ALL ? YO_TILE_STEP : YO_STEP);
  if (r == R_WEEK && rows[r].start > 0 && c >= rows[r].start) x += YO_NOW_GAP;
  return x;
}
static float cardW(int r) { return r == R_ALL ? YO_TILE_W : YO_CARD_W; }
// Home's rule: the card in focus takes the first place and the row slides under it,
// up to the last card. The week keeps what was just watched in view on the left.
static float scrollOf(int r) {
  float util = NV_SCREEN_W - settings_content_x() - NV_HOME_SAFE_RIGHT, slack = 12.0f, end, t;
  int c = col[r];
  if (r == R_WEEK) c = c > YO_WEEK_BACK ? c - YO_WEEK_BACK : 0;
  t = cardX(r, c) - (c ? slack : 0.0f);
  end = cardX(r, count(r) - 1) + cardW(r) + slack - util;
  if (t > end) t = end;
  return t > 0.0f ? t : 0.0f;
}

void yours_start(void) {
  int r;
  quit = 0; asked = 0; askedPage = YOURS_NOTHING; okSince = 0;
  history_request();
  schedule_start();
  if (waitingPage != YOURS_NOTHING && started) {      // back from one of the full pages
    waitingPage = YOURS_NOTHING;
    goingBack = 1;
    rebuild();
    return;
  }
  started = 1;
  waitingPage = YOURS_NOTHING;
  moved = 0; row = 0;
  memset(col, 0, sizeof col);
  memset(focusA, 0, sizeof focusA);
  memset(velX, 0, sizeof velX);
  memset(rev, 0, sizeof rev);
  velRow = 0.0f;
  restRow = restCol = -1;
  memset(&stage, 0, sizeof stage);
  stage.row = -1;
  nCopyL = 0;
  rebuild();
  schedule_update_consecutive();
  rowPos = (float)row;
  for (r = 0; r < N_ROWS; r++) scrollX[r] = scrollOf(r);
  enteredAt = SDL_GetTicks();
}

int yours_wants_quit(void) { int q = quit; quit = 0; return q; }
int yours_asked_open(HomeItem *out) {
  if (!asked) return 0;
  asked = 0;
  *out = askedItem;
  return 1;
}
YoursPage yours_asked_page(void) { YoursPage p = askedPage; askedPage = YOURS_NOTHING; return p; }
int yours_waiting(void) { return waitingPage != YOURS_NOTHING; }

static void goPage(YoursPage p) { askedPage = waitingPage = p; }
static YoursPage pageOfRow(int r) {
  return r == R_WEEK ? YOURS_SCHEDULE : r == R_SAVED ? YOURS_LIBRARY : YOURS_HISTORY;
}

static void open_(void) {
  const CatItem *ci;
  if (row == R_ALL) { if (col[row] < nTiles) goPage((YoursPage)tiles[col[row]]); return; }
  if (col[row] >= rows[row].n) { goPage(pageOfRow(row)); return; }
  if (rows[row].v[col[row]].page) { goPage((YoursPage)rows[row].v[col[row]].page); return; }
  ci = inCatalog(&rows[row].v[col[row]]);
  if (!ci) return;
  page_trailer_close();                  // the title page fades in from the picture
  memset(&askedItem, 0, sizeof askedItem);
  askedItem.idx_ = rows[row].v[col[row]].idx;
  askedItem.rect = rectFocus;
  askedItem.art_img = ci->backdrop[0] ? ci->backdrop : ci->poster;
  askedItem.title_text = ci->title_text;
  askedItem.genre_name = ci->genre_name;
  askedItem.meta = ci->meta;
  asked = 1;
}

void yours_event(const SDL_Event *e) {
  SDL_Keycode k = e->key.keysym.sym;
  int ok = k == SDLK_RETURN || k == SDLK_KP_ENTER, r;
  if (e->type == SDL_QUIT) { quit = 1; return; }
  if (page_trailer_event(e)) return;
  if (ok) {                              // acts on release: held, it opens the menu
    if (e->type == SDL_KEYDOWN) {
      if (!e->key.repeat) { okSince = SDL_GetTicks(); if (!okSince) okSince = 1; }
    } else if (e->type == SDL_KEYUP && okSince) {
      Uint32 held = SDL_GetTicks() - okSince;
      okSince = 0;
      if (held >= NV_HOLD_MS && row < R_ALL && col[row] < rows[row].n && inCatalog(&rows[row].v[col[row]]))
        { card_open_from(rectFocus, rectArt, 18.0f / YO_CARD_H * YO_CARD_W); ctx_open(rows[row].v[col[row]].idx); }
      else open_();
    }
    return;
  }
  if (e->type != SDL_KEYDOWN) return;
  okSince = 0;
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) {
    // First back to the top row, on today; from there, out.
    int top = rowStep(-1, 1);
    if (top >= 0 && row != top) { row = top; moved = 1; }
    else quit = 1;
    return;
  }
  if (k == SDLK_LEFT && col[row] > 0) { col[row]--; moved = 1; }
  else if (k == SDLK_RIGHT && col[row] < count(row) - 1) { col[row]++; moved = 1; }
  else if (k == SDLK_DOWN && (r = rowStep(row, 1)) >= 0) { row = r; moved = 1; }
  else if (k == SDLK_UP) {
    if ((r = rowStep(row, -1)) >= 0) { row = r; moved = 1; }
    else quit = 1;                       // the top bar
  }
}

// ---------------------------------------------------------------------------
// The picture and the texts
// ---------------------------------------------------------------------------
static void artOf(const YoCard *c, char *dst, size_t size) {
  const CatItem *ci = inCatalog(c);
  const char *u = ci ? hero_art_url_highlight(ci, settings_hero_source(), settings_hero_art_different()) : NULL;
  snprintf(dst, size, "%s", u ? u : "");
}

static void focusStage(YoStage *s) {
  int r = row, c = col[row];
  const CatItem *ci;
  const char *l;
  memset(s, 0, sizeof *s);
  s->row = r;
  if (r == R_ALL || c >= rows[r].n || rows[r].v[c].page) {
    // A page, not a title: the picture is the one of its first card.
    int from;
    s->page = r == R_ALL ? tiles[c] : c < rows[r].n ? rows[r].v[c].page : (int)pageOfRow(r);
    from = s->page == YOURS_SCHEDULE ? R_WEEK : s->page == YOURS_HISTORY ? R_WATCHED : R_SAVED;
    if (s->page == YOURS_LISTS && rows[R_SAVED].n > 1) s->c = rows[R_SAVED].v[1];
    else if (rows[from].n)
      s->c = rows[from].v[from == R_WEEK && rows[from].start < rows[from].n ? rows[from].start : 0];
    if (!s->c.imdb[0] && rows[R_WEEK].n > 1) s->c = rows[R_WEEK].v[1];   // no history yet: the week's
  } else s->c = rows[r].v[c];
  if (!s->c.imdb[0]) return;
  artOf(&s->c, s->art, sizeof s->art);
  ci = inCatalog(&s->c);
  l = ci && !s->page ? hero_art_logo_session_observe(ci) : NULL;
  if (l) snprintf(s->logo, sizeof s->logo, "%s", l);
  if (s->page) return;
  // What is said about it. The history and the watchlist bring a name and little else.
  { TitleAbout a;
    memset(&a, 0, sizeof a);
    snprintf(s->genre, sizeof s->genre, "%s", ci ? ci->genre_name : "");
    snprintf(s->meta, sizeof s->meta, "%s", ci && ci->meta[0] ? ci->meta : s->c.meta);
    snprintf(s->synopsis, sizeof s->synopsis, "%.599s", ci ? ci->synopsis : "");
    s->rating = ci && badge_imdb_visible() ? imdb_ep_rating_item(ci) : 0;
    if (!s->synopsis[0] || !strstr(s->genre, "\xc2\xb7") || !about_minutes(s->meta)) {
      static CatItem full;               // the same words as anywhere else in the app
      if (ci) full = *ci;
      else {
        memset(&full, 0, sizeof full);
        snprintf(full.imdb, sizeof full.imdb, "%s", s->c.imdb);
        snprintf(full.kind, sizeof full.kind, "%s", s->c.kind);
      }
      snprintf(full.meta, sizeof full.meta, "%s", s->meta);
      if (!s->synopsis[0]) about_ask(s->c.imdb, s->c.kind, 1, 1);
      if (about_fill(&full)) {
        snprintf(s->genre, sizeof s->genre, "%s", full.genre_name);
        snprintf(s->meta, sizeof s->meta, "%s", full.meta);
        snprintf(s->synopsis, sizeof s->synopsis, "%.599s", full.synopsis);
        if (!s->rating && badge_imdb_visible()) s->rating = full.rating;
      }
    } }
}

static int stageSame(const YoStage *a, const YoStage *b) {
  return a->row == b->row && a->page == b->page && !strcmp(a->c.imdb, b->c.imdb) &&
         !strcmp(a->c.day, b->c.day) && a->c.epA == b->c.epA && !strcmp(a->art, b->art) &&
         !strcmp(a->logo, b->logo) && a->rating == b->rating && !strcmp(a->genre, b->genre) &&
         !strcmp(a->meta, b->meta) && !strcmp(a->synopsis, b->synopsis);
}

static void stageStep(float dt, Uint32 now) {
  static YoStage want;
  int ready;
  if (restRow != row || restCol != col[row]) { restRow = row; restCol = col[row]; restSince = now; }
  (void)dt;
  if (stage.row >= 0 && now - restSince < YO_REST_MS) return;
  focusStage(&want);
  if (stageSame(&want, &stage)) return;
  ready = !want.art[0] || tex_failed(want.art) || tex_get_hero(want.art) != 0;
  if (want.logo[0] && !tex_failed(want.logo) && !tex_get_larg_any(want.logo, NV_ONE_LOGO_W)) ready = 0;
  if (!want.page && want.c.imdb[0] && !want.synopsis[0]) ready = 0;   // on its way: it comes with the rest
  if (!ready && stage.row >= 0 && now - restSince < YO_WAIT_MS) return;
  // One nobody saw yet is replaced, not pushed down.
  if (nCopyL && copyL[0].a > 0.0f) {
    copyL[2] = copyL[1]; copyL[1] = copyL[0];
    if (nCopyL < 3) nCopyL++;
    copyL[0].waited = 0;
  } else if (!nCopyL) { nCopyL = 1; copyL[0].waited = 0; }
  copyL[0].s = want; copyL[0].a = 0.0f;
  stage = want;
}

void yours_update(float dt, Uint32 now) {
  static unsigned seen;
  static Uint32 last;
  int r, c;
  unsigned s = signature();
  if ((s != seen || goingBack) && (now - last > 700u || goingBack)) {
    last = now; goingBack = 0;
    // Cards that come and go do it under a fade of the page as it was.
    if (seen && drawnEm && now - drawnEm < 100u) app_snap_area(0, 0, NV_SCREEN_W, NV_SCREEN_H);
    rebuild();
    seen = signature();                  // the titles it put in the catalog are its own doing
    if (!moved) for (r = 0; r < N_ROWS; r++) scrollX[r] = scrollOf(r);
  }
  for (r = 0; r < N_ROWS; r++) {
    int n = count(r);
    for (c = 0; c < n && c <= YO_MAX; c++) {
      float t = r == row && c == col[r] ? 1.0f : 0.0f;
      if (focusA[r][c] != t) focusA[r][c] = anim_spring(focusA[r][c], t, dt, NV_SPRING_FOCUS);
    }
    if (n) scrollX[r] = anim_spring2(&velX[r], scrollX[r], scrollOf(r), dt, NV_SPRING2_SCROLL);
  }
  // Steps over the rows with nothing in them.
  { int place = 0;
    for (r = 0; r < row; r++) place += count(r) > 0;
    rowPos = anim_spring2(&velRow, rowPos, (float)place, dt, NV_SPRING2_SCROLL); }
  stageStep(dt, now);
  if (stage.row >= 0 && !stage.page && stage.c.imdb[0])
    page_trailer_want(stage.c.imdb, stage.c.kind, stage.c.title_text, stage.meta,
                      stage.row == row && row < R_ALL && col[row] < rows[row].n && !strcmp(rows[row].v[col[row]].imdb, stage.c.imdb));

  // The quality badges of what is near the focus, like every other poster, and what the
  // neighbours will say.
  if (row < R_ALL && now - restSince > 350u) {
    for (c = col[row] - 1; c <= col[row] + 2; c++) {
      const YoCard *y = c >= 0 && c < rows[row].n && !rows[row].v[c].page ? &rows[row].v[c] : NULL;
      const CatItem *ci = y ? inCatalog(y) : NULL;
      if (y && (!ci || !ci->synopsis[0])) about_ask(y->imdb, y->kind, 1, 0);
    }
    if (avail_wants_candidates(now, 600000 + row * 200 + col[row])) {
      int step;
      for (step = 0, r = row; r >= 0 && r < R_ALL && step < 2; r = rowStep(r, 1), step++) {
        int first = col[r] > 3 ? col[r] - 3 : 0;
        for (c = first; c < first + 12 && c < rows[r].n; c++) {
          const YoCard *y = &rows[r].v[c];
          const CatItem *ci = y->page || (r == R_WEEK && y->past) ? NULL : inCatalog(y);
          if (ci) avail_candidate(ci, step * 20 + (c > col[r] ? c - col[r] : col[r] - c));
        }
      }
      avail_step();
    }
  }
}

static void drawPicture(const ArtLayer *l, float a, void *ctx) {
  const char *url = l->path;
  GLuint t;
  (void)ctx;
  if (l->glow || !(t = tex_get_hero(url))) return;
  gfx_tex_aspect_current = tex_aspect(url);
  gfx_drift(settings_art_drift());
  gfx_rect((GfxRect){ 0, 0, NV_SCREEN_W, NV_HERO_FULL_H }, t, GFX_HERO_FULL, 0, 0, 1.0f, 0, 0, 0, 0, a);
  gfx_drift(0);
  gfx_tex_aspect_current = 0.0f;
}

static const char *pageName(int p) {
  return p == YOURS_LIBRARY ? "Library" : p == YOURS_LISTS ? "Lists" : p == YOURS_SCHEDULE ? "Schedule"
                                                                                          : "Watch history";
}
static const char *pageAbout(int p) {
  return p == YOURS_LIBRARY  ? "Everything you saved, with sorting and filters."
       : p == YOURS_LISTS    ? "Your Trakt and Nuvio lists."
       : p == YOURS_SCHEDULE ? "Every show and movie you follow, with reminders and news."
                             : "Everything you watched, day by day.";
}

// Why the title is on this row, in the accent color.
static void why(const YoStage *s, char *dst, size_t size) {
  const YoCard *c = &s->c;
  char when[64], ep[32];
  int d = c->day[0] ? schedule_days(c->day) : AG_NO_DATA;
  dst[0] = 0;
  if (s->row == R_SAVED) {
    char next[160];
    if (schedule_phrase(c->imdb, next, sizeof next)) snprintf(dst, size, "%s", next);
    else if (c->whenMs > 0 && dayOf(c->whenMs / 1000, when, sizeof when)) {
      char day[64];
      schedule_when(when, day, sizeof day);
      snprintf(dst, size, i18n("Saved %s"), day);
    } else snprintf(dst, size, "%s", i18n("Saved"));
    return;
  }
  if (d == AG_NO_DATA) return;
  schedule_when(c->day, when, sizeof when);
  if (c->past) {
    if (s->row == R_WATCHED && !c->movie && c->epA > 0) {
      yours_episodes(c->season, c->epA, c->epB, ep, sizeof ep);
      snprintf(dst, size, i18n("Last watched %s, %s"), ep, when);
    } else snprintf(dst, size, i18n("Watched %s"), when);
    return;
  }
  if (c->movie) {
    snprintf(dst, size, i18n(c->lanc == AG_LANC_DIGITAL ? "Streaming %s" : c->lanc == AG_LANC_CINEMA
                             ? "In theaters %s" : "Out %s"), when);
    return;
  }
  { char hour[8] = "";
    time_t t = (time_t)c->premiere;
    struct tm lt;
    if (c->premiere > 0 && localtime_r(&t, &lt)) strftime(hour, sizeof hour, "%H:%M", &lt);
    if (hour[0]) snprintf(dst, size, i18n(c->epA == 1 ? "New season %s at %s" : "New episode %s at %s"), when, hour);
    else snprintf(dst, size, i18n(c->epA == 1 ? "New season %s" : "New episode %s"), when); }
}

static void drawCopy(const YoStage *s, float a) {
  const float x = settings_content_x();
  const YoCard *c = &s->c;
  char t[400];
  float y = NV_ONE_TEXT_Y, h;
  TxtLine l;
  if (s->page) {
    l = txt_line(TXT_COND_TITLE1, i18n(pageName(s->page)), 255, 255, 255, 255);
    txt_draw_alpha(l, x, NV_ONE_LOGO_BASE - (float)l.h, a);
    txt_block(TXT_COND_HERO_SIN, i18n(pageAbout(s->page)), 236, 237, 241, x, y, NV_ONE_SIN_W, NV_ONE_LD_SIN, a, 2);
    return;
  }
  if (!c->imdb[0]) return;
  { GLuint tex = s->logo[0] ? tex_get_larg_any(s->logo, NV_ONE_LOGO_W) : 0;
    if (s->logo[0]) live_color_set_logo(s->logo, LIVE_COLOR_HOME);
    if (tex) {
      float ap = tex_aspect(s->logo), w;
      if (ap <= 0.0f) ap = 4.0f;
      h = NV_ONE_LOGO_H; w = h * ap;
      if (w > NV_ONE_LOGO_W) { w = NV_ONE_LOGO_W; h = w / ap; }
      gfx_tex_aspect_current = 0.0f;
      gfx_rect((GfxRect){ x, NV_ONE_LOGO_BASE - h, w, h }, tex, tex_brand_dark(s->logo) ? GFX_BRAND : GFX_TEXT,
               0, 0, 0, 0.0f, 1, 1, 1, a);
    } else if (!s->logo[0] || tex_failed(s->logo)) {
      l = txt_line(TXT_COND_TITLE1, c->title_text[0] ? c->title_text : " ", 255, 255, 255, 255);
      if (l.w <= 1000.0f) txt_draw_alpha(l, x, NV_ONE_LOGO_BASE - (float)l.h, a);
      else {
        h = txt_block(TXT_COND_TITLE2, c->title_text, 255, 255, 255, -1, 0, 1000.0f, 64, 0.0f, 2);
        txt_block(TXT_COND_TITLE2, c->title_text, 255, 255, 255, x, NV_ONE_LOGO_BASE - h, 1000.0f, 64, a, 2);
      }
    } }
  why(s, t, sizeof t);
  if (t[0]) {
    // One white raster, colored when drawn: see copyPart in home.c.
    int ir, ig, ib;
    settings_accent_text(&ir, &ig, &ib);
    l = txt_line_cut(TXT_COND_CALLOUT, t, 255, 255, 255, 255, NV_ONE_SIN_W);
    if (l.tex)
      gfx_rect((GfxRect){ (float)(int)(x + 0.5f), y, (float)l.w, (float)l.h }, l.tex, GFX_BRAND, 0, 0, 0, 0.0f,
               ir / 255.0f, ig / 255.0f, ib / 255.0f, a);
    y += 42.0f;
  }
  // The facts: of the episode on the week, of the title on the other rows.
  { size_t k = 0;
    int rating = s->rating;
    char ep[32];
    float cx = x;
    t[0] = 0;
#define YO_ADD(str) do { const char *s_ = (str); if (s_ && s_[0] && k < sizeof t) \
      k += (size_t)snprintf(t + k, sizeof t - k, "%s%s", k ? "  \xc2\xb7  " : "", s_); } while (0)
    if (s->row == R_WEEK && !c->movie && c->epA > 0) {
      yours_episodes(c->season, c->epA, c->epB, ep, sizeof ep);
      YO_ADD(ep);
      if (c->epB == c->epA) YO_ADD(c->nameEp);
      if (c->duration > 0) { char m[24]; snprintf(m, sizeof m, "%d min", c->duration); YO_ADD(m); }
      YO_ADD(c->net);
      rating = 0;
    } else {
      YO_ADD(s->genre);
      YO_ADD(s->meta);
    }
#undef YO_ADD
    h = 28.0f;
    if (t[0]) {
      l = txt_line_cut(TXT_COND_HERO_META, t, 205, 207, 212, 255, NV_ONE_SIN_W);
      txt_draw_alpha(l, x, y, a);
      cx += l.w + 22.0f; h = l.h;
    }
    if (rating > 0) badge_imdb(cx, y + (h - BADGE_H) * 0.5f, rating, 0, a);
    if (t[0] || rating > 0) y += 48.0f; }
  { const char *syn = s->row == R_WEEK && c->synopsis[0] ? c->synopsis : s->synopsis;
    // The week's title and its days are higher than the other rows': one line less.
    if (syn[0]) txt_block(TXT_COND_HERO_SIN, syn, 236, 237, 241, x, y, NV_ONE_SIN_W, NV_ONE_LD_SIN, a,
                          s->row == R_WEEK ? 2 : 3); }
}

#define YO_COPY_MS 200.0f
static void drawCopies(Uint32 now) {
  float ms = drawnEm && now - drawnEm < 200u ? (float)(now - drawnEm) : 16.0f;
  unsigned long before = txt_refused;
  int i, ready;
  if (!nCopyL) return;
  if (ms > 33.0f) ms = 33.0f;
  if (copyL[0].a < 1.0f) txt_boost(6);
  if (copyL[0].a <= 0.0f) drawCopy(&copyL[0].s, 0.0f);
  ready = txt_refused == before || ++copyL[0].waited > 12;
  if (anim_policy_reduced || (app_snap_held() && ready)) { copyL[0].a = 1.0f; nCopyL = 1; }
  else if (ready || copyL[0].a > 0.0f) {
    copyL[0].a = anim_clamp(copyL[0].a + ms / YO_COPY_MS, 0.0f, 1.0f);
    for (i = 1; i < nCopyL; i++) copyL[i].a -= ms / YO_COPY_MS;
    while (nCopyL > 1 && copyL[nCopyL - 1].a <= 0.0f) nCopyL--;
  }
  for (i = nCopyL - 1; i >= 0; i--)
    if (copyL[i].a > 0.0f) drawCopy(&copyL[i].s, anim_smooth(copyL[i].a));
}

// ---------------------------------------------------------------------------
// The row
// ---------------------------------------------------------------------------
static void pointerCard(int r, int c) { row = r; if (c < count(r)) col[r] = c; moved = 1; }

static void ring(GfxRect r, float radius, float f, float a) {
  float ar, ag, ab;
  if (f <= 0.01f || eyes_card(r, radius, f, a)) return;
  settings_accent(&ar, &ag, &ab);
  if (settings_focus_glow())
    gfx_rect((GfxRect){ r.x - 24.0f, r.y - 24.0f, r.w + 48.0f, r.h + 48.0f }, 0, GFX_SHADOW,
             1.0f, 0, 0, 0.5f, ar, ag, ab, 0.24f * f * a);
  gfx_ring_outside(r, radius, 3.0f, 4.0f, ar, ag, ab, f * a);
}

static void drawPoster(const char *url, GfxRect r, float radius, const char *name, float f, float a,
                       RevealArt *ra, float shine, Uint32 now) {
  GLuint t = url[0] ? tex_get_larg(url, YO_CARD_W) : 0;
  float in = ra ? reveal_art(ra, t != 0, now) : 1.0f;
  if (t) {
    if (in < 0.999f)
      gfx_color(r, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G, NV_COLOR_SKELETON_B, a);
    gfx_tex_aspect_current = tex_aspect(url);
    gfx_sweep_current = shine;
    gfx_rect(r, t, GFX_CARD, f, 0, 0, radius, 0, 0, 0, a * in);
    gfx_sweep_current = 0.0f;
    gfx_tex_aspect_current = 0.0f;
  } else if (url[0] && !tex_failed(url))
    gfx_skeleton(r, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G, NV_COLOR_SKELETON_B, a);
  else art_missing_draw(r, radius, name, 1, a);
}

// "Today", "Yesterday", "Wed 9": the day over the first card of each day.
static void dayName(const char *iso, char *dst, size_t size) {
  int d = schedule_days(iso);
  char w[32], m[32];
  if (d == 0)       snprintf(dst, size, "%s", i18n("Today"));
  else if (d == 1)  snprintf(dst, size, "%s", i18n("Tomorrow"));
  else if (d == -1) snprintf(dst, size, "%s", i18n("Yesterday"));
  else {
    snprintf(w, sizeof w, "%s", i18n(schedule_week_name(schedule_week(iso))));
    if (d < 7 && d > -7) snprintf(dst, size, "%s %d", w, schedule_day(iso));
    else {
      snprintf(m, sizeof m, "%s", i18n(schedule_month_name(schedule_month(iso))));
      if (strlen(m) > 3 && (unsigned char)m[2] < 0x80) m[3] = 0;
      snprintf(dst, size, "%s %d %s", w, schedule_day(iso), m);
    }
  }
}

static void drawDays(float dy, float a) {
  const YoRow *w = &rows[R_WEEK];
  float x0 = settings_content_x(), y = YO_WEEK_DAYS + dy, end = -1.0f, ar, ag, ab;
  int ir, ig, ib, c, first = w->n && w->v[0].page, stuck = -1;
  settings_accent_text(&ir, &ig, &ib);
  settings_accent(&ar, &ag, &ab);
  // The day whose first card already slid out stays on the left edge.
  for (c = first; c < w->n; c++) if (x0 + cardX(R_WEEK, c) - scrollX[R_WEEK] < x0 - 1.0f) stuck = c;
  for (c = first; c < w->n; c++) {
    float x = x0 + cardX(R_WEEK, c) - scrollX[R_WEEK], b = a, room = 1e6f;
    char t[64];
    TxtLine l;
    int today, k;
    if (c > first && !strcmp(w->v[c].day, w->v[c - 1].day) && c != stuck) continue;
    if (c < stuck) continue;
    if (c == stuck) {
      for (k = c + 1; k < w->n; k++) if (strcmp(w->v[k].day, w->v[c].day)) break;
      if (k == c + 1) {                  // its last card is leaving: it goes with it
        b *= anim_clamp(1.0f - (x0 - x) / (YO_CARD_W * 0.6f), 0.0f, 1.0f);
      }
      if (k < w->n) room = x0 + cardX(R_WEEK, k) - scrollX[R_WEEK] - x0 - 16.0f;
      if (k > c + 1) x = x0;
    }
    if (x > NV_SCREEN_W || b <= 0.01f) continue;
    dayName(w->v[c].day, t, sizeof t);
    today = schedule_days(w->v[c].day) == 0;
    l = txt_line_cut(TXT_COND_CAPTION, t, today ? ir : 222, today ? ig : 224, today ? ib : 230, 255,
                     room < 1e5f && room > 40.0f ? room : 400.0f);
    if (end > 0.0f && x - 14.0f > end)
      gfx_color((GfxRect){ end, y + l.h * 0.5f, x - 14.0f - end, 1.5f }, 0.0f, 1, 1, 1, 0.16f * a);
    txt_draw_alpha(l, x, y, b * (w->v[c].past ? 0.72f : 1.0f));
    end = x + l.w + 14.0f;
  }
  if (end > 0.0f && end < NV_SCREEN_W - 40.0f && w->n) {
    float x = x0 + cardX(R_WEEK, w->n - 1) - scrollX[R_WEEK] + YO_CARD_W;
    if (x > NV_SCREEN_W) x = NV_SCREEN_W;
    if (x > end) gfx_color((GfxRect){ end, y + 13.0f, x - end, 1.5f }, 0.0f, 1, 1, 1, 0.16f * a);
  }
  // Now: a line between what was and what will be.
  if (w->start > first && w->start <= w->n) {
    float x = x0 + cardX(R_WEEK, w->start - 1) - scrollX[R_WEEK] + YO_CARD_W + (YO_STEP - YO_CARD_W + YO_NOW_GAP) * 0.5f;
    if (x > 8.0f && x < NV_SCREEN_W)
      gfx_color((GfxRect){ x - 1.5f, y - 2.0f, 3.0f, YO_CARDS_Y + YO_CARD_H + dy - y + 2.0f }, 0.0f, ar, ag, ab, 0.9f * a);
  }
}

static void drawCards(int r, float dy, float a, Uint32 now, float shine) {
  float x0 = settings_content_x(), radius = 18.0f / YO_CARD_H;
  int pass, c, n = count(r);
  for (pass = 0; pass < 2; pass++)       // the one in focus over its neighbours
    for (c = 0; c < n; c++) {
      const YoCard *y = c < rows[r].n && !rows[r].v[c].page ? &rows[r].v[c] : NULL;
      float f = focusA[r][c], x = x0 + cardX(r, c) - scrollX[r] + (r == row ? card_open_shift(c - col[r]) : 0.0f), esc = 1.0f + 0.05f * f, b, in;
      GfxRect q;
      if ((pass == 1) != (f > 0.01f)) continue;
      if (x > NV_SCREEN_W + 20.0f || x < -YO_CARD_W - 20.0f) continue;
      in = r == row ? reveal_enters(enteredAt, (float)(x / YO_STEP) * 30.0f, now) : 1.0f;
      b = a * in;
      q = (GfxRect){ x - YO_CARD_W * (esc - 1.0f) * 0.5f,
                     YO_CARDS_Y + dy + (1.0f - in) * 24.0f - YO_CARD_H * (esc - 1.0f) * 0.5f,
                     YO_CARD_W * esc, YO_CARD_H * esc };
      if (y && y->past && r == R_WEEK) b *= 0.55f + 0.45f * f;   // what is over steps back
      ring(q, radius, f, b);
      if (y) {
        const CatItem *ci = inCatalog(y);
        const char *u = ci && ci->poster[0] ? ci->poster : y->poster;
        char cap[96];
        if (r == row && c == col[r]) snprintf(rectArt, sizeof rectArt, "%s", u);
        drawPoster(u, q, radius, y->title_text, f, b, &rev[r][c], r == row && c == col[r] ? shine : 0.0f, now);
        // Everything on the Watched row was watched: only the quality says something there.
        if (ci && r == R_WATCHED) avail_draw(ci, q.x, q.y, q.w, f, b);
        else if (ci && !y->past) card_labels(ci, q.x, q.y, q.w, q.h, f, b);
        cap[0] = 0;
        if (r == R_WEEK) {
          if (y->movie) snprintf(cap, sizeof cap, "%s", i18n("Movie"));
          else if (y->epA > 0) yours_episodes(y->season, y->epA, y->epB, cap, sizeof cap);
        } else if (f > 0.01f || settings_labels_poster()) snprintf(cap, sizeof cap, "%s", y->title_text);
        if (cap[0]) {
          TxtLine l = txt_line_cut(TXT_COND_CAPTION, cap, 232, 233, 238, 255, YO_CARD_W + 12.0f);
          float v = r == R_WEEK || settings_labels_poster() ? 0.72f + 0.28f * f : f;
          txt_draw_alpha(l, x, YO_CARDS_Y + YO_CARD_H + dy + 14.0f, b * v);
        }
      } else {
        TxtLine l1 = txt_line(TXT_TITLE2, c < rows[r].n ? "\xe2\x86\x90" : "\xe2\x86\x92", 236, 237, 242, 255);
        TxtLine l2 = txt_line(TXT_COND_ROW_TITLE, "See all", 190, 194, 203, 255);
        float h = l1.h + 14.0f + l2.h, yy = q.y + (q.h - h) * 0.5f;
        gfx_color(q, radius, 1, 1, 1, (0.06f + 0.10f * f) * b);
        gfx_rect(q, 0, GFX_RING, 0, 2.0f / q.h, 0, radius, 1, 1, 1, 0.12f * b);
        txt_draw_alpha(l1, q.x + (q.w - l1.w) * 0.5f, yy, 0.95f * b);
        txt_draw_ink(TXT_COND_ROW_TITLE, "See all", 0.0f, 194, 255, f, q.x + (q.w - l2.w) * 0.5f, yy + l1.h + 14.0f, b);
        if (r == R_WEEK) {               // the two ends lead to different pages: which one
          TxtLine l = txt_line_cut(TXT_COND_CAPTION, i18n(pageName(c < rows[r].n ? rows[r].v[c].page : (int)pageOfRow(r))),
                                   232, 233, 238, 255, YO_CARD_W + 12.0f);
          txt_draw_alpha(l, x, YO_CARDS_Y + YO_CARD_H + dy + 14.0f, b * (0.72f + 0.28f * f));
        }
      }
      if (f > 0.5f && r == row && c == col[r]) rectFocus = q;
      if (a > 0.5f && r == row) pointer_target(q.x, q.y, q.w, q.h, pointerCard, NULL, r, c);
    }
}

// The wide cards of the last row: the name of the page, how much is in it and the
// first posters of what it holds.
static void drawTiles(float dy, float a, Uint32 now) {
  float x0 = settings_content_x(), radius = 22.0f / YO_TILE_H;
  int i, k;
  (void)now;
  for (i = 0; i < nTiles; i++) {
    float f = focusA[R_ALL][i], esc = 1.0f + 0.04f * f, x = x0 + cardX(R_ALL, i) - scrollX[R_ALL];
    GfxRect q = { x - YO_TILE_W * (esc - 1.0f) * 0.5f, YO_CARDS_Y + dy - YO_TILE_H * (esc - 1.0f) * 0.5f,
                  YO_TILE_W * esc, YO_TILE_H * esc };
    int page = tiles[i], from = page == YOURS_SCHEDULE ? R_WEEK : page == YOURS_HISTORY ? R_WATCHED : R_SAVED;
    int first = page == YOURS_SCHEDULE ? rows[R_WEEK].start : page == YOURS_LISTS ? 3 : 0;
    if (x > NV_SCREEN_W) break;
    ring(q, radius, f, a);
    gfx_color(q, radius, 0.10f + 0.05f * f, 0.105f + 0.05f * f, 0.125f + 0.05f * f, 0.94f * a);
    for (k = 2; k >= 0; k--) {           // three posters, the nearest one on top
      const YoCard *y = first + k < rows[from].n ? &rows[from].v[first + k] : NULL;
      const CatItem *ci = y ? inCatalog(y) : NULL;
      const char *u = ci && ci->poster[0] ? ci->poster : y ? y->poster : "";
      float h = q.h - 56.0f - (float)k * 22.0f, w = h * (2.0f / 3.0f);
      GfxRect p = { q.x + q.w - 28.0f - w - (2.0f - (float)k) * 34.0f, q.y + (q.h - h) * 0.5f, w, h };
      GLuint t = u[0] ? tex_get_larg(u, YO_CARD_W) : 0;
      if (!t) continue;
      gfx_tex_aspect_current = tex_aspect(u);
      gfx_rect(p, t, GFX_CARD, 0, 0, 0, 12.0f / h, 0, 0, 0, a * (1.0f - 0.28f * (float)k));
      gfx_tex_aspect_current = 0.0f;
    }
    // A long name takes two lines: the posters leave no room for it on one.
    { const char *name = i18n(pageName(page));
      float h = txt_block(TXT_COND_ROW_TITLE, name, 246, 247, 250, -1, 0, YO_TILE_NAME, 40.0f, 0.0f, 2);
      txt_block(TXT_COND_ROW_TITLE, name, 246, 247, 250, q.x + 28.0f, q.y + q.h - 28.0f - h, YO_TILE_NAME, 40.0f, a, 2); }
    pointer_target(q.x, q.y, q.w, q.h, pointerCard, NULL, R_ALL, i);
  }
}

void yours_draw(Uint32 now) {
  static const char *NAME[N_ROWS] = { "Watched and coming up", "Saved", "Watched", "Everything" };
  float shine = reveal_sweep(&sweep, row * 100 + col[row], now), x0 = settings_content_x();
  int r, place = 0;
  if (stage.art[0]) live_color_set(stage.art, LIVE_COLOR_HOME);
  { static ArtStack stack;
    ArtLayer want;
    memset(&want, 0, sizeof want);
    snprintf(want.path, sizeof want.path, "%s", stage.art);
    art_stack_draw(&stack, &want, page_trailer_draw(), anim_policy_reduced, drawPicture, NULL); }
  drawCopies(now);
  drawnEm = now ? now : 1u;

  for (r = 0; r < N_ROWS; r++) {
    float off, dy, a, at;
    TxtLine l;
    if (!count(r)) continue;
    off = (float)place++ - rowPos;
    if (off < -1.0f || off > 1.6f) continue;
    dy = off * NV_ONE_PITCH;
    a = off < 0.0f ? anim_clamp(1.0f + off * 4.0f, 0.0f, 1.0f) : 1.0f;   // gone before it reaches the texts
    at = a * (0.45f + 0.55f * anim_clamp(1.0f - (off < 0.0f ? -off : off), 0.0f, 1.0f));
    if (a <= 0.01f) continue;
    l = txt_line(TXT_COND_ROW_TITLE, i18n(NAME[r]), 245, 246, 249, 255);
    // The week's title leaves room for the days; waiting below, it is where the
    // others are.
    { float y = NV_ONE_TOP + dy;
      if (r == R_WEEK) y = (off > 0.0f ? NV_ONE_TOP + (YO_WEEK_TITLE - NV_ONE_TOP) * anim_clamp(1.0f - off, 0.0f, 1.0f)
                                       : YO_WEEK_TITLE) + dy;
      txt_draw_alpha(l, x0, y, at); }
    if (YO_CARDS_Y + dy < NV_SCREEN_H + 20.0f) {
      if (r == R_ALL) drawTiles(dy, a, now);
      else {
        if (r == R_WEEK) drawDays(dy, a);
        drawCards(r, dy, a, now, shine);
      }
    }
  }
  // Nothing dated and nothing watched yet: say what fills the page.
  if (!count(R_WEEK) && !count(R_SAVED) && !count(R_WATCHED)) {
    int wait = schedule_updating() || history_state() == HIST_LOADING;
    TxtLine l = txt_line(TXT_COND_TITLE3, i18n(wait ? "Getting your shows and movies\xe2\x80\xa6" : "Nothing here yet"), 255, 255, 255, 255);
    txt_draw(l, x0, NV_ONE_TOP - 190.0f);
    // In the empty half of the page, looking at the tile that would fill it.
    if (eyes_quiet() && wait) eyes_waiting(1400.0f, NV_ONE_TOP - 250.0f, 96.0f, 1.0f, 0.3f, 0, now);
    else if (eyes_quiet()) eyes_nothing(1400.0f, NV_ONE_TOP - 250.0f, 96.0f, 1.0f, -0.8f + 0.4f * (float)col[R_ALL], 0.6f, now);
    if (!wait)
      txt_block(TXT_COND_HERO_SIN, i18n("Save a show or a movie and its dates show up here, next to what you watched."),
                200, 203, 210, x0, NV_ONE_TOP - 124.0f, NV_ONE_SIN_W, NV_ONE_LD_SIN, 1.0f, 2);
  }
}
