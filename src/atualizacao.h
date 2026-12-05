// UPDATE notice — when GitHub has a release newer than the compiled
// version, a card tells what changed, once per version.
#ifndef NV_ATUALIZACAO_H
#define NV_ATUALIZACAO_H
#include <SDL2/SDL.h>

// Fires the query in the background. Call once; repeating costs nothing.
void atualizacao_verificar(void);
// Opens the card if the query found a new version not yet shown. Call
// when the home is up and no other card is open.
void atualizacao_mostrar_se_houver(void);
int  atualizacao_aberta(void);
// OPENS THE CARD ON REQUEST, ignoring the "already shown" mark. It is the exit
// door for whoever pressed "Depois": the card only appears by itself ONCE per
// version, and without this that "Depois" would last forever. Does nothing when
// there is no new version.
void atualizacao_abrir(void);
// Known new version ("" if none) — for the version line in Settings.
const char *atualizacao_nova(void);
void atualizacao_evento(const SDL_Event *e);
void atualizacao_atualizar(float dt, Uint32 agora);
void atualizacao_desenhar(Uint32 agora);

#endif
