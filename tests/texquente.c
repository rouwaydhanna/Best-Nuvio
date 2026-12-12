// The texture cache eviction: HOT art (on screen) goes out last, and a
// promotion that does not finish gives back the small texture instead of losing it.
//
// WHY THIS TEST EXISTS. LG log of 16/09/2026: texturas=152 at 95.9 MB of 96 in
// almost every sample — the cache lived at the ceiling. The raw LRU picked the
// lowest `uso` among the READY ones, and the first card drawn in a frame is
// always the one with the lowest `uso` among the VISIBLE ones: each art that came
// in evicted one that was on screen, the drawing asked for it again, and the
// cycle was the "flicker" the owner reported. No screen shows "I evicted what you
// are looking at"; the rule is only proved here.
#include "../src/tex_cache.c"
#include <assert.h>
#include <stdio.h>

static void clear(void) {
  memset(items, 0, sizeof items);
  nMax = 8; frameCurrent = 100; bytesUsed = 0;
  tex_dumps = 0; tex_dumps_hot = 0;
}

// A READY of 100x100 (40 KB, no pyramid so the math comes out round: w>=1024
// has none, so it uses 1024x10). `tex` is 0 on purpose: the test has no GL
// context and glDeleteTextures only runs when there is a texture.
static void ready(int i, unsigned long use, unsigned long frame_) {
  items[i].state = READY; items[i].use = use; items[i].lastFrame = frame_;
  items[i].w = 1024; items[i].h = 10;
  snprintf(items[i].path_str, sizeof items[i].path_str, "a%d", i);
  bytesUsed += bytesTexture(1024, 10);
}

int main(void) {
  // 1. COLD GOES OUT BEFORE HOT, even with a higher `uso`. Item 0 is the oldest
  //    by `uso` (the row's first card) but was drawn in this frame; 1 was drawn
  //    10 frames ago. 1 goes out.
  clear();
  ready(0, 1, 100);
  ready(1, 50, 90);
  ready(2, 60, 99);
  assert(dump(0) == 1);
  assert(items[1].state == EMPTY);
  assert(tex_dumps == 1 && tex_dumps_hot == 0);
  puts("ok  cold goes out before hot, even with more use");

  // 2. ENTRE FRIOS, LRU de sempre.
  clear();
  ready(0, 5, 10); ready(1, 3, 10); ready(2, 9, 10);
  assert(dump(0) == 1);
  puts("ok  entre frios continua LRU");

  // 3. ONLY HOT ONES: prune() does NOT evict (it blows the budget for one frame
  //    instead of erasing the screen), and slotFree() evicts the LRU and COUNTS
  //    it as hot.
  clear();
  ready(0, 7, 100); ready(1, 2, 99); ready(2, 9, 100);
  assert(dump(0) == -1);
  assert(items[1].state == READY);
  budget = 1; prune();
  assert(items[0].state == READY && items[1].state == READY && items[2].state == READY);
  assert(tex_dumps == 0);
  assert(dump(1) == 1);
  assert(tex_dumps == 1 && tex_dumps_hot == 1);
  puts("ok  so quentes: podar segura, slotLivre forca e conta");

  // 4. THE PREVIOUS FRAME is still hot (bombear runs before the frame
  //    advances); two back is not.
  clear();
  ready(0, 1, 99); ready(1, 2, 98);
  assert(dump(0) == 1);
  puts("ok  quente = este quadro ou o anterior");

  // 5. UNDONE PROMOTION returns READY with the small texture, without VAZIO and
  //    without touching bytesUsed — before this it became VAZIO with the
  //    orphaned texture and its bytes summed forever.
  clear();
  ready(0, 1, 100);
  items[0].tex = 77; items[0].limit = 1920; items[0].state = PENDING;
  items[0].urgent = 1;
  { long before = bytesUsed;
    giveup(0);
    assert(items[0].state == READY && items[0].tex == 77);
    assert(items[0].urgent == 0 && items[0].path_str[0] == 'a');
    assert(bytesUsed == before); }
  puts("ok  undone promotion goes back to READY with the old texture");

  // 6. An undone NEW REQUEST becomes VAZIO, as it always did.
  clear();
  items[0].state = PENDING; snprintf(items[0].path_str, 8, "x");
  giveup(0);
  assert(items[0].state == EMPTY && items[0].path_str[0] == 0);
  puts("ok  undone new request becomes VAZIO");

  // 7. THE DRAWING RECEIVES THE OLD TEXTURE DURING THE PROMOTION when it has at
  //    least half the requested width (poster 288 -> open card 544), and NOT when
  //    it is a thumbnail (128 -> hero 1920: it would be a full-screen blur;
  //    there the right thing is to wait, as before).
  clear();
  mtx = SDL_CreateMutex(); cond = SDL_CreateCond();
  ready(0, 1, 100); items[0].tex = 77; items[0].limit = 288; items[0].w = 288;
  items[0].hash = hashPath(items[0].path_str);
  assert(tex_get_limit("a0", 288, 0, 0) == 77);
  // Promotes to 544: goes back to PENDENTE (the queue receives) and the drawing CONTINUES with the 77.
  assert(tex_get_limit("a0", 544, 0, 0) == 77);
  assert(items[0].state == PENDING && items[0].limit == 544);
  assert(tex_get_limit("a0", 544, 0, 0) == 77);
  assert(tex_aspect("a0") > 20.0f);    // 288/10, mesmo PENDENTE
  // 128 thumbnail requested as hero: no texture until the big one arrives.
  clear();
  ready(1, 1, 100); items[1].tex = 78; items[1].limit = 128; items[1].w = 128;
  items[1].hash = hashPath(items[1].path_str);
  assert(tex_get_limit("a1", 1920, 1, 0) == 0);
  assert(items[1].state == PENDING && items[1].tex == 78);
  puts("ok  promotion: old texture serves if it has half the width; thumbnail doesn't");

  // 8. COLD PASS-THROUGH ART BEYOND THREE GOES OUT BEFORE THE POSTER, even though
  //    it is more recent by `uso`. Two heroes (limit 1920) and two sequence
  //    frames (passenger) cold, plus a very old cold poster: the oldest
  //    pass-through goes out, the poster stays. With three pass-through ones, it
  //    goes back to ordinary LRU and the old poster goes out.
  clear();
  ready(0, 1, 10);                       // poster, the oldest of all
  ready(1, 20, 10); items[1].limit = 1920;
  ready(2, 30, 10); items[2].transient = 1;
  ready(3, 40, 10); items[3].limit = 1920;
  ready(4, 50, 10); items[4].transient = 1;
  assert(dump(0) == 1);
  assert(items[0].state == READY);
  assert(dump(0) == 0);
  puts("ok  cold passing art beyond three goes out before the poster");

  // 9. tex_get_transient MARKS the slot; tex_get_larg does not.
  clear();
  assert(tex_get_transient("q1", 480) == 0);
  assert(tex_get_larg("c1", 212) == 0);
  { int q = -1, c = -1;
    for (int i = 0; i < nMax; i++) {
      if (!strcmp(items[i].path_str, "q1")) q = i;
      if (!strcmp(items[i].path_str, "c1")) c = i;
    }
    assert(q >= 0 && items[q].transient == 1);
    assert(c >= 0 && items[c].transient == 0); }
  puts("ok  passing art marks the slot; poster doesn't");

  // 10. PROMOTION WITH THE QUEUE FULL TRIES AGAIN ON THE NEXT REQUEST.
  //
  // THE DEFECT this case pins down: `limite` was written on the REQUEST and the
  // re-decode was only queued if there was room in the queue at that instant.
  // With no room, the request fell on the floor with `limite` already at 1920 —
  // and the promotion condition (`limite > itens[i].limite`) was never true
  // again. The hero stayed with the poster's texture stretched until the item was
  // evicted, which on a home that does not evict is the whole session.
  clear();
  mtx = SDL_CreateMutex(); cond = SDL_CreateCond();
  ready(0, 1, 100); items[0].tex = 91;
  items[0].w = 544; items[0].limit = 544; items[0].ceilingUsed = 544;
  items[0].sourceW = 1920;   // the source has more pixels: promoting is worth it
  items[0].hash = hashPath(items[0].path_str);
  queueIni = 0; queueEnd = MAX_QUEUE - 1;   // cheia: (queueEnd+1)%MAX_QUEUE == queueIni
  // No room: the drawing continues with the small texture (better than gray) and
  // the item stays READY — nothing was queued.
  assert(tex_get_limit("a0", 1920, 1, 0) == 91);
  assert(items[0].state == READY);
  queueIni = 0; queueEnd = 0;              // fila vazia de novo
  // With room, the SAME request queues. The return becomes 0 because 544 does not
  // reach half of 1920: see case 7 — a thumbnail stretched to full screen is
  // worse than waiting for the crossfade.
  assert(tex_get_limit("a0", 1920, 1, 0) == 0);
  assert(items[0].state == PENDING);
  puts("ok  promotion with a full queue tries again on the next request");

  // 11. EXHAUSTED SOURCE IS NOT RE-DECODED. A Cinemeta poster with 250px of
  //     origin requested at 320: redoing it would return the same 250.
  clear();
  mtx = SDL_CreateMutex(); cond = SDL_CreateCond();
  ready(1, 1, 100); items[1].tex = 92;
  items[1].w = 250; items[1].limit = 250; items[1].ceilingUsed = 250;
  items[1].sourceW = 250;
  items[1].hash = hashPath(items[1].path_str);
  queueIni = 0; queueEnd = 0;
  assert(tex_get_limit("a1", 320, 0, 0) == 92);
  assert(items[1].state == READY);
  puts("ok  exhausted source doesn't become a new decode");

  puts("texquente: tudo ok");
  return 0;
}
