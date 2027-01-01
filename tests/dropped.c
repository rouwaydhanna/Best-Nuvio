// A SHOW GIVEN UP ON: dropped here, on the phone, undone, played again, with Trakt down and
// without Trakt. The pretend Trakt below keeps a list and answers as the real one does.
#include "../src/dropped.h"
#include "../src/trakt.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static long now = 1800000000;
time_t clockOfTest(time_t *t) { if (t) *t = now; return now; }

static int profile = 1, linked = 1;
int profiles_active(void) { return profile; }
int trakt_active(void) { return linked; }
int trakt_refused(void) { return 0; }
int trakt_headers(const char **cab, char *aut, size_t n, char *key, size_t m) { snprintf(aut, n, "a"); snprintf(key, m, "k"); cab[0] = NULL; return linked; }

static struct { char name[40], *text; } disk[8];
static int slot(const char *name) {
  int i = 0;
  while (i < 7 && disk[i].name[0] && strcmp(disk[i].name, name)) i++;
  snprintf(disk[i].name, sizeof disk[i].name, "%s", name);
  return i;
}
char *data_read(const char *n) { int i = slot(n); return disk[i].text ? strdup(disk[i].text) : NULL; }
int data_write(const char *n, const char *c) { int i = slot(n); free(disk[i].text); disk[i].text = strdup(c); return 1; }
int data_erase(const char *n) { int i = slot(n); free(disk[i].text); disk[i].text = NULL; return 1; }

static const char *list = "[]";
static int whole = 1;
static void (*meanwhile)(void);
int trakt_pages_whole(void) { return whole; }
char *trakt_download_pages(const char *u, int l, const char *const *c) {
  (void)l; (void)c;
  assert(strstr(u, "/users/hidden/dropped?type=show"));
  if (meanwhile) meanwhile();
  return list ? strdup(list) : NULL;
}
static int posts, status = 201;
static char last[300];
char *net_post_st(const char *u, int s, const char *const *c, const char *b, int *st) {
  (void)s; (void)c;
  snprintf(last, sizeof last, "%s %s", strstr(u, "/users"), b);
  *st = status;
  __atomic_add_fetch(&posts, 1, __ATOMIC_SEQ_CST);
  return strdup("{}");
}
// As the documentation has it: "type" says "show" before the object does.
#define SHOW(imdb, tmdb) "{\"hidden_at\":\"2026-12-01T10:00:00.000Z\",\"type\":\"show\",\"show\":{\"title\":\"S\",\"year\":2020," \
  "\"ids\":{\"trakt\":1,\"slug\":\"s\",\"tvdb\":9,\"imdb\":" imdb ",\"tmdb\":" #tmdb "}}}"
static int reads(const char *l) { const char *cab[1] = { NULL }; list = l; return dropped_read(cab); }
// Gives the sender its time: how many requests went out.
static int sends(void) {
  int before = posts, still = 0, n = posts;
  dropped_pump(now);
  while (still < 15) { usleep(4000); if (posts != n) { n = posts; still = 0; } else still++; }
  return posts - before;
}
static void again(void) { dropped_reload(); }

static void here(void) {
  unsigned r = dropped_revision();
  assert(!dropped_has("tt0000001") && !dropped_has("") && !dropped_has(NULL) && !dropped_has("kitsu:1"));
  dropped_back("tt0000001"); assert(dropped_revision() == r);          // it was not
  dropped_add("tt0000001:2:3");                                        // any of its episodes
  assert(dropped_revision() != r && dropped_has("tt0000001") && dropped_has("tt0000001:1:1") && !dropped_has("tt00000011"));
  assert(!dropped_has("tmdb:1"));
  assert(!sends());                                                    // Undo may still want it
  now += 5; dropped_back("tt0000001"); assert(!dropped_has("tt0000001"));
  now += 60; assert(!sends());                                         // undone: not a word to Trakt
  dropped_add("tt0000001"); now += 11; again();
  assert(dropped_has("tt0000001") && sends() == 1 && strstr(last, "/dropped {\"shows\":[{\"ids\":{\"imdb\":\"tt0000001\"}}]}"));
  now += 60; assert(!sends());
  profile = 2; assert(!dropped_has("tt0000001")); dropped_add("tt0000009"); dropped_back("tt0000009");
  profile = 1; assert(dropped_has("tt0000001"));
  puts("ok here: every episode of it, each profile its own, undone without a trace, told to Trakt after that");
}
static void onTrakt(void) {
  unsigned r;
  // Trakt leaves a show without a single episode watched out of the list.
  assert(reads("[]") && dropped_has("tt0000001"));
  assert(reads("[" SHOW("\"tt0000001\"", 501) "," SHOW("null", 502) "]"));
  assert(dropped_has("tt0000001") && dropped_has("tmdb:501:1:2") && dropped_has("tmdb:502"));
  r = dropped_revision(); assert(reads(list) && dropped_revision() == r);
  // No answer, half an answer: what was known stays.
  assert(!reads(NULL) && dropped_has("tmdb:502"));
  whole = 0; assert(!reads("[]") && dropped_has("tmdb:502")); whole = 1;
  // An episode of it was watched somewhere, or it was taken back there.
  assert(reads("[" SHOW("null", 502) "]") && !dropped_has("tt0000001") && dropped_has("tmdb:502") && dropped_revision() != r);
  again(); assert(!dropped_has("tt0000001") && dropped_has("tmdb:502"));
  puts("ok Trakt: dropped and taken back there counts here, a failed read changes nothing");
}
static void playsIt(void) { dropped_back("tmdb:502:1:4"); sends(); meanwhile = NULL; }
static void playedAgain(void) {
  // While the list is on its way: what it says is already old.
  meanwhile = playsIt;
  assert(!reads("[" SHOW("null", 502) "]") && !dropped_has("tmdb:502"));
  assert(strstr(last, "/dropped/remove {\"shows\":[{\"ids\":{\"tmdb\":502}}]}"));
  // And right after it Trakt may still have it.
  now += 30; assert(reads("[" SHOW("null", 502) "]") && !dropped_has("tmdb:502"));
  assert(!sends());
  // Much later it was dropped again, on the phone.
  now += 600; assert(reads("[" SHOW("null", 502) "]") && dropped_has("tmdb:502"));
  puts("ok played again: back at once, Trakt told, and its old list does not drop it again");
}
static void traktDown(void) {
  status = 503;
  dropped_back("tmdb:502"); assert(sends() == 1 && !dropped_has("tmdb:502"));
  assert(reads("[" SHOW("null", 502) "]") && !dropped_has("tmdb:502"));   // Trakt has not heard of it
  assert(!sends());                                                      // not on every frame
  again(); assert(!dropped_has("tmdb:502"));
  status = 201; now += 20; assert(sends() == 1 && strstr(last, "/remove"));
  assert(reads("[]") && !dropped_has("tmdb:502"));
  // Without Trakt at all.
  linked = 0; dropped_add("tt0000003"); now += 100000; assert(!sends()); again(); assert(dropped_has("tt0000003"));
  linked = 1; assert(sends() == 1 && dropped_has("tt0000003"));
  // A title Trakt does not know stays dropped here, and is not asked about again.
  status = 404; dropped_add("tt0000004"); now += 11; assert(sends() == 1); now += 1000; assert(!sends() && reads("[]") && dropped_has("tt0000004"));
  dropped_forget(); assert(!dropped_has("tt0000003") && !dropped_has("tt0000004") && !disk[slot("dropped-p1.txt")].text);
  puts("ok Trakt down or not linked: it waits, also over a restart, and goes out later");
}
int main(void) { here(); onTrakt(); playedAgain(); traktDown(); puts("dropped: ok"); return 0; }
