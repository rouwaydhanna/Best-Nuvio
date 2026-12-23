// See orig_lang.sh. Includes the module: a "new start" of the app is its statics
// back at zero with the same file on disk.
#include "../src/orig_lang.c"
#include <assert.h>

static char *stored, asks[8][300];
static int nAsks, down;   // down = how many requests get no answer
static const char *key = "k";

const char *desc_key_tmdb_fallback(void) { return key; }
char *data_read(const char *n) { assert(!strcmp(n, "origlang.txt")); return stored ? strdup(stored) : NULL; }
int data_write_light(const char *n, const char *c) { (void)n; free(stored); stored = strdup(c); return 1; }
char *net_download(const char *url, int t) {
  (void)t;
  snprintf(asks[nAsks++], sizeof asks[0], "%s", url);
  if (down > 0) { down--; return NULL; }
  if (strstr(url, "/find/tt18270542")) return strdup("{\"movie_results\":[{\"id\":1,\"title\":\"Ray Gunn\",\"original_language\":\"en\"}],\"tv_results\":[]}");
  if (strstr(url, "/find/tt2")) return strdup("{\"movie_results\":[],\"tv_results\":[{\"id\":2,\"original_language\":\"ko\"}]}");
  if (strstr(url, "/tv/77")) return strdup("{\"id\":77,\"original_language\":\"ja\"}");
  return strdup("{\"movie_results\":[],\"tv_results\":[]}");
}
unsigned sleep(unsigned s) { (void)s; return 0; }

static int answer(const char *id, char *lang) {
  int r;
  for (int i = 0; i < 2000 && !(r = orig_lang_of(id, lang, 8)); i++) usleep(1000);
  return r;
}

int main(void) {
  char lang[8] = "x";
  assert(orig_lang_of("tt18270542", lang, sizeof lang) == -1 && !lang[0]);   // never asked: no wait
  orig_lang_request("tt18270542", 0, 0);
  assert(answer("tt18270542", lang) == 1 && !strcmp(lang, "en"));
  assert(nAsks == 1);
  orig_lang_request("tt18270542", 0, 0);
  assert(nAsks == 1);                                                        // known: not asked again
  // A series by the id of an episode, and one that has no IMDb id.
  orig_lang_request("tt2:1:4", 1, 0);
  assert(answer("tt2:3:1", lang) == 1 && !strcmp(lang, "ko"));
  orig_lang_request("tmdb:77", 1, 77);
  assert(answer("tmdb:77", lang) == 1 && !strcmp(lang, "ja") && strstr(asks[2], "/tv/77?"));
  // The network fails once: asked again. TMDB does not know: the wait ends.
  down = 1; nAsks = 0;
  orig_lang_request("tt9", 0, 0);
  assert(answer("tt9", lang) == -1 && !lang[0] && nAsks == 2);
  // The page's own answer is kept too, and a wrong or empty one is not.
  orig_lang_learn("tt5", "fr"); orig_lang_learn("tt6", ""); orig_lang_learn("", "en");
  assert(orig_lang_of("tt5", lang, sizeof lang) == 1 && !strcmp(lang, "fr"));
  assert(orig_lang_of("tt6", lang, sizeof lang) == -1);
  // The app starts again: known before anything is asked.
  nKnown = loaded = asking = nAsks = 0; asked[0] = 0;
  assert(orig_lang_of("tt18270542", lang, sizeof lang) == 1 && !strcmp(lang, "en") && nAsks == 0);
  // Full: the oldest one leaves.
  for (int i = 0; i < OL_MAX; i++) { char id[24]; snprintf(id, sizeof id, "tt7%05d", i); orig_lang_learn(id, "en"); }
  assert(nKnown == OL_MAX && orig_lang_of("tt18270542", lang, sizeof lang) == -1);
  assert(orig_lang_of("tt700399", lang, sizeof lang) == 1);
  // Without a key there is nobody to ask and nothing to wait for.
  key = "";
  orig_lang_request("tt8", 0, 0);
  assert(orig_lang_of("tt8", lang, sizeof lang) == -1);
  puts("orig_lang: ok");
  return 0;
}
