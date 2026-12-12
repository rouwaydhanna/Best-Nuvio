// UPDATE notice — when GitHub has a release newer than the compiled
// version, a card tells what changed, once per version.
#ifndef NV_UPDATE_H
#define NV_UPDATE_H
#include <SDL2/SDL.h>

// Fires the query in the background. Call once; repeating costs nothing.
void update_verify(void);
// Opens the card if the query found a new version not yet shown. Call
// when the home is up and no other card is open.
void update_show_if_any(void);
int  update_is_open(void);
// OPENS THE CARD ON REQUEST, ignoring the "already shown" mark. It is the exit
// door for whoever pressed "Depois": the card only appears by itself ONCE per
// version, and without this that "Depois" would last forever. Does nothing when
// there is no new version.
void update_open(void);
// Known new version ("" if none) — for the version line in Settings.
const char *update_new(void);
void update_event(const SDL_Event *e);
void update_update(float dt, Uint32 now);
void update_draw(Uint32 now);

#endif
