// The texture cache queue: the URGENT one jumps, the rest keep their order.
//
// WHY THIS TEST EXISTS. @rawldon's #55 measured `[hero] arte atrasada
// chegou em 12249 ms (prazo e 400)` with `pend=17` in the log panel: the art
// that fills the whole screen waited behind seventeen thumbnails because the
// queue was pure FIFO. A queue's order is the kind of thing that breaks silently
// — there is no screen that shows "the hero jumped" —, so it is exercised here.
#include "../src/sdlcompat.h"
#include <SDL2/SDL_image.h>
#include <unistd.h>

static SDL_mutex *raceMtx;
static SDL_cond *raceCond;
static int racePopped;
static int raceRelease;

static void nv_tex_test_after_pop(void) {
  SDL_LockMutex(raceMtx);
  racePopped = 1;
  SDL_CondSignal(raceCond);
  while (!raceRelease) SDL_CondWait(raceCond, raceMtx);
  SDL_UnlockMutex(raceMtx);
}

#define NV_TEX_TEST_AFTER_POP nv_tex_test_after_pop
#include "../src/tex_cache.c"
#include <assert.h>
#include <stdio.h>

static void fill(int *f, int *ini, int *end_pos, const int *idx, int n) {
  int k;
  *ini = *end_pos = 0;
  for (k = 0; k < MAX_ITEMS_ABS; k++) items[k].urgent = 0;
  for (k = 0; k < n; k++) { f[*end_pos] = idx[k]; *end_pos = (*end_pos + 1) % MAX_QUEUE; }
}

static void prepareApi(void) {
  memset(items, 0, sizeof items);
  nMax = 8;
  queueIni = queueEnd = 0;
  decIni = decEnd = 0;
  mtx = SDL_CreateMutex();
  cond = SDL_CreateCond();
  condDec = SDL_CreateCond();
  condFree = SDL_CreateCond();
  running = 1;
  assert(mtx && cond && condDec && condFree);
}

static int itemByName(const char *name_str) {
  int i;
  for (i = 0; i < nMax; i++)
    if (!strcmp(items[i].path_str, name_str)) return i;
  return -1;
}

static void clearApi(void) {
  running = 0;
  SDL_DestroyCond(condFree);
  SDL_DestroyCond(condDec);
  SDL_DestroyCond(cond);
  SDL_DestroyMutex(mtx);
  condFree = condDec = cond = NULL;
  mtx = NULL;
}

int main(void) {
  int f[MAX_QUEUE], ini, end_pos, k;
  int order[6] = { 10, 11, 12, 13, 14, 15 };

  // 1. WITHOUT AN URGENT ONE IT IS FIFO, which is the usual behavior.
  fill(f, &ini, &end_pos, order, 6);
  for (k = 0; k < 6; k++) assert(removeQueue(f, &ini, end_pos) == order[k]);
  assert(ini == end_pos);
  puts("ok  without an urgent one the queue stays FIFO");

  // 2. THE URGENT ONE IN THE MIDDLE GOES FIRST, and the others keep arrival order.
  //    It is the order that makes the row appear from left to right.
  fill(f, &ini, &end_pos, order, 6);
  items[13].urgent = 1;
  assert(removeQueue(f, &ini, end_pos) == 13);
  { int expected[5] = { 10, 11, 12, 14, 15 };
    for (k = 0; k < 5; k++) assert(removeQueue(f, &ini, end_pos) == expected[k]); }
  puts("ok  urgente do meio fura e o resto mantem a ordem");

  // 3. URGENT AT THE HEAD does not shuffle anything.
  fill(f, &ini, &end_pos, order, 6);
  items[10].urgent = 1;
  for (k = 0; k < 6; k++) assert(removeQueue(f, &ini, end_pos) == order[k]);
  puts("ok  urgent at the head goes out as it would");

  // 4. The LAST in the queue jumps too — it is the case of #55: the hero is
  //    requested AFTER the row's posters that were already in the queue.
  fill(f, &ini, &end_pos, order, 6);
  items[15].urgent = 1;
  assert(removeQueue(f, &ini, end_pos) == 15);
  { int expected[5] = { 10, 11, 12, 13, 14 };
    for (k = 0; k < 5; k++) assert(removeQueue(f, &ini, end_pos) == expected[k]); }
  puts("ok  urgente no fim fura a fila inteira");

  // 5. TWO URGENT ONES go out before the ordinary ones and among themselves
  //    respect arrival.
  fill(f, &ini, &end_pos, order, 6);
  items[12].urgent = 1; items[14].urgent = 1;
  assert(removeQueue(f, &ini, end_pos) == 12);
  assert(removeQueue(f, &ini, end_pos) == 14);
  { int expected[4] = { 10, 11, 13, 15 };
    for (k = 0; k < 4; k++) assert(removeQueue(f, &ini, end_pos) == expected[k]); }
  puts("ok  two urgent ones go out in arrival order among themselves");

  // 6. THE QUEUE THAT WRAPPED AROUND in the circular vector. The classic bug of
  //    this kind of code lives here: with ini > fim the "pull forward" crosses
  //    zero.
  { int idx[4] = { 20, 21, 22, 23 };
    ini = end_pos = MAX_QUEUE - 2;
    for (k = 0; k < MAX_ITEMS_ABS; k++) items[k].urgent = 0;
    for (k = 0; k < 4; k++) { f[end_pos] = idx[k]; end_pos = (end_pos + 1) % MAX_QUEUE; }
    assert(ini > end_pos);                 // really wrapped around
    items[23].urgent = 1;             // the last one, already past zero
    assert(removeQueue(f, &ini, end_pos) == 23);
    { int expected[3] = { 20, 21, 22 };
      for (k = 0; k < 3; k++) assert(removeQueue(f, &ini, end_pos) == expected[k]); }
    assert(ini == end_pos); }
  puts("ok  circular queue that wrapped around also reorders correctly");

  // 7. AUTOMATIC BACKGROUND IS NOT AN URGENT HERO. This uses tex_cache's real
  // functions, instead of copying the policy into a fixture: the prefetch path
  // (`tex_get`) goes into the network queue; the local path goes straight to
  // the decode queue, without taking a network worker or blocking the UI.
  prepareApi();
  assert(tex_get("/app/art/icones/menu.png") == 0);
  assert(tex_get("https://catalogo/fundo-auto.jpg") == 0);
  { int icon = itemByName("/app/art/icones/menu.png");
    int autoBg = itemByName("https://catalogo/fundo-auto.jpg");
    assert(icon >= 0 && autoBg >= 0);
    assert(!items[icon].urgent && !items[autoBg].urgent);
    assert(items[icon].localDirect && items[icon].inQueueDec);
    assert(!items[autoBg].localDirect);
    assert(removeQueue(queueDec, &decIni, decEnd) == icon);
    items[icon].inQueueDec = 0;
    assert(removeQueue(queue, &queueIni, queueEnd) == autoBg); }
  clearApi();
  puts("ok  prefetch de fundo automatico cede aos icones locais");

  // 8. PROMOTION ONLY AFTER THE PREFETCH IS READY. The hero request that raises
  // the quality of a reserve already present remains normal: even if an icon
  // comes in afterwards, the reserve does not gain artificial priority.
  prepareApi();
  assert(tex_get("https://catalogo/fundo-auto.jpg") == 0);
  { int autoBg = itemByName("https://catalogo/fundo-auto.jpg");
    assert(autoBg >= 0);
    items[autoBg].state = READY;
    items[autoBg].tex = 42;
    items[autoBg].w = 640;
    items[autoBg].h = 360;
    items[autoBg].ceilingUsed = 640;
    items[autoBg].sourceW = 1920;
    assert(tex_get_hero("https://catalogo/fundo-auto.jpg") == 0);
    assert(!items[autoBg].urgent);
    assert(items[autoBg].state == PENDING);
    assert(removeQueue(queue, &queueIni, queueEnd) == autoBg); }
  clearApi();
  puts("ok  promotion of the automatic background to hero stays normal");

  // 9. CUSTOM ART KEEPS THE HERO PRIORITY. The fix does not change the image
  // chosen by the account: when it asks for hero directly, it keeps jumping
  // ahead of the posters' queue.
  prepareApi();
  assert(tex_get("/app/art/icones/menu.png") == 0);
  assert(tex_get_hero("https://conta/fundo-custom.jpg") == 0);
  { int custom = itemByName("https://conta/fundo-custom.jpg");
    int icon = itemByName("/app/art/icones/menu.png");
    assert(custom >= 0 && icon >= 0 && items[custom].urgent);
    assert(removeQueue(queue, &queueIni, queueEnd) == custom);
    assert(items[icon].localDirect && items[icon].inQueueDec);
    assert(removeQueue(queueDec, &decIni, decEnd) == icon); }
  clearApi();
  puts("ok  fundo customizado continua urgente");

  // 10. FULL LOCAL DOES NOT BLOCK. The item stays PENDENTE without duplicating
  // the queue; when a slot opens, the next request puts it in exactly once.
  prepareApi();
  decIni = 0; decEnd = MAX_QUEUE - 1;
  assert(tex_get("/app/art/icones/menu.png") == 0);
  { int icon = itemByName("/app/art/icones/menu.png");
    assert(icon >= 0 && items[icon].localDirect && !items[icon].inQueueDec);
    decIni = decEnd = 0;
    assert(tex_get("/app/art/icones/menu.png") == 0);
    assert(items[icon].inQueueDec);
    assert(removeQueue(queueDec, &decIni, decEnd) == icon); }
  clearApi();
  puts("ok  local doesn't wait for a full queue and requeues without duplicating");

  // 11. THE DECODER IN PROGRESS ALSO BLOCKS DUPLICATION. The barrier sits between
  // the removal from the queue and the reading of the BMP: while the thread is
  // stopped with PENDENTE, several UI requests must observe the same active
  // work, and not create a second decode entry.
  {
    const char *path = "/tmp/nuvio-texfila-race.bmp";
    SDL_Surface *bmp = SDL_CreateRGBSurface(0, 8, 8, 32,
                                             0x00ff0000, 0x0000ff00,
                                             0x000000ff, 0xff000000);
    SDL_Thread *worker;
    int idx, q;
    assert(bmp);
    SDL_FillRect(bmp, NULL, SDL_MapRGBA(bmp->format, 31, 97, 211, 255));
    assert(SDL_SaveBMP(bmp, path) == 0);
    SDL_FreeSurface(bmp);
    prepareApi();
    raceMtx = SDL_CreateMutex(); raceCond = SDL_CreateCond();
    assert(raceMtx && raceCond);
    racePopped = 0; raceRelease = 0;
    dirCache[0] = 0;
    assert(tex_get(path) == 0);
    idx = itemByName(path);
    assert(idx >= 0 && items[idx].inQueueDec);
    worker = SDL_CreateThread(threadDecode, "tex-race", NULL);
    assert(worker);
    SDL_LockMutex(raceMtx);
    while (!racePopped) SDL_CondWait(raceCond, raceMtx);
    SDL_UnlockMutex(raceMtx);
    for (q = 0; q < 8; q++) assert(tex_get(path) == 0);
    SDL_LockMutex(mtx);
    assert(decIni == decEnd);
    assert(items[idx].inQueueDec);
    SDL_UnlockMutex(mtx);
    SDL_LockMutex(raceMtx);
    raceRelease = 1; SDL_CondSignal(raceCond);
    SDL_UnlockMutex(raceMtx);
    SDL_Delay(50);
    SDL_LockMutex(mtx); running = 0; SDL_CondSignal(condDec); SDL_UnlockMutex(mtx);
    SDL_WaitThread(worker, NULL);
    SDL_LockMutex(mtx);
    assert(items[idx].state == DECODED);
    assert(!items[idx].inQueueDec);
    assert(items[idx].sup != NULL);
    SDL_FreeSurface(items[idx].sup); items[idx].sup = NULL;
    SDL_UnlockMutex(mtx);
    SDL_DestroyCond(raceCond); SDL_DestroyMutex(raceMtx);
    raceCond = NULL; raceMtx = NULL;
    clearApi();
    unlink(path);
  }
  puts("ok  active decoder keeps a single entry under repeated requests");

  puts("texfila: tudo ok");
  return 0;
}
