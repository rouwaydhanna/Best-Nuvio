// Account collections in the web's shape -> ColFolder, and the row key by id.
#include "../src/collections.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
const char *addons_base_by_id(const char *id) { return id && !strcmp(id, "org.x") ? "https://resolvido" : ""; }
int main(void) {
  const char *web =
    "[{\"collections_json\":{\"collections\":[{\"id\":\"c1\",\"title\":\"Streaming\",\"backdropImageUrl\":\"https://img/bg.jpg\","
    "\"folders\":[{\"id\":\"f1\",\"title\":\"Netflix\",\"coverImageUrl\":\"https://img/nf.jpg\",\"titleLogoUrl\":\"https://img/nf.png\",\"hideTitle\":true,"
    "\"sources\":[{\"provider\":\"addon\",\"addonId\":\"x\",\"addonBaseUrl\":\"https://addon/abc/manifest.json\",\"type\":\"movie\",\"catalogId\":\"nf_movies\",\"title\":\"Movies\",\"genre\":\"None\"},"
    "{\"provider\":\"tmdb\",\"tmdbSourceType\":\"DISCOVER\"},"
    "{\"addonBaseUrl\":\"https://addon/abc\",\"type\":\"series\",\"catalogId\":\"nf_series\",\"catalogName\":\"Series\"}]},"
    "{\"id\":\"f2\",\"title\":\"Vazia\",\"sources\":[]}]}]}}]";
  assert(col_set_json(web) == 1);
  assert(col_has_account());
  assert(col_has_key_group("collection_c1"));
  assert(!col_has_key_group("collection_nao_configurada"));
  const ColFolder *f = col_folder(0);
  assert(f && !strcmp(f->group, "Streaming") && !strcmp(f->groupId, "c1") && !strcmp(f->id, "f1"));
  assert(!strcmp(f->hero, "https://img/bg.jpg") && !strcmp(f->cover, "https://img/nf.jpg") && f->hideTitle == 1);
  assert(f->nSources == 3);
  assert(!strcmp(f->sources[0].base, "https://addon/abc") && !strcmp(f->sources[0].catId, "nf_movies") && !f->sources[0].genre[0]);
  // The tmdb source ENTERS (issue #44): before, it was discarded and a folder
  // made only of tmdb/trakt sources vanished entirely — the collection
  // "installed on the site" that never showed up on the TV.
  assert(!strcmp(f->sources[1].prov, "tmdb") && !strcmp(f->sources[1].tmdbKind, "DISCOVER"));
  assert(!strcmp(f->sources[2].title, "Series") && !strcmp(f->sources[2].type, "series"));
  puts("ok  web shape: RPC row, manifest.json cut, tmdb source goes in, genre None empty");

  char key2[192];
  col_key_group("Streaming", key2, sizeof key2); assert(!strcmp(key2, "collection_c1"));
  col_key_group("Outro", key2, sizeof key2);     assert(!strcmp(key2, "collection_Outro"));
  puts("ok  key by collection id, name when there's no id");

  // Trakt source from the site's editor: public list by id, with sorting.
  assert(col_set_json("{\"collections\":[{\"id\":\"ct\",\"title\":\"T\",\"folders\":[{\"id\":\"g\",\"title\":\"G\",\"sources\":["
    "{\"provider\":\"trakt\",\"traktListId\":1234,\"mediaType\":\"MOVIE\",\"sortBy\":\"rank\",\"sortHow\":\"asc\",\"title\":\"Top filmes\"},"
    "{\"provider\":\"tmdb\",\"tmdbSourceType\":\"PERSON\",\"tmdbId\":6384,\"mediaType\":\"MOVIE\",\"filters\":{\"withGenres\":\"28\"}},"
    "{\"provider\":\"desconhecido\",\"catalogId\":\"x\"}]}]}]}") == 1);
  f = col_folder(0);
  assert(f->nSources == 2);   // provedor desconhecido continua fora
  assert(!strcmp(f->sources[0].prov, "trakt") && f->sources[0].traktList == 1234
         && !strcmp(f->sources[0].sort, "rank") && !strcmp(f->sources[0].order, "asc"));
  assert(!strcmp(f->sources[1].prov, "tmdb") && !strcmp(f->sources[1].tmdbKind, "PERSON")
         && f->sources[1].tmdbId == 6384 && strstr(f->sources[1].filters, "withGenres"));
  puts("ok  trakt and tmdb sources go in with id, sorting and filters");

  // escaped string, as parseRemoteCollectionsPayload accepts
  const char *esc = "{\"collections_json\":\"{\\\"collections\\\":[{\\\"id\\\":\\\"c9\\\",\\\"title\\\":\\\"T\\\",\\\"folders\\\":[{\\\"id\\\":\\\"g\\\",\\\"title\\\":\\\"G\\\",\\\"sources\\\":[{\\\"addonBaseUrl\\\":\\\"https://a\\\",\\\"type\\\":\\\"movie\\\",\\\"catalogId\\\":\\\"k\\\"}]}]}]}\"}";
  assert(col_set_json(esc) == 1 && !strcmp(col_folder(0)->groupId, "c9"));
  puts("ok  collections_json as an escaped string");

  // empty doesn't erase
  assert(col_set_json("{\"collections\":[]}") == 0 && col_n() == 1);
  puts("ok  empty keeps what was there");
  // source with only an addonId (as the account sends it): enters, and the base
// resolves on access
  assert(col_set_json("{\"collections\":[{\"id\":\"c\",\"title\":\"T\",\"folders\":[{\"id\":\"g\",\"title\":\"G\",\"sources\":[{\"provider\":\"addon\",\"addonId\":\"org.x\",\"type\":\"movie\",\"catalogId\":\"k\"}]}]}]}") == 1);
  assert(!strcmp(col_folder(0)->sources[0].base, "https://resolvido"));
  puts("ok  addonId without URL resolves through the probe");
  // the real RPC: collections_json is the array directly
  assert(col_set_json("[{\"profile_id\":1,\"collections_json\":[{\"id\":\"r\",\"title\":\"R\",\"folders\":[{\"id\":\"g\",\"title\":\"G\",\"sources\":[{\"addonId\":\"a\",\"type\":\"movie\",\"catalogId\":\"k\"}]}]}],\"updated_at\":\"x\"}]") == 1);
  assert(!strcmp(col_folder(0)->groupId, "r"));
  puts("ok  RPC row with the array directly");
  // FOCUS GIF (#29). The package keeps no URL at all — it converts the GIF into
  // 001.jpg..090.jpg on import —, so the URL only arrives through here. Without
  // this reading the account's collections never animate, which is the whole
  // issue.
  assert(col_set_json("{\"collections\":[{\"id\":\"c\",\"title\":\"T\",\"folders\":["
    "{\"id\":\"g1\",\"title\":\"Com GIF\",\"focusGifUrl\":\"https://cdn/a.gif\","
      "\"sources\":[{\"addonId\":\"a\",\"type\":\"movie\",\"catalogId\":\"k\"}]},"
    "{\"id\":\"g2\",\"title\":\"Sem campo\","
      "\"sources\":[{\"addonId\":\"a\",\"type\":\"movie\",\"catalogId\":\"k\"}]},"
    "{\"id\":\"g3\",\"title\":\"Desligado\",\"focusGifUrl\":\"https://cdn/c.gif\",\"focusGifEnabled\":false,"
      "\"sources\":[{\"addonId\":\"a\",\"type\":\"movie\",\"catalogId\":\"k\"}]}]}]}") == 3);
  assert(!strcmp(col_folder(0)->focusGif, "https://cdn/a.gif"));
  assert(!col_folder(1)->focusGif[0]);   // absent field is the common case
  assert(!col_folder(2)->focusGif[0]);   // focusGifEnabled:false desliga
  puts("ok  focusGifUrl goes in, missing field stays empty, focusGifEnabled:false turns it off");
  // package + account with the same id: local art stays, group/title from the
// account
  { char dir[] = "/tmp/nuvio-col-XXXXXX"; char path_str[300]; FILE *f;
    assert(mkdtemp(dir));
    snprintf(path_str, sizeof path_str, "%s/collections.json", dir); f = fopen(path_str, "w");
    fputs("{\"groups\":[{\"id\":\"c1\",\"title\":\"Streaming\",\"folders\":[{\"id\":\"f1\",\"title\":\"Netflix\",\"cover\":\"collections/f1/cover.jpg\",\"hero\":\"collections/f1/hero.jpg\",\"frames\":12,\"sources\":[{\"title\":\"Movies\",\"base\":\"https://addon/abc\",\"type\":\"movie\",\"catId\":\"nf_movies\"}]}]}]}", f); fclose(f);
    assert(col_load(dir) == 1 && col_folder(0)->local && col_folder(0)->frames == 12);
    assert(!col_has_account());
    assert(col_set_json("{\"collections\":[{\"id\":\"c1\",\"title\":\"Streaming Renomeado\",\"folders\":[{\"id\":\"f1\",\"title\":\"Netflix\",\"coverImageUrl\":\"https://cdn/nf.webp\",\"sources\":[{\"addonId\":\"x\",\"type\":\"movie\",\"catalogId\":\"nf_movies\"}]}]},{\"id\":\"c2\",\"title\":\"Nova\",\"folders\":[{\"id\":\"f9\",\"title\":\"Nova pasta\",\"coverImageUrl\":\"https://cdn/n.webp\",\"sources\":[{\"addonId\":\"x\",\"type\":\"movie\",\"catalogId\":\"k\"}]}]}]}") == 2);
    assert(strstr(col_folder(0)->hero, "/collections/f1/hero.jpg") && col_folder(0)->frames == 12 && col_folder(0)->local);
    assert(col_has_account() && col_has_key_group("collection_c1"));
    assert(!strcmp(col_folder(0)->group, "Streaming Renomeado") && !strcmp(col_folder(0)->sources[0].base, "https://addon/abc"));
    assert(!strcmp(col_folder(1)->cover, "https://cdn/n.webp") && !col_folder(1)->local);
    puts("ok  package folder keeps art and frames; the account gives group, title and new folders"); }
  // THE ACCOUNT'S GIF AGAINST THE PACKAGE'S ART. The rule is "the local version
  // stays whole", and the GIF doesn't contradict it: the package has no
  // focusGif to lose.
  //   frames > 0  — already animates through the curated sequence; the
  //                 account's URL is ignored.
  //   frames == 0 — there is no animation at all; the URL enters, otherwise the
  //                 folder would stay still despite having a GIF available.
  { char dir[] = "/tmp/nuvio-colgif-XXXXXX"; char path_str[300]; FILE *f;
    const char *account =
      "{\"collections\":[{\"id\":\"c1\",\"title\":\"G\",\"folders\":["
      "{\"id\":\"comq\",\"title\":\"Com quadros\",\"focusGifUrl\":\"https://cdn/q.gif\","
        "\"sources\":[{\"addonId\":\"a\",\"type\":\"movie\",\"catalogId\":\"k\"}]},"
      "{\"id\":\"semq\",\"title\":\"Sem quadros\",\"focusGifUrl\":\"https://cdn/s.gif\","
        "\"sources\":[{\"addonId\":\"a\",\"type\":\"movie\",\"catalogId\":\"k\"}]}]}]}";
    assert(mkdtemp(dir));
    snprintf(path_str, sizeof path_str, "%s/collections.json", dir); f = fopen(path_str, "w");
    fputs("{\"groups\":[{\"id\":\"c1\",\"title\":\"G\",\"folders\":["
          "{\"id\":\"comq\",\"title\":\"Com quadros\",\"frames\":12,"
            "\"sources\":[{\"title\":\"M\",\"base\":\"https://a\",\"type\":\"movie\",\"catId\":\"k\"}]},"
          "{\"id\":\"semq\",\"title\":\"Sem quadros\",\"frames\":0,"
            "\"sources\":[{\"title\":\"M\",\"base\":\"https://a\",\"type\":\"movie\",\"catId\":\"k\"}]}]}]}", f);
    fclose(f);
    assert(col_load(dir) == 2);
    assert(!col_folder(0)->focusGif[0] && !col_folder(1)->focusGif[0]);
    assert(col_set_json(account) == 2);
    assert(col_folder(0)->frames == 12 && !col_folder(0)->focusGif[0]);
    assert(col_folder(1)->frames == 0 && !strcmp(col_folder(1)->focusGif, "https://cdn/s.gif"));
    assert(col_folder(0)->local && col_folder(1)->local);
    remove(path_str); rmdir(dir);
    puts("ok  the account's GIF only goes into a local folder that has no frame sequence"); }
  // THE FOUR LEVELS OF col_diagnostics. What this test guards is not the
  // function but the ABILITY TO TELL causes APART: the four cases below
  // produce today the same symptom on screen (a stray row on the home, #18) and
  // the level is the only thing that says which of them happened. If two of
  // them go back to returning the same number, the diagnosis becomes useless
  // again and the reporter goes back to sending logs that decide nothing.
  { char g[64];
    assert(col_set_json("{\"collections\":[{\"id\":\"c\",\"title\":\"Streaming\","
           "\"folders\":[{\"id\":\"g\",\"title\":\"G\",\"sources\":["
           "{\"addonBaseUrl\":\"https://x\",\"type\":\"movie\",\"catalogId\":\"top\"}]}]}]}") == 1);
    assert(col_diagnostics("https://outro", "movie", "top", g, sizeof g) == 0);
    assert(col_diagnostics("https://x", "series", "top", g, sizeof g) == 1);
    assert(col_diagnostics("https://x", "movie", "imdbRating", g, sizeof g) == 2);
    assert(col_diagnostics("https://x", "movie", "top", g, sizeof g) == 3);
    // The group goes out too: without it, level 3 says "matched" and doesn't say
    // WHERE, and level 3 is exactly the case where the person has to go unhide
    // something.
    assert(!strcmp(g, "Streaming"));
    // An empty base matches nothing. Without this guard a row with no base would
    // match every source not yet resolved — the false positive that
    // col_by_catalog already avoids, repeated here because there are two scans.
    assert(col_diagnostics("", "movie", "top", g, sizeof g) == 0);
    puts("ok  col_diagnostic separates the four reasons for not taking it"); }

  // Real profile: 14 collections and 296 folders. The old limit of 256 folders
  // cut the last three groups, even though they were saved on the account.
  { const size_t capacity = 80000;
    char *json = malloc(capacity);
    size_t used = 0;
    assert(json);
    used += snprintf(json + used, capacity - used, "{\"collections\":[");
    for (int g = 0; g < 14; g++) {
      int folders = g == 13 ? 23 : 21;
      used += snprintf(json + used, capacity - used,
                        "%s{\"id\":\"c%02d\",\"title\":\"Colecao %02d\",\"folders\":[",
                        g ? "," : "", g, g);
      for (int p = 0; p < folders; p++)
        used += snprintf(json + used, capacity - used,
                          "%s{\"id\":\"f%02d_%02d\",\"title\":\"Pasta\",\"sources\":["
                          "{\"addonId\":\"x\",\"type\":\"movie\",\"catalogId\":\"top\"}]}",
                          p ? "," : "", g, p);
      used += snprintf(json + used, capacity - used, "]}");
      assert(used < capacity);
    }
    snprintf(json + used, capacity - used, "]}");
    assert(col_set_json(json) == 296 && col_n() == 296);
    assert(col_has_key_group("collection_c00"));
    assert(col_has_key_group("collection_c13"));
    free(json);
    puts("ok  14 collections and 296 folders go in without truncating the last groups"); }

  puts("colecoes: tudo ok");
  return 0;
}
