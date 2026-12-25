// THE SCREENSAVER'S MIX, WEEKS OF IT (Roro, 2026-12-25: "it's showing the same
// titles and repeat").
//
// Plays screensaver_mix.c the way screensaver.c does: a session makes a list, shows
// some pictures of it and a key ends it; the next one starts from the memory.
#include "screensaver_mix.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c, ...) do { if (!(c)) { failures++; if (failures < 20) { printf("FAILED: "); printf(__VA_ARGS__); printf("\n"); } } } while (0)

#define MAX 2000
static MixItem home[MAX], v[MAX];
static uint64_t memory[MAX];
static int nMemory;

// `cw` being watched, `saved` in the list and the rest in Home rows of 20.
static int pool(int cw, int saved, int rows) {
  int i, n = cw + saved + rows * 20;
  for (i = 0; i < n; i++) {
    char name[32], id[32], genre[16];
    snprintf(name, sizeof name, "Title %d", i);
    snprintf(id, sizeof id, "tt%07d", i);
    snprintf(genre, sizeof genre, "Genre %d", rand() % 8);
    home[i] = (MixItem){ mix_key(name, "movie", id), mix_id(id), mix_genre(genre),
                         i < cw ? 0 : i < cw + saved ? 1 : 2 + (i - cw - saved) / 20, 1, i };
  }
  return n;
}

static void session(int n, int len, int *shown, int *lastAt, int *clock, int *shortest) {
  int i;
  memcpy(v, home, (size_t)n * sizeof *v);
  mix_order(v, n, memory, nMemory);
  for (i = 0; i < len && i < n; i++) {
    int r = v[i].ref;
    if (lastAt[r] >= 0 && *clock - lastAt[r] - 1 < *shortest) *shortest = *clock - lastAt[r] - 1;
    lastAt[r] = (*clock)++;
    shown[r]++;
    nMemory = mix_seen(memory, nMemory, MAX, v[i].key);
  }
}

// Sessions of `len` pictures until every title was shown about `times` times.
static void weeks(const char *what, int cw, int saved, int rows, int len, int times) {
  static int shown[MAX], lastAt[MAX];
  int n = pool(cw, saved, rows), clock = 0, shortest = MAX * 10, i, least = 1 << 30, most = 0, first = -1;
  memset(shown, 0, sizeof shown);
  for (i = 0; i < n; i++) lastAt[i] = -1;
  nMemory = 0;
  while (clock < n * times) {
    session(n, len, shown, lastAt, &clock, &shortest);
    if (first < 0) {
      for (i = 0; i < n && shown[i]; i++) ;
      if (i == n) first = clock;
    }
  }
  for (i = 0; i < n; i++) { if (shown[i] < least) least = shown[i]; if (shown[i] > most) most = shown[i]; }
  printf("%-34s %4d titles, %2d a time: all seen after %d, never back before %d others, shown %d to %d times\n",
         what, n, len, first, shortest, least, most);
  CHECK(first >= n && first < n + len, "%s: a title came back before all had been shown", what);
  CHECK(shortest >= n * 2 / 3 - 14, "%s: a title came back after only %d others", what, shortest);
  CHECK(most - least <= times / 2 + 1, "%s: shown from %d to %d times", what, least, most);
}

static int alike(int n) {
  int i, k = 0;
  for (i = 1; i < n; i++) k += v[i].group == v[i - 1].group;
  return k;
}

int main(void) {
  int seed;
  for (seed = 1; seed <= 5; seed++) {
    srand((unsigned)seed);
    weeks("an evening left alone", 12, 50, 12, 160, 6);
    weeks("five minutes at a time", 12, 50, 12, 15, 6);
    weeks("a key after every picture", 12, 50, 12, 1, 6);
    weeks("a big library", 20, 800, 16, 40, 4);
    weeks("Continue Watching alone", 12, 0, 0, 5, 20);
    weeks("three titles", 3, 0, 0, 2, 20);
  }

  // New titles on Home go first, once.
  { int n = pool(12, 50, 12), i, k = 0, old = n - 20;
    nMemory = 0;
    for (i = 0; i < old; i++) nMemory = mix_seen(memory, nMemory, MAX, home[i].key);
    memcpy(v, home, (size_t)n * sizeof *v);
    mix_order(v, n, memory, nMemory);
    for (i = 0; i < 20; i++) k += v[i].ref >= old;
    CHECK(k == 20, "only %d of 20 new titles went first", k); }

  // Neighbors: with thirteen places to choose from, hardly ever two of the same.
  { int n = pool(12, 50, 12), i;
    nMemory = 0;
    memcpy(v, home, (size_t)n * sizeof *v);
    mix_order(v, n, memory, 0);
    printf("same place twice in a row: %d of %d\n", alike(n), n - 1);
    CHECK(alike(n) <= n / 25, "%d neighbors from the same place", alike(n));
    // and the person's own are all along the way, not in one block
    { int q, own[4] = {0};
      for (i = 0; i < n; i++) own[i * 4 / n] += v[i].group < 2;
      for (q = 0; q < 4; q++) CHECK(own[q] >= 5, "quarter %d has only %d of their own", q + 1, own[q]); }
    // nothing lost and nothing twice
    { static int has[MAX];
      for (i = 0; i < n; i++) has[v[i].ref]++;
      for (i = 0; i < n; i++) CHECK(has[i] == 1, "title %d is %d times in the order", i, has[i]); } }

  // One title from several places
  { MixItem a = { mix_key("The Bear", "series", "tt1:2:5"), mix_id("tt1:2:5"), 0, 0, 1, 0 };
    MixItem b = { mix_key("The Bear", "series", "tt1"), mix_id("tt1"), 0, 1, 1, 1 };
    MixItem c = { mix_key("the bear", "series", "tmdb:9"), mix_id("tmdb:9"), 0, 2, 0, 2 };
    MixItem d = { mix_key("O Urso", "series", "tmdb:9:1:1"), mix_id("tmdb:9:1:1"), 0, 2, 0, 3 };
    MixItem e = { mix_key("The Bear", "movie", "tt2"), mix_id("tt2"), 0, 2, 1, 4 };
    MixItem f = { mix_key("The Bear", "movie", "tt3"), mix_id("tt3"), 0, 2, 1, 5 };
    int n = mix_add(v, 0, MAX, a);
    CHECK(mix_add(v, n, MAX, b) == 1, "an episode and its show are two titles");
    CHECK(mix_add(v, n, MAX, c) == 1, "the same show by another id is two titles");
    CHECK(mix_id("tmdb:9:1:1") == mix_id("tmdb:9") && mix_id("tmdb:9") != mix_id("tmdb:8"), "ids of TMDB");
    n = mix_add(v, n, MAX, e);
    CHECK(n == 2, "a film and a show of one name are one title");
    CHECK(mix_add(v, n, MAX, f) == 3, "a film and its remake are one title");
    CHECK(mix_add(v, 1, 1, d) == 1, "past the end"); }

  // A full memory forgets the oldest
  { uint64_t few[3] = {0};
    int n = 0;
    n = mix_seen(few, n, 3, 1); n = mix_seen(few, n, 3, 2); n = mix_seen(few, n, 3, 3);
    n = mix_seen(few, n, 3, 2);
    CHECK(n == 3 && few[0] == 1 && few[1] == 3 && few[2] == 2, "shown again goes to the end");
    n = mix_seen(few, n, 3, 4);
    CHECK(n == 3 && few[0] == 3 && few[1] == 2 && few[2] == 4, "the oldest is forgotten"); }

  printf(failures ? "%d failures\n" : "ok\n", failures);
  return failures != 0;
}
