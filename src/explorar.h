// Explorar: the sky of the person's stories. What they watched becomes a star,
// what the stories have in common becomes a line, and between two stars the
// next one is born. The data comes from mapa.c (local catalog at once, TMDB on
// a thread, with cache); this module only draws and navigates.
#ifndef NV_EXPLORAR_H
#define NV_EXPLORAR_H

#include <SDL2/SDL.h>

void explorar_iniciar(void);
void explorar_encerrar(void);
void explorar_evento(const SDL_Event *e);
void explorar_atualizar(float dt, Uint32 agora);
void explorar_desenhar(Uint32 agora);

// Navigation flags in the same contract as the other screens: reading consumes
// the request, avoiding reopening the detail or the side bar on every frame.
int explorar_quer_sair(void);
int explorar_pediu_abrir(int *indice);

#endif
