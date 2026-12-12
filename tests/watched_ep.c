// THE WATCHED-EPISODES MAP. No network: feeds the reader the body that
// Trakt returns, transcribed from the /sync/watched/shows contract.
//
// What this test protects, and what the screen will depend on: the difference
// between 0 ("known not to have been watched") and -1 ("not known"). Confusing
// the two makes the episode list claim "not watched" for a series it never
// queried — the same family of defect as the hero showing the previous title's art.
#include "watched_ep.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

// /shows/<id>/progress/watched, with `completed` explicit per episode.
static const char *PROG =
"{\"aired\":15,\"completed\":4,\"seasons\":["
 "{\"number\":1,\"aired\":10,\"completed\":3,\"episodes\":["
   "{\"number\":1,\"completed\":true,\"last_watched_at\":\"2026-01-01T00:00:00.000Z\"},"
   "{\"number\":2,\"completed\":true},"
   "{\"number\":3,\"completed\":false},"
   "{\"number\":4,\"completed\":true}]},"
 "{\"number\":2,\"aired\":5,\"completed\":1,\"episodes\":["
   "{\"number\":1,\"completed\":true},"
   "{\"number\":2,\"completed\":false}]}]}";

int main(void) {
  int n;

  // Before any read NOTHING is known, and that is not "not watched".
  assert(watched_ep_state("tt14688458", 1, 1) == -1);
  assert(!watched_ep_known("tt14688458"));
  puts("ok  no data, the state is -1 and not 0");

  n = watched_ep_read_progress("tt14688458", PROG);
  assert(n == 6);
  assert(watched_ep_n() == 6);
  puts("ok  the series progress goes in whole");

  // HERE 0 IS AN ASSERTION, not an absence: the response enumerates the whole
  // series and says yes or no per episode. That is what lets the screen write
  // "not watched" without lying.
  assert(watched_ep_state("tt14688458", 1, 3) == 0);
  assert(watched_ep_state("tt14688458", 2, 2) == 0);
  puts("ok  completed:false becomes 0, and not -1");


  assert(watched_ep_state("tt14688458", 1, 2) == 1);
  assert(watched_ep_state("tt14688458", 2, 1) == 1);
  puts("ok  temporadas e episodios casam");

  // A SERIES NEVER QUERIED stays -1. 0 only exists where the response asserted it.
  assert(watched_ep_state("tt14688458", 9, 9) == -1);
  assert(watched_ep_state("tt99999999", 1, 1) == -1);
  puts("ok  series not queried stays -1");

  // THE COMPOSITE KEY MATCHES THE SIMPLE ONE. "tt123:2:8" is the format
  // CatItem.imdb carries on a "Continue watching" item, and the caller doesn't
  // always know which of the two it holds.
  assert(watched_ep_state("tt14688458:2:1", 2, 1) == 1);
  assert(watched_ep_known("tt14688458:9:9"));
  puts("ok  composite id and simple id are the same key");

  assert(watched_ep_count("tt14688458") == 4);
  assert(watched_ep_count("tt99999999") == 0);
  puts("ok  a contagem por titulo conta so os vistos");

  // MARK AND UNMARK on the TV: immediate local effect, without waiting for the network.
  watched_ep_set("tt14688458", 1, 1, 0);
  assert(watched_ep_state("tt14688458", 1, 1) == 0);
  assert(watched_ep_count("tt14688458") == 3);
  watched_ep_set("tt14688458", 1, 1, 1);
  assert(watched_ep_count("tt14688458") == 4);
  // Marking again doesn't duplicate the row.
  assert(watched_ep_n() == 6);
  puts("ok  marking and unmarking without duplicating");

  // A new episode goes in; season 0 (specials) is valid, episode 0 is not.
  watched_ep_set("tt14688458", 0, 1, 1);
  assert(watched_ep_state("tt14688458", 0, 1) == 1);
  watched_ep_set("tt14688458", 1, 0, 1);
  assert(watched_ep_n() == 7);
  puts("ok  season 0 counts, episode 0 doesn't");

  watched_ep_forget();
  assert(watched_ep_n() == 0 && watched_ep_state("tt14688458", 1, 1) == -1);
  puts("ok  logout esvazia o mapa");

  assert(watched_ep_read_progress("tt1", "{\"sem\":\"temporadas\"}") == -1);
  assert(watched_ep_read_progress("tt1", NULL) == -1);
  assert(watched_ep_read_progress(NULL, PROG) == -1);
  puts("ok  invalid body returns -1 without writing anything");

  // --- THE SCREEN'S THREE GESTURES, which are the same batch in different sizes ---
  watched_ep_forget();
  watched_ep_read_progress("tt14688458", PROG);
  { WatchedPair batch[32];
    int k;

    // UP TO HERE. The order is (season, number) IN THAT ORDER: stopping at S2E1
    // takes the whole of season 1 plus the first of season 2 — and not "every
    // episode with number <= 1", which would catch S1E1 and leave S1E4 behind.
    k = watched_ep_until_here("tt14688458", 2, 1, batch, 32);
    assert(k == 5);
    { int i, foundT1E4 = 0, foundT2E2 = 0;
      for (i = 0; i < k; i++) {
        if (batch[i].season == 1 && batch[i].episode2 == 4) foundT1E4 = 1;
        if (batch[i].season == 2 && batch[i].episode2 == 2) foundT2E2 = 1;
      }
      assert(foundT1E4);    // temporada anterior inteira entra
      assert(!foundT2E2); } // what comes after in the same season, no
    puts("ok  \"up to here\" respects (season, number) and not just the number");

    // TEMPORADA INTEIRA.
    k = watched_ep_season("tt14688458", 1, batch, 32);
    assert(k == 4);
    k = watched_ep_season("tt14688458", 2, batch, 32);
    assert(k == 2);
    k = watched_ep_season("tt14688458", 9, batch, 32);
    assert(k == 0);
    puts("ok  a temporada inteira, e temporada inexistente devolve zero");

    // THE BATCH ONLY COUNTS WHO CHANGED. Marking what was already watched returns
    // 0, and that is what stops the screen from sending a POST to Trakt for nothing.
    k = watched_ep_season("tt14688458", 1, batch, 32);
    assert(watched_ep_mark_batch("tt14688458", batch, k, 1) == 1);  // only S1E3
    assert(watched_ep_mark_batch("tt14688458", batch, k, 1) == 0);
    assert(watched_ep_count("tt14688458") == 5);
    assert(watched_ep_mark_batch("tt14688458", batch, k, 0) == 4);
    assert(watched_ep_count("tt14688458") == 1);
    puts("ok  o lote conta so quem mudou de estado");

    // Ceiling respected, without writing outside.
    k = watched_ep_until_here("tt14688458", 2, 2, batch, 3);
    assert(k == 3);
    puts("ok  o teto do vetor e respeitado");

    // COUNT MODE. The screen needs the number to write "Up to here (7
    // episodes)" BEFORE deciding to act, and the first version passed max=0
    // with a real vector — the loop stopped at `k < max` and the label said
    // zero on every row.
    assert(watched_ep_until_here("tt14688458", 2, 2, NULL, 0) == 6);
    assert(watched_ep_season("tt14688458", 1, NULL, 0) == 4);
    assert(watched_ep_season("tt14688458", 9, NULL, 0) == 0);
    puts("ok  null output counts without truncating at max");
  }

  puts("vistoep: tudo ok");
  return 0;
}
