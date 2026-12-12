/* THE SIZE VARIANT IN THE TEXTURE CACHE (23/09/2026, art_size.h).
 *
 * What has to keep holding with the download URL different from the key:
 *   1. the card downloads the variant (w780), writes to disk under ITS name and
 *      the item keeps the original URL as the key;
 *   2. the decode records ceilingUsed = the variant's ceiling and sourceW unknown,
 *      and the promotion to hero (1920) happens and downloads the original;
 *   3. a w1280 decoded at 1280 does not block the promotion to 1920 — without
 *      the fix, sourceW=1280 = w and the condition `sourceW > w` blocked the hero;
 *   4. the card again, with the variant already on disk: no network, and the
 *      decode reads the variant's file (and does not try to download the original).
 *
 * The network is replaced: each TMDB size returns a JPEG of that size's real
 * width (argv[1..3]: 780, 1280 and 1600 wide). */
#include <stdio.h>
#include <assert.h>
#include <unistd.h>
#define net_download_bin netTest
#include "../src/tex_cache.c"
#undef net_download_bin

static const char *fileW780, *fileW1280, *fileOrig;
static int downloads;
static char lastUrl[600];

static char *readFile(const char *p, long *n) {
  FILE *f = fopen(p, "rb"); char *b;
  assert(f);
  fseek(f, 0, SEEK_END); *n = ftell(f); rewind(f);
  b = malloc((size_t)*n);
  assert(fread(b, 1, (size_t)*n, f) == (size_t)*n); fclose(f);
  return b;
}

char *netTest(const char *url, int timeout, long *n) {
  (void)timeout;
  downloads++;
  snprintf(lastUrl, sizeof lastUrl, "%s", url);
  if (strstr(url, "/t/p/w780/")) return readFile(fileW780, n);
  if (strstr(url, "/t/p/w1280/")) return readFile(fileW1280, n);
  return readFile(fileOrig, n);
}

static const char *ORIG = "https://image.tmdb.org/t/p/original/fIhXD6m9LJgC7yDMOHMpYgkYAJ.jpg";
static const char *W780 = "https://image.tmdb.org/t/p/w780/fIhXD6m9LJgC7yDMOHMpYgkYAJ.jpg";

static int exists(const char *p) { return access(p, F_OK) == 0; }

/* A slot with the request, as tex_get_limit leaves it. */
static void request(int idx, const char *url, int limit) {
  memset(&items[idx], 0, sizeof items[idx]);
  items[idx].state = PENDING;
  items[idx].limit = limit;
  items[idx].hash = hashPath(url);
  items[idx].lum = -1;
  snprintf(items[idx].path_str, sizeof items[idx].path_str, "%s", url);
}

/* Runs the decode thread until the item leaves PENDENTE. */
static void decode(int idx) {
  SDL_Thread *th;
  int k;
  SDL_LockMutex(mtx); running = 1; toDecode(idx); SDL_UnlockMutex(mtx);
  th = SDL_CreateThread(threadDecode, "tex-variante", NULL);
  assert(th);
  for (k = 0; k < 400; k++) {
    int ready;
    SDL_LockMutex(mtx); ready = items[idx].state != PENDING; SDL_UnlockMutex(mtx);
    if (ready) break;
    SDL_Delay(10);
  }
  SDL_LockMutex(mtx); running = 0; SDL_CondSignal(condDec); SDL_UnlockMutex(mtx);
  SDL_WaitThread(th, NULL);
  assert(items[idx].state == DECODED && items[idx].sup);
  /* What tex_pump would do, without GL: texture published at the width that came out. */
  items[idx].w = items[idx].sup->w; items[idx].h = items[idx].sup->h;
  SDL_FreeSurface(items[idx].sup); items[idx].sup = NULL;
  items[idx].tex = 1;
  items[idx].state = READY;
}

/* The promotion asks again through the API: 1 if the item went back to the network queue. */
static int promoted(int idx, int limit) {
  int before = queueEnd;
  (void)tex_get_limit(items[idx].path_str, limit, 1, 0);
  return items[idx].state == PENDING && queueEnd != before && queue[before] == idx;
}

int main(int argc, char **argv) {
  char dir[] = "/tmp/nuvio-texvariante-XXXXXX", dst[600], fpath[600], cmd[700];
  assert(argc == 4);
  fileW780 = argv[1]; fileW1280 = argv[2]; fileOrig = argv[3];
  assert(mkdtemp(dir));
  memset(items, 0, sizeof items);
  nMax = 8;
  mtx = SDL_CreateMutex(); cond = SDL_CreateCond();
  condDec = SDL_CreateCond(); condFree = SDL_CreateCond();
  assert(mtx && cond && condDec && condFree);
  { char m[600]; FILE *fm; snprintf(m, sizeof m, "%s/.limpo-143", dir);
    fm = fopen(m, "w"); if (fm) { fputs("1\n", fm); fclose(fm); } }
  tex_cache_dir(dir);

  /* The Home pin must protect the name that the download really writes. */
  { char variant_one[600], file[600];
    int cap = capOfWidth(200.0f);
    assert(art_size_url(ORIG, cap, variant_one, sizeof variant_one));
    tex_cache_mark_larg(NV_CACHE_ART_GROUP_HOME, ORIG, 200.0f, 1, 0);
    nameOfCache(variant_one, file, sizeof file);
    assert(art_cache_native_protected(file));
    nameOfCache(ORIG, file, sizeof file);
    assert(!art_cache_native_protected(file));
    art_cache_clear_refs_group(NV_CACHE_ART_GROUP_HOME);
    puts("ok  pin protege a variante do poster gravada no disco"); }

  /* 1. Card at 704: downloads w780, key stays the original. */
  { int was = 0;
    request(0, ORIG, 704);
    assert(downloadToItem(0, ORIG, dst, sizeof dst, &was, NULL) == 1);
    assert(was == 1 && downloads == 1 && !strcmp(lastUrl, W780));
    assert(items[0].limitSize == 704 && items[0].raw);
    assert(!strcmp(items[0].path_str, ORIG));
    tex_cache_wait_recordings();
    nameOfCache(W780, fpath, sizeof fpath); assert(exists(fpath));
    nameOfCache(ORIG, fpath, sizeof fpath); assert(!exists(fpath));
    puts("ok  card a 704 baixa o w780 e grava sob o nome dele; a chave e a original"); }

  /* 2. Decode and promotion to hero. */
  decode(0);
  printf("    card: %dx%d tetoUsado=%d fonteW=%d\n", items[0].w, items[0].h,
         items[0].ceilingUsed, items[0].sourceW);
  assert(items[0].w == 704 && items[0].ceilingUsed == 704 && items[0].sourceW == 0);
  assert(promoted(0, 1920));
  { int was = 0;
    assert(downloadToItem(0, ORIG, dst, sizeof dst, &was, NULL) == 1);
    assert(was == 1 && downloads == 2 && !strcmp(lastUrl, ORIG));
    assert(items[0].limitSize == 0); }
  decode(0);
  printf("    heroi: %dx%d tetoUsado=%d fonteW=%d\n", items[0].w, items[0].h,
         items[0].ceilingUsed, items[0].sourceW);
  assert(items[0].w == 1600 && items[0].sourceW == 1600);
  assert(!promoted(0, 1920));
  puts("ok  promotion to hero downloads the original and stops when the source runs out");

  /* 3. 1280 hero (Desempenho profile) at w1280, then 1920. */
  { int was = 0;
    queueIni = queueEnd = 0;
    memset(&items[0], 0, sizeof items[0]);   /* same key: the search would find 0 */
    request(1, ORIG, 1280);
    assert(downloadToItem(1, ORIG, dst, sizeof dst, &was, NULL) == 1);
    assert(strstr(lastUrl, "/t/p/w1280/") && items[1].limitSize == 1280); }
  decode(1);
  printf("    w1280: %dx%d tetoUsado=%d fonteW=%d\n", items[1].w, items[1].h,
         items[1].ceilingUsed, items[1].sourceW);
  assert(items[1].w == 1280 && items[1].sourceW == 0);
  assert(promoted(1, 1920));
  puts("ok  w1280 decoded at 1280 doesn't lock the promotion to 1920");

  /* 4. Card again, w780 on disk: no network on the network thread nor in the decode. */
  { int was = 1, before;
    queueIni = queueEnd = 0;
    before = downloads;
    memset(&items[1], 0, sizeof items[1]);
    request(2, ORIG, 704);
    assert(downloadToItem(2, ORIG, dst, sizeof dst, &was, NULL) == 1);
    assert(was == 0 && downloads == before && !items[2].raw);
    assert(items[2].limitSize == 704);
    decode(2);
    assert(downloads == before && items[2].w == 704);
    puts("ok  variant on disk: hit without network and the decode reads its file"); }

  /* 5. Unknown host: the item's URL is the download's. */
  { int was = 0;
    const char *png = "https://pub-x.r2.dev/Backdrops/Untitled%20design.png";
    request(3, png, 704);
    assert(downloadToItem(3, png, dst, sizeof dst, &was, NULL) == 1);
    assert(!strcmp(lastUrl, png) && items[3].limitSize == 0);
    releaseRaw(&items[3]);
    puts("ok  unknown host downloads the URL as it came"); }

  tex_cache_wait_recordings();
  snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir); assert(system(cmd) == 0);
  puts("texvariante: tudo ok");
  return 0;
}
