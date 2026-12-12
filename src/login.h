// Login screen: big code, address, and nothing else.
//
// It is the app's FIRST screen when there is no account, and it covers everything. There is no
// text field: search.c's keyboard only has "a-z0-9", no uppercase, no "@"
// and no dot, so e-mail and password are not typeable here. Whoever types is the
// phone; the TV only shows the code and waits.
#ifndef NV_LOGIN_H
#define NV_LOGIN_H
#include <SDL2/SDL.h>

void login_start(void);
void login_event(const SDL_Event *e);
void login_update(float dt, Uint32 now);
void login_draw(Uint32 now);

// 1 when the screen has finished its work (there is a session) and the app should move on.
int  login_done(void);

#endif
