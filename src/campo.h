// ONE PLAIN TEXT FIELD typed with the TV's own keyboard (LG's on-screen
// keyboard via SDL_StartTextInput), for long values such as an API key where
// the app's D-pad grid (teclado.c) is the wrong tool. Roro asked for exactly
// this after the grid kept popping LG's keyboard up without taking its text.
//
// The field accepts typed text by every path SDL may use on the TV:
// SDL_TEXTINPUT, SDL_TEXTEDITING (text still being composed) and plain
// printable key presses, plus Ctrl+V from a USB keyboard. The log line
// "[campo] teclado entrega por ..." tells which one the TV really used.
#ifndef NV_CAMPO_H
#define NV_CAMPO_H
#include <SDL2/SDL.h>

#define CAMPO_MAX 200
enum { CAMPO_NADA = 0, CAMPO_PRONTO, CAMPO_CANCELOU };

// `ocultar`: a secret; only its start and end are drawn.
void campo_abrir(const char *titulo, const char *dica, int max, int ocultar);
int  campo_aberto(void);
void campo_evento(const SDL_Event *e);
void campo_atualizar(float dt);
void campo_desenhar(Uint32 agora);
int  campo_resultado(void);      // consumed on read, like teclado_resultado
const char *campo_texto(void);
#endif
