// Channel PiP — the first-exit question. See pipintro.c for why.
#ifndef NV_PIPINTRO_H
#define NV_PIPINTRO_H
#include <SDL2/SDL.h>

// -1 = not decided yet (show the card), 1 = PiP on exit, 0 = closes for good.
int  pipintro_decisao(void);
// Opens the card only when the decision doesn't exist yet.
void pipintro_abrir(void);
int  pipintro_aberto(void);
void pipintro_evento(const SDL_Event *e);
void pipintro_atualizar(float dt, Uint32 agora);
void pipintro_desenhar(Uint32 agora);

#endif
