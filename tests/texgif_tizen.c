// HOW MANY TIMES TIZEN DOWNLOADS A GIF (tests/texgif-tizen.sh).
//
// WHY THIS TEST EXISTS. On Tizen only GIF goes to a file (gif.c reads by path).
// The network thread downloaded the body into memory, discovered it was a GIF,
// threw the bytes away and called ensureLocal — which downloaded everything
// again when the file did not exist, and when it existed the in-memory download
// had already been lost. In the D1 logs of rawldon's TV the 1 MB GIF avatar came
// off the network 2 to 4 times per session (`image_requests=2 net_ms=3169` on
// the first request of 2565). Here the XMLHttpRequest is fake and counts the
// requests (tests/texgif-shim.js); what is measured is downloadToItem, the same
// one the network thread calls.
//
// EXPECTED RESULT after the fix:
//   gif_primeiro=1 gif_de_novo=0 gif_depois_de_reabrir=0 jpg=1 jpg_em_arquivo=0
// Before (v1.4.5): gif_primeiro=2 gif_de_novo=1 gif_depois_de_reabrir=1.
#include "../src/tex_cache.c"
#include <assert.h>

EM_JS(int, xhr_n, (), { return globalThis.nvXhrN | 0; });

#define URL_GIF "https://media4.giphy.com/media/teste/giphy.gif"
#define URL_JPG "https://image.tmdb.org/t/p/w342/teste.jpg"

static int ask_for(const char *url) {
  char dst[600];
  int wasNet = 0, before = xhr_n(), r;
  TexFetchTrace tr = {0, 0, 0, 0, 0};
  memset(&items[0], 0, sizeof items[0]);
  snprintf(items[0].path_str, sizeof items[0].path_str, "%s", url);
  items[0].state = PENDING;
  items[0].limit = 352;
  r = downloadToItem(0, url, dst, sizeof dst, &wasNet, &tr);
  assert(r == 1);
  releaseRaw(&items[0]);
  return xhr_n() - before;
}

int main(void) {
  int g1, g2, g3, j1, jFile = 0;
  mtx = SDL_CreateMutex();
  tex_cache_dir("/cache");
  g1 = ask_for(URL_GIF);
  g2 = ask_for(URL_GIF);
#ifdef NV_TEST_REOPEN
  // "Reopening the app": the in-memory record goes away and the folder scan, the
  // same as at startup, redoes it. The file stays in /cache (IDBFS on the TV).
  nFileDisk = 0;
  tex_cache_dir("/cache");
#endif
  g3 = ask_for(URL_GIF);
  j1 = ask_for(URL_JPG);
  { char fpath[600]; struct stat st;
    nameOfCache(URL_JPG, fpath, sizeof fpath);
    jFile = stat(fpath, &st) == 0; }
  printf("RESULTADO gif_primeiro=%d gif_de_novo=%d gif_depois_de_reabrir=%d jpg=%d jpg_em_arquivo=%d\n",
         g1, g2, g3, j1, jFile);
  fflush(stdout);
  return 0;
}
