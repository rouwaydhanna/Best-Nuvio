#include "tonight.h"
#include "arrival.h"
#include "available.h"
#include "cw_order.h"
#include "dropped.h"
#include "lang.h"
#include "new_episode.h"
#include "progress.h"
#include "saved.h"
#include "schedule.h"
#include "watched_ep.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

int tonight_same(const char *a, const char *b) {
  size_t i = 0;
  if (!a || !b || !a[0] || !b[0]) return 0;
  // "tmdb:123" has its colon in the prefix.
  if (!strncmp(a, "tmdb:", 5) && !strncmp(b, "tmdb:", 5)) { a += 5; b += 5; }
  while (a[i] && a[i] != ':' && a[i] == b[i]) i++;
  return (!a[i] || a[i] == ':') && (!b[i] || b[i] == ':');
}

void tonight_text_left(int minutes, char *dst, size_t size) {
  int h = minutes / 60, m = minutes % 60;
  if (h && m) snprintf(dst, size, i18n("%dh %dmin left"), h, m);
  else if (h) snprintf(dst, size, i18n("%dh left"), h);
  else snprintf(dst, size, i18n("%dmin left"), m);
}

int tonight_mix(const int n[3], int max, int *out) {
  int k, i, q = 0, most = 0;
  for (k = 0; k < 3; k++) if (n[k] > most) most = n[k];
  for (i = 0; i < most; i++)
    for (k = 0; k < 3 && q < max; k++)
      if (i < n[k]) out[q++] = k * 100 + i;
  return q;
}

static int has(const TonightPick *v, int n, const char *id) {
  int i;
  for (i = 0; i < n; i++) {
    const CatItem *c = cat_item(v[i].idx);
    if (c && tonight_same(c->imdb, id)) return 1;
  }
  return 0;
}

// Titles that get in only with sources, and what was last known about them.
#define WANTED_MAX 48
static int wanted[WANTED_MAX], nWanted;

int tonight_wanted(int i) { return i >= 0 && i < nWanted ? wanted[i] : -1; }

// 1 = can be watched, 0 = no sources, -1 = not known yet. Asked about from now on.
static int watchable(int idx) {
  int i;
  for (i = 0; i < nWanted && wanted[i] != idx; i++) {}
  if (i == nWanted && nWanted < WANTED_MAX) wanted[nWanted++] = idx;
  return avail_watchable(cat_item(idx));
}

// TAKEN OUT OF CONTINUE WATCHING MEANS OUT OF THIS ROW TOO (Roro, 2026-12-25): a saved film
// came back in the same row as "Saved" or "Now streaming". It stays out until it is played
// again, or until something newer than the removal happens: `day` (ISO) is when, "" = nothing.
static int takenOut(const char *id, const char *day) {
  long long ms = prog_taken_ms(id);
  time_t at = (time_t)(ms / 1000);
  struct tm tm;
  char then[12];
  if (ms <= 0) return 0;
  if (!day || !day[0] || !localtime_r(&at, &tm)) return 1;
  strftime(then, sizeof then, "%Y-%m-%d", &tm);
  return strncmp(day, then, 10) <= 0;
}

// The day of the last episode that has aired, "" = not known.
static const char *lastAired(const AgItem *a) {
  int d = a->dataNext[0] ? schedule_days(a->dataNext) : AG_NO_DATA;
  return d != AG_NO_DATA && d <= 0 ? a->dataNext : a->dataUlt;
}

// "New today" / "New yesterday" / "New episode".
static void newText(const char *id, char *dst, size_t size) {
  const AgItem *a = schedule_log(id);
  int d = AG_NO_DATA;
  if (a && lastAired(a)[0]) d = schedule_days(lastAired(a));
  snprintf(dst, size, "%s", i18n(d == 0 ? "New today" : d == -1 ? "New yesterday" : "New episode"));
}

// Why a Continue Watching card is worth tonight; 0 = it is not (not aired yet).
static int whyCw(int idx, TonightPick *p) {
  const CatItem *c = cat_item(idx);
  if (!c || !c->imdb[0] || c->progress >= 90) return 0;
  p->idx = idx;
  if (c->progress > 0 || c->posSec > 0) {
    p->why = TN_LEFT;
    if (c->remainingMin > 0) tonight_text_left(c->remainingMin, p->text, sizeof p->text);
    else snprintf(p->text, sizeof p->text, "%s", i18n("Resume"));
    return 1;
  }
  if (cwo_e_future(c->imdb)) return 0;
  if (new_episode_has(c)) {
    char id[24];
    size_t i = 0;
    while (c->imdb[i] && c->imdb[i] != ':' && i + 1 < sizeof id) { id[i] = c->imdb[i]; i++; }
    id[i] = 0;
    p->why = TN_NEW;
    newText(id, p->text, sizeof p->text);
    return 1;
  }
  p->why = TN_NEXT;
  if (c->season > 0 && c->episode2 == 1 && c->season > 1)
    snprintf(p->text, sizeof p->text, i18n("Next: season %d"), c->season);
  else if (c->season > 0 && c->episode2 > 0)
    snprintf(p->text, sizeof p->text, i18n("Next: S%dE%d"), c->season, c->episode2);
  else if (c->episode2 > 0)
    snprintf(p->text, sizeof p->text, i18n("Next: E%d"), c->episode2);
  else snprintf(p->text, sizeof p->text, "%s", i18n("Up next"));
  return 1;
}

int tonight_build(const int *cw, int nCw, int resume, TonightPick *out, int max) {
  static TonightPick a[3][TONIGHT_MAX];
  int n[3] = { 0, 0, 0 }, order[TONIGHT_MAX * 3], i, q, w = 0;
  if (max > TONIGHT_MAX) max = TONIGHT_MAX;
  nWanted = 0;

  // 0: what was left half way, and the next episode of what is being followed.
  if (resume >= 0) {
    const CatItem *r = cat_item(resume);
    // The Continue Watching copy knows the time left; the plain one may not.
    if (r) for (i = 0; i < nCw; i++) {
      const CatItem *c = cat_item(cw[i]);
      if (c && tonight_same(c->imdb, r->imdb)) { resume = cw[i]; r = c; break; }
    }
    if (r && r->imdb[0]) {
      TonightPick *p = &a[0][0];
      p->idx = resume; p->why = TN_LEFT;
      if (r->remainingMin > 0) tonight_text_left(r->remainingMin, p->text, sizeof p->text);
      else snprintf(p->text, sizeof p->text, "%s", i18n("Resume"));
      n[0] = 1;
    }
  }
  for (i = 0; i < nCw && n[0] < TONIGHT_CW_MAX; i++) {
    const CatItem *c = cat_item(cw[i]);
    if (!c || has(a[0], n[0], c->imdb)) continue;
    if (whyCw(cw[i], &a[0][n[0]])) n[0]++;
  }

  // 1: episodes of the last days nobody has seen here yet.
  for (i = 0; i < schedule_n() && n[1] < TONIGHT_MAX; i++) {
    const AgItem *it = schedule_list(i);
    int idx;
    if (!it || it->movie || !it->imdb[0]) continue;
    if (has(a[0], n[0], it->imdb) || has(a[1], n[1], it->imdb)) continue;
    idx = cat_index_by_imdb(it->imdb);
    if (idx < 0 || !new_episode_has(cat_item(idx))) continue;
    if (takenOut(it->imdb, lastAired(it))) continue;
    a[1][n[1]].idx = idx;
    a[1][n[1]].why = TN_NEW;
    newText(it->imdb, a[1][n[1]].text, sizeof a[1][0].text);
    n[1]++;
  }

  // 2: saved movies that can now be watched at home.
  { static ChEvent ev[TONIGHT_MAX * 2];
    int ne = arrival_events(ev, TONIGHT_MAX * 2);
    for (i = 0; i < ne && n[2] < TONIGHT_MAX; i++) {
      int idx = cat_index_by_imdb(ev[i].imdb);
      const CatItem *c = idx >= 0 ? cat_item(idx) : NULL;
      if (!c || c->progress >= 90 || cat_item_watched(c)) continue;
      if (has(a[0], n[0], c->imdb) || has(a[2], n[2], c->imdb)) continue;
      if (takenOut(c->imdb, ev[i].data)) continue;
      if (watchable(idx) != 1) continue;
      a[2][n[2]].idx = idx;
      a[2][n[2]].why = TN_STREAM;
      if (ev[i].prov[0] && strlen(ev[i].prov) < 16)
        snprintf(a[2][n[2]].text, sizeof a[2][0].text, i18n("Now on %s"), ev[i].prov);
      else snprintf(a[2][n[2]].text, sizeof a[2][0].text, "%s", i18n("Now streaming"));
      n[2]++;
    } }

  q = tonight_mix(n, max, order);
  for (i = 0; i < q; i++) out[w++] = a[order[i] / 100][order[i] % 100];

  // Too short to be a row worth opening the app on: the last titles saved.
  // THE ONES ALREADY IN IT STAY (2.0.1). The catalogs arrive one by one and each
  // brings more of the saved titles: picking again from the top put other cards
  // under the person's eyes every second. A new title saved starts over.
  { static char stay[TONIGHT_MAX][24];
    static int nStay;
    static unsigned stayRev;
    int lim = max < TONIGHT_FILL ? max : TONIGHT_FILL, first = w;
    int waiting = 0;      // places kept for titles still being looked up
    if (stayRev != saved_revision()) { nStay = 0; stayRev = saved_revision(); }
    for (i = -nStay; i < saved_n() && w > 0 && w + waiting < (i < 0 ? max : lim); i++) {
      const SavedItem *s = i < 0 ? NULL : saved_item(i);
      int idx = i < 0 ? cat_index_by_imdb(stay[i + nStay]) : s ? cat_index_by_imdb(s->id) : -1;
      const CatItem *c = idx >= 0 ? cat_item(idx) : NULL;
      if (!c || !c->poster[0] || cat_item_watched(c) || has(out, w, c->imdb)) continue;
      if (takenOut(c->imdb, "") || (!strcmp(c->kind, "series") && dropped_has(c->imdb))) continue;
      { int can = watchable(idx);
        if (can < 0) waiting++;
        if (can != 1) continue; }
      out[w].idx = idx;
      out[w].why = TN_SAVED;
      snprintf(out[w].text, sizeof out[w].text, "%s", i18n("Saved"));
      w++;
    }
    for (nStay = 0, i = first; i < w; i++, nStay++) {
      const CatItem *c = cat_item(out[i].idx);
      size_t k = 0;
      // Without the episode, as cat_index_by_imdb wants it.
      const char *id = c ? c->imdb : "";
      if (!strncmp(id, "tmdb:", 5)) k = 5;
      while (id[k] && id[k] != ':' && k + 1 < sizeof stay[0]) k++;
      memcpy(stay[nStay], id, k); stay[nStay][k] = 0;
    } }
  return w;
}

unsigned tonight_signature(void) {
  static unsigned last;
  static Uint32 when;
  Uint32 now = SDL_GetTicks();
  static ChEvent ev[TONIGHT_MAX * 2];
  unsigned h = 2166136261u;
  int i, n;
  if (when && now - when < 1000u) return last;
  when = now ? now : 1u;
  h = (h ^ saved_revision()) * 16777619u;
  h = (h ^ (unsigned)watched_ep_n()) * 16777619u;
  h = (h ^ (unsigned)prog_taken_n()) * 16777619u;
  h = (h ^ dropped_revision()) * 16777619u;
  h = (h ^ (unsigned)(time(NULL) / 3600)) * 16777619u;
  n = arrival_events(ev, TONIGHT_MAX * 2);
  for (i = 0; i < n; i++) {
    const char *s;
    for (s = ev[i].imdb; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
  }
  for (i = 0; i < nWanted; i++)
    h = (h ^ (unsigned)(avail_watchable(cat_item(wanted[i])) + 2)) * 16777619u;
  last = h ? h : 1u;
  return last;
}
