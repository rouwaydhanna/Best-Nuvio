// WHAT'S NEW IN 1.4.2 card — five short highlights and an invitation to
// run the diagnostic right there.
#ifndef NV_NOVIDADES142_H
#define NV_NOVIDADES142_H
#include <SDL2/SDL.h>

void novidades142_primeira_vez(void);
int  novidades142_aberto(void);
// 1 while the card is still going to appear this session (not seen and not
// decided) or is open. app.c uses it to NOT open the global diagnostic
// presentation before it: the card already invites to the diagnostic, and two
// notices in a row about the same thing is one too many.
int  novidades142_pendente(void);
void novidades142_evento(const SDL_Event *e);
void novidades142_atualizar(float dt, Uint32 agora);
void novidades142_desenhar(Uint32 agora);
void novidades142_abrir(void);
// 1 only once after "Rodar o diagnostico": the caller opens the screen.
int  novidades142_pediu_diagnostico(void);

#endif
