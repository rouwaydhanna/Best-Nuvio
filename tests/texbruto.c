// The card with ANOTHER title's art (24/09/2026, owner's C9): "Resident Evil"
// showed the logo of "Searching" and "Hokum" the one of "Missing", in the row and
// in the Saved panel at the same time, with the catalog and the disk cache files
// RIGHT.
//
// The path this test redoes, with tex_cache's real functions:
//   1. the network thread downloads the logo and leaves the bytes in Item.bruto;
//   2. the panel scrolled, the request went stale, and the decode thread gives up
//      on it (giving up: VAZIO, path zeroed) — without releasing the bytes;
//   3. the VAZIO slot is the first one slotFree returns, and another title's
//      poster comes into it;
//   4. the poster is already on disk: downloadToItem finds the file and returns
//      without touching `bruto`;
//   5. the decode prefers `bruto` over the file — and decodes the LOGO into the
//      poster. The guard "is the slot still this request's?" passes, because the
//      item's path really is the poster's. The wrong texture stays in the cache
//      with the right name.
#include "../src/sdlcompat.h"
#include <SDL2/SDL_image.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../src/tex_cache.c"
#include <assert.h>
#include <stdio.h>

#define LOGO   "https://image.tmdb.org/t/p/w780/4AmlH0mEn8gL6HEmSX0QYbdItmA.png"
#define POSTER "https://images.metahub.space/poster/medium/tt35672862/img"
#define DIR    "/tmp/nuvio-texbruto-cache"

// PNG with noise, to get past the 512 bytes that hitDisk requires. `r`/`b`
// say what color it is: the logo red, the poster blue.
static SDL_Surface *image(int r, int b) {
  SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, 64, 64, 32, SDL_PIXELFORMAT_ABGR8888);
  unsigned x = 12345;
  int i;
  assert(s);
  for (i = 0; i < 64 * 64; i++) {
    unsigned char *p = (unsigned char *)s->pixels + i * 4;
    x = x * 1103515245u + 12345u;
    p[0] = r ? 200 + (x >> 16) % 50 : (x >> 16) % 20;
    p[1] = (x >> 20) % 20;
    p[2] = b ? 200 + (x >> 24) % 50 : (x >> 24) % 20;
    p[3] = 255;
  }
  return s;
}

static unsigned char *bytesPng(SDL_Surface *s, long *n) {
  const char *tmp = DIR "/tmp.png";
  unsigned char *buf;
  FILE *f;
  assert(IMG_SavePNG(s, tmp) == 0);
  f = fopen(tmp, "rb"); assert(f);
  fseek(f, 0, SEEK_END); *n = ftell(f); fseek(f, 0, SEEK_SET);
  buf = malloc((size_t)*n); assert(buf);
  assert(fread(buf, 1, (size_t)*n, f) == (size_t)*n);
  fclose(f); unlink(tmp);
  return buf;
}

static int find(const char *c) {
  int i;
  for (i = 0; i < nMax; i++) if (items[i].state != EMPTY && !strcmp(items[i].path_str, c)) return i;
  return -1;
}

static void wait_(int idx, State e) {
  int k;
  for (k = 0; k < 400; k++) {
    int ok;
    SDL_LockMutex(mtx); ok = items[idx].state == e && !items[idx].inQueueDec; SDL_UnlockMutex(mtx);
    if (ok) return;
    SDL_Delay(5);
  }
  fprintf(stderr, "slot %d didn't reach state %d (it is in %d)\n", idx, e, items[idx].state);
  assert(0);
}

int main(void) {
  SDL_Thread *dec;
  unsigned char *logo;
  long nLogo;
  int a, b;

  // The clock starts at its first reading, and 0 means "never requested".
  SDL_GetTicks(); SDL_Delay(5);
  mkdir(DIR, 0755);
  memset(items, 0, sizeof items);
  nMax = 8;
  mtx = SDL_CreateMutex(); cond = SDL_CreateCond();
  condDec = SDL_CreateCond(); condFree = SDL_CreateCond();
  running = 1;
  snprintf(dirCache, sizeof dirCache, "%s", DIR);

  { SDL_Surface *blue = image(0, 1), *red = image(1, 0);
    char fpath[600];
    nameOfCache(POSTER, fpath, sizeof fpath);
    assert(IMG_SavePNG(blue, fpath) == 0);   // the right poster, already on disk
    logo = bytesPng(red, &nLogo);          // the logo that the network delivered
    SDL_FreeSurface(blue); SDL_FreeSurface(red); }

  dec = SDL_CreateThread(threadDecode, "tex-dec", NULL);
  assert(dec);

  // 1. The logo is requested and the network thread delivers the bytes in the item.
  frameCurrent = 10;
  assert(tex_get(LOGO) == 0);
  a = find(LOGO); assert(a >= 0);
  SDL_LockMutex(mtx);
  assert(removeQueue(queue, &queueIni, queueEnd) == a);
  items[a].raw = logo; items[a].nRaw = nLogo;
  // 2. ...and the card left the screen: 8 frames and 200 ms with nobody drawing it.
  frameCurrent += NV_TEX_STALE_FRAMES + 2;
  items[a].lastRequest = SDL_GetTicks();
  SDL_UnlockMutex(mtx);
  SDL_Delay(NV_TEX_STALE_MS + 20);
  SDL_LockMutex(mtx); toDecode(a); SDL_UnlockMutex(mtx);
  wait_(a, EMPTY);
  // Whoever gives up releases the bytes. Checked only at the end, after the
  // symptom: what matters to show is the wrong poster, not the field.
  { int left_over = items[a].raw != NULL;
    printf("     bytes do logo no slot vago: %s\n", left_over ? "SIM" : "no");

  // 3. Another title's poster comes into the slot that was left vacant.
  frameCurrent++;
  assert(tex_get(POSTER) == 0);
  b = find(POSTER); assert(b == a);
  SDL_LockMutex(mtx);
  assert(removeQueue(queue, &queueIni, queueEnd) == b);
  SDL_UnlockMutex(mtx);
  // 4. Disk hit: the network thread downloads nothing.
  { char local[600]; int wasNet = 1;
    assert(downloadToItem(b, POSTER, local, sizeof local, &wasNet, NULL) == 1);
    assert(!wasNet); }
  SDL_LockMutex(mtx); toDecode(b); SDL_UnlockMutex(mtx);
  wait_(b, DECODED);

  // 5. What came out of the decode has to be the poster (blue), not the logo (red).
  { SDL_Surface *s = items[b].sup;
    unsigned char *p;
    assert(s && s->format->format == SDL_PIXELFORMAT_ABGR8888);
    p = (unsigned char *)s->pixels + (s->h / 2) * s->pitch + (s->w / 2) * 4;
    printf("     pixel do cartaz: r=%d b=%d\n", p[0], p[2]);
    assert(p[2] > 150 && p[0] < 60);
    SDL_FreeSurface(s); items[b].sup = NULL; }
  puts("ok  poster entering the free slot shows the poster, not the previous art");
  assert(!left_over);
  puts("ok  request abandoned in decode leaves no bytes in the slot"); }

  SDL_LockMutex(mtx); running = 0; SDL_CondBroadcast(condDec); SDL_UnlockMutex(mtx);
  SDL_WaitThread(dec, NULL);
  { char fpath[600]; nameOfCache(POSTER, fpath, sizeof fpath); unlink(fpath); }
  rmdir(DIR);
  puts("texbruto: tudo ok");
  return 0;
}
