// WHAT'S NEW IN 1.4.8 card — the live color preview (three package titles
// swapping color) and the version's changes in five short groups.
#ifndef NV_NOVIDADES148_H
#define NV_NOVIDADES148_H
#include <SDL2/SDL.h>

// Package art folder (the same as app_iniciar): the preview uses background and logo
// of three of its titles, with no network.
void novidades148_dir(const char *dirArte);
void novidades148_primeira_vez(void);
int  novidades148_aberto(void);
void novidades148_evento(const SDL_Event *e);
void novidades148_atualizar(float dt, Uint32 agora);
void novidades148_desenhar(Uint32 agora);
void novidades148_abrir(void);

// What the card asked for on closing, only once: the caller opens the screen.
#define N148_PEDIU_NADA        0
#define N148_PEDIU_COR         1   // Settings, on the "Cor de destaque" line
#define N148_PEDIU_VELOCIDADE  2   // Diagnostic, straight to the speed test
int  novidades148_pedido(void);

// For testing: 1 when the palettes of the three titles have already arrived.
int  novidades148_previa_pronta(void);

#endif
