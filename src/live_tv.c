#define _GNU_SOURCE
#include "live_tv_int.h"
#include "anim.h"
#include "data.h"
#include "island.h"
#include "lang.h"
#include "layout.h"
#include "live_add.h"
#include "live_relay.h"
#include "nord.h"
#include "okkey.h"
#include "player.h"
#include "profiles.h"
#include "settings.h"
#include "sleep.h"
#include "streams.h"
#include "text.h"
#include "video.h"
#include <pthread.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Lv L;

// --- what is kept: live-tv-p<N>.txt, one thing a line -----------------------------------
#define FAVS    400
#define RECENTS  12
#define HIDDEN 1000
#define PINS     24
#define REMINDS  40
#define OTHERS   60
#define WAYHOSTS 40
typedef struct { LiveKey key; long long start; char title[120]; } Remind;
static struct {
  int profile;                              // whose it is; 0 = not read
  LiveKey fav[FAVS], recent[RECENTS], hidden[HIDDEN], last, other[OTHERS];
  int otherAt[OTHERS];                      // the copy of a channel that was asked for
  int nFav, nRecent, nHidden, nOther;
  char pin[PINS][80]; int nPin, ownPins;
  char wayHost[WAYHOSTS][80]; int way[WAYHOSTS], nWay;   // how the TV takes the channels of a server (WY_)
  Remind remind[REMINDS]; int nRemind;
} K;
static Uint32 keepAt;                       // when to write it; 0 = nothing changed

static int byKey(const void *a, const void *b) {
  LiveKey x = *(const LiveKey *)a, y = *(const LiveKey *)b;
  return x < y ? -1 : x > y;
}
static void keep(Uint32 wait) { keepAt = L.now_ + wait; if (!keepAt) keepAt = 1; }
static void keepFile(char d[40]) { snprintf(d, 40, "live-tv-p%d.txt", K.profile); }
static void keepWrite(void) {
  size_t size = 4096 + (size_t)K.nWay * 100 + (size_t)(K.nFav + K.nHidden) * 32 + (size_t)K.nRemind * 200, n = 0;
  char *t, name[40];
  keepAt = 0;
  if (!K.profile || !(t = malloc(size))) return;
#define ADD(...) do { if (n < size) n += (size_t)snprintf(t + n, size - n, __VA_ARGS__); } while (0)
  t[0] = 0;
  if (K.last) ADD("last\t%016llx\n", K.last);
  for (int i = 0; i < K.nFav; i++) ADD("fav\t%016llx\n", K.fav[i]);
  for (int i = 0; i < K.nRecent; i++) ADD("recent\t%016llx\n", K.recent[i]);
  for (int i = 0; i < K.nHidden; i++) ADD("hidden\t%016llx\n", K.hidden[i]);
  for (int i = 0; i < K.nOther; i++) ADD("other\t%016llx\t%d\n", K.other[i], K.otherAt[i]);
  for (int i = 0; i < K.nWay; i++) ADD("way\t%d\t%s\n", K.way[i], K.wayHost[i]);
  if (K.ownPins) { ADD("pins\n"); for (int i = 0; i < K.nPin; i++) ADD("pin\t%s\n", K.pin[i]); }
  for (int i = 0; i < K.nRemind; i++) ADD("remind\t%016llx\t%lld\t%s\n", K.remind[i].key, K.remind[i].start, K.remind[i].title);
#undef ADD
  keepFile(name);
  if (n < size) data_write(name, t);
  free(t);
}
static void keepRead(void) {
  char name[40], *t, *s, *e;
  memset(&K, 0, sizeof K);
  K.profile = profiles_active();
  if (K.profile < 1) K.profile = 1;
  keepFile(name);
  if (!(t = data_read(name))) return;
  for (s = t; *s; s = e) {
    char what[12] = "", *v;
    LiveKey k;
    e = strchr(s, '\n');
    if (e) *e++ = 0; else e = s + strlen(s);
    v = strchr(s, '\t');
    snprintf(what, sizeof what, "%.*s", v ? (int)(v - s) : 11, s);
    if (!strcmp(what, "pins")) { K.ownPins = 1; continue; }
    if (!v) continue;
    v++;
    if (!strcmp(what, "pin")) { if (K.nPin < PINS) snprintf(K.pin[K.nPin++], sizeof K.pin[0], "%s", v); continue; }
    if (!strcmp(what, "way")) {
      const char *h = strchr(v, '\t');
      if (h && K.nWay < WAYHOSTS && atoi(v) >= 0 && atoi(v) < 5) { K.way[K.nWay] = atoi(v); snprintf(K.wayHost[K.nWay++], sizeof K.wayHost[0], "%s", h + 1); }
      continue;
    }
    k = strtoull(v, &v, 16);
    if (!k) continue;
    if (!strcmp(what, "last")) K.last = k;
    else if (!strcmp(what, "fav") && K.nFav < FAVS) K.fav[K.nFav++] = k;
    else if (!strcmp(what, "recent") && K.nRecent < RECENTS) K.recent[K.nRecent++] = k;
    else if (!strcmp(what, "hidden") && K.nHidden < HIDDEN) K.hidden[K.nHidden++] = k;
    else if (!strcmp(what, "other") && K.nOther < OTHERS) { K.other[K.nOther] = k; K.otherAt[K.nOther++] = *v ? atoi(v + 1) : 0; }
    else if (!strcmp(what, "remind") && K.nRemind < REMINDS && *v) {
      Remind *r = &K.remind[K.nRemind++];
      r->key = k; r->start = strtoll(v + 1, &v, 10);
      snprintf(r->title, sizeof r->title, "%s", *v ? v + 1 : "");
    }
  }
  free(t);
  qsort(K.hidden, (size_t)K.nHidden, sizeof K.hidden[0], byKey);
}

// --- channels and groups ----------------------------------------------------------------
static LiveList *held;                      // L.l, for as long as it is on the screen
static int *kindOf[LK_N], nKindOf[LK_N];    // what is on now, newest first
static int *kindNext[LK_N], nKindNext[LK_N], passAt = -1;
static time_t passFor;
static int favs[FAVS], nFavs, recents[RECENTS], nRecents, hids[HIDDEN], nHids;
static int placeIn(int g, int c);
static int *found, nFound, foundNames, searchAt = -1;
static unsigned char *isFound;
static char searchFor[40];
static struct { int g, n, *v; } path;       // the channels you go through stay while you go through them

static const char *const KIND_NAME[LK_N] = { "", "Films now", "Series now", "Sports now", "News now", "Kids now" };
const char *const LV_KEYS[38] = {
  "a","b","c","d","e","f","g","h","i","j","k","l","m","n","o","p","q","r","s","t","u","v","w","x","y","z",
  "0","1","2","3","4","5","6","7","8","9", "Space", "Delete" };
static const float TONE[10][3] = {
  { .122f, .341f, .788f }, { .761f, .247f, .525f }, { .059f, .616f, .545f }, { .847f, .137f, .184f }, { .851f, .408f, .227f },
  { .353f, .294f, .839f }, { .184f, .620f, .267f }, { .541f, .227f, .722f }, { .169f, .498f, .620f }, { .659f, .455f, .165f } };

const char *lv_name(int c) { return L.l && c >= 0 && c < L.l->n ? LIVE_TEXT(L.l, L.l->chan[c].name) : ""; }
const float *lv_color(int c) { return TONE[L.l && c >= 0 && c < L.l->n ? L.l->chan[c].tone % 10 : 0]; }
int  lv_numbers(void) { return settings_live_numbers(); }
void lv_clock(time_t t, char d[8]) { struct tm m; d[0] = 0; if (localtime_r(&t, &m)) strftime(d, 8, "%H:%M", &m); }
int  lv_is_now(int g) { return g >= 0 && g < L.nG && L.g[g].kind == GK_NOW; }
int  lv_favorite(int c) { for (int i = 0; i < nFavs; i++) if (favs[i] == c) return i; return -1; }
int  lv_first_list(void) { for (int i = 0; i < L.nG; i++) if (L.g[i].kind >= GK_LIST) return i; return L.nG; }
int  lv_all(void) { int i = L.nG - 1; while (i > 0 && L.g[i].kind != GK_ALL) i--; return i; }
int  lv_pinned(int g) { for (int i = 0; g >= 0 && g < L.nG && i < K.nPin; i++) if (!strcmp(K.pin[i], L.g[g].id)) return 1; return 0; }
static LiveKey keyOf(int c) { return L.l && c >= 0 && c < L.l->n ? L.l->chan[c].key : 0; }

const LiveProg *lv_prog(int c, time_t t) { const LiveProg *p; int i = live_prog_at(c, t); return i >= 0 && live_progs(c, &p) > i ? p + i : NULL; }
const LiveProg *lv_prog_after(int c, time_t t) {
  const LiveProg *p;
  int n = live_progs(c, &p);
  for (int i = 0; i < n; i++) if ((time_t)p[i].start > t) return p + i;
  return NULL;
}
const LiveProg *lv_guide_prog(int c) { return lv_prog(c, L.gt > time(NULL) ? L.gt : time(NULL)); }
int lv_reminded(int c, time_t start) {
  LiveKey k = keyOf(c);
  for (int i = 0; k && i < K.nRemind; i++) if (K.remind[i].key == k && K.remind[i].start == (long long)start) return 1;
  return 0;
}

static void places(void) {                  // favorites and recent ones, as places in the list
  nFavs = nRecents = 0;
  for (int i = 0; i < K.nFav; i++) { int c = live_find(L.l, K.fav[i]); if (c >= 0) favs[nFavs++] = c; }
  for (int i = 0; i < K.nRecent; i++) { int c = live_find(L.l, K.recent[i]); if (c >= 0) recents[nRecents++] = c; }
  nHids = 0;
  for (int i = 0; i < K.nHidden; i++) { int c = live_find(L.l, K.hidden[i]); if (c >= 0) hids[nHids++] = c; }
  L.nG = lv_all() + 1 + (nHids > 0);        // the group of the hidden ones is there while there are any
  if (L.lg >= L.nG) { L.lg = L.lgf = lv_all(); L.fi = 0; }
}
static int hiddenOne(int c) { for (int i = 0; i < nHids; i++) if (hids[i] == c) return 1; return 0; }
// The channels of every group of the list, without the hidden ones.
static void arrange(void) {
  const LiveList *l = L.l;
  int n = 0;
  memset(L.at, 0, (size_t)(l->nGroups + 1) * sizeof *L.at);
#define OUT(c) (K.nHidden && bsearch(&l->chan[c].key, K.hidden, (size_t)K.nHidden, sizeof K.hidden[0], byKey))
  for (int c = 0; c < l->n; c++) if (!OUT(c)) { L.at[l->chan[c].group + 1]++; n++; }
  for (int g = 0; g < l->nGroups; g++) L.at[g + 1] += L.at[g];
  { int *to = malloc((size_t)(l->nGroups + 1) * sizeof *to);
    if (!to) { L.nOrder = 0; return; }
    memcpy(to, L.at, (size_t)(l->nGroups + 1) * sizeof *to);
    for (int c = 0; c < l->n; c++) if (!OUT(c)) L.order[to[l->chan[c].group]++] = c;
    free(to); }
#undef OUT
  L.nOrder = n;
  passAt = 0;                               // what is on now is gathered again
}

// WHAT IS ON NOW over all the channels, a slice a frame: 20,000 at once would be a hitch.
#define SLICE 1200
typedef struct { unsigned start; int chan, at; } Started;
static int byStart(const void *a, const void *b) {
  const Started *x = a, *y = b;
  return x->start != y->start ? (x->start > y->start ? -1 : 1) : x->at - y->at;
}
static Started *started[LK_N];
static void passStep(void) {
  time_t t = time(NULL);
  if (!L.l) return;
  if (passAt < 0) { if (t / 60 == passFor / 60) return; passAt = 0; }
  if (!passAt) { memset(nKindNext, 0, sizeof nKindNext); passFor = t; }
  for (int i = 0; i < SLICE && passAt < L.nOrder; i++, passAt++) {
    int c = L.order[passAt], k = L.l->chan[c].kind;
    const LiveProg *p = lv_prog(c, passFor);
    if (p && p->kind) k = p->kind;
    if (k > LK_OTHER && k < LK_N) started[k][nKindNext[k]++] = (Started){ p ? p->start : 0, c, passAt };
  }
  if (passAt < L.nOrder) return;
  for (int k = 1; k < LK_N; k++) {
    qsort(started[k], (size_t)nKindNext[k], sizeof(Started), byStart);
    for (int i = 0; i < nKindNext[k]; i++) kindNext[k][i] = started[k][i].chan;
    { int *v = kindOf[k]; kindOf[k] = kindNext[k]; kindNext[k] = v; nKindOf[k] = nKindNext[k]; }
  }
  passAt = -1;
}

const int *lv_members(int g, int *n) {
  *n = 0;
  if (!L.l || g < 0 || g >= L.nG) return NULL;
  switch (L.g[g].kind) {
    case GK_FAV: *n = nFavs; return favs;
    case GK_REC: *n = nRecents; return recents;
    case GK_NOW: *n = nKindOf[L.g[g].arg]; return kindOf[L.g[g].arg];
    case GK_LIST: *n = L.at[L.g[g].arg + 1] - L.at[L.g[g].arg]; return L.order + L.at[L.g[g].arg];
    case GK_HID: *n = nHids; return hids;
    default: *n = L.nOrder; return L.order;
  }
}
const int *lv_shown(int *n) {
  if (L.mode == LV_LIST && L.searching && L.q[0]) { *n = nFound; return found; }
  if (L.mode == LV_LIST) return lv_members(L.searching ? lv_all() : L.lg, n);
  return lv_members(L.gi, n);
}
int lv_focus(void) { int n; const int *v = lv_shown(&n); return n ? v[L.fi < 0 ? 0 : L.fi >= n ? n - 1 : L.fi] : -1; }
static int placeIn(int g, int c) { int n; const int *v = lv_members(g, &n); for (int i = 0; i < n; i++) if (v[i] == c) return i; return -1; }
static int groupCalled(const char *id) { for (int i = 0; i < L.nG; i++) if (!strcmp(L.g[i].id, id)) return i; return -1; }
static int ownGroup(int c) {                // its country
  if (L.l && c >= 0) for (int i = lv_first_list(); i < L.nG; i++) if (L.g[i].kind == GK_LIST && L.g[i].arg == L.l->chan[c].group) return i;
  return lv_all();
}
int lv_line(int *out, int max) {            // the pinned ones, and the one you are in, before "All channels"
  int n = 0;
  int all = lv_all();
  for (int g = 0; g < all && n < max - 1; g++) if (lv_pinned(g) || g == L.gi) out[n++] = g;
  if (L.nG) out[n++] = all;
  return n;
}
static int lineAt(int g) { int v[PINS + 4], n = lv_line(v, PINS + 4); for (int i = 0; i < n; i++) if (v[i] == g) return i; return n ? n - 1 : 0; }

static void unmake(void) {
  free(L.g); free(L.order); free(L.at); free(found); free(isFound); free(path.v);
  L.g = NULL; L.order = L.at = found = NULL; isFound = NULL; path.v = NULL; path.n = 0;
  L.nG = L.nOrder = nFound = nFavs = nRecents = 0;
  for (int k = 0; k < LK_N; k++) { free(kindOf[k]); free(kindNext[k]); free(started[k]); kindOf[k] = kindNext[k] = NULL; started[k] = NULL; nKindOf[k] = 0; }
  live_list_release(held); held = NULL; L.l = NULL;
  passAt = searchAt = -1;
}
static void group(const char *id, const char *name, int kind, int arg) {
  LvGroup *g = &L.g[L.nG++];
  snprintf(g->id, sizeof g->id, "%s", id); g->name = name; g->kind = kind; g->arg = arg;
}
// Another list: everything that was a place in the old one is looked up in the new one.
static void make(void) {
  LiveKey kNow = keyOf(L.now), kPrev = keyOf(L.prev), kFoc = keyOf(lv_focus()), kSlot[8], kTune = keyOf(L.tune.chan);
  char gid[80] = "", lid[80] = "", id[16];
  const LiveList *l;
  int ok = 1;
  for (int i = 0; i < 8; i++) kSlot[i] = keyOf(L.slot[i]);
  if (L.gi < L.nG) snprintf(gid, sizeof gid, "%s", L.g[L.gi].id);
  if (L.lg < L.nG) snprintf(lid, sizeof lid, "%s", L.g[L.lg].id);
  unmake();
  L.menu.on = L.mv.on = 0;
  held = live_list_hold(); L.l = l = held;
  if (!l || !l->n) { unmake(); L.now = L.prev = L.tune.chan = -1; return; }
  L.g = calloc((size_t)l->nGroups + 10, sizeof *L.g);
  L.order = malloc((size_t)l->n * sizeof *L.order);
  L.at = calloc((size_t)l->nGroups + 2, sizeof *L.at);
  found = malloc((size_t)l->n * sizeof *found); isFound = calloc((size_t)l->n, 1);
  for (int k = 1; k < LK_N; k++) {
    kindOf[k] = malloc((size_t)l->n * sizeof(int)); kindNext[k] = malloc((size_t)l->n * sizeof(int));
    started[k] = malloc((size_t)l->n * sizeof(Started));
    ok = ok && kindOf[k] && kindNext[k] && started[k];
  }
  if (!ok || !L.g || !L.order || !L.at || !found || !isFound) { unmake(); L.now = L.prev = L.tune.chan = -1; return; }
  group("fav", "Favorites", GK_FAV, 0);
  group("rec", "Recent", GK_REC, 0);
  for (int k = 1; k < LK_N; k++) { snprintf(id, sizeof id, "now%d", k); group(id, KIND_NAME[k], GK_NOW, k); }
  for (int g = 0; g < l->nGroups; g++) group(l->group[g].key, l->group[g].name, GK_LIST, g);
  group("all", "All channels", GK_ALL, 0);
  group("hid", "Hidden", GK_HID, 0);
  if (!K.ownPins) {                         // until the person chooses: these, and the first country
    static const char *const first[] = { "fav", "rec", "now1", "now3" };
    K.nPin = 0;
    for (int i = 0; i < 4; i++) snprintf(K.pin[K.nPin++], sizeof K.pin[0], "%s", first[i]);
    if (l->nGroups) snprintf(K.pin[K.nPin++], sizeof K.pin[0], "%s", l->group[0].key);
  }
  places(); arrange();
  L.now = live_find(l, kNow); L.prev = live_find(l, kPrev); L.tune.chan = live_find(l, kTune);
  for (int i = 0; i < 8; i++) L.slot[i] = live_find(l, kSlot[i]);
  L.gi = groupCalled(gid); L.lg = groupCalled(lid);
  if (L.gi < 0) L.gi = nFavs ? 0 : L.now >= 0 ? ownGroup(L.now) : lv_first_list();
  if (L.lg < 0) L.lg = L.gi;
  L.lgf = L.lg; L.ni = lineAt(L.gi);
  if (L.searching) searchFor[0] = 0;
  { int n; const int *v = lv_shown(&n), c = live_find(l, kFoc);
    L.fi = 0;
    for (int i = 0; i < n; i++) if (v[i] == c) L.fi = i; }
  L.still = 1;
}

// --- search -----------------------------------------------------------------------------
static int startsWord(const char *text, const char *q) {
  size_t n = strlen(q);
  for (const char *s = text; (s = strstr(s, q)); s += n) if (s == text || s[-1] == ' ') return 1;
  return 0;
}
int lv_searched_all(void) { return searchAt < 0; }
static void searchStep(void) {
  char q[40];
  if (!L.l || !L.searching) return;
  live_plain(L.q, q, sizeof q);
  while (q[0] && q[strlen(q) - 1] == ' ') q[strlen(q) - 1] = 0;
  if (strcmp(q, searchFor)) {
    snprintf(searchFor, sizeof searchFor, "%s", q);
    nFound = 0; searchAt = -1;
    memset(isFound, 0, (size_t)L.l->n);
    if (!q[0]) { memcpy(found, L.order, (size_t)L.nOrder * sizeof *found); nFound = L.nOrder; return; }
    for (int i = 0; i < L.nOrder; i++) { int c = L.order[i]; if (startsWord(LIVE_TEXT(L.l, L.l->chan[c].plain), q)) { found[nFound++] = c; isFound[c] = 1; } }
    foundNames = nFound;
    if (strlen(q) >= 2) searchAt = 0;       // then what is on, a slice a frame
  }
  if (searchAt < 0) return;
  { time_t t = time(NULL);
    for (int i = 0; i < 700 && searchAt < L.nOrder; i++, searchAt++) {
      int c = L.order[searchAt];
      const LiveProg *p = isFound[c] ? NULL : lv_prog(c, t);
      char plain[200];
      if (!p) continue;
      live_plain(live_prog_title(p), plain, sizeof plain);
      if (startsWord(plain, searchFor)) { found[nFound++] = c; isFound[c] = 1; }
    }
    if (searchAt >= L.nOrder) searchAt = -1; }
}

// --- the picture ------------------------------------------------------------------------
// A channel is asked for when the pressing stops. What doesn't come gets its next copy, and
// after the last one the card says so.
#define REST_MS      340u
#define OPEN_MS    12000u    // nothing has come at all
#define FILL_MS    25000u    // it is filling, and there is another way to try
#define LOAD_MS    45000u    // it is filling: LG needed 20 s for one live channel (app.c, CHANNEL_OPENS_CEILING_MS)
#define STARVE_MS   9000u
#define STEADY_MS  60000u
static struct {
  int mine;                                 // the TV's video is ours
  char url[4096];
  int copy, tried, again;                   // which copy, how many were, and the same one once more
  char from[2048];                          // the copy's own address
  int way, ways, known, looked;             // how it is handed over now (WY_), which ones were (bits), the server's own, and is `look` read
  Uint32 openAt, since, onSince;
  int shown, width, height, settled;
  int sharp, blunt;                         // asked to open in a good quality at once (kbps), and once more without that
} T;
static int notSharp;                        // the TV had trouble with that: not any more this time
// HOW A CHANNEL IS HANDED TO THE TV. SVT played the plain way and nothing else did (C4, 2.27.0),
// and only the TV can tell what it takes. So they are tried in turn, and the one that gave a
// picture is kept for the channels of the same server.
enum { WY_HLS, WY_RELAY, WY_PLAIN, WY_FILE, WY_FINAL, WY_N };
static const char *const WAY[WY_N] = { "as HLS", "through the app", "the plain way", "from a file", "where it leads" };
static const Uint32 WAY_MS[WY_N] = { 12000u, 10000u, 9000u, 8000u, 8000u };   // with nothing coming at all
typedef struct { _Atomic int done; int source, ok, look; char land[3], kept[2048], head[1200], from[2048], file[500]; LiveLook at; } Ask;
static LiveLook look;
static Ask *ask;                            // one at a time; the thread frees what nobody waits for
static int away;                            // another app is in front
static int clockTold;                       // the TV has told the time for a channel

enum { CN_NONE, CN_CLOSING, CN_GOES, CN_MOVING, CN_IN, CN_COMES, CN_BACK, CN_ENDS };   // the corner, see live_tv_over
static int cn; static float cnK; static Uint32 cnAt;
static int pageAsked, cnCover_, cnFocused, cnTop = 1;
static float cnCoverK, cnFocusK;
static int pageUp;                          // the page is on the screen

static GfxRect corner(void) { return (GfxRect){ 1360, (cn == CN_GOES ? !cnTop : cnTop) ? 128.0f : 749.0f, 460, 259 }; }
static void place(void) {                   // the TV's picture goes where it belongs
  GfxRect r = cn == CN_GOES || cn == CN_MOVING || cn == CN_IN || cn == CN_COMES || cn == CN_ENDS ? corner() : (GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  float a = T.width > 0 && T.height > 0 ? (float)T.width / (float)T.height : r.w / r.h;
  // Broadcasts squeeze 16:9 into narrower frames: 720 x 576, 544 x 576, 1440 x 1080.
  if ((T.height == 576 && T.width <= 720) || (T.height == 480 && T.width <= 720 && T.width != 640) ||
      (T.height == 1080 && T.width >= 1280 && T.width < 1920)) a = 16.0f / 9.0f;
  if (a > r.w / r.h + .01f) { float h = r.w / a; r.y += (r.h - h) * .5f; r.h = h; }
  else if (a < r.w / r.h - .01f) { float w = r.h * a; r.x += (r.w - w) * .5f; r.w = w; }
  // The TV has to hear the size of the frame too: channels come in 576, 720 and 1080 lines,
  // and video_window alone keeps the source it was first told.
  if (T.width > 0 && T.height > 0 && T.shown)
    video_window_source(0, 0, T.width & ~1, T.height & ~1, (int)(r.x + .5f), (int)(r.y + .5f), (int)(r.w + .5f), (int)(r.h + .5f));
  else video_window((int)(r.x + .5f), (int)(r.y + .5f), (int)(r.w + .5f), (int)(r.h + .5f));
}
float lv_slow(void) {                       // 0..1: the channel takes its time, and the card says so
  Sint32 k = (Sint32)(L.now_ - T.openAt) - 5000;
  return (L.tune.state != TN_ASK && L.tune.state != TN_OPENS) || k <= 0 ? 0 : k >= 400 ? 1 : (float)k / 400.0f;
}
static void hush(void) {                    // lets go of the video, if it is still the channel's
  if (T.mine && !strcmp(video_url_current(), T.url)) video_stop();
  T.mine = 0; T.shown = 0;
}
static void *askThread(void *u) {
  Ask *a = u;
  // A server that turned us away before is asked through the channel's country at once.
  const int first = a->look && a->land[0] && live_relay_was_shut(a->from);
  if (first) a->ok = live_relay_abroad(a->from, a->head, a->land, &a->at);
  if (!a->ok) a->ok = a->look ? live_relay_look(a->from, a->head, a->file[0] ? a->file : NULL, &a->at) : live_address(a->source, a->kept, a->from, sizeof a->from);
  if (!first && a->look && !a->ok && a->at.shut && a->land[0]) a->ok = live_relay_abroad(a->from, a->head, a->land, &a->at);
  if (atomic_exchange(&a->done, 1) == 2) free(a);      // nobody waits any more
  return NULL;
}
static void askDrop(void) { if (ask && atomic_exchange(&ask->done, 2) == 1) free(ask); ask = NULL; }
static void headersOf(const LiveStream *s, char *head, size_t size) {
  const char *agent = LIVE_TEXT(L.l, s->agent), *referer = LIVE_TEXT(L.l, s->referer);
  size_t n = 0;
  head[0] = 0;
  if (agent[0]) n = (size_t)snprintf(head, size, "User-Agent: %s\n", agent);
  if (referer[0] && n < size) snprintf(head + n, size - n, "Referer: %s\n", referer);
}
static void hostOf(const char *u, char *dst, size_t size) {
  const char *h = strstr(u, "://");
  h = h ? h + 3 : u;
  snprintf(dst, size, "%.*s", (int)strcspn(h, "/?#"), h);
}
static int wayOf(const char *url) {
  char h[80];
  hostOf(url, h, sizeof h);
  for (int i = 0; i < K.nWay; i++) if (!strcmp(K.wayHost[i], h)) return K.way[i];
  return -1;
}
static int bare(const char *u) {             // a stream and no playlist: .ts, or a login's address that ends in a number
  const char *e = u + strcspn(u, "?#"), *n = e;
  while (n > u && n[-1] >= '0' && n[-1] <= '9') n--;
  return (e - u > 3 && !strncmp(e - 3, ".ts", 3)) || (n < e && n > u && n[-1] == '/');
}
static void wayKeep(void) {                 // this one gave a picture
  char h[80];
  int i = 0;
  if (T.known == T.way) return;
  hostOf(T.from, h, sizeof h);
  while (i < K.nWay && strcmp(K.wayHost[i], h)) i++;
  if (i == WAYHOSTS) { memmove(K.wayHost, K.wayHost + 1, sizeof K.wayHost - sizeof K.wayHost[0]); memmove(K.way, K.way + 1, sizeof K.way - sizeof K.way[0]); i--; }
  else if (i == K.nWay) K.nWay++;
  snprintf(K.wayHost[i], sizeof K.wayHost[0], "%s", h); K.way[i] = T.known = T.way;
  keep(300);
}
static void failed(void);
static int askFor(const LiveStream *st, int lookToo) {
  pthread_t t;
  askDrop();
  ask = calloc(1, sizeof *ask);
  if (!ask) return 0;
  ask->source = st->source; ask->look = lookToo;
  if (lookToo) { snprintf(ask->from, sizeof ask->from, "%s", T.from); if (!data_path(ask->file, sizeof ask->file, "live-way.m3u8")) ask->file[0] = 0; }
  else snprintf(ask->kept, sizeof ask->kept, "%s", LIVE_TEXT(L.l, st->url));
  headersOf(st, ask->head, sizeof ask->head);
  { int land = L.l->group[L.l->chan[L.tune.chan].group].country;       // the one it may have to be fetched through
    if (lookToo && land >= 0 && nord_ready()) snprintf(ask->land, sizeof ask->land, "%s", live_country_code(land)); }
  L.tune.state = TN_ASK; T.since = L.now_;
  if (pthread_create(&t, NULL, askThread, ask)) { free(ask); ask = NULL; return 0; }
  pthread_detach(t);
  return 1;
}
// LG's player opens a channel in its lowest quality and climbs for some seconds. A third of what
// the speed test found is safe to open with, also when somebody else uses the wifi.
static int startKbps(void) {
  int k = stream_speed();
  if (notSharp || T.blunt) return 0;
  return !k ? 6000 : k / 3 < 1500 ? 1500 : k / 3 > 20000 ? 20000 : k / 3;
}
static void playWay(int w, const char *url, const LiveStream *s) {
  char head[1200];
  headersOf(s, head, sizeof head);
  snprintf(T.url, sizeof T.url, "%s", url);
  T.way = w; T.ways |= 1 << w;
  video_start();
  video_recover_by_app(0);
  video_hold(0);
  video_set_headers(head);                            // through the app too: the pieces come straight from the server
  video_set_dv(0); video_set_film(0); video_set_mp4(0); video_set_private(1);
  video_set_hls(w != WY_PLAIN && w != WY_FILE);        // a file goes as the trailers do (trailer_apple.c)
  T.sharp = w != WY_PLAIN && w != WY_FILE ? startKbps() : 0;
  video_set_hls_start(T.sharp);
  T.width = T.height = T.shown = 0;
  L.tune.state = TN_OPENS; T.since = L.now_;
  printf("[live] tried %s, from %d kbps\n", WAY[w], T.sharp);
  T.mine = video_play(url) != 0;
  place();
}
static const char *urlOf(int w) {           // "" = not to be had; a way before the look is never one
  switch (w) {
    case WY_RELAY: return look.relay;
    case WY_FILE:  return look.file;
    case WY_FINAL: return strcmp(look.final, T.from) ? look.final : "";
    default:       return T.from;
  }
}
static int wayNext(void) {                  // the one to try now, or -1
  static const int list[] = { WY_HLS, WY_RELAY, WY_PLAIN, WY_FILE, WY_FINAL }, other[] = { WY_PLAIN, WY_HLS, WY_RELAY, WY_FILE, WY_FINAL };
  const int *o = strstr(T.from, ".m3u8") ? list : other;
  if (T.known >= 0 && !(T.ways & 1 << T.known)) return T.known;
  for (int i = 0; i < WY_N; i++) {
    int w = o[i];
    if (T.ways & 1 << w || (look.abroad && w != WY_RELAY)) continue;
    if (T.looked && !urlOf(w)[0]) continue;
    if (T.looked && !look.final[0] && w != WY_PLAIN && !look.abroad) continue;       // it is no playlist
    return w;
  }
  return -1;
}
static void tryWay(void) {
  int s = L.l ? live_stream(L.l, L.tune.chan, T.copy) : -1, w;
  const LiveStream *st;
  if (s < 0) { failed(); return; }
  st = &L.l->stream[s];
  w = wayNext();
  // A bare stream has one way, and a second visit could use up the one place a login has.
  if (w < 0 || (T.ways && bare(T.from))) { failed(); return; }
  if (!T.looked && (T.ways || w == WY_RELAY || w == WY_FILE || w == WY_FINAL)) {
    if (ask && ask->look) { L.tune.state = TN_ASK; T.since = L.now_; }     // it is on its way already
    else if (!askFor(st, 1)) failed();
    return;
  }
  if (!urlOf(w)[0]) { T.ways |= 1 << w; tryWay(); return; }
  playWay(w, urlOf(w), st);
}
static void waysFresh(void) { T.ways = T.looked = T.blunt = 0; T.known = bare(T.from) ? -1 : wayOf(T.from); memset(&look, 0, sizeof look); }
static void openIt(void) {
  int s = L.l ? live_stream(L.l, L.tune.chan, T.copy) : -1;
  const LiveStream *st;
  const char *kept;
  if (s < 0) { failed(); return; }
  st = &L.l->stream[s]; kept = LIVE_TEXT(L.l, st->url);
  hush();
  askDrop();
  T.ways = T.looked = 0;
  // A portal is asked for the address first.
  if (!strncmp(kept, "portal:", 7) || !strncmp(kept, "login:", 6)) { if (!askFor(st, 0)) failed(); return; }
  if (!live_address(st->source, kept, T.from, sizeof T.from)) { failed(); return; }
  waysFresh();
  tryWay();
}
static void failed(void) {
  int n = L.l && L.tune.chan >= 0 ? L.l->chan[L.tune.chan].nStreams : 0;
  printf("[live] a copy did not play (%d of %d)%s\n", T.tried + 1, n, video_failed() ? ", refused" : "");
  fflush(stdout);
  hush();
  if (++T.tried < n) { T.copy = (T.copy + 1) % n; openIt(); }
  else L.tune.state = TN_DEAD;
}
static int another(void) {                  // is there a way left, as far as is known
  return !bare(T.from) && wayNext() >= 0;
}
static void wayFailed(void) {
  printf("[live] no picture %s after %u ms: loaded %d, filled %.1f s, size %dx%d, clock %d, visits %d, error %d%s\n", WAY[T.way], L.now_ - T.since, video_ready(),
         video_buffer_end(), video_sized() ? video_width() : 0, video_sized() ? video_height() : 0, video_moves(), T.looked ? live_relay_asked() : 0, video_error_code(), video_failed() ? ", refused" : "");
  fflush(stdout);
  hush();
  // This way has played here before, so it may be the quality it was asked to open in.
  if (T.sharp && T.way == T.known && !look.abroad) { T.blunt = 1; T.ways &= ~(1 << T.way); }
  tryWay();
}
static int answered(void) {                 // the thread is back: 0 = there is no such channel
  int ok = ask->ok;
  if (ask->look) { look = ask->at; T.looked = 1; if (look.shut) L.tune.shut = ask->land[0] ? 2 : 1; }
  else { snprintf(T.from, sizeof T.from, "%s", ask->from); if (ok) waysFresh(); }
  free(ask); ask = NULL;
  return ok;
}
static void tunerStep(void) {
  Uint32 now = L.now_;
  if (away) return;
  switch (L.tune.state) {
    case TN_REST:
      // The one that runs stays until the new card has covered it.
      if ((Sint32)(now - T.openAt) >= 0 && !(L.growing && T.mine)) openIt();
      break;
    case TN_ASK:
      if (ask && atomic_load(&ask->done) == 1) {
        if (answered()) tryWay(); else failed();
      } else if (now - T.since > (ask && ask->land[0] ? 28000u : OPEN_MS)) { askDrop(); failed(); }     // abroad it may take a few servers
      break;
    case TN_OPENS:
      // ready = it was loaded; the picture is there once its clock runs.
      // "Ready" alone is a black screen: it can be many seconds ahead of the first frame.
      { int fills = video_buffer_end() > .5 || video_sized(), more = another();
        Uint32 most = fills ? more ? FILL_MS : LOAD_MS : look.abroad ? 20000u : more ? WAY_MS[T.way] : OPEN_MS;
        // While nothing comes, the app looks at the channel itself: one that is gone says so here.
        // Sooner when there is a way into its country, as LG's player needn't say that it was refused.
        if (!fills && !T.looked && !ask && more && now - T.since > (nord_ready() ? 1000u : 3000u)) {
          int s = live_stream(L.l, L.tune.chan, T.copy);
          Uint32 since = T.since;
          if (s >= 0) askFor(&L.l->stream[s], 1);
          L.tune.state = TN_OPENS; T.since = since;
        }
        if (ask && atomic_load(&ask->done) == 1 && !answered() && !fills) { failed(); break; }
        // It comes through its country: nothing will come this way.
        if (look.abroad && T.way != WY_RELAY && !fills) { wayFailed(); break; }
        // It never came for our address: no use in waiting for the rest.
        if (T.way == WY_RELAY && !fills && !live_relay_asked() && most > 5000u) most = 5000u;
        if (!T.mine || video_failed() || now - T.since > most) {
          if (!T.mine || video_failed() || clockTold || !video_ready() || more) { wayFailed(); break; }
        } else if (!video_ready() || !video_moves()) break; }
      // (A TV that never tells the time for channels: shown after the wait, as it may well play.)
      if (video_moves()) { clockTold = 1; if (T.blunt && T.way == T.known) notSharp = 1; wayKeep(); }
      T.shown = 1;
      {
        L.tune.state = TN_ON; T.onSince = now; T.settled = 0;
        printf("[live] on %s after %u ms, %u since it was chosen\n", WAY[T.way], now - T.since, now - T.openAt);
        fflush(stdout);
      }
      break;
    case TN_ON:
      if (video_sized() && (video_width() != T.width || video_height() != T.height)) {
        T.width = video_width(); T.height = video_height(); place();
        printf("[live] %dx%d, %u ms after the picture came\n", T.width, T.height, now - T.onSince); fflush(stdout);
      }
      if (!T.settled && now - T.onSince > 5000u) {       // not every one that was passed by is a recent one
        LiveKey k = keyOf(L.tune.chan);
        int i = 0;
        T.settled = 1;
        while (i < K.nRecent && K.recent[i] != k) i++;
        if (i == K.nRecent && K.nRecent < RECENTS) K.nRecent++;
        if (i >= RECENTS) i = RECENTS - 1;
        memmove(K.recent + 1, K.recent, (size_t)i * sizeof K.recent[0]);
        K.recent[0] = k; K.last = k;
        { int c = lv_focus(); places(); if (L.g && L.g[L.gi].kind == GK_REC && L.mode != LV_LIST) { int p = placeIn(L.gi, c); if (p >= 0) L.fi = p; } }
        keep(500);
      }
      if (T.settled == 1 && now - T.onSince > STEADY_MS) { T.settled = 2; T.tried = T.again = 0; }
      if (video_failed() || video_finished() || video_buffering_ms() > STARVE_MS) {
        int silent = !video_failed();
        printf("[live] it stopped after %u s\n", (now - T.onSince) / 1000u);
        if (silent && !T.again) { T.again = 1; openIt(); } else failed();
      }
      if (sleep_won(now)) { hush(); L.tune.state = TN_WAITS; }
      break;
    default: break;
  }
}

// The card of a channel stands in for its picture: on a strip that runs up and down, or
// growing out of the cell it was chosen in.
static void tuneTo(int c, int dir, const GfxRect *from, Uint32 wait) {
  if (!L.l || c < 0) return;
  if (c != L.now) { L.prev = L.now; L.now = c; }
  L.banAt = L.now_; if (!L.banAt) L.banAt = 1;
  // Back to the one that still runs under the cards.
  if (dir && L.stripTo + dir == L.vidAt && T.mine && keyOf(c) && L.slot[L.vidAt & 7] == c && L.seen > .5f) {
    L.stripTo = L.vidAt; L.tune.chan = c; L.tune.state = TN_ON; L.growing = 0; askDrop();
    return;
  }
  if (!dir) {
    L.growing = from ? 1 : 2; L.grow = 0;
    L.growBox = from ? *from : (GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H };
    L.strip = (float)(L.stripTo + 1); L.stripV = 0;
    L.stripTo++;
  } else { if (L.growing) { L.growing = 0; L.grow = 1; } L.stripTo += dir; }
  L.slot[L.stripTo & 7] = c;
  askDrop();
  L.tune.chan = c; L.tune.state = TN_REST; L.tune.shut = 0;
  T.openAt = L.now_ + wait; T.copy = T.tried = T.again = 0;
  for (int i = 0; i < K.nOther; i++) if (K.other[i] == keyOf(c)) T.copy = K.otherAt[i] % (L.l->chan[c].nStreams > 0 ? L.l->chan[c].nStreams : 1);
}
// Once the card covers the screen, the channel before is let go.
static void stripStep(float dt) {
  L.strip = anim_spring2(&L.stripV, L.strip, (float)L.stripTo, dt, 17.0f);
  if (L.growing) { L.grow = anim_ramp(L.grow, 1, dt, L.growing == 2 ? 200.0f : 340.0f); if (L.grow >= 1) L.growing = 0; }
  if (L.vidAt != L.stripTo && T.mine && !L.growing && L.tune.state == TN_REST && fabsf(L.strip - (float)L.vidAt) > .98f) hush();
  if (L.vidAt != L.stripTo && !L.growing && fabsf(L.strip - (float)L.stripTo) < .004f) {
    L.strip = (float)L.stripTo;
    if (L.tune.state == TN_REST || L.tune.state == TN_WAITS) hush();
    L.vidAt = L.stripTo; L.seen = 0;
  }
  if (L.vidAt == L.stripTo) {
    int on = L.tune.state == TN_ON && T.mine;
    // While it stood still for a moment (the same copy once more) the card is back at once.
    L.seen = on ? anim_ramp(L.seen, 1, dt, 300.0f) : L.tune.state == TN_REST && L.seen >= 1 && T.mine ? L.seen : anim_ramp(L.seen, 0, dt, 200.0f);
  }
}

// --- moving between the depths ----------------------------------------------------------
static Uint32 idleAt, okAt, numAt;
static int okHeld, asked, entered;
static void rest(void) { idleAt = L.now_; }
static void setMode(int m) { L.mode = m; L.z = Z_ROW; rest(); }
static void freshPath(void) { path.n = 0; }
static void settle(void) {                  // the row comes up on the channel that is on
  int p;
  freshPath();
  p = placeIn(L.gi, L.now);
  if (p < 0) { L.gi = ownGroup(L.now); p = placeIn(L.gi, L.now); }
  L.fi = p < 0 ? 0 : p;
  L.ni = lineAt(L.gi);
  L.still = L.still || L.kRow < .02f;
}
static void zap(int d) {
  int n = 0, i;
  const int *v = lv_members(L.gi, &n);
  if (path.n && path.g == L.gi) { v = path.v; n = path.n; }
  else if (n) {
    int *w = realloc(path.v, (size_t)n * sizeof *w);
    if (w) { memcpy(w, v, (size_t)n * sizeof *w); path.v = w; path.n = n; path.g = L.gi; v = w; }
  }
  if (!n) return;
  for (i = 0; i < n && v[i] != L.now; i++) {}
  i = i == n ? 0 : (i + d + n) % n;
  if (v[i] != L.now) tuneTo(v[i], d, NULL, REST_MS);
  else L.banAt = L.now_;
}
static void toWatch(void) { L.mode = LV_WATCH; L.z = Z_ROW; L.searching = 0; }
static void choose(int c, int found_) {     // OK on a channel, wherever it stands
  GfxRect from = lv_cell();
  freshPath();
  if (c != L.now || L.tune.state == TN_WAITS || L.tune.state == TN_DEAD || L.tune.state == TN_OFF) tuneTo(c, 0, &from, 60);
  else L.banAt = L.now_;
  if (found_) L.gi = ownGroup(c);
  toWatch();
}
static void toList(int g, int from) {
  int p;
  L.came = from; L.mode = LV_LIST; L.searching = 0; L.lg = g; L.lz = LZ_CHANNELS;
  p = placeIn(g, L.now);
  if (p < 0 && from == LV_WATCH) { L.lg = ownGroup(L.now); p = placeIn(L.lg, L.now); }
  L.fi = p < 0 ? 0 : p; L.lgf = L.lg; L.still = 1; L.banAt = 0;
}
static void toGuide(int from) { L.mode = LV_GUIDE; L.guideFrom = from; L.z = Z_ROW; L.gt = time(NULL); L.ws = L.gt / 1800 * 1800; L.still = 1; }
static void listOut(void) {
  int p;
  if (L.came == LV_WATCH) { toWatch(); return; }
  setMode(LV_ROW);
  if (lv_pinned(L.lg) || L.lg == lv_all()) L.gi = L.lg;
  L.ni = lineAt(L.gi); p = placeIn(L.gi, L.now); L.fi = p < 0 ? 0 : p; L.still = 1;
}

// --- the menu of a channel (hold OK) ----------------------------------------------------
static const char *const MENU_NAME[LM_N] = { "From the start", "Favorite", "Move", "Subtitles", "Sleep timer", "Another source", "Hide" };
static struct { char title[160]; int year, season, episode, film; } wanted;
static void menuRows(void) {
  int c = L.menu.chan, n = 0, watching = L.menu.from == LV_WATCH;
  const LiveProg *p = lv_prog(c, time(NULL));
  if (hiddenOne(c)) { L.menu.row[0] = LM_HIDE; L.menu.n = 1; L.menu.i = 0; return; }
  if (p && (p->kind == LK_FILM || (p->kind == LK_SERIES && p->episode))) L.menu.row[n++] = LM_START;
  L.menu.row[n++] = LM_FAV;
  if (lv_favorite(c) >= 0 && nFavs > 1) L.menu.row[n++] = LM_MOVE;
  if (watching && video_n_subtitle() > 0) L.menu.row[n++] = LM_SUBS;
  if (watching) L.menu.row[n++] = LM_SLEEP;
  if (L.l->chan[c].nStreams > 1) L.menu.row[n++] = LM_OTHER;
  L.menu.row[n++] = LM_HIDE;
  L.menu.n = n;
  if (L.menu.i >= n) L.menu.i = n - 1;
}
static int copyOf(int c) {
  int n = L.l->chan[c].nStreams;
  if (c == L.tune.chan && n > 0) return T.copy % n;
  for (int i = 0; i < K.nOther; i++) if (K.other[i] == keyOf(c) && n > 0) return K.otherAt[i] % n;
  return 0;
}
const char *lv_menu_word(int r, char *v, unsigned size) {
  int c = L.menu.chan, k = L.menu.row[r];
  v[0] = 0;
  switch (k) {
    case LM_START: { const LiveProg *p = lv_prog(c, time(NULL)); if (p) snprintf(v, size, "%s", live_prog_title(p)); break; }
    case LM_FAV: snprintf(v, size, "%s", i18n(lv_favorite(c) >= 0 ? "Yes" : "No")); break;
    case LM_MOVE: snprintf(v, size, i18n("%d of %d favorites"), lv_favorite(c) + 1, nFavs); break;
    case LM_SUBS: { int s = video_subtitle_current(); const VideoTrack *t = s >= 0 ? video_subtitle(s) : NULL; snprintf(v, size, "%s", t ? t->label2 : i18n("Off")); break; }
    case LM_SLEEP: { const char *s = sleep_label(L.now_), *d = strstr(s, ": "); snprintf(v, size, "%s", sleep_on() && d ? d + 2 : i18n("Off")); break; }
    case LM_OTHER: snprintf(v, size, i18n("%d of %d"), copyOf(c) + 1, L.l->chan[c].nStreams); break;
    default: if (hiddenOne(c)) return i18n("Bring back"); snprintf(v, size, "%s", i18n("Until you bring it back")); break;
  }
  return i18n(MENU_NAME[k]);
}
static void openMenu(int c) {
  if (c < 0) return;
  L.menu.on = 1; L.menu.chan = c; L.menu.i = 0; L.menu.from = L.mode;
  L.menu.box = L.mode == LV_WATCH ? (GfxRect){ LV_X, 1016, 0, 0 } : lv_cell();
  L.menuF = L.menuFV = 0;
  menuRows();
}

// --- what the clock says ------------------------------------------------------------------
enum { NT_NONE, NT_PLAIN, NT_UNHIDE, NT_SWITCH, NT_START, NT_OPEN };
static struct { int kind; IslandNote note; LiveKey key; Uint32 until; } N;
static void say(int kind, const char *title, const char *line, const char *act, const char *icon, LiveKey key, Uint32 ms) {
  static unsigned count;
  memset(&N, 0, sizeof N);
  N.kind = kind; N.key = key; N.until = L.now_ + ms;
  N.note.kind = ISLAND_LIVE;
  snprintf(N.note.key, sizeof N.note.key, "l:%u", ++count);
  snprintf(N.note.title, sizeof N.note.title, "%s", title);
  snprintf(N.note.line, sizeof N.note.line, "%s", line);
  snprintf(N.note.act, sizeof N.note.act, "%s", act);
  N.note.icon = icon;
}
void live_tv_tell(const char *title, const char *line) { say(NT_PLAIN, title, line, "", "aj_tv", 0, 3600); }
static void askStart(int c) {
  const LiveProg *p = lv_prog(c, time(NULL));
  if (!p) return;
  snprintf(wanted.title, sizeof wanted.title, "%s", live_prog_title(p));
  wanted.year = p->year; wanted.season = p->season; wanted.episode = p->episode; wanted.film = p->kind == LK_FILM;
  live_tv_tell(wanted.title, i18n("Looking for it"));
}
int live_tv_asked_title(char *title, unsigned size, int *year, int *season, int *episode, int *film) {
  if (!wanted.title[0]) return 0;
  snprintf(title, size, "%s", wanted.title);
  *year = wanted.year; *season = wanted.season; *episode = wanted.episode; *film = wanted.film;
  wanted.title[0] = 0;
  return 1;
}
static struct { LiveKey fav[FAVS], recent[RECENTS]; int nFav, nRecent; } before;   // Undo brings these back too
static void hide(int c, int yes) {
  LiveKey k = keyOf(c), foc = keyOf(lv_focus());
  int i = 0, n;
  const int *v;
  if (!k) return;
  if (yes) { memcpy(before.fav, K.fav, sizeof K.fav); memcpy(before.recent, K.recent, sizeof K.recent); before.nFav = K.nFav; before.nRecent = K.nRecent; }
  while (i < K.nHidden && K.hidden[i] != k) i++;
  if (yes && i == K.nHidden && K.nHidden < HIDDEN) K.hidden[K.nHidden++] = k;
  else if (!yes && i < K.nHidden) K.hidden[i] = K.hidden[--K.nHidden];
  qsort(K.hidden, (size_t)K.nHidden, sizeof K.hidden[0], byKey);
  arrange();
  for (int j = 0; j < nFavs; j++) if (yes && favs[j] == c) { memmove(K.fav + j, K.fav + j + 1, (size_t)(K.nFav - j - 1) * sizeof K.fav[0]); K.nFav--; break; }
  for (int j = 0; j < K.nRecent; j++) if (yes && K.recent[j] == k) { memmove(K.recent + j, K.recent + j + 1, (size_t)(K.nRecent - j - 1) * sizeof K.recent[0]); K.nRecent--; break; }
  places(); freshPath(); searchFor[0] = 1; searchFor[1] = 0;
  v = lv_shown(&n);
  for (i = 0; i < n; i++) if (keyOf(v[i]) == foc) { L.fi = i; break; }
  if (L.fi >= n) L.fi = n ? n - 1 : 0;
  keep(300);
}
int live_tv_note_event(const SDL_Event *e) {
  int sc = e->key.keysym.scancode, c, kind = N.kind;
  if (e->type != SDL_KEYDOWN || e->key.repeat || !kind || !N.note.act[0] || island_wanted() != ISLAND_LIVE) return 0;
  if (sc != NV_SCANCODE_BLUE && e->key.keysym.sym != SDLK_s) return 0;
  c = live_find(L.l, N.key);
  N.kind = NT_NONE;
  if (kind == NT_UNHIDE) {
    int p;
    memcpy(K.fav, before.fav, sizeof K.fav); memcpy(K.recent, before.recent, sizeof K.recent); K.nFav = before.nFav; K.nRecent = before.nRecent;
    hide(c, 0);
    if ((L.mode == LV_ROW || (L.mode == LV_LIST && !L.searching)) && (p = placeIn(L.mode == LV_LIST ? L.lg : L.gi, c)) >= 0) L.fi = p;
  }
  else if (kind == NT_START) askStart(c);
  else if (kind == NT_OPEN) pageAsked = 1;
  else if (kind == NT_SWITCH && c >= 0) {
    for (int i = 0; i < K.nRemind; i++) if (K.remind[i].key == N.key && K.remind[i].start <= (long long)time(NULL) + 60) { K.remind[i] = K.remind[--K.nRemind]; break; }
    keep(300);
    if (cn) { tuneTo(c, 0, NULL, 60); live_tv_back(); }
    else if (pageUp) { tuneTo(c, 0, NULL, 60); toWatch(); }
    else { tuneTo(c, 0, NULL, 60); pageAsked = 1; }
  }
  return 1;
}
static int ready;                           // channels that were just added
void live_tv_ready(int n) { ready = n; }
static void noteStep(void) {
  time_t t = time(NULL);
  if (ready && !live_store_busy()) {
    char line[80], n[24];
    snprintf(line, sizeof line, i18n(ready == 1 ? "%s channel is ready" : "%s channels are ready"), live_add_number(ready, n, sizeof n));
    ready = 0;
    if (!pageUp && !cn) say(NT_OPEN, i18n("Live TV"), line, i18n("Watch"), "aj_tv", 0, 9000);
  }
  for (int i = 0; i < K.nRemind; i++) {     // a program that begins
    Remind r = K.remind[i];
    int c;
    char line[200];
    if (r.start > (long long)t) continue;
    K.remind[i] = K.remind[--K.nRemind]; keep(300);
    c = live_find(L.l, r.key);
    if (c < 0 || t - r.start > 600 || (c == L.now && T.mine)) break;
    snprintf(line, sizeof line, i18n("Starts now on %s"), lv_name(c));
    say(NT_SWITCH, r.title, line, i18n("Watch"), "sino", r.key, 12000);
    break;
  }
  // Well into a film that just came on: it can be had from its beginning. Once a channel.
  { static LiveKey told[16]; static int nTold;
    const LiveProg *p;
    if (pageUp && L.mode == LV_WATCH && !L.menu.on && !N.kind && L.tune.state == TN_ON && L.now_ - T.onSince > 2600u && L.now_ - T.onSince < 8000u &&
        (p = lv_prog(L.now, t)) && p->kind == LK_FILM && t - (time_t)p->start > 240) {
      LiveKey k = keyOf(L.now);
      int i = 0;
      char line[80];
      while (i < 16 && told[i] != k) i++;
      if (i == 16) {
        told[nTold++ & 15] = k;
        snprintf(line, sizeof line, i18n("Started %d min ago"), (int)((t - (time_t)p->start) / 60));
        say(NT_START, live_prog_title(p), line, i18n("From the start"), "plr_rotate-ccw", k, 6500);
      }
    } }
  if (N.kind && (Sint32)(L.now_ - N.until) > 0) N.kind = NT_NONE;
  if (N.kind) island_want(&N.note);
}

// --- keys -------------------------------------------------------------------------------
enum { K_NO, K_UP, K_DOWN, K_LEFT, K_RIGHT, K_OK, K_HOLD, K_BACK, K_CHU, K_CHD };
static int clampI(int v, int n) { return v < 0 || n <= 0 ? 0 : v >= n ? n - 1 : v; }

static void favorite(int c, int yes) {
  LiveKey k = keyOf(c);
  int i = 0;
  while (i < K.nFav && K.fav[i] != k) i++;
  if (yes && i == K.nFav && K.nFav < FAVS) K.fav[K.nFav++] = k;
  else if (!yes && i < K.nFav) { memmove(K.fav + i, K.fav + i + 1, (size_t)(K.nFav - i - 1) * sizeof K.fav[0]); K.nFav--; }
  places(); freshPath(); keep(300);
  { int n; lv_shown(&n); L.fi = clampI(L.fi, n); }
}
static void menuKey(int k) {
  int c = L.menu.chan;
  if (k == K_BACK || k == K_HOLD || k == K_LEFT) { L.menu.on = 0; rest(); return; }
  if (k == K_UP) L.menu.i = clampI(L.menu.i - 1, L.menu.n);
  if (k == K_DOWN) L.menu.i = clampI(L.menu.i + 1, L.menu.n);
  if (k != K_OK) return;
  switch (L.menu.row[L.menu.i]) {
    case LM_START: L.menu.on = 0; askStart(c); return;
    case LM_FAV: favorite(c, lv_favorite(c) < 0); break;
    case LM_MOVE: {
      int p;
      L.menu.on = 0; L.mode = LV_ROW; L.z = Z_ROW; L.searching = 0; L.gi = 0; L.ni = 0; L.still = L.kRow < .02f;
      p = placeIn(0, c); L.fi = p < 0 ? 0 : p;
      L.mv.on = 1; L.mv.chan = c; L.mv.nWas = K.nFav < 64 ? K.nFav : 64;
      memcpy(L.mv.was, K.fav, (size_t)L.mv.nWas * sizeof K.fav[0]);
      return; }
    case LM_SUBS: { int n = video_n_subtitle(), s = video_subtitle_current() + 1; video_choose_subtitle(s >= n ? -1 : s); break; }
    case LM_SLEEP: sleep_cycle(L.now_); break;
    case LM_OTHER: {
      int i = 0, to = (copyOf(c) + 1) % L.l->chan[c].nStreams;
      LiveKey key = keyOf(c);
      while (i < K.nOther && K.other[i] != key) i++;
      if (i == OTHERS) { memmove(K.other, K.other + 1, (OTHERS - 1) * sizeof K.other[0]); memmove(K.otherAt, K.otherAt + 1, (OTHERS - 1) * sizeof K.otherAt[0]); i--; }
      else if (i == K.nOther) K.nOther++;
      K.other[i] = key; K.otherAt[i] = to; keep(300);
      if (c == L.now) { T.copy = to; T.tried = T.again = 0; askDrop(); L.tune.state = TN_REST; T.openAt = L.now_ + 500; }
      break; }
    case LM_HIDE:
      L.menu.on = 0;
      if (hiddenOne(c)) { hide(c, 0); return; }
      if (c == L.now) zap(1);
      hide(c, 1);
      say(NT_UNHIDE, lv_name(c), i18n("Hidden"), i18n("Undo"), "plr_rotate-ccw", keyOf(c), 7000);
      return;
    default: break;
  }
  menuRows();
}
static void moveKey(int k) {
  int i = lv_favorite(L.mv.chan), to = k == K_LEFT ? i - 1 : k == K_RIGHT ? i + 1 : i;
  if (i < 0) { L.mv.on = 0; return; }
  if (to != i && to >= 0 && to < nFavs) {    // the saved list may hold ones that are not here now
    LiveKey a = keyOf(favs[i]), b = keyOf(favs[to]);
    int pa = -1, pb = -1;
    for (int j = 0; j < K.nFav; j++) { if (K.fav[j] == a) pa = j; if (K.fav[j] == b) pb = j; }
    if (pa >= 0 && pb >= 0) { K.fav[pa] = b; K.fav[pb] = a; }
    places(); L.fi = to;
  }
  if (k == K_BACK) { memcpy(K.fav, L.mv.was, (size_t)L.mv.nWas * sizeof K.fav[0]); places(); i = lv_favorite(L.mv.chan); L.fi = i < 0 ? 0 : i; }
  if (k == K_BACK || k == K_OK || k == K_HOLD) { L.mv.on = 0; freshPath(); keep(300); rest(); }
}
static void letter(int i) {
  size_t n = strlen(L.q);
  if (i == 37) { if (n) L.q[n - 1] = 0; }
  else if (n < 18 && !(i == 36 && !n)) { L.q[n] = i == 36 ? ' ' : LV_KEYS[i][0]; L.q[n + 1] = 0; }
  L.fi = 0; L.still = 1;
  searchStep();
}
static void groupPick(int g) { L.lgf = g; if (g >= 0 && g != L.lg) { L.lg = g; L.fi = 0; L.still = 1; } }
static void listKey(int k) {
  int n;
  lv_shown(&n);
  if (k == K_BACK) {
    if (L.searching) { L.searching = 0; L.lz = LZ_GROUPS; L.lgf = -1; L.fi = 0; L.still = 1; } else listOut();
    return;
  }
  if (k == K_CHU || k == K_CHD) { L.lz = LZ_CHANNELS; L.fi = clampI(L.fi + (k == K_CHU ? -8 : 8), n); return; }
  if (L.lz == LZ_LETTERS) {
    int c = L.kx > 35 ? (L.kx - 36) * 3 : L.kx % 6, r = L.kx / 6;
    if (k == K_LEFT && c) L.kx--;
    else if (k == K_RIGHT) { if (L.kx == 37 || (L.kx < 36 && c == 5)) { if (n) { L.lz = LZ_CHANNELS; L.fi = 0; } } else L.kx++; }
    else if (k == K_UP && r) L.kx = L.kx > 35 ? 30 + c : L.kx - 6;
    else if (k == K_DOWN) L.kx = r < 5 ? L.kx + 6 : r == 5 ? 36 + (c > 2) : L.kx;
    else if (k == K_OK) letter(L.kx);
    return;
  }
  if (L.lz == LZ_GROUPS) {
    if (k == K_HOLD && L.lgf >= 0 && L.lgf < lv_all()) {
      int on = lv_pinned(L.lgf);
      if (on) { int i = 0; while (strcmp(K.pin[i], L.g[L.lgf].id)) i++; memmove(K.pin[i], K.pin[i + 1], (size_t)(K.nPin - i - 1) * sizeof K.pin[0]); K.nPin--; }
      else if (K.nPin < PINS) snprintf(K.pin[K.nPin++], sizeof K.pin[0], "%s", L.g[L.lgf].id);
      K.ownPins = 1; keep(300);
      say(NT_PLAIN, i18n(L.g[L.lgf].name), i18n(on ? "No longer above your channels" : "Now above your channels"), "", "plr_check", 0, 3200);
    }
    if (k == K_UP && L.lgf >= 0) groupPick(L.lgf - 1);
    else if (k == K_DOWN && L.lgf < L.nG - 1) groupPick(L.lgf + 1);
    else if (k == K_OK && L.lgf < 0) { L.searching = 1; L.q[0] = 0; L.lz = LZ_LETTERS; L.kx = 0; L.fi = 0; L.still = 1; searchFor[0] = 1; searchFor[1] = 0; searchStep(); }
    else if ((k == K_RIGHT || k == K_OK) && L.lgf >= 0 && n) L.lz = LZ_CHANNELS;
    return;
  }
  if (k == K_UP) L.fi = clampI(L.fi - 1, n);
  if (k == K_DOWN) L.fi = clampI(L.fi + 1, n);
  if (k == K_LEFT) { L.lz = L.searching ? LZ_LETTERS : LZ_GROUPS; L.lgf = L.lg; }
  if (k == K_HOLD && n) openMenu(lv_focus());
  if (!L.searching && L.g[L.lg].kind == GK_HID) { if (k == K_OK && n) openMenu(lv_focus()); return; }
  if (k == K_RIGHT && !L.searching && n) { L.gi = L.lg; toGuide(LV_LIST); }
  if (k == K_OK && n) {
    int c = lv_focus(), search = L.searching;
    if (!search) L.gi = L.lg;
    choose(c, search);
  }
}
static void guideBack(void) {
  if (L.guideFrom == LV_LIST) { L.mode = LV_LIST; L.searching = 0; L.lg = L.lgf = L.gi; L.lz = LZ_CHANNELS; L.still = 1; }
  else { setMode(LV_ROW); L.still = 1; }
}
static void namesKey(int k) {
  int v[PINS + 4], n = lv_line(v, PINS + 4), m, was = L.gi;
  if (k == K_LEFT || k == K_RIGHT) {
    int i = clampI(L.ni + (k == K_LEFT ? -1 : 1), n), p;
    L.gi = v[i]; L.ni = lineAt(L.gi); freshPath();
    if (L.gi != was) { p = placeIn(L.gi, L.now); L.fi = p < 0 ? 0 : p; L.still = 1; }
    return;
  }
  lv_members(L.gi, &m);
  if (k == K_OK && L.mode == LV_ROW) { toList(L.gi, LV_ROW); return; }
  if ((k == K_DOWN || k == K_OK) && m) L.z = Z_ROW;
  else if (k == K_UP) { if (L.mode == LV_GUIDE) { guideBack(); } else asked = LIVE_TO_BAR; }
  else if (k == K_BACK) { if (L.mode == LV_GUIDE) guideBack(); else asked = LIVE_HOME; }
}
static void press(int k) {
  int n, c;
  if (L.menu.on) { menuKey(k); return; }
  if (L.mv.on) { moveKey(k); return; }
  if (L.mode == LV_LIST) { listKey(k); return; }
  rest();
  if (k == K_CHU || k == K_CHD) { zap(k == K_CHU ? 1 : -1); toWatch(); return; }
  if (L.mode == LV_WATCH) {
    if (k == K_UP) zap(1);
    else if (k == K_DOWN) zap(-1);
    else if (k == K_LEFT) { if (L.prev >= 0) { tuneTo(L.prev, 0, NULL, 60); if (placeIn(L.gi, L.now) < 0) L.gi = ownGroup(L.now); freshPath(); } }
    else if (k == K_RIGHT) toList(L.gi, LV_WATCH);
    else if (k == K_HOLD) openMenu(L.now);
    else if (k == K_OK && (L.tune.state == TN_DEAD || L.tune.state == TN_WAITS)) tuneTo(L.now, 0, NULL, 60);
    else if (k == K_OK || k == K_BACK) { settle(); setMode(LV_ROW); L.banAt = 0; }
    return;
  }
  if (L.z == Z_NAMES) { namesKey(k); return; }
  if (k == K_BACK) { if (L.mode == LV_GUIDE) guideBack(); else asked = LIVE_HOME; return; }
  lv_members(L.gi, &n);
  c = lv_focus();
  if (k == K_HOLD) { openMenu(c); return; }
  if (L.mode == LV_ROW) {
    if (k == K_LEFT) L.fi = clampI(L.fi - 1, n);
    else if (k == K_RIGHT) L.fi = clampI(L.fi + 1, n);
    else if (k == K_UP) { L.z = Z_NAMES; L.ni = lineAt(L.gi); }
    else if (k == K_DOWN && n) toGuide(LV_ROW);
    else if (k == K_OK && n) choose(c, 0);
    return;
  }
  { time_t t = time(NULL), at = L.gt > t ? L.gt : t;
    const LiveProg *p = lv_guide_prog(c), *q;
    if (k == K_RIGHT) {
      time_t to = (q = lv_prog_after(c, at)) ? (time_t)q->start : (at / 1800 + 1) * 1800;
      if (to < t / 1800 * 1800 + 24 * 3600) L.gt = to + 1;
    }
    else if (k == K_LEFT) { time_t to = p ? (time_t)p->start - 1 : (at - 1) / 1800 * 1800 - 1; if (at > t) L.gt = to > t ? to : t; }
    else if (k == K_UP) { if (L.fi) L.fi--; else { L.z = Z_NAMES; L.ni = lineAt(L.gi); } }
    else if (k == K_DOWN) L.fi = clampI(L.fi + 1, n);
    else if (k == K_OK && n) {
      if (!p || (time_t)p->start <= t) { choose(c, 0); return; }
      if (lv_reminded(c, p->start)) {
        for (int i = 0; i < K.nRemind; i++) if (K.remind[i].key == keyOf(c) && K.remind[i].start == (long long)p->start) { K.remind[i] = K.remind[--K.nRemind]; break; }
      } else if (K.nRemind < REMINDS) {
        Remind *r = &K.remind[K.nRemind++];
        char hour[8], line[80];
        r->key = keyOf(c); r->start = p->start; snprintf(r->title, sizeof r->title, "%s", live_prog_title(p));
        for (char *s = r->title; *s; s++) if (*s == '\t' || *s == '\n') *s = ' ';
        lv_clock(p->start, hour);
        snprintf(line, sizeof line, i18n("You will be told at %s"), hour);
        say(NT_PLAIN, r->title, line, "", "sino", 0, 3200);
      }
      keep(300);
    }
    // The window follows.
    p = lv_guide_prog(c); at = p && (time_t)p->start > t ? (time_t)p->start : L.gt > t ? L.gt : t;
    if (at < L.ws || at > L.ws + 100 * 60) { time_t first = t / 1800 * 1800; L.ws = at / 1800 * 1800 - (at > L.ws ? 1800 : 0); if (L.ws < first) L.ws = first; } }
}
static void digit(int d) {
  size_t n = strlen(L.digits);
  if (n >= 4) { memmove(L.digits, L.digits + 1, n); n--; }
  L.digits[n] = (char)('0' + d); L.digits[n + 1] = 0;
  numAt = L.now_;
}
static void digitsStep(void) {
  int c;
  if (!numAt || L.now_ - numAt < 1100u) return;
  numAt = 0; c = atoi(L.digits) - 1;
  if (!L.l || c < 0 || c >= L.l->n) return;
  if (placeIn(L.gi, c) < 0) L.gi = ownGroup(c);
  freshPath();
  if (c != L.now || L.tune.state == TN_WAITS) tuneTo(c, 0, NULL, 60);
  toWatch();
}
void live_tv_event(const SDL_Event *e) {
  SDL_Keycode s = e->key.keysym.sym;
  int sc = e->key.keysym.scancode, k = K_NO, rep = e->type == SDL_KEYDOWN && e->key.repeat;
  if (e->type != SDL_KEYDOWN && e->type != SDL_KEYUP) return;
  L.now_ = SDL_GetTicks();
  if (s == SDLK_RETURN || s == SDLK_KP_ENTER) {       // on release; held, it opens the menu
    if (okkey_is((unsigned)entered)) return;
    if (!L.l) { if (e->type == SDL_KEYDOWN && !rep && live_store_loaded() && !live_sources()) asked = LIVE_ADD; return; }
    if (e->type == SDL_KEYDOWN) {
      if (L.lz == LZ_LETTERS && L.mode == LV_LIST && L.searching && !L.menu.on) { press(K_OK); return; }
      if (!okAt && !okHeld) { okAt = L.now_ ? L.now_ : 1; }
    } else { if (okAt) { okAt = 0; press(K_OK); } okHeld = 0; }
    return;
  }
  if (e->type != SDL_KEYDOWN) return;
  okAt = 0;
  if (s == SDLK_ESCAPE || s == SDLK_AC_BACK || s == SDLK_BACKSPACE || s == SDLK_DELETE || sc == NV_SCANCODE_BACK) k = rep ? K_NO : K_BACK;
  else if (sc == NV_SCANCODE_CH_UP || s == SDLK_PAGEUP) k = K_CHU;
  else if (sc == NV_SCANCODE_CH_DOWN || s == SDLK_PAGEDOWN) k = K_CHD;
  else if (s == SDLK_UP) k = K_UP;
  else if (s == SDLK_DOWN) k = K_DOWN;
  else if (s == SDLK_LEFT) k = K_LEFT;
  else if (s == SDLK_RIGHT) k = K_RIGHT;
  else if (L.l && s >= SDLK_0 && s <= SDLK_9 && !rep) { digit((int)(s - SDLK_0)); return; }
  else if (L.l && s >= SDLK_KP_1 && s <= SDLK_KP_0 && !rep) { digit(s == SDLK_KP_0 ? 0 : (int)(s - SDLK_KP_1) + 1); return; }
  if (!k) return;
  if (!L.l) { if (k == K_BACK) asked = LIVE_HOME; else if (k == K_UP && !rep) asked = LIVE_TO_BAR; return; }
  // Held: the cursor runs, but it neither zaps through channels nor leaves the page.
  if (rep && (L.mode == LV_WATCH || (k != K_CHU && k != K_CHD && ((L.mode == LV_ROW && k != K_LEFT && k != K_RIGHT) || (L.z == Z_NAMES && k == K_UP) || (L.mode == LV_GUIDE && k == K_UP && !L.fi) || (L.mode == LV_LIST && k == K_LEFT) || (L.mode == LV_LIST && k == K_RIGHT && L.lz == LZ_CHANNELS))))) return;
  press(k);
}
int live_tv_asked(void) { int a = asked; asked = 0; return a; }

// --- the page ---------------------------------------------------------------------------
static int running;                         // the store and the guide work
static int first;                           // the page waits for its first channel
static void begin(void) {                   // with a list there: the last channel, or the first one
  int c = live_find(L.l, K.last);
  if (c < 0 && nRecents) c = recents[0];
  if (c < 0 && nFavs) c = favs[0];
  if (c < 0 && L.nOrder) c = L.order[0];
  first = 0;
  if (c < 0) return;
  L.now = c; L.prev = nRecents > 1 ? recents[1] : -1;
  L.slot[L.stripTo & 7] = c; L.strip = (float)L.stripTo; L.vidAt = L.stripTo; L.seen = 0;
  L.tune.chan = c; L.tune.state = settings_live_wait() ? TN_WAITS : TN_REST;
  T.openAt = L.now_ + 700; T.copy = T.tried = T.again = 0;
  for (int i = 0; i < K.nOther; i++) if (K.other[i] == keyOf(c)) T.copy = K.otherAt[i];
  if (K.profile && placeIn(L.gi, c) < 0) { int f = placeIn(0, c); L.gi = f >= 0 ? 0 : ownGroup(c); }
  settle();
}
static int sorts;                           // Settings sent here to put the favorites in order
static void sortNow(void) {
  sorts = 0; L.gi = 0; L.mode = LV_ROW; L.z = Z_ROW; L.fi = 0; L.ni = 0; freshPath();
  if (nFavs > 1) { L.still = 0; L.rowX = L.rowF = 0; openMenu(favs[0]); L.menu.i = 1; L.menuF = 1; }
}
static void wakeUp(void) {
  if (!running) { running = 1; keepRead(); L.now = L.prev = L.tune.chan = -1; for (int i = 0; i < 8; i++) L.slot[i] = -1; }
  live_guide_own(settings_live_guide());
  { LiveKey k[1 + RECENTS + FAVS];
    int n = 0;
    if (K.last) k[n++] = K.last;
    for (int i = 0; i < K.nRecent; i++) k[n++] = K.recent[i];
    for (int i = 0; i < K.nFav; i++) k[n++] = K.fav[i];
    live_guide_first(k, n); }
  live_store_start(); live_guide_start();
}
void live_tv_start(void) {
  L.now_ = SDL_GetTicks();
  wakeUp();
  entered = (int)okkey_opening();
  asked = 0; okAt = okHeld = 0; numAt = 0;
  L.mode = LV_ROW; L.z = Z_ROW; L.searching = 0; L.menu.on = L.mv.on = 0; L.banAt = 0;
  L.kRow = L.kPage = 1; L.kWords = L.kList = L.kGuide = L.kBan = L.kMenu = L.kNum = 0; L.still = 1;
  rest();
  sorts = pageAsked == 2;
  if (sorts) { pageAsked = 0; if (cn) { cn = CN_NONE; place(); } first = L.now < 0 || L.tune.state == TN_OFF; if (L.l) { if (first) begin(); sortNow(); } return; }
  if ((pageAsked || cn) && L.now >= 0 && L.tune.state != TN_OFF) {                    // it was in the corner, or a reminder chose the channel
    if (cn) { cn = CN_NONE; place(); }
    L.seen = T.mine && L.tune.state == TN_ON ? 1.0f : 0.0f;
    L.mode = LV_WATCH; L.kRow = 0; L.banAt = L.now_;
    pageAsked = 0; first = 0;
    if (L.l) settle();
    return;
  }
  pageAsked = 0; first = 1;
  if (L.l) begin();
}
float live_tv_bar(void) { return pageUp ? L.kRow * (1 - L.kList) * (1 - L.kGuide) : 1.0f; }

int  live_tv_has(void) { return T.mine; }
int  live_tv_corner(void) { return cn && cn != CN_ENDS; }
static void dropChannel(void) { askDrop(); hush(); L.tune.state = TN_OFF; cn = CN_NONE; L.seen = 0; }
void live_tv_let_go(void) { if (T.mine || cn || L.tune.state == TN_REST || L.tune.state == TN_ASK || L.tune.state == TN_OPENS) dropChannel(); }
void live_tv_leave(void) {
  if (T.mine && L.tune.state == TN_ON && settings_corner() && L.vidAt == L.stripTo && L.seen > .5f) { cn = CN_CLOSING; cnK = 1; }
  else dropChannel();
  L.menu.on = L.mv.on = 0;
}
void live_tv_back(void) { if (cn == CN_IN || cn == CN_COMES || cn == CN_GOES || cn == CN_MOVING) { cn = CN_BACK; } }
void live_tv_end(void) { if (cn) cn = CN_ENDS; else dropChannel(); }
void live_tv_sort(void) { wakeUp(); pageAsked = 2; }
int  live_tv_asked_page(void) { int p = pageAsked && !pageUp; return p; }
void live_tv_corner_cover(int yes, int focused, int top) {
  cnCover_ = yes; cnFocused = focused;
  if (top != cnTop) { cnTop = top; if (cn == CN_IN || cn == CN_COMES) cn = CN_GOES;
    else if (cn == CN_GOES) cn = CN_COMES;                            // it never left
    else if (cn == CN_MOVING) { cnAt = L.now_; place(); } }
}
int live_tv_corner_event(const SDL_Event *e) {
  int sc = e->key.keysym.scancode;
  if (e->type != SDL_KEYDOWN || e->key.repeat || (cn != CN_IN && cn != CN_COMES && cn != CN_GOES && cn != CN_MOVING) || (sc != NV_SCANCODE_CH_UP && sc != NV_SCANCODE_CH_DOWN)) return 0;
  L.now_ = SDL_GetTicks();
  zap(sc == NV_SCANCODE_CH_UP ? 1 : -1);
  L.strip = (float)L.stripTo; L.stripV = 0; hush(); L.vidAt = L.stripTo; L.seen = 0;
  return 1;
}
void live_tv_hidden(int yes) {
  if (yes == away) return;
  away = yes;
  if (!running) return;
  if (yes) { if (keepAt) keepWrite(); askDrop(); if (T.mine) { hush(); L.tune.state = TN_REST; T.openAt = 0; } }
  else if (L.tune.state == TN_REST) { T.openAt = SDL_GetTicks() + 300; T.tried = T.again = 0; }
}
void live_tv_switched(void) {
  if (!running) return;
  if (keepAt) keepWrite();
  dropChannel(); N.kind = NT_NONE;
  live_guide_stop(); if (!settings_live_wants()) live_store_stop();
  unmake();
  memset(&L, 0, sizeof L);
  running = 0; first = 1;
}
int live_tv_busy(void) {
  return running && ((pageUp && (L.tune.state == TN_REST || L.tune.state == TN_ASK || L.tune.state == TN_OPENS || L.growing || first)) || (cn && cn != CN_IN));
}
const char *live_tv_says(void) {
  static const char *const M[] = { "watch", "row", "list", "guide" }, *const S[] = { "off", "rest", "ask", "opens", "on", "dead", "waits" };
  static char t[200];
  snprintf(t, sizeof t, "%s/%s/%s/%s%s%s", !running ? "off" : pageUp ? M[L.mode] : cn ? "corner" : "away", S[L.tune.state], lv_name(L.now),
           L.l ? L.mode == LV_LIST ? (L.searching ? L.q : L.g[L.lg].id) : L.g[L.gi].id : "-", L.menu.on ? "/menu" : "", L.mv.on ? "/move" : "");
  return t;
}

static void cornerStep(float dt) {
  float ms = dt * 1000.0f > 33 ? 33 : dt * 1000.0f;
  cnCoverK = anim_ramp(cnCoverK, (float)cnCover_, dt, 160);
  cnFocusK = anim_spring(cnFocusK, (float)cnFocused, dt, NV_SPRING_FOCUS);
  if (anim_policy_reduced) ms = 1000;
  switch (cn) {
    case CN_CLOSING: if ((cnK -= ms / 260.0f) <= 0) { cnK = 0; cn = CN_MOVING; cnAt = L.now_; place(); } break;
    case CN_GOES:    if ((cnK -= ms / 140.0f) <= 0) { cnK = 0; cn = CN_MOVING; cnAt = L.now_; place(); } break;
    case CN_MOVING:  if (L.now_ - cnAt > 90u) cn = CN_COMES; break;
    case CN_COMES:   if ((cnK += ms / 220.0f) >= 1) { cnK = 1; cn = CN_IN; } break;
    case CN_BACK:    if (cnK > 0) { if ((cnK -= ms / 160.0f) <= 0) { cnK = 0; cnAt = L.now_; place(); } }
                     else if (L.now_ - cnAt > 90u) { cn = CN_NONE; pageAsked = 1; L.seen = 0; } break;
    case CN_ENDS:    if ((cnK -= ms / 160.0f) <= 0) dropChannel(); break;
    default: break;
  }
  if (cn == CN_IN && L.tune.state == TN_DEAD) cn = CN_ENDS;
}
float lv_corner(GfxRect *r, float *whole, float *focus) {
  *r = corner(); *whole = 0; *focus = cnFocusK;
  if (cn == CN_CLOSING) { *whole = anim_smooth(cnK); return 0; }
  return cn ? anim_smooth(cnK) * (1 - anim_smooth(cnCoverK)) : 0;
}

static float ramp(float v, int on, float dt) { return anim_ramp(v, on ? 1.0f : 0.0f, dt, on ? 280.0f : 220.0f); }
static void moveAll(float dt) {
  float t = dt > .05f ? .05f : dt;
  int here = L.l != NULL, calm = !L.menu.on, n, row, c = lv_focus();
#define TO(name, goal, w) do { if (L.still) { L.name = (goal); L.name##V = 0; } else L.name = anim_spring2(&L.name##V, L.name, (goal), t, w); } while (0)
  if (L.still) { L.rowIn = L.gdIn = 0; L.lsIn = L.searching && L.keysK > .5f ? 1 : 0; }   // what was found takes the place at once, letter by letter
  L.rowIn = anim_ramp(L.rowIn, 1, dt, 220); L.lsIn = anim_ramp(L.lsIn, 1, dt, 220); L.gdIn = anim_ramp(L.gdIn, 1, dt, 260);
  L.kPage = anim_ramp(L.kPage, 1, dt, 250);
  L.kRow = ramp(L.kRow, L.mode == LV_ROW || !here, dt);
  L.kList = ramp(L.kList, here && L.mode == LV_LIST, dt);
  L.kGuide = ramp(L.kGuide, here && L.mode == LV_GUIDE, dt);
  L.kBan = ramp(L.kBan, here && L.mode == LV_WATCH && calm && L.banAt && L.now_ - L.banAt < (L.tune.state == TN_ON ? 4600u : 60000u), dt);
  L.kMenu = ramp(L.kMenu, L.menu.on, dt);
  L.kNum = ramp(L.kNum, numAt != 0, dt);
  L.keysK = ramp(L.keysK, L.searching, dt);
  L.upK = anim_spring(L.upK, L.mv.on ? 1.0f : 0.0f, dt, 14);
  lv_shown(&n);
  L.fi = clampI(L.fi, n);
  { int off = n > 4 ? L.fi - 1 : 0;
    if (off > n - 4) off = n - 4;
    if (off < 0) off = 0;
    TO(rowX, (float)off * LV_STEP, NV_SPRING2_SCROLL); TO(rowF, (float)L.fi, NV_SPRING2_SCROLL); }
  { int off = L.fi - 4;
    if (off > n - 9) off = n - 9;
    if (off < 0) off = 0;
    TO(lsY, (float)off * LV_LINE, 16); TO(lsF, (float)L.fi, 16); }
  { float end = lv_group_y(L.nG - 1) + LV_GRP_H - 900, y = L.lgf < 0 ? 0 : lv_group_y(L.lgf) - 400;
    if (y > end) y = end;
    if (y < 0) y = 0;
    { int snap = L.still; if (L.kList > .5f) L.still = 0;      // the groups stand there already: the cursor moves
    TO(gsY, y, 16); TO(gsF, lv_group_y(L.lz == LZ_GROUPS ? L.lgf : L.lg), 16); L.still = snap; } }
  { int off = L.fi - 2;
    time_t base = time(NULL) / 1800 * 1800;
    if (off > n - 6) off = n - 6;
    if (off < 0) off = 0;
    if (L.ws < base) L.ws = base;
    TO(gdY, (float)off * LV_GUIDE_H, 14); TO(gdX, (float)(L.ws - base) / 60.0f * LV_MIN, 14);
    row = L.fi;
    { const LiveProg *p = L.mode == LV_GUIDE && c >= 0 ? lv_guide_prog(c) : NULL;
      float a = p ? ((float)((long long)p->start - (long long)base)) / 60.0f * LV_MIN : 0, b = p ? ((float)((long long)p->stop - (long long)base)) / 60.0f * LV_MIN : a + 24 * 600;
      float left = (float)(L.ws - base) / 60.0f * LV_MIN;
      if (a < left) a = left;
      if (b > left + 1560) b = left + 1560;
      TO(fx, a, 14); TO(fw, b - a - 6, 14); TO(fy, (float)row * LV_GUIDE_H, 14); } }
  TO(menuF, (float)L.menu.i, 20);
#undef TO
  L.namesK = anim_spring(L.namesK, L.z == Z_NAMES ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
  L.zoneK = anim_spring(L.zoneK, (float)L.lz, dt, NV_SPRING_FOCUS);
  L.still = 0;
}
void live_tv_update(float dt, Uint32 now, int here) {
  static int was;
  if (!settings_live_tv()) { if (running) live_tv_switched(); was = pageUp = 0; return; }
  L.now_ = now;
  if (running && K.profile != profiles_active() && profiles_active() > 0) { live_tv_switched(); if (here) live_tv_start(); }
  if (!running) {                          // nothing runs until the page is opened, or a program somebody waits for begins
    static int read_; static Uint32 looked;
    if (read_ != profiles_active()) { read_ = profiles_active(); keepRead(); }
    pageUp = here; was = here;
    if (ready) wakeUp();
    else if (K.nRemind && now - looked > 5000u) { looked = now; for (int i = 0; i < K.nRemind; i++) if (K.remind[i].start - (long long)time(NULL) < 60) { wakeUp(); break; } }
    return;
  }
  live_store_pump(); live_guide_pump();
  if (live_list_serial() != L.serial) {
    L.serial = live_list_serial();
    make();
    if (L.l && first && here) begin();
    if (L.l && sorts && here) sortNow();
  }
  if (live_guide_serial() != L.guideSerial) { L.guideSerial = live_guide_serial(); passAt = L.l ? 0 : -1; searchFor[0] = 1; searchFor[1] = 0; }
  { static Uint32 asked_;                   // a list is read again once a day; a silent one is asked now and then
    if (live_store_loaded() && !live_store_busy() && (!asked_ || now - asked_ > 1800000u)) { asked_ = now ? now : 1; live_store_refresh(0); } }
  pageUp = here;
  if (was && !here && !cn && T.mine) dropChannel();      // left without a word
  was = here;
  if (here && okAt && now - okAt >= NV_HOLD_MS) { okAt = 0; okHeld = 1; if (L.l) press(K_HOLD); }
  if (here || cn) passStep();
  if (L.l) {
    if (here) { searchStep(); digitsStep(); }
    tunerStep();
    noteStep();
  }
  stripStep(dt);
  cornerStep(dt);
  if (here > 1) rest();
  // Back from a film: the channel it took the picture from.
  if (here && L.l && !first && L.now >= 0 && L.tune.state == TN_OFF && !away) {
    L.slot[L.stripTo & 7] = L.now; L.strip = (float)L.stripTo; L.vidAt = L.stripTo; L.seen = 0; L.growing = 0;
    L.tune.chan = L.now; L.tune.state = TN_REST; T.openAt = now + 600; T.tried = T.again = 0;
  }
  if (here) {
    if (L.mode == LV_ROW && L.l && !L.menu.on && !L.mv.on && L.tune.state == TN_ON && now - idleAt > 14000u) { toWatch(); L.banAt = 0; }
    moveAll(dt);
  }
  if (keepAt && (Sint32)(now - keepAt) >= 0) keepWrite();
}
int lv_color_now(void) { int c = L.mode == LV_WATCH ? L.now : lv_focus(); return c >= 0 ? c : L.now; }
