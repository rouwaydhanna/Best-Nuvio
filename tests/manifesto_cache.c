// SINGLE manifest cache (desc_manifesto_cache_obter/guardar, descoberta.h).
//
// Born from the unification of addons.c's capability probe
// (addons_sondar_manifestos) and the discovery's manifest download
// (descoberta.c: maniLargar/fioManifesto). Both started using the SAME
// table (maniCache, protected by maniTrava inside descoberta.c); this
// test proves the contract both sides depend on, without needing to build the
// addon tree or talk to the real network.
//
// IT ONLY LINKS descoberta.c: neither of the two public functions calls network,
// addons.c, SDL, ajustes, fileiras, colecoes, trakt or cloud — only the static
// lock and table of the file itself. Linking with -dead_strip (see
// manifesto_cache.sh, same recipe as tests/homepos.sh) discards the rest of
// descoberta.c that is not reached from here, so none of those external
// symbols needs a stub.
#include "../src/descoberta.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// SIMULATES A CALLER (the probe OR the discovery): queries the cache; on a
// miss, "downloads" (really just increments `downloads` and fabricates a body) and
// stores the result for the next caller. It is exactly the pair of calls that
// sondar() (addons.c) and maniLargar()/fioManifesto() (descoberta.c) make
// today, just without a real network — hence the test proving "same url and version =
// one download" without needing a rede_baixar stub wired into the rest of the app.
static int downloads;

static char *pedir(const char *url, unsigned versao) {
  char *corpo = desc_manifesto_cache_obter(url, versao);
  if (corpo) return corpo;
  downloads++;
  { char buf[64];
    snprintf(buf, sizeof buf, "{\"id\":\"addon-%u\"}", versao);
    corpo = strdup(buf); }
  desc_manifesto_cache_guardar(url, versao, corpo);
  return corpo;
}

int main(void) {
  char *a, *b, *c;

  // Two "calls" with the SAME url and version — only one generates a download. It is the case
  // that motivated the unification: addonsui.c/guia.c calling addons_sondar_
  // manifestos() after the discovery already downloaded the same addon in this
  // same list version.
  downloads = 0;
  a = pedir("https://addon/manifest.json", 7);
  assert(downloads == 1);
  b = pedir("https://addon/manifest.json", 7);
  assert(downloads == 1);
  assert(a && b && !strcmp(a, b));
  free(a); free(b);

  // Different URL: finds nothing from the first, generates ITS OWN download.
  downloads = 0;
  a = pedir("https://um/manifest.json", 1);
  b = pedir("https://outro/manifest.json", 1);
  assert(downloads == 2);
  free(a); free(b);

  // SAME url, different VERSION: the addon list changed (turn on/off,
  // install, remove) and the old entry is stale — it has to download again,
  // never hand over the old version's body.
  downloads = 0;
  a = pedir("https://addon/manifest.json", 1);
  b = pedir("https://addon/manifest.json", 2);
  assert(downloads == 2);
  assert(strcmp(a, b) != 0);
  free(a); free(b);

  // desc_manifesto_cache_guardar DOES NOT TAKE OWNERSHIP: the caller is still the owner of the
  // original body and can free it right away, without the cache being left with a
  // dangling pointer (use-after-free if the copy were not real).
  { char *original = strdup("{\"id\":\"x\"}");
    desc_manifesto_cache_guardar("https://posse/manifest.json", 9, original);
    free(original);   // if guardar() had taken ownership, this would be a double free further on
    c = desc_manifesto_cache_obter("https://posse/manifest.json", 9);
    assert(c && !strcmp(c, "{\"id\":\"x\"}"));
    free(c); }

  // NULL or empty body: guardar() registers nothing (and does not take the process down).
  desc_manifesto_cache_guardar("https://vazio/manifest.json", 1, NULL);
  desc_manifesto_cache_guardar("https://vazio/manifest.json", 1, "");
  assert(desc_manifesto_cache_obter("https://vazio/manifest.json", 1) == NULL);

  // Url never stored: a clean miss, no memory garbage.
  assert(desc_manifesto_cache_obter("https://nunca/manifest.json", 1) == NULL);

  printf("PASS: cache unica de manifesto (obter/guardar) — %d asserts\n", 1);
  return 0;
}
