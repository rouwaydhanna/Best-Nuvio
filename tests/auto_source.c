// ISSUE #130: HOW MANY URLS THE AUTOMATIC CHOICE TOUCHES BEFORE PLAYING THE VIDEO.
//
// The reporter saw 6 files of the same series in TorBox's panel after ONE
// playback. Each "touch" here is what costs a file on the debrid account: the
// GET with Range on the AIOStreams link or debrid.c's createtorrent. The test
// has no network — it counts the verify() calls streams.c would make.
//
//   bash tests/auto_source.sh
#include "auto_source.h"
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAILED %s:%d: ", __FILE__, __LINE__); \
  printf(__VA_ARGS__); printf("\n"); } } while (0)

#define N 12
typedef struct {
  int good[N];            // 1 = a verificacao aprova
  int played[N];          // how many times this source's URL was touched
  unsigned char excl[N]; // the exclusion from the list (stream_auto_delete)
  int total;             // toques somados
} Scene;

static int verify(int i, void *u) {
  Scene *c = u;
  c->played[i]++;
  c->total++;
  return c->good[i];
}
static void failed(int i, void *u) { ((Scene *)u)->excl[i] = 1; }

static void scene(Scene *c, int good) {
  int i;
  memset(c, 0, sizeof *c);
  for (i = 0; i < N; i++) c->good[i] = good;
}

// One pick, like stream_first_good: queue + serial check.
static int choose(Scene *c, int mode, int requested, int preferred,
                    const long *points, const unsigned char *above, int *played) {
  int queue[16], nf;
  nf = auto_source_queue(mode, N, preferred, points, above, c->excl,
                      auto_source_attempts(mode, requested), queue);
  return auto_source_first(queue, nf, verify, failed, c, played);
}

// THE WHOLE PLAYBACK, as app.c conducts it: picks, hands to the player, and if
// the player fails (or, in "Primeira da lista", if the check fails) tries the
// next while it fits in 1 + repor. `playsNoPlayer[i]` = 1 if the player opens
// that source. Returns the index that played or -1.
static int play(Scene *c, int mode, int refill, const int *playsNoPlayer,
                      const long *points) {
  int attempts = 0, max = 1 + refill;
  for (;;) {
    int e = choose(c, mode, 8, -1, points, NULL, NULL);
    if (e < 0) {
      // app.c: only "Primeira da lista" resends after an empty check.
      if (mode == AUTO_SOURCE_FIRST && ++attempts < max) continue;
      return -1;
    }
    attempts++;
    if (playsNoPlayer[e]) return e;
    c->excl[e] = 1;                       // tryNextSourceVOD
    if (attempts >= max) return -1;
  }
}

int main(void) {
  Scene c;
  int e, played, i;
  long pts[N];
  unsigned char above[N];
  int player[N];

  for (i = 0; i < N; i++) pts[i] = 1000 + i;   // the BEST is the last

  // 1) The report's case: everything cached, everything works. "Primeira da lista"
  //    touches ONE URL — index 0's, in the addon's order.
  scene(&c, 1);
  e = choose(&c, AUTO_SOURCE_FIRST, 8, -1, pts, NULL, &played);
  CHECK(e == 0, "first in list picked %d", e);
  CHECK(played == 1 && c.total == 1, "first in list played %d URLs", c.total);

  // 2) "Melhor fonte" with everything working: also ONE URL, the highest-scoring
  //    one. The parallel batch from before touched at least 4 here (4 threads
  //    leaving together).
  scene(&c, 1);
  e = choose(&c, AUTO_SOURCE_BEST, 8, -1, pts, NULL, &played);
  CHECK(e == N - 1, "best source picked %d", e);
  CHECK(c.total == 1, "best source played %d URLs with the first one working", c.total);

  // 3) The preferred one (fontepref) goes in front in both modes, and remains ONE
  //    candidate in "Primeira da lista" mode.
  scene(&c, 1);
  e = choose(&c, AUTO_SOURCE_FIRST, 8, 5, pts, NULL, &played);
  CHECK(e == 5 && c.total == 1, "preferida: escolheu %d, tocou %d", e, c.total);

  // 4) "Primeira da lista" never checks a second one, even when the first doesn't
  //    work: whoever decides whether to try another is app.c's budget.
  scene(&c, 1); c.good[0] = 0;
  e = choose(&c, AUTO_SOURCE_FIRST, 8, -1, pts, NULL, &played);
  CHECK(e == -1 && c.total == 1, "first that fails: picked %d, played %d", e, c.total);
  CHECK(c.excl[0] == 1, "the one that failed didn't leave the queue");
  //    ...and the next call goes to 1, without touching 0 again.
  e = choose(&c, AUTO_SOURCE_FIRST, 8, -1, pts, NULL, &played);
  CHECK(e == 1 && c.played[0] == 1 && c.total == 2, "reenvio: %d, 0 tocada %dx", e, c.played[0]);

  // 5) Quality ceiling: the one over the ceiling goes to the end, without leaving.
  scene(&c, 1);
  memset(above, 0, sizeof above); above[0] = above[1] = 1;
  e = choose(&c, AUTO_SOURCE_FIRST, 8, -1, pts, above, &played);
  CHECK(e == 2 && c.total == 1, "teto: escolheu %d", e);
  memset(above, 1, sizeof above);
  scene(&c, 1);
  e = choose(&c, AUTO_SOURCE_FIRST, 8, -1, pts, above, &played);
  CHECK(e == 0, "tudo acima do teto: escolheu %d (tem de tocar mesmo assim)", e);

  // 6) "Melhor fonte" with the two best failing: in series, stops at the third —
  //    3 URLs, never the fourth.
  scene(&c, 1); c.good[N - 1] = c.good[N - 2] = 0;
  e = choose(&c, AUTO_SOURCE_BEST, 8, -1, pts, NULL, &played);
  CHECK(e == N - 3 && c.total == 3, "best with 2 failures: %d, played %d", e, c.total);
  CHECK(c.played[N - 4] == 0, "played a candidate after the one that worked");

  // 7) The `tentativas` limit holds: nothing works, 8 requested, 8 touched.
  scene(&c, 0);
  e = choose(&c, AUTO_SOURCE_BEST, 8, -1, pts, NULL, &played);
  CHECK(e == -1 && c.total == 8, "nothing works: played %d", c.total);

  // 8) THE WHOLE PLAYBACK in "Primeira da lista" with the default (repor = 2):
  //    0 fails the check, 1 hangs in the player, 2 plays.
  //    3 URLs, each ONE time.
  scene(&c, 1); c.good[0] = 0;
  for (i = 0; i < N; i++) player[i] = 1;
  player[1] = 0;
  e = play(&c, AUTO_SOURCE_FIRST, 2, player, pts);
  CHECK(e == 2 && c.total == 3, "fluxo repor=2: tocou %d, total %d", e, c.total);
  for (i = 0; i < N; i++) CHECK(c.played[i] <= 1, "URL %d tocada %dx", i, c.played[i]);

  // 9) "Outra fonte se falhar" turned off: one URL and done.
  scene(&c, 1);
  for (i = 0; i < N; i++) player[i] = 0;
  e = play(&c, AUTO_SOURCE_FIRST, 0, player, pts);
  CHECK(e == -1 && c.total == 1, "repor=0: tocou %d URLs", c.total);

  // 10) Bounded worst case: nothing plays in the player, repor = 3 -> 4 URLs.
  scene(&c, 1);
  e = play(&c, AUTO_SOURCE_FIRST, 3, player, pts);
  CHECK(e == -1 && c.total == 4, "repor=3, nothing plays: %d URLs", c.total);

  // 11) "Melhor fonte" in the whole flow with everything working: ONE URL.
  scene(&c, 1);
  for (i = 0; i < N; i++) player[i] = 1;
  e = play(&c, AUTO_SOURCE_BEST, 2, player, pts);
  CHECK(e == N - 1 && c.total == 1, "melhor, fluxo: %d URLs", c.total);

  CHECK(auto_source_attempts(AUTO_SOURCE_FIRST, 8) == 1, "first asks for more than 1");
  CHECK(auto_source_attempts(AUTO_SOURCE_BEST, 8) == 8, "melhor mudou de 8");


  // WELL-SEEDED GUARD (Roro 12/12): MP4 with 4 seeders vs same-quality MKV
  // with 300. The MP4 bonus (5000) no longer wins; the MKV leads the group.
  { int g[4] = { 1, 1, 1, 0 };
    int sd[4] = { 300, 4, 180, 50 };
    long p4[4] = { 1080, 6080, 1080, 22160 };       // [3] = 4K, its own group
    auto_source_seeds(4, g, sd, p4);
    CHECK(p4[1] < p4[0] && p4[1] < p4[2], "4-seeder MP4 still above: %ld", p4[1]);
    CHECK(p4[0] == 1080 && p4[2] == 1080 && p4[3] == 22160, "well-seeded ones moved");
    CHECK(p4[1] > 0, "fell out of its band: %ld", p4[1]); }
  // Close enough keeps the preference: MP4 with 160 vs MKV with 300.
  { int g[2] = { 1, 1 }, sd[2] = { 300, 160 };
    long p2[2] = { 1080, 6080 };
    auto_source_seeds(2, g, sd, p2);
    CHECK(p2[1] == 6080, "160 of 300 was lowered"); }
  // Plenty (>= 100) and a quarter of the top keeps it; below a quarter does not.
  { int g[3] = { 2, 2, 2 }, sd[3] = { 1000, 260, 120 };
    long p3[3] = { 1080, 6080, 7080 };
    auto_source_seeds(3, g, sd, p3);
    CHECK(p3[1] == 6080, "260 of 1000 was lowered");
    CHECK(p3[2] == 1079, "120 of 1000 not lowered below the floor: %ld", p3[2]); }
  // No seeder count (http source): never compared, never moved.
  { int g[2] = { -1, 1 }, sd[2] = { 0, 500 };
    long p2[2] = { 6080, 1080 };
    auto_source_seeds(2, g, sd, p2);
    CHECK(p2[0] == 6080, "source without seeders moved"); }
  if (failures) { printf("auto_source: %d failure(s)\n", failures); return 1; }
  printf("fonteauto: tudo ok\n");
  return 0;
}
