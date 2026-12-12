#ifndef NV_DISCOVER_H
#define NV_DISCOVER_H
#include <SDL2/SDL.h>
void discover_start(void);
void discover_start_screen(void);
void discover_hide(void);
void discover_event(const SDL_Event *e);
void discover_update(float dt, Uint32 now);
void discover_draw(Uint32 now, int active);
void discover_shortcut(int idx_);
int discover_wants_quit(void);
int discover_asked_open(int *idx_);
#endif
