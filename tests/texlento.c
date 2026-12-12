/* SLOW DISK DOES NOT DELAY THE ART (22/09/2026).
 *
 * Reproduces on the Mac what the C9 log showed: a cache folder with ~3000
 * files, ~500 Home pins and an eMMC that takes hundreds of ms per write.
 * Before the fix the download only handed the bytes to the decode after writing
 * and after scanning the folder twice under discoMtx, and another thread's disk
 * hit waited on the same lock. MEASURED with this scenario on the old code
 * (simulated write of 400 ms): delivery in 863 ms and concurrent hit in 809 ms;
 * with an instant disk, 447 ms and 392 ms — only the scans.
 *
 * Here the ORDER is proved: the bytes reach the decode (and become a surface)
 * before the file exists, and the write happens afterwards, in the background. */
#include <stdio.h>
#include <assert.h>
#include <pthread.h>
#include <sys/time.h>
#include <unistd.h>
static int delayMs, downloads;
static size_t writeSlow(const void *p, size_t a, size_t b, FILE *f) {
  if (delayMs) usleep((useconds_t)delayMs * 1000);
  return fwrite(p, a, b, f);
}
#define fwrite writeSlow
#define net_download_bin netTest
#include "../src/tex_cache.c"
#undef fwrite
#undef net_download_bin

static unsigned char *jpg; static long njpg;
char *netTest(const char *url, int timeout, long *n) {
  char *b = malloc((size_t)njpg);
  (void)url; (void)timeout;
  memcpy(b, jpg, (size_t)njpg); *n = njpg; downloads++;
  return b;
}
static double now(void) {
  struct timeval tv; gettimeofday(&tv, NULL);
  return tv.tv_sec * 1000.0 + tv.tv_usec / 1000.0;
}
static double hitMs;
static void *reader(void *a) {
  char dst[600]; double t;
  (void)a;
  usleep(50000);   /* comes in the middle of the slow write */
  t = now();
  assert(ensureLocal("https://teste/antiga-0001.jpg", dst, sizeof dst, NULL, NULL));
  hitMs = now() - t;
  return NULL;
}
static int exists(const char *p) { return access(p, F_OK) == 0; }
static int protected(const char *p, void *ctx) { return diskProtected(p, ctx); }

/* The download only writes into the slot that is still the same request (sameRequest). */
static void request(int idx, const char *url) {
  items[idx].state = PENDING;
  snprintf(items[idx].path_str, sizeof items[idx].path_str, "%s", url);
}

int main(void) {
  char dir[] = "/tmp/nuvio-texlento-XXXXXX", dst[600], fpath[600], cmd[700];
  FILE *f; int i; pthread_t th; double t, delivery, surface;
  SDL_Surface *s;
  f = fopen("tests/sample.jpg", "rb"); assert(f);
  fseek(f, 0, SEEK_END); njpg = ftell(f); rewind(f);
  jpg = malloc((size_t)njpg); assert(fread(jpg, 1, (size_t)njpg, f) == (size_t)njpg); fclose(f);
  assert(mkdtemp(dir));
  snprintf(dirCache, sizeof dirCache, "%s", dir);
  for (i = 0; i < 3000; i++) {
    char u[128], name_str[600]; struct utimbuf ut = {1000 + i, 1000 + i};
    snprintf(u, sizeof u, "https://teste/antiga-%04d.jpg", i);
    nameOfCache(u, name_str, sizeof name_str);
    f = fopen(name_str, "wb"); assert(f); fwrite(jpg, 1, (size_t)njpg, f); fclose(f);
    utime(name_str, &ut);
  }
  for (i = 0; i < 500; i++) {
    char u[128]; snprintf(u, sizeof u, "https://teste/pino-%04d.jpg", i);
    art_cache_mark_group(NV_CACHE_ART_GROUP_HOME, u, NV_CACHE_ART_MEDIUM, 1, 0);
  }
  /* The 5 oldest are essential: the pruning has to skip them. */
  for (i = 0; i < 5; i++) {
    char u[128]; snprintf(u, sizeof u, "https://teste/antiga-%04d.jpg", i);
    art_cache_mark_group(NV_CACHE_ART_GROUP_PROFILE, u, NV_CACHE_ART_MEDIUM, 1, 0);
  }
  mtx = SDL_CreateMutex(); nMax = 4;

  /* Installation that already went through 1.4.3's one-time cleanup: without the
   * mark the background thread would erase this test cache (see clearCachePoisoned). */
  { char m[600]; FILE *fm; snprintf(m, sizeof m, "%s/.limpo-143", dir);
    fm = fopen(m, "w"); if (fm) { fputs("1\n", fm); fclose(fm); } }
  t = now(); tex_cache_dir(dir);
  printf("tex_cache_dir: %.1f ms (before: ~150 ms, synchronous scan)\n", now() - t);
  for (i = 0; i < 500 && !art_cache_native_index_ready(); i++) usleep(10000);
  assert(art_cache_native_index_ready());
  tex_cache_wait_recordings();
  printf("ok  indice em fundo: %.1f MB, teto efetivo %.0f MB\n",
         art_cache_native_index_bytes() / 1048576.0, ceilingDisk() / 1048576.0);
  assert(ceilingDisk() <= NV_CACHE_DISK_MAX && ceilingDisk() >= NV_CACHE_DISK_FLOOR);

  /* 1. Download with a slow disk: immediate delivery, file only afterwards. */
  delayMs = 400;
  pthread_create(&th, NULL, reader, NULL);
  { TexFetchTrace tr = {0, 0, 0, 0, 0}; int was = 0;
    t = now();
    request(0, "https://teste/nova.jpg");
    assert(downloadToItem(0, "https://teste/nova.jpg", dst, sizeof dst, &was, &tr) == 1);
    delivery = now() - t;
    assert(was == 1 && items[0].raw && items[0].nRaw == njpg);
    nameOfCache("https://teste/nova.jpg", fpath, sizeof fpath);
    assert(!exists(fpath));   /* THE ORDER: bytes in the decode before the file */
    s = jpeg_fast_load_mem(items[0].raw, (size_t)items[0].nRaw, 640, NULL, NULL);
    surface = now() - t;
    assert(s); SDL_FreeSurface(s);
    printf("ok  entrega ao decode %.1f ms, superficie pronta %.1f ms, gravacao simulada %d ms"
           " (persist_ms=%u; before: 863 ms)\n", delivery, surface, delayMs, tr.persistMs);
    assert(surface < delayMs / 4.0); }
  pthread_join(th, NULL);
  printf("ok  disk hit from another thread during the write: %.1f ms (before: 809 ms)\n", hitMs);
  assert(hitMs < delayMs / 4.0);

  /* 2. Same request with the write still queued: no network. */
  { int was = 1, before = downloads;
    request(1, "https://teste/nova.jpg");
    assert(downloadToItem(1, "https://teste/nova.jpg", dst, sizeof dst, &was, NULL) == 1);
    if (!exists(fpath)) assert(was == 0 && downloads == before && items[1].raw);
    puts("ok  bytes still in the queue serve the same request without going back to the network"); }
  releaseRaw(&items[0]); releaseRaw(&items[1]);

  /* 3. The write happens, in the background, and enters the index. */
  tex_cache_wait_recordings();
  { struct stat st; assert(!stat(fpath, &st) && st.st_size == njpg); }
  snprintf(cmd, sizeof cmd, "%s.fila", fpath); assert(!exists(cmd));
  puts("ok  file written later, no leftover temporary");

  /* 4. A full queue discards the write, never delays the delivery. */
  delayMs = 100;
  { double worst = 0; long descBefore = gravDiscards;
    for (i = 0; i < 60; i++) {
      char u[128]; int was = 0;
      snprintf(u, sizeof u, "https://teste/rajada-%02d.jpg", i);
      t = now();
      request(2, u);
      assert(downloadToItem(2, u, dst, sizeof dst, &was, NULL) == 1 && was == 1);
      if (now() - t > worst) worst = now() - t;
      releaseRaw(&items[2]);
    }
    printf("ok  burst of 60 with disk at %d ms/file: worst delivery %.1f ms, %ld writes discarded\n",
           delayMs, worst, gravDiscards - descBefore);
    assert(gravDiscards > descBefore && worst < delayMs / 2.0); }
  delayMs = 0;
  tex_cache_wait_recordings();

  /* 5. Pruning by the index: oldest first, essential ones stay. */
  { long erased = art_cache_native_prune(0, 8L * 1024 * 1024, 0, 0, protected, NULL);
    char old[600];
    assert(erased > 0 && art_cache_native_index_bytes() <= 6L * 1024 * 1024);
    nameOfCache("https://teste/antiga-0000.jpg", old, sizeof old); assert(exists(old));
    nameOfCache("https://teste/antiga-0005.jpg", old, sizeof old); assert(!exists(old));
    printf("ok  pruning by the index: %ld deleted, essential ones kept\n", erased); }

  snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir); assert(system(cmd) == 0);
  /* 4. #116: the slot became ANOTHER request during the download (a local icon).
   * The old art's bytes cannot go into it: the decode would draw the
   * wrong image in place of the icon. */
  { int was = 0;
    free(items[3].raw); items[3].raw = NULL; items[3].nRaw = 0;
    request(3, "art/icones/menu_home.png");
    assert(downloadToItem(3, "https://teste/outra.jpg", dst, sizeof dst, &was, NULL) == -1);
    assert(items[3].raw == NULL && items[3].nRaw == 0);
    assert(!strcmp(items[3].path_str, "art/icones/menu_home.png"));
    puts("ok  slot reaproveitado durante o download: bytes descartados, icone intacto"); }
  puts("texlento: tudo ok");
  return 0;
}
