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

// NETWORK STUB. intro.c calls rede_baixar in the download thread; this test only
// exercises the READER, so the stub exists to link and nothing else. Returning
// NULL is the right behavior if someone calls intro_pedir here by mistake:
// zero markers, no network.
char *rede_baixar(const char *url, int segundos) {
  (void)url; (void)segundos; return NULL;
}

static const IntroTrecho *achar(const IntroTrecho *v, int n, int tipo) {
  int i;
  for (i = 0; i < n; i++) if (v[i].tipo == tipo) return &v[i];
  return NULL;
}

// Compares in milliseconds so the assertion does not depend on floating point.
static int mesmoSeg(double a, double esperado) {
  double d = a - esperado;
  return d < 0.001 && d > -0.001;
}

int main(void) {
  IntroTrecho v[8];
  int n;

  // MOVIE: /v3/media?imdb_id=tt0111161 (Shawshank). Only credits, no end.
  n = intro_extrair("{\"tmdb_id\":278,\"type\":\"movie\","
                    "\"credits\":[{\"start_ms\":8300000,\"end_ms\":null}]}", v, 8);
  assert(n == 1);
  { const IntroTrecho *c = achar(v, n, INTRO_CREDITOS);
    assert(c);
    assert(mesmoSeg(c->inicio, 8300.0));   // 8,300,000 ms, and not 8,300,000 s
    // end ZERO is the contract of "until the end of the media" (null end_ms). Without this,
    // an end of 0 would be read as an empty segment and the marker would vanish.
    assert(c->fim == 0.0); }
  puts("ok  filme: creditos em milissegundos, fim nulo vira 'ate o fim'");

  // MOVIE with an opening and WITHOUT credits: /v3/media?imdb_id=tt0816692
  // (Interstellar). null start_ms = starts at zero.
  n = intro_extrair("{\"tmdb_id\":157336,\"type\":\"movie\","
                    "\"intro\":[{\"start_ms\":null,\"end_ms\":53000}]}", v, 8);
  assert(n == 1);
  { const IntroTrecho *a = achar(v, n, INTRO_ABERTURA);
    assert(a && mesmoSeg(a->inicio, 0.0) && mesmoSeg(a->fim, 53.0));
    assert(!achar(v, n, INTRO_CREDITOS)); }
  puts("ok  filme: start nulo vira zero, e ausencia de creditos nao inventa um");

  // SERIE: /v3/media?imdb_id=tt14688458&season=1&episode=1 (Silo T1E1).
  n = intro_extrair("{\"tmdb_id\":125988,\"type\":\"tv\",\"season\":1,\"episode\":1,"
                    "\"intro\":[{\"start_ms\":272500,\"end_ms\":366000}],"
                    "\"credits\":[{\"start_ms\":3503000,\"end_ms\":null}]}", v, 8);
  assert(n == 2);
  { const IntroTrecho *a = achar(v, n, INTRO_ABERTURA);
    const IntroTrecho *c = achar(v, n, INTRO_CREDITOS);
    assert(a && mesmoSeg(a->inicio, 272.5) && mesmoSeg(a->fim, 366.0));
    assert(c && mesmoSeg(c->inicio, 3503.0)); }
  puts("ok  serie: abertura e creditos na mesma resposta");

  // MORE THAN ONE SEGMENT OF THE SAME TYPE — and that is the reason the key is an array. A reader
  // that only took the first element would pass the cases above and fail here.
  n = intro_extrair("{\"type\":\"tv\",\"intro\":["
                    "{\"start_ms\":1000,\"end_ms\":2000},"
                    "{\"start_ms\":5000,\"end_ms\":6000}]}", v, 8);
  assert(n == 2);
  assert(mesmoSeg(v[0].inicio, 1.0) && mesmoSeg(v[1].inicio, 5.0));
  puts("ok  duas aberturas no mesmo episodio entram as duas");

  // RECAP has its own type: the player skips opening and recap, but the post-play
  // only cares about credits. Swapping the types would make the panel come up during the opening.
  n = intro_extrair("{\"type\":\"tv\",\"recap\":[{\"start_ms\":0,\"end_ms\":30000}]}", v, 8);
  assert(n == 1 && v[0].tipo == INTRO_RESUMO);
  puts("ok  recap vira INTRO_RESUMO e nao abertura");

  // AN INVERTED OR EMPTY SEGMENT DOES NOT GO IN. It comes from bad data in the database, and
  // a segment with end <= start would leave intro_ativo true forever.
  n = intro_extrair("{\"type\":\"tv\",\"intro\":["
                    "{\"start_ms\":9000,\"end_ms\":9000},"
                    "{\"start_ms\":9000,\"end_ms\":1000}]}", v, 8);
  assert(n == 0);
  puts("ok  trecho vazio ou invertido e descartado");

  // WHAT THE API ANSWERS WHEN IT DOES NOT KNOW THE TITLE, and the rest of the garbage.
  assert(intro_extrair("{\"error\":\"media not found\"}", v, 8) == 0);
  assert(intro_extrair("{}", v, 8) == 0);
  assert(intro_extrair("nao e json", v, 8) == 0);
  assert(intro_extrair("", v, 8) == 0);
  assert(intro_extrair(NULL, v, 8) == 0);
  assert(intro_extrair("{\"credits\":[{\"start_ms\":1000,\"end_ms\":2000}]}", v, 0) == 0);
  puts("ok  404, vazio, lixo e max=0 devolvem zero sem estourar");

  puts("intro: tudo ok");
  return 0;
}
