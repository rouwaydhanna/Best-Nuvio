// Drives the production home trailer state machine with deterministic platform
// boundaries. The state machine itself comes from src/home.c; only catalog,
// settings, network-result, and trailer-player edges are stubbed here.
#include "../src/home.h"
#include "../src/settings.h"
#include "../src/trailer.h"
#include "../src/trailer_apple.h"
#include "../src/extras.h"
#include "../src/anim.h"
#include "../src/trailer_source.h"
#include <stdio.h>
#include <string.h>

#define static
#include "../src/home.c"
#undef static

static CatItem item;
static int trailerSetting = 1;
// "Trailer source" (trailer_source.h). The rule is the production one
// (src/trailer_source.c goes into the emcc line); only the stored value is the test's.
static int sourceSetting = TRF_AUTO;
static int lastSound = -1;
static int appleReady;
static int appleOpenFails;
static int youtubeReady;
static int imdbReady, imdbAnswered;
static int opened;
static int playing;
static int openedCount;
static int appleFailure;
static char lastSource[128];

int cat_n(void) { return 1; }
const CatItem *cat_item(int i) { return i == 0 ? &item : NULL; }

int settings_hero_on(void) { return 1; }
int settings_trailer_hero(void) { return trailerSetting; }
int settings_tmdb_trailers(void) { return 1; }
int settings_trailer_source(void) { return sourceSetting; }

int trailer_supported(void) { return 1; }
int trailer_is_open(void) { return opened; }
int trailer_full(void) { return 0; }
int trailer_playing(void) { return opened && playing; }
int trailer_failed(void) {
  int r = appleFailure;
  appleFailure = 0;
  return r;
}
void trailer_close(void) { opened = 0; playing = 0; }
int trailer_state(void) { return opened ? (playing ? 1 : -1) : -2; }
void trailer_open(const char *source, GfxRect r, int sound, int full) {
  (void)r; (void)full;
  lastSound = sound;
  snprintf(lastSource, sizeof lastSource, "%s", source);
  openedCount++;
  if (appleOpenFails && strstr(source, "apple")) {
    appleFailure = 1;
    opened = 0;
    playing = 0;
    return;
  }
  opened = 1;
  playing = 0;
}

void trailer_apple_request(const char *imdb, const char *title_text, const char *meta, int series2) {
  (void)imdb; (void)title_text; (void)meta; (void)series2;
}
const char *trailer_apple_url(const char *imdb) {
  (void)imdb;
  return appleReady ? "https://media.test/apple.m3u8" : NULL;
}
int trailer_apple_answered(const char *imdb) { (void)imdb; return appleReady; }

// IMDb (#136): on Samsung it exists when the build has the recommendations
// service; here trailer_source_set_imdb_tizen decides.
void trailer_imdb_request(const char *imdb) { (void)imdb; }
const char *trailer_imdb_url(const char *imdb, const char **name_str) {
  (void)imdb; if (name_str) *name_str = "Trailer";
  return imdbReady ? "https://media.test/imdb.mp4" : NULL;
}
int trailer_imdb_answered(const char *imdb) { (void)imdb; return imdbReady || imdbAnswered; }

void extras_hero_trailer_request(const char *imdb, int series2, long tmdbId) {
  (void)imdb; (void)series2; (void)tmdbId;
}
int extras_hero_trailer_get(const char *imdb, char *dst, unsigned cap) {
  (void)imdb;
  if (!youtubeReady || !dst || cap < 12) return 0;
  snprintf(dst, cap, "%s", "dQw4w9WgXcQ");
  return 1;
}

static int check(const char *name, int ok) {
  if (!ok) { fprintf(stderr, "FAILED: %s\n", name); return 1; }
  printf("ok %s\n", name);
  return 0;
}

static void resetState(const char *id) {
  memset(&item, 0, sizeof item);
  snprintf(item.imdb, sizeof item.imdb, "%s", id);
  snprintf(item.title_text, sizeof item.title_text, "Fixture");
  snprintf(item.meta, sizeof item.meta, "2026");
  snprintf(item.kind, sizeof item.kind, "movie");
  heroCurrent = 0;
  heroWanted = -1;
  heroEnters = 1.0f;
  heroLeaves = 0.0f;
  focusHero = 1;
  focus.row = -1;
  heroTrailerItem = -1;
  heroTrailerImdb[0] = 0;
  heroTrailerSince = 0;
  heroTrailerTried = 0;
  heroTrailerPreparingUntil = 0;
  heroTrailerSource = 0;
  heroTrailerAppleFailed = 0;
  heroTrailerFade = 0.0f;
  trailerSetting = 1;
  sourceSetting = TRF_AUTO;
  lastSound = -1;
  appleReady = 0;
  appleOpenFails = 0;
  youtubeReady = 0;
  imdbReady = 0; imdbAnswered = 1;
  trailer_source_set_imdb_tizen(1);
  opened = 0;
  playing = 0;
  openedCount = 0;
  appleFailure = 0;
  lastSource[0] = 0;
}

int main(void) {
  const Uint32 start = 100;
  int rc = 0;

  // Apple is ready and opens, but fails before playback. The next source on
  // Samsung is IMDb (#136) and it is attempted exactly once. YouTube, even
  // with an id in hand, never opens in the hero: its iframe costs ~1 s of main
  // thread on the AU7000 and then fails with error 153.
  resetState("tt0000001");
  youtubeReady = 1;
  imdbReady = 1;
  appleReady = 1;
  appleOpenFails = 1;
  home_trailer_step(1, 0.016f, start);
  home_trailer_step(1, 0.016f, start + NV_TRAILER_HERO_WAIT_MS);
  rc |= check("Apple opens only after the window", openedCount == 1 && strstr(lastSource, "apple"));
  home_trailer_step(1, 0.016f, start + NV_TRAILER_HERO_WAIT_MS + 1);
  rc |= check("Apple failure frees IMDb", opened && strstr(lastSource, "imdb"));
  home_trailer_step(1, 0.016f, start + NV_TRAILER_HERO_WAIT_MS + 2);
  rc |= check("Apple failure doesn't repeat IMDb", openedCount == 2);

  // A source which never reaches playing gets its own preparation window.
  // The fallback receives a fresh window too.
  resetState("tt0000002");
  youtubeReady = 1;
  imdbReady = 1;
  appleReady = 1;
  home_trailer_step(1, 0.016f, start);
  home_trailer_step(1, 0.016f, start + NV_TRAILER_HERO_WAIT_MS);
  const Uint32 appleDeadline = start + NV_TRAILER_HERO_WAIT_MS + NV_TRAILER_HERO_PREPARES_MS;
  const Uint32 nextDeadline = appleDeadline + NV_TRAILER_HERO_PREPARES_MS;
  home_trailer_step(1, 0.016f, appleDeadline - 1);
  rc |= check("Apple still prepares before its own deadline", opened && strstr(lastSource, "apple"));
  home_trailer_step(1, 0.016f, appleDeadline);
  rc |= check("Apple timeout opens IMDb with a new deadline", opened && strstr(lastSource, "imdb"));
  home_trailer_step(1, 0.016f, appleDeadline + 1);
  rc |= check("IMDb permanece aberto durante a janela nova", opened && strstr(lastSource, "imdb"));
  home_trailer_step(1, 0.016f, nextDeadline);
  rc |= check("IMDb timeout ends the source and frees the hero (no YouTube)", !opened && heroTrailerSource == 3 &&
              openedCount == 2 && !heroTrailerHolding(nextDeadline));

  // A source resolved at 3199 ms still gets a complete preparation window;
  // the resolution budget is not reused as its playback deadline.
  resetState("tt0000002b");
  appleReady = 1;
  home_trailer_step(1, 0.016f, start);
  home_trailer_step(1, 0.016f, start + NV_TRAILER_HERO_MAX_WAIT_MS - 1);
  rc |= check("Apple no ultimo instante ganha janela util", opened && strstr(lastSource, "apple") &&
              heroTrailerPreparingUntil == start + NV_TRAILER_HERO_MAX_WAIT_MS - 1 + NV_TRAILER_HERO_PREPARES_MS);

  // Turning the preference off during playback closes the source, clears the
  // fade immediately, and leaves the rotation helper free.
  playing = 1;
  heroTrailerFade = 0.8f;
  trailerSetting = 0;
  home_trailer_step(1, 0.016f, start + NV_TRAILER_HERO_MAX_WAIT_MS + 1);
  rc |= check("OFF durante playback reseta trailer e fade", !opened && heroTrailerItem < 0 && heroTrailerFade == 0.0f);
  rc |= check("OFF libera rotacao", !heroTrailerHolding(start + NV_TRAILER_HERO_MAX_WAIT_MS + 1));

  // Apple still without an answer and IMDb already in hand: the hero waits for Apple for the
  // whole window; only at the end of it, with no Apple, does IMDb come in.
  resetState("tt0000002c");
  imdbReady = 1;
  youtubeReady = 1;
  home_trailer_step(1, 0.016f, start);
  home_trailer_step(1, 0.016f, start + NV_TRAILER_HERO_WAIT_MS);
  rc |= check("IMDb doesn't run over Apple without a reply", !opened && openedCount == 0);
  home_trailer_step(1, 0.016f, start + NV_TRAILER_HERO_MAX_WAIT_MS);
  rc |= check("no Apple at the end of the window, IMDb comes in", opened && strstr(lastSource, "imdb"));

  // Only YouTube has a trailer: on the Samsung hero, nothing opens (the art stays).
  resetState("tt0000002d");
  youtubeReady = 1;
  appleReady = 0;
  home_trailer_step(1, 0.016f, start);
  home_trailer_step(1, 0.016f, start + NV_TRAILER_HERO_MAX_WAIT_MS);
  rc |= check("Samsung hero never opens the YouTube iframe", openedCount == 0 && heroTrailerTried &&
              !heroTrailerHolding(start + NV_TRAILER_HERO_MAX_WAIT_MS));

  // Without any source, the source wait is finite and the helper stops
  // holding the hero at the exact configured budget.
  resetState("tt0000003");
  home_trailer_step(1, 0.016f, start);
  home_trailer_step(1, 0.016f, start + NV_TRAILER_HERO_MAX_WAIT_MS);
  rc |= check("no sources ends at the limit", !opened && heroTrailerTried &&
              !heroTrailerHolding(start + NV_TRAILER_HERO_MAX_WAIT_MS));

  // Reusing a hero slot for another identity cannot retain the old fade or
  // preparation state.
  heroTrailerFade = 0.9f;
  snprintf(item.imdb, sizeof item.imdb, "%s", "tt0000004");
  home_trailer_step(1, 0.016f, start + NV_TRAILER_HERO_MAX_WAIT_MS + 1);
  rc |= check("troca de identidade reseta fade", heroTrailerFade == 0.0f);

  // --- "Trailer source" on the Samsung hero (this binary is -D__EMSCRIPTEN__).
  // Fixed Apple: an Apple error does NOT fall back to another source.
  resetState("tt0000010");
  sourceSetting = TRF_APPLE;
  youtubeReady = 1;
  imdbReady = 1;
  appleReady = 1;
  appleOpenFails = 1;
  home_trailer_step(1, 0.016f, start);
  home_trailer_step(1, 0.016f, start + NV_TRAILER_HERO_WAIT_MS);
  home_trailer_step(1, 0.016f, start + NV_TRAILER_HERO_WAIT_MS + 1);
  home_trailer_step(1, 0.016f, start + NV_TRAILER_HERO_WAIT_MS + 2);
  rc |= check("fixed Apple: error keeps the art, no other source", openedCount == 1 && !opened &&
              heroTrailerSource == 3 && strstr(lastSource, "apple"));

  // Fixed YouTube: the Samsung hero does not open the iframe; the art stays, with a
  // finite deadline (the title page still plays YouTube).
  resetState("tt0000011");
  sourceSetting = TRF_YOUTUBE;
  youtubeReady = 1;
  appleReady = 1;
  home_trailer_step(1, 0.016f, start);
  home_trailer_step(1, 0.016f, start + NV_TRAILER_HERO_WAIT_MS);
  rc |= check("fixed YouTube: hero opens nothing", openedCount == 0 && heroTrailerTried &&
              !heroTrailerHolding(start + NV_TRAILER_HERO_WAIT_MS));

  // Fixed IMDb with the service: only IMDb, muted, without waiting for Apple.
  resetState("tt0000012");
  sourceSetting = TRF_IMDB;
  imdbReady = 1;
  appleReady = 1;
  home_trailer_step(1, 0.016f, start);
  home_trailer_step(1, 0.016f, start + NV_TRAILER_HERO_WAIT_MS);
  rc |= check("fixed IMDb with service: only IMDb", openedCount == 1 && opened && strstr(lastSource, "imdb"));
  rc |= check("Samsung hero opens muted", lastSound == 0);

  // Fixed IMDb WITHOUT the service in the build: nothing, with a finite deadline.
  resetState("tt0000012b");
  trailer_source_set_imdb_tizen(0);
  sourceSetting = TRF_IMDB;
  imdbReady = 1;
  appleReady = 1;
  home_trailer_step(1, 0.016f, start);
  home_trailer_step(1, 0.016f, start + NV_TRAILER_HERO_WAIT_MS);
  rc |= check("fixed IMDb without service: nothing opens", openedCount == 0 && heroTrailerTried &&
              !heroTrailerHolding(start + NV_TRAILER_HERO_WAIT_MS));

  // Automatic keeps the order: with all ready, Apple.
  resetState("tt0000013");
  youtubeReady = 1;
  imdbReady = 1;
  appleReady = 1;
  home_trailer_step(1, 0.016f, start);
  home_trailer_step(1, 0.016f, start + NV_TRAILER_HERO_WAIT_MS);
  rc |= check("Automatico: Apple primeiro", openedCount == 1 && strstr(lastSource, "apple"));

  puts(rc ? "home-trailer-timer: FAILED" : "home-trailer-timer: tudo ok");
  return rc ? 1 : 0;
}
