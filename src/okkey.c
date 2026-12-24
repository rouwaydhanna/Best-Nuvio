#include "okkey.h"

// A release can get lost (the TV's own menu takes it). Repeats of a held key come
// closer together than this, so a longer silence means a new press.
#define OKKEY_LOST_MS 1200u

static unsigned press;
static int down;
static Uint32 last;

void okkey_event(const SDL_Event *e) {
  Uint32 now;
  if (e->type != SDL_KEYDOWN && e->type != SDL_KEYUP) return;
  if (e->key.keysym.sym != SDLK_RETURN && e->key.keysym.sym != SDLK_KP_ENTER) return;
  if (e->type == SDL_KEYUP) { down = 0; return; }
  now = SDL_GetTicks();
  // Not `repeat`: the TV may send a held key as separate presses with repeat = 0.
  if (!down || now - last > OKKEY_LOST_MS) press++;
  down = 1;
  last = now;
}

unsigned okkey_opening(void) { return down ? press : 0; }
int okkey_is(unsigned p) { return p && p == press; }
