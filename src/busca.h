// Search screen, in the format of the Apple TV app: on-screen keyboard on the left,
// grid of posters on the right filtering as you type.
//
// The screen exists because on a TV device there is no physical keyboard: ALL text input
// goes through the D-pad, and that is why the choice of the keyboard's shape (grid
// versus tvOS's single line) changes the experience more than any visual
// detail. The justification for the choice is at the top of busca.c.
#ifndef NV_BUSCA_H
#define NV_BUSCA_H
#include <SDL2/SDL.h>
#include "home.h"

int  busca_iniciar(void);
void busca_evento(const SDL_Event *e);
void busca_atualizar(float dt, Uint32 agora);
void busca_desenhar(Uint32 agora);
// 1 when Back should close the screen. Back only gets here after exhausting
// what it has to undo INSIDE the search (leaving the results back to
// the keyboard); closing directly from the middle of the results loses the typed text without
// the user having asked for it.
int  busca_quer_sair(void);
void busca_encerrar(void);

// OK pressed on a poster: returns 1 ONCE and writes in
// `indiceCatalogo` the index in cat_item(). Consumes the request, like
// home_pediu_abrir.
int  busca_pediu_abrir(int *indiceCatalogo);

// Focused poster with the rectangle it occupies on screen IN THIS frame, in the same
// format that the home delivers — it is what detail_abrir needs for the card to fly
// from there instead of appearing out of nowhere. 0 if there has not yet been a frame drawn with
// focus on the results.
int  busca_item_focado(HomeItem *out);

#endif
