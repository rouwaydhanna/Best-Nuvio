// READING THE TheIntroDB MARKERS.
//
// The payloads below are REAL API RESPONSES, captured with curl before the
// reader existed — not my invention. They are what pins down the three things
// that changed along with the source and that would give a silent error if swapped:
//
//   1. the keys are ARRAYS and not objects (a type can have several segments);
//   2. the times come in MILLISECONDS (seconds would give a number a thousand times
//      wrong without looking wrong);
//   3. `null` has meaning: start = 0, end = "until the end of the media".
//
//   bash tests/intro.sh
#include "../src/intro.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

// NETWORK STUB. intro.c calls net_download in the download thread; this test only
// exercises the READER, so the stub exists to link and nothing else. Returning
// NULL is the right behavior if someone calls intro_request here by mistake:
// zero markers, no network.
char *net_download(const char *url, int seconds) {
  (void)url; (void)seconds; return NULL;
}

static const IntroSpan *find(const IntroSpan *v, int n, int kind) {
  int i;
  for (i = 0; i < n; i++) if (v[i].kind == kind) return &v[i];
  return NULL;
}

// Compares in milliseconds so the assertion does not depend on floating point.
static int sameSec(double a, double expected) {
  double d = a - expected;
  return d < 0.001 && d > -0.001;
}

int main(void) {
  IntroSpan v[8];
  int n;

  // MOVIE: /v3/media?imdb_id=tt0111161 (Shawshank). Only credits, no end.
  n = intro_extract("{\"tmdb_id\":278,\"type\":\"movie\","
                    "\"credits\":[{\"start_ms\":8300000,\"end_ms\":null}]}", v, 8);
  assert(n == 1);
  { const IntroSpan *c = find(v, n, INTRO_CREDITS);
    assert(c);
    assert(sameSec(c->start, 8300.0));   // 8,300,000 ms, and not 8,300,000 s
    // end ZERO is the contract of "until the end of the media" (null end_ms). Without this,
    // an end of 0 would be read as an empty segment and the marker would vanish.
    assert(c->end_pos == 0.0); }
  puts("ok  filme: creditos em milissegundos, fim nulo vira 'ate o fim'");

  // MOVIE with an opening and WITHOUT credits: /v3/media?imdb_id=tt0816692
  // (Interstellar). null start_ms = starts at zero.
  n = intro_extract("{\"tmdb_id\":157336,\"type\":\"movie\","
                    "\"intro\":[{\"start_ms\":null,\"end_ms\":53000}]}", v, 8);
  assert(n == 1);
  { const IntroSpan *a = find(v, n, INTRO_INTRO);
    assert(a && sameSec(a->start, 0.0) && sameSec(a->end_pos, 53.0));
    assert(!find(v, n, INTRO_CREDITS)); }
  puts("ok  movie: null start becomes zero, and missing credits doesn't invent one");

  // SERIE: /v3/media?imdb_id=tt14688458&season=1&episode=1 (Silo T1E1).
  n = intro_extract("{\"tmdb_id\":125988,\"type\":\"tv\",\"season\":1,\"episode\":1,"
                    "\"intro\":[{\"start_ms\":272500,\"end_ms\":366000}],"
                    "\"credits\":[{\"start_ms\":3503000,\"end_ms\":null}]}", v, 8);
  assert(n == 2);
  { const IntroSpan *a = find(v, n, INTRO_INTRO);
    const IntroSpan *c = find(v, n, INTRO_CREDITS);
    assert(a && sameSec(a->start, 272.5) && sameSec(a->end_pos, 366.0));
    assert(c && sameSec(c->start, 3503.0)); }
  puts("ok  series: intro and credits in the same reply");

  // MORE THAN ONE SEGMENT OF THE SAME TYPE — and that is the reason the key is an array. A reader
  // that only took the first element would pass the cases above and fail here.
  n = intro_extract("{\"type\":\"tv\",\"intro\":["
                    "{\"start_ms\":1000,\"end_ms\":2000},"
                    "{\"start_ms\":5000,\"end_ms\":6000}]}", v, 8);
  assert(n == 2);
  assert(sameSec(v[0].start, 1.0) && sameSec(v[1].start, 5.0));
  puts("ok  duas aberturas no mesmo episodio entram as duas");

  // RECAP has its own type: the player skips opening and recap, but the post-play
  // only cares about credits. Swapping the types would make the panel come up during the opening.
  n = intro_extract("{\"type\":\"tv\",\"recap\":[{\"start_ms\":0,\"end_ms\":30000}]}", v, 8);
  assert(n == 1 && v[0].kind == INTRO_SUMMARY);
  puts("ok  recap becomes INTRO_RESUMO and not intro");

  // AN INVERTED OR EMPTY SEGMENT DOES NOT GO IN. It comes from bad data in the database, and
  // a segment with end <= start would leave intro_active true forever.
  n = intro_extract("{\"type\":\"tv\",\"intro\":["
                    "{\"start_ms\":9000,\"end_ms\":9000},"
                    "{\"start_ms\":9000,\"end_ms\":1000}]}", v, 8);
  assert(n == 0);
  puts("ok  empty or inverted segment is discarded");

  // WHAT THE API ANSWERS WHEN IT DOES NOT KNOW THE TITLE, and the rest of the garbage.
  assert(intro_extract("{\"error\":\"media not found\"}", v, 8) == 0);
  assert(intro_extract("{}", v, 8) == 0);
  assert(intro_extract("not json", v, 8) == 0);
  assert(intro_extract("", v, 8) == 0);
  assert(intro_extract(NULL, v, 8) == 0);
  assert(intro_extract("{\"credits\":[{\"start_ms\":1000,\"end_ms\":2000}]}", v, 0) == 0);
  puts("ok  404, empty, garbage and max=0 return zero without overflowing");

  puts("intro: tudo ok");
  return 0;
}
