// Library screen: tabs at the top and a grid of posters below.
//
// It is the only screen of the app where the content is a user's SET, not an
// editorial showcase. That is why the tabs are not decoration: "Minha Lista" and
// "Comprados" exist on the device as account state and change during use,
// and the screen needs to stay legible when that set is empty.
#ifndef NV_BIBLIOTECA_H
#define NV_BIBLIOTECA_H
#include <SDL2/SDL.h>

int  biblioteca_iniciar(void);
void biblioteca_evento(const SDL_Event *e);
void biblioteca_atualizar(float dt, Uint32 agora);
void biblioteca_desenhar(Uint32 agora);
int  biblioteca_quer_sair(void);   // 1 when Back should close the screen
void biblioteca_encerrar(void);

// OK pressed on a poster: consumes the request and returns 1, writing in
// *indiceCatalogo the index of the item IN THE CATALOG (not the position in the grid — the
// grid is filtered, and whoever opens the detail needs the real item).
int  biblioteca_pediu_abrir(int *indiceCatalogo);

// Account state, in memory. Exposed because whoever marks a title is the detail screen
// (the "+" button), not the library: without this the "Minha Lista" tab could only
// be fed from inside this module, and the detail's "+" would have
// nowhere to write.
int  biblioteca_na_lista(int indiceCatalogo);
void biblioteca_alternar_lista(int indiceCatalogo);
int  biblioteca_comprado(int indiceCatalogo);

#endif
