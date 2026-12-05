// THE LONG PRESS ON THE POSTER, from the threshold until the modal does not click by itself.
//
// Owner's report: "the button to hold the cards is too fast and ends up
// clicking twice when I hold it... it already clicks automatically when it opens the
// modal and I'm holding".
//
// These are two defects in the same gesture:
//   - the home opened the menu at NV_HOLD_FEEDBACK_MS (110 ms) instead of
//     NV_HOLD_MS, i.e. in less than an ordinary tap;
//   - the modal opens WITH THE FINGER STILL ON THE BUTTON (home.c fires at the threshold, not on
//     KEYUP), and the remote's auto-repeat turned into an immediate choice.
#include "ctxmenu.h"
#include "catalogo.h"
#include "layout.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void tecla(int tipo, int k, int repeticao) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = tipo;
  e.key.keysym.sym = k;
  e.key.repeat = repeticao;
  ctx_evento(&e);
}

int main(void) {
  CatItem c = { 0 };

  // The threshold is a single one across the whole app, and it must not go back to being short.
  assert(NV_HOLD_MS >= 700);

  snprintf(c.tipo, sizeof c.tipo, "movie");
  snprintf(c.titulo, sizeof c.titulo, "Sinners");
  snprintf(c.imdb, sizeof c.imdb, "tt31193180");
  cat_definir(&c, 1);

  // 1. THE OK THAT OPENED DOES NOT CHOOSE. While the finger does not come up, the modal stays
  //    up and no option is triggered.
  ctx_abrir(0);
  assert(ctx_aberto());
  tecla(SDL_KEYDOWN, SDLK_RETURN, 0);
  assert(ctx_aberto() && ctx_pediu_detalhes() < 0);
  tecla(SDL_KEYDOWN, SDLK_RETURN, 1);   // repeticao do controle
  assert(ctx_aberto() && ctx_pediu_detalhes() < 0);
  puts("ok  o OK que abriu o modal nao escolhe nada");

  // 2. AFTER RELEASING, a new tap chooses. "Ver detalhes" is the first
  //    option, and it closes the modal.
  tecla(SDL_KEYUP, SDLK_RETURN, 0);
  tecla(SDL_KEYDOWN, SDLK_RETURN, 0);
  assert(!ctx_aberto());
  assert(ctx_pediu_detalhes() == 0);
  puts("ok  um toque novo escolhe");

  // 3. REPEAT IS NEVER A CHOICE, not even with the modal already released.
  ctx_abrir(0);
  tecla(SDL_KEYUP, SDLK_RETURN, 0);
  tecla(SDL_KEYDOWN, SDLK_RETURN, 1);
  assert(ctx_aberto() && ctx_pediu_detalhes() < 0);
  tecla(SDL_KEYDOWN, SDLK_RETURN, 0);
  assert(!ctx_aberto() && ctx_pediu_detalhes() == 0);
  puts("ok  repeticao automatica nao escolhe");

  // 4. THE LAST OPTION RESPONDS. "On the LG it doesn't select, it skips and does
  //    nothing" — "Tirar de Continuar assistindo" is the last in the list, and it is the one
  //    that disappears when montar() shrinks. Here the focus goes down to it and the OK has
  //    to act: the resume position disappears and the modal closes.
  { CatItem c2 = *cat_item(0);
    c2.progresso = 42; c2.restanteMin = 51;
    cat_definir(&c2, 1); }
  ctx_abrir(0);
  tecla(SDL_KEYUP, SDLK_RETURN, 0);
  tecla(SDL_KEYDOWN, SDLK_DOWN, 0);
  tecla(SDL_KEYDOWN, SDLK_DOWN, 0);
  tecla(SDL_KEYDOWN, SDLK_DOWN, 0);   // Ver detalhes -> biblioteca -> assistido -> retomada
  tecla(SDL_KEYDOWN, SDLK_RETURN, 0);
  assert(!ctx_aberto());
  assert(cat_item(0)->progresso == 0);
  puts("ok  a ultima opcao do modal responde ao OK");

  puts("hold: tudo ok");
  return 0;
}
