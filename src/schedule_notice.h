// THE REMINDER CARD — what "Lembrar-me" (Remind me) does on a TV that has no push.
//
// Neither webOS nor Tizen deliver notifications to a closed app, and this app has no
// background service: there is no way to alert someone who does not have Nuvio
// open. What DOES exist is the mechanism the app already uses to speak once about
// something — the update card (update.c) and the Social explainer
// (rec_intro.c), both with a per-content mark on disk.
//
// This card follows the same discipline: it opens on the home, once per
// EPISODE (the mark is the reminder date, saved in lembretes-p<N>.txt), and
// lists what premiered. Once closed, it does not come back — unless TMDB announces a new
// date, and then it is another episode.
#ifndef NV_SCHEDULE_NOTICE_H
#define NV_SCHEDULE_NOTICE_H
#include <SDL2/SDL.h>

// Opens if there is an overdue reminder not yet notified. Call with the home up and
// no other card open, like update_show_if_any.
void schedule_notice_show_if_any(void);
int  schedule_notice_is_open(void);
void schedule_notice_event(const SDL_Event *e);
void schedule_notice_update(float dt, Uint32 now);
void schedule_notice_draw(Uint32 now);

#endif
