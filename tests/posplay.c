// THE NEXT EPISODE CARD, from the OK until the request reaches the router.
//
// Issue #14: "the next episode notice appears, I press OK, and the next one
// doesn't start". The report came with a video, and in the video the card
// DOESN'T EVEN GO AWAY — it stays on screen after the OK. This test covers the
// whole path that app.c consumes: posplay_event -> posplay_asked_episode.
#include "posplay.h"
#include "catalog.h"
#include "player.h"
#include "sleep.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int keycode(int k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  return posplay_event(&e);
}

// STABLE DURATION (#115): the panel only decides after the duration has stood
// still for a few seconds. The cases below fake that time with ten 1 s frames
// at the start of the title, where nothing can come up.
static void warm(double dur) {
  int i;
  for (i = 0; i < 10; i++) posplay_update(1.0f, 500, 0.0, dur, 0, 0);
}

// Leaves the panel up with the series at T5E3, whose next is T5E4.
static void openPanel(void) {
  posplay_close();
  warm(3600.0);
  posplay_update(0.016f, 1000, 3000.0, 3600.0, 0, 1);
  assert(posplay_visible());
}

int main(void) {
  CatItem c = { 0 };
  CatEp eps[10] = { 0 };
  int i, t = 0, e = 0;

  snprintf(c.kind, sizeof c.kind, "series");
  snprintf(c.title_text, sizeof c.title_text, "Game of Thrones");
  snprintf(c.imdb, sizeof c.imdb, "tt0944947");
  c.season = 5; c.episode2 = 3;      // what is playing
  cat_set(&c, 1);
  for (i = 0; i < 10; i++) {
    eps[i].season = 5; eps[i].episode2 = i + 1;
    snprintf(eps[i].name_str, sizeof eps[i].name_str, "Episodio %d", i + 1);
  }
  cat_set_episodes(0, eps, 10);
  assert(cat_n_episodes(0) == 10);

  // 1. OK ARMS THE REQUEST. It is issue #14: posplay_event stored pedT/pedE and
  //    then called posplay_close, which zeroed both.
  openPanel();
  assert(keycode(SDLK_RETURN) == 1);
  assert(!posplay_visible());
  assert(posplay_asked_episode(&t, &e));
  assert(t == 5 && e == 4);
  assert(!posplay_asked_episode(&t, &e));   // consumed only once
  puts("ok  OK arma o proximo episodio");

  // 2. AND THE CARD DOES NOT COME BACK. Without marking it dismissed, the
  //    condition to appear stays true and the panel reopens on the next frame
  //    — which is exactly what the report's video shows.
  posplay_update(0.016f, 1016, 3016.0, 3600.0, 0, 1);
  assert(!posplay_visible());
  puts("ok  the card doesn't reopen after the OK");

  // 3. BACK stays on the episode: dismisses without requesting anything.
  posplay_close();
  openPanel();
  assert(keycode(SDLK_AC_BACK) == 1);
  assert(!posplay_visible() && !posplay_asked_episode(&t, &e));
  posplay_update(0.016f, 1016, 3016.0, 3600.0, 0, 1);
  assert(!posplay_visible());
  puts("ok  Back dismisses without asking for an episode");

  // 4. DOWN gives the controls back (2) and also requests nothing.
  posplay_close();
  openPanel();
  assert(keycode(SDLK_DOWN) == 2);
  assert(!posplay_visible() && !posplay_asked_episode(&t, &e));
  puts("ok  Down gives back the player without asking for an episode");

  // 5. FINAL COUNTDOWN. The "A seguir em %d s" header, the 5 s constant and the
  //    block that consumes `closeEm` had existed from the start; what was
  //    missing was the line that arms the clock, so the panel stayed on "A
  //    seguir" forever and nothing played by itself. In the report's video
  //    that is what you see.
  posplay_close();
  warm(3600.0);
  posplay_update(0.016f, 1000, 3597.0, 3600.0, 0, 1);   // faltam 3 s
  assert(posplay_visible());
  posplay_update(0.016f, 1000 + 3100, 3600.0, 3600.0, 0, 1);
  assert(!posplay_visible());
  assert(posplay_asked_episode(&t, &e) && t == 5 && e == 4);
  puts("ok  a contagem final toca o proximo sozinha");

  // 5b. STILL WATCHING? (sleep.c). The countdown above was the first episode
  //     started with no key pressed; two more and the fourth countdown asks
  //     instead of playing. OK still plays it; a key press resets the count.
  for (i = 0; i < SLEEP_AUTO_MAX - 1; i++) {
    posplay_close();
    warm(3600.0);
    posplay_update(0.016f, 1000, 3597.0, 3600.0, 0, 1);
    posplay_update(0.016f, 1000 + 3100, 3600.0, 3600.0, 0, 1);
    assert(posplay_asked_episode(&t, &e));
  }
  posplay_close();
  warm(3600.0);
  posplay_update(0.016f, 1000, 3597.0, 3600.0, 0, 1);
  posplay_update(0.016f, 1000 + 3100, 3600.0, 3600.0, 0, 1);
  posplay_update(0.016f, 1000 + 9000, 3600.0, 3600.0, 0, 1);
  assert(posplay_visible() && !posplay_asked_episode(&t, &e));
  sleep_key();
  assert(keycode(SDLK_RETURN) == 1);
  assert(posplay_asked_episode(&t, &e) && t == 5 && e == 4);
  puts("ok  after 3 episodes without a key asks if still watching");

  // 5c. SLEEP TIMER "End of episode": the countdown ends and nothing plays.
  posplay_close();
  { Uint32 z = 0; while (!sleep_end_episode()) sleep_cycle(z); }
  warm(3600.0);
  posplay_update(0.016f, 1000, 3597.0, 3600.0, 0, 1);
  posplay_update(0.016f, 1000 + 3100, 3600.0, 3600.0, 0, 1);
  assert(!posplay_visible() && !posplay_asked_episode(&t, &e));
  assert(!sleep_on());
  puts("ok  sleep timer at the end of the episode doesn't play the next");

  // 6. OUTSIDE THE WINDOW arms no countdown.
  posplay_close();
  posplay_update(0.016f, 1000, 1800.0, 3600.0, 0, 0);
  assert(!posplay_visible());
  posplay_update(0.016f, 1000 + 9000, 1809.0, 3600.0, 0, 0);
  assert(!posplay_asked_episode(&t, &e));
  puts("ok  outside the window nothing is armed");

  // 7. LAST EPISODE: there is no next, the panel does not come up.
  posplay_close();
  { CatItem u = *cat_item(0);
    u.season = 5; u.episode2 = 10;
    cat_set(&u, 1);
    cat_set_episodes(0, eps, 10); }
  warm(3600.0);
  posplay_update(0.016f, 1000, 3597.0, 3600.0, 0, 1);
  assert(!posplay_visible());
  posplay_update(0.016f, 1000 + 9000, 3600.0, 3600.0, 0, 1);
  assert(!posplay_asked_episode(&t, &e));
  puts("ok  last episode doesn't offer a next one");

  // 8. THE PLAYER DECIDES, not the catalog item. Seen only on the TV:
  //    playing T2E8 with the item still pointing at T2E6 (which is how the
  //    series came in, via "Continuar assistindo"), the panel offered T2E7.
  posplay_close();
  { CatItem u = *cat_item(0);
    u.season = 5; u.episode2 = 2;      // the item was left behind
    cat_set(&u, 1);
    cat_set_episodes(0, eps, 10); }
  player_open(0, NULL);
  player_set_episode(5, 8);          // the player is at T5E8
  warm(3600.0);
  posplay_update(0.016f, 1000, 3000.0, 3600.0, 0, 1);
  assert(posplay_visible());
  assert(keycode(SDLK_RETURN) == 1);
  assert(posplay_asked_episode(&t, &e));
  assert(t == 5 && e == 9);               // and not 3, the "next" of E2
  puts("ok  the next comes from the episode the player is playing");

  // 9. A REAL CREDITS MARKER (janela 2) starts the countdown at once, like
  //    Max/Netflix: 10 s, not the final seconds of the file.
  posplay_close();
  warm(3600.0);
  posplay_update(0.016f, 1000, 3400.0, 3600.0, 0, 2);   // 200 s left
  assert(posplay_visible());
  posplay_update(0.016f, 1000 + 9000, 3409.0, 3600.0, 0, 2);
  assert(posplay_visible() && !posplay_asked_episode(&t, &e));
  posplay_update(0.016f, 1000 + 10100, 3410.0, 3600.0, 0, 2);
  assert(!posplay_visible());
  assert(posplay_asked_episode(&t, &e) && t == 5 && e == 9);
  puts("ok  credits marker: 10 s countdown starts right away");

  // 10. WATCH CREDITS: RIGHT moves to it and stops the countdown; OK on it
  //     dismisses without asking for an episode.
  posplay_close();
  warm(3600.0);
  posplay_update(0.016f, 1000, 3400.0, 3600.0, 0, 2);
  assert(keycode(SDLK_RIGHT) == 1);
  posplay_update(0.016f, 1000 + 20000, 3420.0, 3600.0, 0, 2);
  assert(posplay_visible() && !posplay_asked_episode(&t, &e));
  assert(keycode(SDLK_LEFT) == 1);           // back on Next episode: still stopped
  posplay_update(0.016f, 1000 + 40000, 3440.0, 3600.0, 0, 2);
  assert(posplay_visible() && !posplay_asked_episode(&t, &e));
  assert(keycode(SDLK_RIGHT) == 1);
  assert(keycode(SDLK_RETURN) == 1);
  assert(!posplay_visible() && !posplay_asked_episode(&t, &e));
  posplay_update(0.016f, 1000 + 41000, 3441.0, 3600.0, 0, 2);
  assert(!posplay_visible());
  puts("ok  Watch credits stops the countdown and dismisses");

  // A PROVISIONAL DURATION (#115): in its first instant the pipeline may report 60 s, and
  // everything would be the end. A duration that just changed decides nothing.
  posplay_close();
  warm(3600.0);
  posplay_update(0.5f, 1000, 16.0, 60.0, 0, 1);
  assert(!posplay_visible());
  posplay_close();
  puts("ok  #115: a duration that just changed opens no panel");

  // WHEN THE CARD COMES UP. Issue #34: "the play next option kicks in before the show has
  // got to the credits"; and Roro, 2026-12-27: "the episode still has time left".
  { struct { const char *name_str; double pos, dur, cred, end; int before, expected; } cs[] = {
      // 22.5 min with credits 60 s from the end.
      { "marked, a second before the credits",  1289.0, 1350.0, 1290.0,    0.0,  0, 0 },
      { "marked, the credits begin",            1290.0, 1350.0, 1290.0,    0.0,  0, 2 },
      { "marked up to the end of the file",     1300.0, 1350.0, 1290.0, 1345.0,  0, 2 },
      // Nobody marked them: the last 30 s, and no longer the last two minutes.
      { "no mark, 110 s left",                  1240.0, 1350.0,    0.0,    0.0,  0, 0 },
      { "no mark, 31 s left",                   1319.0, 1350.0,    0.0,    0.0,  0, 0 },
      { "no mark, 30 s left",                   1320.0, 1350.0,    0.0,    0.0,  0, 1 },
      // A mark in the middle of the episode is wrong, and must not silence the card.
      { "refused mark, middle of the episode",  2000.0, 3000.0, 1000.0,    0.0,  0, 0 },
      { "refused mark, end of the episode",     2970.0, 3000.0, 1000.0,    0.0,  0, 1 },
      // One more scene after the credits.
      { "scene after the credits, during them", 1300.0, 1350.0, 1250.0, 1310.0,  0, 0 },
      { "scene after the credits, its end",     1325.0, 1350.0, 1250.0, 1310.0,  0, 1 },
      // A time chosen in Settings rules alone.
      { "10 s asked for, credits rolling",      1300.0, 1350.0, 1290.0,    0.0, 10, 0 },
      { "10 s asked for, 10 s left",            1340.0, 1350.0, 1290.0,    0.0, 10, 1 },
      { "1 min asked for, before the credits",  1290.0, 1350.0, 1320.0,    0.0, 60, 1 },
      { "no duration",                             0.0,    0.0,    0.0,    0.0,  0, 0 },
    };
    for (size_t k3 = 0; k3 < sizeof cs / sizeof *cs; k3++) {
      int r = player_rule_card(cs[k3].pos, cs[k3].dur, cs[k3].cred, cs[k3].end, cs[k3].before);
      if (r != cs[k3].expected) {
        fprintf(stderr, "FAILED: %s -> %d, expected %d\n",
                cs[k3].name_str, r, cs[k3].expected);
        assert(0);
      }
      // Whoever takes the next episode from the card has watched this one (#100).
      if (r) assert(player_rule_finished(cs[k3].pos, cs[k3].dur, cs[k3].cred));
    } }
  puts("ok  the card waits for the credits, or for the time asked for");

  puts("posplay: all ok");
  /* Intro/guest lookups are still running on detached threads; a normal exit
     tears down OpenSSL under them and crashes now and then. Leave at once. */
  fflush(stdout);
  _exit(0);
}
