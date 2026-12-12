// SINGLE manifest cache (desc_manifest_cache_get/guardar, discovery.h).
//
// Born from the unification of addons.c's capability probe
// (addons_probe_manifests) and the discovery's manifest download
// (discovery.c: maniDrop/threadManifest). Both started using the SAME
// table (maniCache, protected by maniLock inside discovery.c); this
// test proves the contract both sides depend on, without needing to build the
// addon tree or talk to the real network.
//
// IT ONLY LINKS discovery.c: neither of the two public functions calls network,
// addons.c, SDL, ajustes, fileiras, colecoes, trakt or cloud — only the static
// lock and table of the file itself. Linking with -dead_strip (see
// manifest_cache.sh, same recipe as tests/homepos.sh) discards the rest of
// discovery.c that is not reached from here, so none of those external
// symbols needs a stub.
#include "../src/discovery.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// SIMULATES A CALLER (the probe OR the discovery): queries the cache; on a
// miss, "downloads" (really just increments `downloads` and fabricates a body) and
// stores the result for the next caller. It is exactly the pair of calls that
// probe() (addons.c) and maniDrop()/threadManifest() (discovery.c) make
// today, just without a real network — hence the test proving "same url and version =
// one download" without needing a net_download stub wired into the rest of the app.
static int downloads;

static char *ask_for(const char *url, unsigned version) {
  char *body_text = desc_manifest_cache_get(url, version);
  if (body_text) return body_text;
  downloads++;
  { char buf[64];
    snprintf(buf, sizeof buf, "{\"id\":\"addon-%u\"}", version);
    body_text = strdup(buf); }
  desc_manifest_cache_store(url, version, body_text);
  return body_text;
}

int main(void) {
  char *a, *b, *c;

  // Two "calls" with the SAME url and version — only one generates a download. It is the case
  // that motivated the unification: addons_ui.c/guide.c calling addons_sondar_
  // manifestos() after the discovery already downloaded the same addon in this
  // same list version.
  downloads = 0;
  a = ask_for("https://addon/manifest.json", 7);
  assert(downloads == 1);
  b = ask_for("https://addon/manifest.json", 7);
  assert(downloads == 1);
  assert(a && b && !strcmp(a, b));
  free(a); free(b);

  // Different URL: finds nothing from the first, generates ITS OWN download.
  downloads = 0;
  a = ask_for("https://um/manifest.json", 1);
  b = ask_for("https://outro/manifest.json", 1);
  assert(downloads == 2);
  free(a); free(b);

  // SAME url, different VERSION: the addon list changed (turn on/off,
  // install, remove) and the old entry is stale — it has to download again,
  // never hand over the old version's body.
  downloads = 0;
  a = ask_for("https://addon/manifest.json", 1);
  b = ask_for("https://addon/manifest.json", 2);
  assert(downloads == 2);
  assert(strcmp(a, b) != 0);
  free(a); free(b);

  // desc_manifest_cache_store DOES NOT TAKE OWNERSHIP: the caller is still the owner of the
  // original body and can free it right away, without the cache being left with a
  // dangling pointer (use-after-free if the copy were not real).
  { char *original = strdup("{\"id\":\"x\"}");
    desc_manifest_cache_store("https://posse/manifest.json", 9, original);
    free(original);   // if store() had taken ownership, this would be a double free further on
    c = desc_manifest_cache_get("https://posse/manifest.json", 9);
    assert(c && !strcmp(c, "{\"id\":\"x\"}"));
    free(c); }

  // NULL or empty body: store() registers nothing (and does not take the process down).
  desc_manifest_cache_store("https://vazio/manifest.json", 1, NULL);
  desc_manifest_cache_store("https://vazio/manifest.json", 1, "");
  assert(desc_manifest_cache_get("https://vazio/manifest.json", 1) == NULL);

  // Url never stored: a clean miss, no memory garbage.
  assert(desc_manifest_cache_get("https://nunca/manifest.json", 1) == NULL);

  printf("PASS: cache unica de manifesto (obter/guardar) — %d asserts\n", 1);
  return 0;
}
