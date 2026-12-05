// FIRST-TIME EXPLAINER of "Salvos", shown only once after this update.
//
// Why it exists: the BLUE key changed owners. Whoever already used the app
// opened the "Sua atividade" panel with it; from now on it opens "Salvos".
// Changing a shortcut's destination without warning is the fastest way for the
// person to think the app broke — they press it, see something else, and have
// no way to find out where what used to be there went.
//
// It also asks the ONLY question the app cannot answer on its own: where the
// "+" should write to. See the note in salvosintro.c — the two options are not
// equivalent in this app, and the text on screen says so.
//
// It follows the pattern of registro_aviso_primeira_vez (registro.c): the mark
// is only written AFTER the card has been seen and answered. If the app dies
// with it on screen, it comes back — which is right.
#ifndef NV_SALVOSINTRO_H
#define NV_SALVOSINTRO_H
#include <SDL2/SDL.h>

// Decides whether the explainer should appear, reading the mark on disk. Call
// when the app is already on the home and already has a data folder; it is
// cheap and idempotent (it decides once per process).
void sintro_primeira_vez(void);

int  sintro_aberto(void);
void sintro_evento(const SDL_Event *e);
void sintro_atualizar(float dt, Uint32 agora);
void sintro_desenhar(Uint32 agora);
// THE BUTTON THAT OPENS IT, drawn: blue disc on the LG, top half of the channel
// rocker on the Samsung. The notices toast uses the same drawing — the same
// key, the same glyph, everywhere that names it.
void sintro_tecla_atalho(float x, float y, float lado, float a);

#endif
