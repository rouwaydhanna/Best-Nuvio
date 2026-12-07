// SCREENSAVER (protetor.c). Roro, 2026-12-06: "some sort of screensaver option
// that you can modify in settings somewhere, like what to show, and when it
// triggers".
//
// After N idle minutes (Settings > Appearance > Screensaver) the app covers the
// screen with a slow slideshow of backdrops (Continue watching, My list, the
// Home rows, or a mix), with the clock, the date and the title's name. Every
// picture drifts and zooms a little and the text block moves between pictures,
// so nothing sits still on an OLED panel.
//
// NEVER DURING PLAYBACK: the player, a full-screen trailer and the login screen
// hold it off (protetor_atualizar's `bloqueado`). Background trailers do not:
// the hero/detail trailers stop when it starts (protetor_ativo is part of their
// "ready" checks), otherwise a hero that rotates trailers would keep it off
// forever.
//
// Any key wakes it and is swallowed, so the key that wakes does nothing else.
// OK also opens the title on screen (protetor_pediu_abrir).
//
// On webOS the TV has its own screensaver (the fireworks one) that starts on
// idle apps. While ours is on, the app answers the TV's screensaver requests
// with "not now" (com.webos.service.tvpower registerScreenSaverRequest), so
// ours gets to show. With ours set to Off the TV's is let through as before.
#ifndef NV_PROTETOR_H
#define NV_PROTETOR_H
#include <SDL.h>

void protetor_iniciar(void);
// Every event from main.c's loop, before anyone else. Input counts as
// activity; with the screensaver up a key closes it and 1 comes back (consumed).
int  protetor_evento(const SDL_Event *e);
// `bloqueado`: something is playing or the screen must not be covered.
void protetor_atualizar(float dt, Uint32 agora, int bloqueado);
void protetor_desenhar(Uint32 agora);
int  protetor_ativo(void);      // 1 while it is up (or fading in)
// 1 when it hides the whole app (fully in, a picture or the clock screen on
// top): app.c then skips drawing the screens underneath. Those were several
// full-screen layers per frame on the TV's GPU, and the slow zoom stuttered.
int  protetor_cobre(void);
void protetor_mostrar(void);    // Settings' "Show screensaver now"
// IMDb id of the title OK was pressed on, once; NULL otherwise.
const char *protetor_pediu_abrir(void);

#endif
