// The "Tonight" row: what gets in, in which order and with which reason.
//
// tonight.c is linked alone; everything it asks (catalog, schedule, saved list,
// arrivals) is answered by the doubles below.
#include "tonight.h"
#include "arrival.h"
#include "available.h"
#include "cw_order.h"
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

static int fails;
#define CHECK(c) do { if (!(c)) { printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static CatItem cat[24];
static int nCat, newEp[24], watched[24], future[24];
static int sources[24];     // what the add-ons said: 0 = they have it, 1 = none, 2 = not asked yet
static AgItem ag[8];
static int nAg;
static SavedItem sv[16];
static int nSv;
static ChEvent evs[8];
static int nEv;

const char *i18n(const char *s) { return s; }
const CatItem *cat_item(int i) { return i >= 0 && i < nCat ? &cat[i] : NULL; }
int cat_index_by_imdb(const char *id) {
  for (int i = 0; i < nCat; i++) if (!strcmp(cat[i].imdb, id)) return i;
  return -1;
}
int cat_item_watched(const CatItem *c) { return watched[c - cat]; }
int avail_watchable(const CatItem *c) { int s = sources[c - cat]; return s == 0 ? 1 : s == 1 ? 0 : -1; }
int new_episode_has(const CatItem *c) { return c && newEp[c - cat]; }
int cwo_e_future(const char *id) { int i = cat_index_by_imdb(id); return i >= 0 && future[i]; }
int schedule_n(void) { return nAg; }
const AgItem *schedule_list(int i) { return i >= 0 && i < nAg ? &ag[i] : NULL; }
const AgItem *schedule_log(const char *id) {
  for (int i = 0; i < nAg; i++) if (!strcmp(ag[i].imdb, id)) return &ag[i];
  return NULL;
}
// "+0" today, "-1" yesterday, "-5" five days ago.
int schedule_days(const char *iso) { int d = 0; sscanf(iso, "%d", &d); return d; }
int saved_n(void) { return nSv; }
static unsigned svRev = 1;
unsigned saved_revision(void) { return svRev; }
const SavedItem *saved_item(int i) { return i >= 0 && i < nSv ? &sv[i] : NULL; }
int watched_ep_n(void) { return 0; }
// Taken out of Continue Watching: which title, and how many days ago.
static char takenId[24];
static int takenDays;
long long prog_taken_ms(const char *id) {
  return takenId[0] && tonight_same(id, takenId) ? ((long long)time(NULL) - takenDays * 86400LL) * 1000 : 0;
}
int prog_taken_n(void) { return takenId[0] != 0; }
// The show given up on.
static char droppedId[24];
int dropped_has(const char *id) { return droppedId[0] && !strcmp(id, droppedId); }
unsigned dropped_revision(void) { return droppedId[0] != 0; }
int arrival_events(ChEvent *out, int max) {
  int n = nEv < max ? nEv : max;
  memcpy(out, evs, (size_t)n * sizeof *out);
  return n;
}

static int add(const char *id, const char *kind) {
  CatItem *c = &cat[nCat];
  snprintf(c->imdb, sizeof c->imdb, "%s", id);
  snprintf(c->kind, sizeof c->kind, "%s", kind);
  snprintf(c->poster, sizeof c->poster, "p");
  return nCat++;
}
static void reset(void) {
  memset(cat, 0, sizeof cat); memset(newEp, 0, sizeof newEp); memset(sources, 0, sizeof sources);
  memset(watched, 0, sizeof watched); memset(future, 0, sizeof future);
  nCat = nAg = nSv = nEv = 0;
}
static void episode(const char *id, const char *last) {
  memset(&ag[nAg], 0, sizeof ag[0]);
  snprintf(ag[nAg].imdb, sizeof ag[0].imdb, "%s", id);
  snprintf(ag[nAg].dataUlt, sizeof ag[0].dataUlt, "%s", last);
  nAg++;
}
static void save(const char *id) { snprintf(sv[nSv++].id, sizeof sv[0].id, "%s", id); }
static void arrive(const char *id, const char *prov) {
  memset(&evs[nEv], 0, sizeof evs[0]);
  snprintf(evs[nEv].imdb, sizeof evs[0].imdb, "%s", id);
  snprintf(evs[nEv].prov, sizeof evs[0].prov, "%s", prov);
  nEv++;
}

static void testIds(void) {
  CHECK(tonight_same("tt1", "tt1"));
  CHECK(tonight_same("tt1:2:3", "tt1"));
  CHECK(!tonight_same("tt1", "tt12"));
  CHECK(tonight_same("tmdb:12", "tmdb:12:1:4"));
  CHECK(!tonight_same("tmdb:12", "tmdb:13"));
  CHECK(!tonight_same("", ""));
}
static void testText(void) {
  char t[48];
  tonight_text_left(31, t, sizeof t);  CHECK(!strcmp(t, "31min left"));
  tonight_text_left(60, t, sizeof t);  CHECK(!strcmp(t, "1h left"));
  tonight_text_left(107, t, sizeof t); CHECK(!strcmp(t, "1h 47min left"));
}
static void testMix(void) {
  int n[3] = { 2, 1, 3 }, o[10], q = tonight_mix(n, 10, o);
  const int want[6] = { 0, 100, 200, 1, 201, 202 };
  CHECK(q == 6 && !memcmp(o, want, sizeof want));
  CHECK(tonight_mix(n, 4, o) == 4);
}
// The whole row: started, next episode, new episode, arrived movie, then saved.
static void testRow(void) {
  TonightPick v[TONIGHT_MAX];
  int cw[4], n, show, film, news, arrived, waiting, done, seen, plain;
  reset();
  show = add("tt1:1:4", "series"); cat[show].progress = 40; cat[show].remainingMin = 30;
  film = add("tt2", "movie");      cat[film].progress = 95;             // finished
  waiting = add("tt3", "series");  future[waiting] = 1;                 // next one has not aired
  done = add("tt4", "series");     cat[done].season = 2; cat[done].episode2 = 5;
  news = add("tt5", "series");     newEp[news] = 1; episode("tt5", "0");
  arrived = add("tt6", "movie");   arrive("tt6", "Netflix");
  seen = add("tt7", "movie");      watched[seen] = 1; arrive("tt7", "Netflix"); save("tt7");
  plain = add("tt8", "movie");     save("tt8"); save("tt6");
  cw[0] = show; cw[1] = film; cw[2] = waiting; cw[3] = done;
  n = tonight_build(cw, 4, -1, v, TONIGHT_MAX);
  CHECK(n == 5);
  CHECK(v[0].idx == show && v[0].why == TN_LEFT && !strcmp(v[0].text, "30min left"));
  CHECK(v[1].idx == news && v[1].why == TN_NEW && !strcmp(v[1].text, "New today"));
  CHECK(v[2].idx == arrived && v[2].why == TN_STREAM && !strcmp(v[2].text, "Now on Netflix"));
  CHECK(v[3].idx == done && v[3].why == TN_NEXT && !strcmp(v[3].text, "Next: S2E5"));
  CHECK(v[4].idx == plain && v[4].why == TN_SAVED);
}
// What was playing last leads, once, with the copy that knows the time left.
static void testLeads(void) {
  TonightPick v[TONIGHT_MAX];
  int cw[2], n, a, b, plain;
  reset();
  plain = add("tt2", "series");
  a = add("tt1:1:1", "series"); cat[a].progress = 10; cat[a].remainingMin = 50;
  b = add("tt2:3:1", "series"); cat[b].progress = 70; cat[b].remainingMin = 9;
  cw[0] = a; cw[1] = b;
  n = tonight_build(cw, 2, plain, v, TONIGHT_MAX);
  CHECK(n == 2 && v[0].idx == b && !strcmp(v[0].text, "9min left") && v[1].idx == a);
}
// Nothing started, nothing new: saved titles alone do not make the row.
static void testEmpty(void) {
  TonightPick v[TONIGHT_MAX];
  reset();
  add("tt8", "movie"); save("tt8");
  CHECK(tonight_build(NULL, 0, -1, v, TONIGHT_MAX) == 0);
}

// The catalogs arrive one by one: the saved titles already in the row keep their
// places, whatever comes in later. A change in the saved list starts over.
static void testSavedStay(void) {
  TonightPick v[TONIGHT_MAX];
  char id[16];
  int cw[1], n, i, first[TONIGHT_MAX], nFirst;
  reset(); svRev++;
  for (i = 0; i < 12; i++) { snprintf(id, sizeof id, "tt%d", 100 + i); save(id); }
  cw[0] = add("tt1", "movie"); cat[cw[0]].progress = 40; cat[cw[0]].remainingMin = 30;
  add("tt108", "movie"); add("tt109", "movie");
  n = tonight_build(cw, 1, -1, v, TONIGHT_MAX);
  CHECK(n == 3 && v[0].idx == cw[0]);
  nFirst = n; for (i = 0; i < n; i++) first[i] = v[i].idx;
  for (i = 0; i < 8; i++) { snprintf(id, sizeof id, "tt%d", 100 + i); add(id, "movie"); }
  n = tonight_build(cw, 1, -1, v, TONIGHT_MAX);
  CHECK(n > nFirst);
  for (i = 0; i < nFirst; i++) CHECK(v[i].idx == first[i]);
  svRev++;
  n = tonight_build(cw, 1, -1, v, TONIGHT_MAX);
  CHECK(v[1].idx != first[1]);
}

static int inRow(const TonightPick *v, int n, int idx) {
  for (int i = 0; i < n; i++) if (v[i].idx == idx) return v[i].why;
  return TN_NONE;
}
static const char *day(int ago) {
  static char b[4][12]; static int k;
  time_t t = time(NULL) - ago * 86400L;
  char *d = b[k++ % 4];
  strftime(d, 12, "%Y-%m-%d", localtime(&t));
  return d;
}
// Taken out of Continue Watching: not back in the same row for being saved, for having
// arrived or for its last episode, until something newer than that happens.
static void testTakenOut(void) {
  TonightPick v[TONIGHT_MAX];
  int cw[1], n, film, show;
  reset(); svRev++;
  cw[0] = add("tt1", "movie"); cat[cw[0]].progress = 40; cat[cw[0]].remainingMin = 30;
  film = add("tt2", "movie"); save("tt2");
  n = tonight_build(cw, 1, -1, v, TONIGHT_MAX);
  CHECK(inRow(v, n, film) == TN_SAVED);
  snprintf(takenId, sizeof takenId, "tt2"); takenDays = 1;
  n = tonight_build(cw, 1, -1, v, TONIGHT_MAX);
  CHECK(n == 1 && !inRow(v, n, film));
  arrive("tt2", "Netflix"); snprintf(evs[0].data, sizeof evs[0].data, "%s", day(1));
  n = tonight_build(cw, 1, -1, v, TONIGHT_MAX);
  CHECK(!inRow(v, n, film));
  snprintf(evs[0].data, sizeof evs[0].data, "%s", day(0));     // it arrived after that
  n = tonight_build(cw, 1, -1, v, TONIGHT_MAX);
  CHECK(inRow(v, n, film) == TN_STREAM);
  nEv = 0; takenId[0] = 0;                                     // undone
  n = tonight_build(cw, 1, -1, v, TONIGHT_MAX);
  CHECK(inRow(v, n, film) == TN_SAVED);

  show = add("tt3", "series"); newEp[show] = 1; episode("tt3", day(2));
  n = tonight_build(cw, 1, -1, v, TONIGHT_MAX);
  CHECK(inRow(v, n, show) == TN_NEW);
  snprintf(takenId, sizeof takenId, "tt3:1:4");
  n = tonight_build(cw, 1, -1, v, TONIGHT_MAX);
  CHECK(!inRow(v, n, show));
  snprintf(ag[0].dataUlt, sizeof ag[0].dataUlt, "%s", day(0)); // another one since then
  n = tonight_build(cw, 1, -1, v, TONIGHT_MAX);
  CHECK(inRow(v, n, show) == TN_NEW);
  takenId[0] = 0;
}

// A show given up on stays saved, and stays out of the row.
static void testDropped(void) {
  TonightPick v[TONIGHT_MAX];
  int cw[1], n, show;
  unsigned before;
  reset(); svRev++;
  cw[0] = add("tt1", "movie"); cat[cw[0]].progress = 40; cat[cw[0]].remainingMin = 30;
  show = add("tt2", "series"); save("tt2");
  n = tonight_build(cw, 1, -1, v, TONIGHT_MAX);
  CHECK(inRow(v, n, show) == TN_SAVED);
  before = tonight_signature();
  snprintf(droppedId, sizeof droppedId, "tt2");
  CHECK(tonight_signature() != before);
  n = tonight_build(cw, 1, -1, v, TONIGHT_MAX);
  CHECK(!inRow(v, n, show));
  droppedId[0] = 0;
  n = tonight_build(cw, 1, -1, v, TONIGHT_MAX);
  CHECK(inRow(v, n, show) == TN_SAVED);
}

// Only what can be watched (Dune: Part Three, saved, in cinemas, without a source). What is
// still being looked up keeps its place empty, and everything undecided is asked about.
static void testNoSources(void) {
  TonightPick v[TONIGHT_MAX];
  int cw[1], n, i, dune, out, late;
  char id[16];
  reset(); svRev++;
  cw[0] = add("tt1", "movie"); cat[cw[0]].progress = 40; cat[cw[0]].remainingMin = 30;
  sources[cw[0]] = 1;                                          // started: stays all the same
  dune = add("tt2", "movie"); save("tt2"); sources[dune] = 1;
  late = add("tt3", "movie"); save("tt3"); sources[late] = 2;
  out = add("tt4", "movie"); arrive("tt4", "Netflix"); sources[out] = 1;
  for (i = 0; i < 9; i++) { snprintf(id, sizeof id, "tt%d", 50 + i); add(id, "movie"); save(id); }
  n = tonight_build(cw, 1, -1, v, TONIGHT_MAX);
  CHECK(n == TONIGHT_FILL - 1 && v[0].idx == cw[0]);
  CHECK(!inRow(v, n, dune) && !inRow(v, n, late) && !inRow(v, n, out));
  CHECK(tonight_wanted(0) == out && tonight_wanted(1) == dune && tonight_wanted(2) == late);
  CHECK(tonight_wanted(8) == -1 && tonight_wanted(-1) == -1);
  sources[late] = 0;                                           // it has them: comes in at the end
  { int before = v[1].idx;
    n = tonight_build(cw, 1, -1, v, TONIGHT_MAX);
    CHECK(n == TONIGHT_FILL && v[1].idx == before && inRow(v, n, late) == TN_SAVED); }
  sources[dune] = sources[out] = 0;                            // out at home at last
  svRev++;
  n = tonight_build(cw, 1, -1, v, TONIGHT_MAX);
  CHECK(v[1].idx == out && v[1].why == TN_STREAM && v[2].idx == dune);
}

int main(void) {
  testNoSources();
  testTakenOut();
  testDropped();
  testSavedStay();
  testIds(); testText(); testMix(); testRow(); testLeads(); testEmpty();
  printf(fails ? "tonight: %d failure(s)\n" : "tonight: ok\n", fails);
  return fails != 0;
}
