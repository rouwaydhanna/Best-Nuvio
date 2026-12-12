// THE TRAILER SOURCE CHOICE (trailer_source.c), without network, without screen and
// with BOTH platforms in the same binary: `tizen` is an argument, not an #ifdef,
// so what Samsung would do is proved on the Mac too.
//
// Covers the owner's three decisions of 22/09/2026:
//   - Samsung never asks for a trailer with sound (and OK in full screen does not
//     switch source because of sound);
//   - each value of "Fonte do trailer" tries ONLY its own source;
//   - Automatic keeps today's order, Apple -> IMDb -> YouTube, waiting for Apple
//     to answer before passing the turn.
#include "../src/trailer_source.h"
#include <stdio.h>
#include <string.h>

// trailer_source.c reads the setting through this function; here it is a number of the test.
static int settingTest;
int settings_trailer_source(void) { return settingTest; }

static int failures;
static void check(const char *name_str, int ok) {
  printf("%s %s\n", ok ? "ok " : "FALHOU", name_str);
  if (!ok) failures++;
}

// All the sources with a trailer and already answered.
static TrailerCandidates all(void) {
  TrailerCandidates c;
  memset(&c, 0, sizeof c);
  c.apple = "https://apple/v.m3u8"; c.appleAnswered = 1;
  c.imdb = "https://imdb/v.mp4";    c.imdbAnswered = 1;
  c.youtube = "dQw4w9WgXcQ";        c.youtubeAnswered = 1;
  return c;
}

static int picks(int aj, int tz, const TrailerCandidates *c, const char **u) {
  int q = -1; const char *x = NULL;
  TrailerDecision d = trailer_source_choose(aj, tz, c, &x, &q);
  if (u) *u = x;
  return d == TRF_OPENS ? q : d == TRF_WAIT ? -1 : 0;
}

int main(void) {
  int o[3], n, tz;
  TrailerCandidates c;
  const char *u;

  // --- Som
  check("Samsung never asks with sound", trailer_source_with_sound(1) == 0);
  check("LG still has sound in full screen", trailer_source_with_sound(0) == 1);

  // --- Automatic: today's order, filtered by what the TV plays
  n = trailer_source_order(TRF_AUTO, 0, o);
  check("LG automatico: Apple -> IMDb", n == 2 && o[0] == TRF_APPLE && o[1] == TRF_IMDB);
  n = trailer_source_order(TRF_AUTO, 1, o);
  check("Samsung automatico: Apple -> YouTube", n == 2 && o[0] == TRF_APPLE && o[1] == TRF_YOUTUBE);
  n = trailer_source_order(99, 1, o);
  check("unknown value reads as automatic", n == 2 && o[0] == TRF_APPLE);

  for (tz = 0; tz <= 1; tz++) {
    char name_str[120];
    c = all();
    snprintf(name_str, sizeof name_str, "%s automatic: Apple first with all", tz ? "Samsung" : "LG");
    check(name_str, picks(TRF_AUTO, tz, &c, &u) == TRF_APPLE && !strcmp(u, c.apple));

    // Apple has not answered yet: the next one does NOT win by arriving first.
    c = all(); c.apple = NULL; c.appleAnswered = 0;
    snprintf(name_str, sizeof name_str, "%s automatico: espera a Apple responder", tz ? "Samsung" : "LG");
    check(name_str, picks(TRF_AUTO, tz, &c, NULL) == -1);

    // Apple answered with no trailer: the platform's next one gets the turn.
    c.appleAnswered = 1;
    snprintf(name_str, sizeof name_str, "%s automatico: Apple vazia cede a vez", tz ? "Samsung" : "LG");
    check(name_str, picks(TRF_AUTO, tz, &c, &u) == (tz ? TRF_YOUTUBE : TRF_IMDB));

    // Apple gave an error on the element: same thing, without reopening the same URL.
    c = all(); c.appleFailed = 1;
    snprintf(name_str, sizeof name_str, "%s automatic: Apple with an error gives way", tz ? "Samsung" : "LG");
    check(name_str, picks(TRF_AUTO, tz, &c, &u) == (tz ? TRF_YOUTUBE : TRF_IMDB));
    snprintf(name_str, sizeof name_str, "%s automatic: after Apple comes the next", tz ? "Samsung" : "LG");
    check(name_str, trailer_source_after(TRF_AUTO, tz, TRF_APPLE) == (tz ? TRF_YOUTUBE : TRF_IMDB));

    // Nobody has one: no trailer (and it does not wait forever).
    memset(&c, 0, sizeof c);
    c.appleAnswered = c.imdbAnswered = c.youtubeAnswered = 1;
    snprintf(name_str, sizeof name_str, "%s automatic: nobody has it, no trailer", tz ? "Samsung" : "LG");
    check(name_str, picks(TRF_AUTO, tz, &c, NULL) == 0);

    // --- Fixed source: ONLY it
    c = all();
    snprintf(name_str, sizeof name_str, "%s Apple fixa: abre Apple", tz ? "Samsung" : "LG");
    check(name_str, picks(TRF_APPLE, tz, &c, &u) == TRF_APPLE);
    c.apple = NULL;
    snprintf(name_str, sizeof name_str, "%s fixed Apple without Apple: no trailer, no fallback", tz ? "Samsung" : "LG");
    check(name_str, picks(TRF_APPLE, tz, &c, NULL) == 0);
    c = all(); c.appleFailed = 1;
    snprintf(name_str, sizeof name_str, "%s fixed Apple with an error: no next", tz ? "Samsung" : "LG");
    check(name_str, picks(TRF_APPLE, tz, &c, NULL) == 0 && trailer_source_after(TRF_APPLE, tz, TRF_APPLE) == 0);

    c = all();
    snprintf(name_str, sizeof name_str, "%s IMDb fixo: %s", tz ? "Samsung" : "LG", tz ? "nao toca nesta TV" : "abre IMDb, pula a Apple");
    check(name_str, picks(TRF_IMDB, tz, &c, &u) == (tz ? 0 : TRF_IMDB));
    c.appleAnswered = 0; c.apple = NULL;
    snprintf(name_str, sizeof name_str, "%s fixed IMDb doesn't wait for Apple", tz ? "Samsung" : "LG");
    check(name_str, picks(TRF_IMDB, tz, &c, NULL) == (tz ? 0 : TRF_IMDB));

    c = all();
    snprintf(name_str, sizeof name_str, "%s YouTube fixo: %s", tz ? "Samsung" : "LG", tz ? "abre YouTube, pula a Apple" : "nao toca nesta TV");
    check(name_str, picks(TRF_YOUTUBE, tz, &c, &u) == (tz ? TRF_YOUTUBE : 0));
    if (tz) check("Samsung YouTube fixo entrega o id", !strcmp(u, "dQw4w9WgXcQ"));
    c.youtube = NULL; c.youtubeAnswered = 0;
    snprintf(name_str, sizeof name_str, "%s fixed YouTube still without a list: %s", tz ? "Samsung" : "LG", tz ? "espera" : "sem trailer");
    check(name_str, picks(TRF_YOUTUBE, tz, &c, NULL) == (tz ? -1 : 0));

    for (n = TRF_APPLE; n <= TRF_YOUTUBE; n++) {
      int k = trailer_source_order(n, tz, o);
      snprintf(name_str, sizeof name_str, "%s setting %d: at most one source, its own", tz ? "Samsung" : "LG", n);
      check(name_str, k <= 1 && (k == 0 || o[0] == n));
    }
  }

  // --- Samsung WITH the recommendations service (#136): IMDb now exists
  // there, between Apple and YouTube — all in the app's <video> before the iframe.
  check("no NV_REC_URL in the test, IMDb out on Samsung", trailer_source_imdb_tizen() == 0);
  trailer_source_set_imdb_tizen(1);
  n = trailer_source_order(TRF_AUTO, 1, o);
  check("Samsung with service: Apple -> IMDb -> YouTube",
          n == 3 && o[0] == TRF_APPLE && o[1] == TRF_IMDB && o[2] == TRF_YOUTUBE);
  n = trailer_source_order(TRF_AUTO, 0, o);
  check("LG doesn't change: Apple -> IMDb", n == 2 && o[0] == TRF_APPLE && o[1] == TRF_IMDB);
  c = all(); c.apple = NULL;
  check("Samsung with service: no Apple, IMDb before YouTube", picks(TRF_AUTO, 1, &c, &u) == TRF_IMDB && !strcmp(u, c.imdb));
  c = all(); c.appleFailed = 1;
  check("Samsung with service: Apple with an error gives way to IMDb", picks(TRF_AUTO, 1, &c, &u) == TRF_IMDB);
  c = all(); c.apple = NULL; c.imdb = NULL;
  check("Samsung with service: no Apple and no IMDb, YouTube", picks(TRF_AUTO, 1, &c, &u) == TRF_YOUTUBE);
  c = all(); c.apple = NULL; c.imdb = NULL; c.imdbAnswered = 0;
  check("Samsung with service: IMDb still without a reply holds YouTube", picks(TRF_AUTO, 1, &c, NULL) == -1);
  check("Samsung with service: after Apple IMDb, after IMDb YouTube",
          trailer_source_after(TRF_AUTO, 1, TRF_APPLE) == TRF_IMDB &&
          trailer_source_after(TRF_AUTO, 1, TRF_IMDB) == TRF_YOUTUBE &&
          trailer_source_after(TRF_AUTO, 1, TRF_YOUTUBE) == 0);
  c = all();
  check("Samsung with service: fixed IMDb plays", picks(TRF_IMDB, 1, &c, &u) == TRF_IMDB);
  trailer_source_set_imdb_tizen(0);

  // Build shortcut: reads the stored setting.
  settingTest = TRF_YOUTUBE;
  check("trailerfonte_ajuste le o ajuste", trailer_source_setting() == TRF_YOUTUBE);

  puts(failures ? "trailer-source: FAILED" : "trailer-source: all ok");
  return failures ? 1 : 0;
}
