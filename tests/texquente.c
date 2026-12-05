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

static void limpar(void) {
  memset(itens, 0, sizeof itens);
  nMax = 8; quadroAtual = 100; bytesUsados = 0;
  tex_despejos = 0; tex_despejos_quentes = 0;
}

// A READY of 100x100 (40 KB, no pyramid so the math comes out round: w>=1024
// has none, so it uses 1024x10). `tex` is 0 on purpose: the test has no GL
// context and glDeleteTextures only runs when there is a texture.
static void pronto(int i, unsigned long uso, unsigned long quadro) {
  itens[i].estado = PRONTO; itens[i].uso = uso; itens[i].ultimoQuadro = quadro;
  itens[i].w = 1024; itens[i].h = 10;
  snprintf(itens[i].caminho, sizeof itens[i].caminho, "a%d", i);
  bytesUsados += bytesTextura(1024, 10);
}

int main(void) {
  // 1. COLD GOES OUT BEFORE HOT, even with a higher `uso`. Item 0 is the oldest
  //    by `uso` (the row's first card) but was drawn in this frame; 1 was drawn
  //    10 frames ago. 1 goes out.
  limpar();
  pronto(0, 1, 100);
  pronto(1, 50, 90);
  pronto(2, 60, 99);
  assert(despejar(0) == 1);
  assert(itens[1].estado == VAZIO);
  assert(tex_despejos == 1 && tex_despejos_quentes == 0);
  puts("ok  frio sai antes do quente, mesmo com uso maior");

  // 2. ENTRE FRIOS, LRU de sempre.
  limpar();
  pronto(0, 5, 10); pronto(1, 3, 10); pronto(2, 9, 10);
  assert(despejar(0) == 1);
  puts("ok  entre frios continua LRU");

  // 3. ONLY HOT ONES: podar() does NOT evict (it blows the budget for one frame
  //    instead of erasing the screen), and slotLivre() evicts the LRU and COUNTS
  //    it as hot.
  limpar();
  pronto(0, 7, 100); pronto(1, 2, 99); pronto(2, 9, 100);
  assert(despejar(0) == -1);
  assert(itens[1].estado == PRONTO);
  orcamento = 1; podar();
  assert(itens[0].estado == PRONTO && itens[1].estado == PRONTO && itens[2].estado == PRONTO);
  assert(tex_despejos == 0);
  assert(despejar(1) == 1);
  assert(tex_despejos == 1 && tex_despejos_quentes == 1);
  puts("ok  so quentes: podar segura, slotLivre forca e conta");

  // 4. THE PREVIOUS FRAME is still hot (bombear runs before the frame
  //    advances); two back is not.
  limpar();
  pronto(0, 1, 99); pronto(1, 2, 98);
  assert(despejar(0) == 1);
  puts("ok  quente = este quadro ou o anterior");

  // 5. UNDONE PROMOTION returns READY with the small texture, without VAZIO and
  //    without touching bytesUsados — before this it became VAZIO with the
  //    orphaned texture and its bytes summed forever.
  limpar();
  pronto(0, 1, 100);
  itens[0].tex = 77; itens[0].limite = 1920; itens[0].estado = PENDENTE;
  itens[0].urgente = 1;
  { long antes = bytesUsados;
    desistir(0);
    assert(itens[0].estado == PRONTO && itens[0].tex == 77);
    assert(itens[0].urgente == 0 && itens[0].caminho[0] == 'a');
    assert(bytesUsados == antes); }
  puts("ok  promocao desfeita volta a PRONTO com a textura antiga");

  // 6. PEDIDO NOVO desfeito vira VAZIO, como sempre foi.
  limpar();
  itens[0].estado = PENDENTE; snprintf(itens[0].caminho, 8, "x");
  desistir(0);
  assert(itens[0].estado == VAZIO && itens[0].caminho[0] == 0);
  puts("ok  pedido novo desfeito vira VAZIO");

  // 7. THE DRAWING RECEIVES THE OLD TEXTURE DURING THE PROMOTION when it has at
  //    least half the requested width (poster 288 -> open card 544), and NOT when
  //    it is a thumbnail (128 -> hero 1920: it would be a full-screen blur;
  //    there the right thing is to wait, as before).
  limpar();
  mtx = SDL_CreateMutex(); cond = SDL_CreateCond();
  pronto(0, 1, 100); itens[0].tex = 77; itens[0].limite = 288; itens[0].w = 288;
  itens[0].hash = hashCaminho(itens[0].caminho);
  assert(tex_obter_limite("a0", 288, 0, 0) == 77);
  // Promotes to 544: goes back to PENDENTE (the queue receives) and the drawing CONTINUES with the 77.
  assert(tex_obter_limite("a0", 544, 0, 0) == 77);
  assert(itens[0].estado == PENDENTE && itens[0].limite == 544);
  assert(tex_obter_limite("a0", 544, 0, 0) == 77);
  assert(tex_aspecto("a0") > 20.0f);    // 288/10, mesmo PENDENTE
  // 128 thumbnail requested as hero: no texture until the big one arrives.
  limpar();
  pronto(1, 1, 100); itens[1].tex = 78; itens[1].limite = 128; itens[1].w = 128;
  itens[1].hash = hashCaminho(itens[1].caminho);
  assert(tex_obter_limite("a1", 1920, 1, 0) == 0);
  assert(itens[1].estado == PENDENTE && itens[1].tex == 78);
  puts("ok  promocao: textura antiga serve se tem metade da largura; miniatura nao");

  // 8. COLD PASS-THROUGH ART BEYOND THREE GOES OUT BEFORE THE POSTER, even though
  //    it is more recent by `uso`. Two heroes (limit 1920) and two sequence
  //    frames (passenger) cold, plus a very old cold poster: the oldest
  //    pass-through goes out, the poster stays. With three pass-through ones, it
  //    goes back to ordinary LRU and the old poster goes out.
  limpar();
  pronto(0, 1, 10);                       // poster, the oldest of all
  pronto(1, 20, 10); itens[1].limite = 1920;
  pronto(2, 30, 10); itens[2].passageiro = 1;
  pronto(3, 40, 10); itens[3].limite = 1920;
  pronto(4, 50, 10); itens[4].passageiro = 1;
  assert(despejar(0) == 1);
  assert(itens[0].estado == PRONTO);
  assert(despejar(0) == 0);
  puts("ok  arte de passagem fria alem de tres sai antes do cartaz");

  // 9. tex_obter_passageira MARKS the slot; tex_obter_larg does not.
  limpar();
  assert(tex_obter_passageira("q1", 480) == 0);
  assert(tex_obter_larg("c1", 212) == 0);
  { int q = -1, c = -1;
    for (int i = 0; i < nMax; i++) {
      if (!strcmp(itens[i].caminho, "q1")) q = i;
      if (!strcmp(itens[i].caminho, "c1")) c = i;
    }
    assert(q >= 0 && itens[q].passageiro == 1);
    assert(c >= 0 && itens[c].passageiro == 0); }
  puts("ok  passageira marca o slot; cartaz nao");

  // 10. PROMOTION WITH THE QUEUE FULL TRIES AGAIN ON THE NEXT REQUEST.
  //
  // THE DEFECT this case pins down: `limite` was written on the REQUEST and the
  // re-decode was only queued if there was room in the queue at that instant.
  // With no room, the request fell on the floor with `limite` already at 1920 —
  // and the promotion condition (`limite > itens[i].limite`) was never true
  // again. The hero stayed with the poster's texture stretched until the item was
  // evicted, which on a home that does not evict is the whole session.
  limpar();
  mtx = SDL_CreateMutex(); cond = SDL_CreateCond();
  pronto(0, 1, 100); itens[0].tex = 91;
  itens[0].w = 544; itens[0].limite = 544; itens[0].tetoUsado = 544;
  itens[0].fonteW = 1920;   // the source has more pixels: promoting is worth it
  itens[0].hash = hashCaminho(itens[0].caminho);
  filaIni = 0; filaFim = MAX_FILA - 1;   // cheia: (filaFim+1)%MAX_FILA == filaIni
  // No room: the drawing continues with the small texture (better than gray) and
  // the item stays READY — nothing was queued.
  assert(tex_obter_limite("a0", 1920, 1, 0) == 91);
  assert(itens[0].estado == PRONTO);
  filaIni = 0; filaFim = 0;              // fila vazia de novo
  // With room, the SAME request queues. The return becomes 0 because 544 does not
  // reach half of 1920: see case 7 — a thumbnail stretched to full screen is
  // worse than waiting for the crossfade.
  assert(tex_obter_limite("a0", 1920, 1, 0) == 0);
  assert(itens[0].estado == PENDENTE);
  puts("ok  promocao com fila cheia tenta de novo no pedido seguinte");

  // 11. EXHAUSTED SOURCE IS NOT RE-DECODED. A Cinemeta poster with 250px of
  //     origin requested at 320: redoing it would return the same 250.
  limpar();
  mtx = SDL_CreateMutex(); cond = SDL_CreateCond();
  pronto(1, 1, 100); itens[1].tex = 92;
  itens[1].w = 250; itens[1].limite = 250; itens[1].tetoUsado = 250;
  itens[1].fonteW = 250;
  itens[1].hash = hashCaminho(itens[1].caminho);
  filaIni = 0; filaFim = 0;
  assert(tex_obter_limite("a1", 320, 0, 0) == 92);
  assert(itens[1].estado == PRONTO);
  puts("ok  fonte esgotada nao vira decode novo");

  puts("texquente: tudo ok");
  return 0;
}
