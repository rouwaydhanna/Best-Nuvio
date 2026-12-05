// Login screen: big code, address, and nothing else.
//
// It is the app's FIRST screen when there is no account, and it covers everything. There is no
// text field: busca.c's keyboard only has "a-z0-9", no uppercase, no "@"
// and no dot, so e-mail and password are not typeable here. Whoever types is the
// phone; the TV only shows the code and waits.
#ifndef NV_LOGIN_H
#define NV_LOGIN_H
#include <SDL2/SDL.h>

void login_iniciar(void);
void login_evento(const SDL_Event *e);
void login_atualizar(float dt, Uint32 agora);
void login_desenhar(Uint32 agora);

// 1 when the screen has finished its work (there is a session) and the app should move on.
int  login_concluido(void);

#endif
