// THE REMINDER CARD — what "Lembrar-me" (Remind me) does on a TV that has no push.
//
// Neither webOS nor Tizen deliver notifications to a closed app, and this app has no
// background service: there is no way to alert someone who does not have Nuvio
// open. What DOES exist is the mechanism the app already uses to speak once about
// something — the update card (atualizacao.c) and the Social explainer
// (recintro.c), both with a per-content mark on disk.
//
// This card follows the same discipline: it opens on the home, once per
// EPISODE (the mark is the reminder date, saved in lembretes-p<N>.txt), and
// lists what premiered. Once closed, it does not come back — unless TMDB announces a new
// date, and then it is another episode.
#ifndef NV_AGENDAVISO_H
#define NV_AGENDAVISO_H
#include <SDL2/SDL.h>

// Opens if there is an overdue reminder not yet notified. Call with the home up and
// no other card open, like atualizacao_mostrar_se_houver.
void agendaviso_mostrar_se_houver(void);
int  agendaviso_aberto(void);
void agendaviso_evento(const SDL_Event *e);
void agendaviso_atualizar(float dt, Uint32 agora);
void agendaviso_desenhar(Uint32 agora);

#endif
