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
#include <fcntl.h>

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
static void warm(double dur, int ehSeries) {
  int i;
  for (i = 0; i < 10; i++) posplay_update(1.0f, 500, 0.0, dur, ehSeries, 0, 0);
}

// THE MOVIE DECISION, by the log line (see the long note in main: without
// related titles, posplay_visible() would say "no" in any case). Runs one
// frame with the output diverted and says whether "[posplay] related at "
// came out.
static int frameMovieDecide(float dt, double pos, double dur) {
  char line[256];
  FILE *f;
  int decided = 0, saved, fpath;
  fflush(stdout);
  saved = dup(fileno(stdout));
  fpath = open("/tmp/nuvio-posplay-log.txt", O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (fpath >= 0) {
    dup2(fpath, fileno(stdout));
    close(fpath);
    posplay_update(dt, 1000, pos, dur, 0, 0, 0);
    fflush(stdout);
    dup2(saved, fileno(stdout));
  }
  close(saved);
  f = fopen("/tmp/nuvio-posplay-log.txt", "r");
  if (f) {
    while (fgets(line, sizeof line, f))
      if (strstr(line, "[posplay] related at ")) decided = 1;
    fclose(f);
  }
  remove("/tmp/nuvio-posplay-log.txt");
  return decided;
}

// Leaves the panel up with the series at T5E3, whose next is T5E4.
static void openPanel(void) {
  posplay_close();
  warm(3600.0, 1);
  posplay_update(0.016f, 1000, 3000.0, 3600.0, 1, 0, 1);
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
  posplay_update(0.016f, 1016, 3016.0, 3600.0, 1, 0, 1);
  assert(!posplay_visible());
  puts("ok  the card doesn't reopen after the OK");

  // 3. BACK stays on the episode: dismisses without requesting anything.
  posplay_close();
  openPanel();
  assert(keycode(SDLK_AC_BACK) == 1);
  assert(!posplay_visible() && !posplay_asked_episode(&t, &e));
  posplay_update(0.016f, 1016, 3016.0, 3600.0, 1, 0, 1);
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
  warm(3600.0, 1);
  posplay_update(0.016f, 1000, 3597.0, 3600.0, 1, 0, 1);   // faltam 3 s
  assert(posplay_visible());
  posplay_update(0.016f, 1000 + 3100, 3600.0, 3600.0, 1, 0, 1);
  assert(!posplay_visible());
  assert(posplay_asked_episode(&t, &e) && t == 5 && e == 4);
  puts("ok  a contagem final toca o proximo sozinha");

  // 5b. STILL WATCHING? (sleep.c). The countdown above was the first episode
  //     started with no key pressed; two more and the fourth countdown asks
  //     instead of playing. OK still plays it; a key press resets the count.
  for (i = 0; i < SLEEP_AUTO_MAX - 1; i++) {
    posplay_close();
    warm(3600.0, 1);
    posplay_update(0.016f, 1000, 3597.0, 3600.0, 1, 0, 1);
    posplay_update(0.016f, 1000 + 3100, 3600.0, 3600.0, 1, 0, 1);
    assert(posplay_asked_episode(&t, &e));
  }
  posplay_close();
  warm(3600.0, 1);
  posplay_update(0.016f, 1000, 3597.0, 3600.0, 1, 0, 1);
  posplay_update(0.016f, 1000 + 3100, 3600.0, 3600.0, 1, 0, 1);
  posplay_update(0.016f, 1000 + 9000, 3600.0, 3600.0, 1, 0, 1);
  assert(posplay_visible() && !posplay_asked_episode(&t, &e));
  sleep_key();
  assert(keycode(SDLK_RETURN) == 1);
  assert(posplay_asked_episode(&t, &e) && t == 5 && e == 4);
  puts("ok  after 3 episodes without a key asks if still watching");

  // 5c. SLEEP TIMER "End of episode": the countdown ends and nothing plays.
  posplay_close();
  { Uint32 z = 0; while (!sleep_end_episode()) sleep_cycle(z); }
  warm(3600.0, 1);
  posplay_update(0.016f, 1000, 3597.0, 3600.0, 1, 0, 1);
  posplay_update(0.016f, 1000 + 3100, 3600.0, 3600.0, 1, 0, 1);
  assert(!posplay_visible() && !posplay_asked_episode(&t, &e));
  assert(!sleep_on());
  puts("ok  sleep timer at the end of the episode doesn't play the next");

  // 6. OUTSIDE THE WINDOW arms no countdown.
  posplay_close();
  posplay_update(0.016f, 1000, 1800.0, 3600.0, 1, 0, 0);
  assert(!posplay_visible());
  posplay_update(0.016f, 1000 + 9000, 1809.0, 3600.0, 1, 0, 0);
  assert(!posplay_asked_episode(&t, &e));
  puts("ok  outside the window nothing is armed");

  // 7. LAST EPISODE: there is no next, the panel does not come up.
  posplay_close();
  { CatItem u = *cat_item(0);
    u.season = 5; u.episode2 = 10;
    cat_set(&u, 1);
    cat_set_episodes(0, eps, 10); }
  warm(3600.0, 1);
  posplay_update(0.016f, 1000, 3597.0, 3600.0, 1, 0, 1);
  assert(!posplay_visible());
  posplay_update(0.016f, 1000 + 9000, 3600.0, 3600.0, 1, 0, 1);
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
  warm(3600.0, 1);
  posplay_update(0.016f, 1000, 3000.0, 3600.0, 1, 0, 1);
  assert(posplay_visible());
  assert(keycode(SDLK_RETURN) == 1);
  assert(posplay_asked_episode(&t, &e));
  assert(t == 5 && e == 9);               // and not 3, the "next" of E2
  puts("ok  the next comes from the episode the player is playing");

  // 9. A REAL CREDITS MARKER (janela 2) starts the countdown at once, like
  //    Max/Netflix: 10 s, not the final seconds of the file.
  posplay_close();
  warm(3600.0, 1);
  posplay_update(0.016f, 1000, 3400.0, 3600.0, 1, 0, 2);   // 200 s left
  assert(posplay_visible());
  posplay_update(0.016f, 1000 + 9000, 3409.0, 3600.0, 1, 0, 2);
  assert(posplay_visible() && !posplay_asked_episode(&t, &e));
  posplay_update(0.016f, 1000 + 10100, 3410.0, 3600.0, 1, 0, 2);
  assert(!posplay_visible());
  assert(posplay_asked_episode(&t, &e) && t == 5 && e == 9);
  puts("ok  credits marker: 10 s countdown starts right away");

  // 10. WATCH CREDITS: RIGHT moves to it and stops the countdown; OK on it
  //     dismisses without asking for an episode.
  posplay_close();
  warm(3600.0, 1);
  posplay_update(0.016f, 1000, 3400.0, 3600.0, 1, 0, 2);
  assert(keycode(SDLK_RIGHT) == 1);
  posplay_update(0.016f, 1000 + 20000, 3420.0, 3600.0, 1, 0, 2);
  assert(posplay_visible() && !posplay_asked_episode(&t, &e));
  assert(keycode(SDLK_LEFT) == 1);           // back on Next episode: still stopped
  posplay_update(0.016f, 1000 + 40000, 3440.0, 3600.0, 1, 0, 2);
  assert(posplay_visible() && !posplay_asked_episode(&t, &e));
  assert(keycode(SDLK_RIGHT) == 1);
  assert(keycode(SDLK_RETURN) == 1);
  assert(!posplay_visible() && !posplay_asked_episode(&t, &e));
  posplay_update(0.016f, 1000 + 41000, 3441.0, 3600.0, 1, 0, 2);
  assert(!posplay_visible());
  puts("ok  Watch credits stops the countdown and dismisses");

  // THE MOVIE PANEL MUST NOT COME UP AT THE START. Report: "More Like This
  // appears when the movie starts".
  //
  // The credits estimate has a floor of 150 s (PP_MOVIE_MIN_S). Without a
  // ceiling, that floor became the rule for anything shorter: at second ZERO
  // there was already less left than the window and the panel decided to come
  // up. The same at the initial instant when the pipeline still reports a
  // small duration.
  //
  // THE ASSERTION IS ON THE LOG LINE, not on posplay_visible(). The movie path
  // is only visible when there are related titles, which come from the network
  // and here are zero — so visibility would say "did not appear" in EVERY case
  // and the test would pass with anything, even with the function turned off.
  // The line "[posplay] related at ..." is printed exactly when the
  // decision fires, which is what this test wants to measure.
  { struct { double dur, pos; int expected; const char *name_str; } cases[] = {
      { 3600.0,    0.0, 0, "filme de 1h no segundo zero" },
      { 3600.0,   30.0, 0, "filme de 1h aos 30 s" },
      {  120.0,    0.0, 0, "2 min video at zero — shorter than the floor" },
      {   80.0,    5.0, 0, "video de 80 s logo no comeco" },
      { 3600.0, 3550.0, 1, "filme de 1h faltando 50 s" },
      {  120.0,  115.0, 1, "video de 2 min faltando 5 s" },
    };
    size_t k2;
    for (k2 = 0; k2 < sizeof cases / sizeof cases[0]; k2++) {
      char line[256] = "";
      FILE *f;
      int decided = 0, saved, fpath;
      posplay_close();
      warm(cases[k2].dur, 0);
      // dup/dup2 and not freopen("/dev/tty"): the test runs in a pipe in
      // test-all.sh, where /dev/tty does not exist — reopening through it
      // would lose the output of the rest of the file, which is what happened
      // in the first version.
      fflush(stdout);
      saved = dup(fileno(stdout));
      fpath = open("/tmp/nuvio-posplay-log.txt", O_WRONLY | O_CREAT | O_TRUNC, 0600);
      if (fpath >= 0) {
        dup2(fpath, fileno(stdout));
        close(fpath);
        posplay_update(0.016f, 1000, cases[k2].pos, cases[k2].dur, 0, 0, 0);
        fflush(stdout);
        dup2(saved, fileno(stdout));
      }
      close(saved);
      f = fopen("/tmp/nuvio-posplay-log.txt", "r");
      if (f) {
        while (fgets(line, sizeof line, f))
          if (strstr(line, "[posplay] related at ")) decided = 1;
        fclose(f);
      }
      if (decided != cases[k2].expected) {
        fprintf(stderr, "FAILED: %s -> decided=%d, expected %d\n",
                cases[k2].name_str, decided, cases[k2].expected);
        assert(0);
      }
    }
    remove("/tmp/nuvio-posplay-log.txt");
    posplay_close(); }
  puts("ok  the movie panel doesn't come up at the start, and still comes up at the end");

  // #115, Owlphibia29: "More like this appears too early — at the start of the
  // movie". The movie's credits marker went through unchecked: an "Opening
  // Credits" chapter at 90 s (or an opening-credits stretch in TheIntroDB)
  // opened the panel at 90 s. The pure rule first.
  { struct { const char *name_str; double pos, dur, cred; int expected; } cf[] = {
      // The defect: marker at the start. Before this, it returned 1.
      { "creditos de abertura aos 90 s, em 95 s",  95.0, 7200.0,   90.0, 0 },
      { "creditos de abertura aos 90 s, em 1 h", 3600.0, 7200.0,   90.0, 0 },
      // A refused marker does not silence the panel: the estimate applies at the end.
      { "marcador recusado, estimativa no fim",  7000.0, 7200.0,   90.0, 1 },
      // A marker in the middle of the movie is not final credits either.
      { "marcador no meio do filme",             3700.0, 7200.0, 3600.0, 0 },
      // Good marker: it decides, and before it nothing comes up (not even the
// estimate).
      { "marker accepted, before it",           6800.0, 7200.0, 6900.0, 0 },
      { "marcador aceito, chegou nele",          6900.0, 7200.0, 6900.0, 1 },
      // Never before the halfway point, even in a short video where floor and
      // window get mixed up.
      { "video de 30 s aos 10 s",                  10.0,   30.0,    0.0, 0 },
      { "video de 30 s aos 16 s",                  16.0,   30.0,    0.0, 1 },
      { "no duration",                              0.0,    0.0,    0.0, 0 },
    };
    size_t k4;
    for (k4 = 0; k4 < sizeof cf / sizeof *cf; k4++) {
      int r = posplay_rule_movie(cf[k4].pos, cf[k4].dur, cf[k4].cred);
      if (r != cf[k4].expected) {
        fprintf(stderr, "FAILED: %s -> %d, expected %d\n",
                cf[k4].name_str, r, cf[k4].expected);
        assert(0);
      }
    } }
  puts("ok  #115: marcador de creditos no comeco do filme e recusado");

  // And the PROVISIONAL DURATION: if the pipeline reports 30 s at the first
  // instant, "30 s video at 16 s" above is true for the rule — what holds it
  // back is the stable-duration requirement. A frame with a new duration
  // decides nothing, neither for the movie nor for the series (whose 2 min
  // rule would apply immediately).
  posplay_close();
  warm(7200.0, 0);
  assert(!frameMovieDecide(0.5f, 16.0, 30.0));   // duracao mudou agora
  assert(!frameMovieDecide(0.5f, 16.5, 30.0));
  // And the lock is not forever: with the duration still, the end decides.
  posplay_close();
  warm(30.0, 0);
  assert(frameMovieDecide(0.5f, 16.0, 30.0));
  posplay_close();
  warm(3600.0, 1);
  posplay_update(0.5f, 1000, 16.0, 60.0, 1, 0, 1);   // serie: 60 s provisorios
  assert(!posplay_visible());
  posplay_close();
  puts("ok  #115: a duration that just changed opens no panel");

  // THE NEXT EPISODE CARD, issue #34: "the play next option kicks in
  // before the show has got to the credits". The cause was rule order, not a
  // missing marker: the marker was read and approved, and the 2-minute rule
  // right below it opened the card first on every episode whose credits
  // started less than 120 s from the end — which is most of them.
  { struct { const char *name_str; double pos, dur, cred; int expected; } cs[] = {
      // 22.5 min with credits 60 s from the end. At 110 s from the end the old rule
      // already opened the card; the marker says there is still a minute of
      // episode left.
      { "marker accepted, still before it",   1240.0, 1350.0, 1290.0, 0 },
      { "marcador aceito, chegou nele",        1290.0, 1350.0, 1290.0, 1 },
      { "marker accepted, after it",        1330.0, 1350.0, 1290.0, 1 },
      // With no marker at all, the 2-minute rule remains the rule.
      { "no marker, within the 2 min",      1240.0, 1350.0,    0.0, 1 },
      { "no marker, outside the 2 min",        1200.0, 1350.0,    0.0, 0 },
      // Absurd marker (credits in the middle of the episode) is REFUSED by the
      // sanity check and must not silence the rule below — otherwise the card
      // would never appear on that episode.
      { "marcador recusado, meio do episodio", 2000.0, 3000.0, 1000.0, 0 },
      { "marcador recusado, fim do episodio",  2900.0, 3000.0, 1000.0, 1 },
      // Invalid duration: decides nothing.
      { "no duration",                            0.0,    0.0,    0.0, 0 },
    };
    for (size_t k3 = 0; k3 < sizeof cs / sizeof *cs; k3++) {
      int r = player_rule_next(cs[k3].pos, cs[k3].dur, cs[k3].cred);
      if (r != cs[k3].expected) {
        fprintf(stderr, "FAILED: %s -> %d, expected %d\n",
                cs[k3].name_str, r, cs[k3].expected);
        assert(0);
      }
    } }
  puts("ok  o cartao de proximo episodio obedece ao marcador de creditos");

  puts("posplay: all ok");
  /* Intro/guest lookups are still running on detached threads; a normal exit
     tears down OpenSSL under them and crashes now and then. Leave at once. */
  fflush(stdout);
  _exit(0);
}
