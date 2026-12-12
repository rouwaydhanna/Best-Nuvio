// WHAT'S NEW IN 1.4.2 card — five short highlights and an invitation to
// run the diagnostic right there.
#ifndef NV_WHATSNEW142_H
#define NV_WHATSNEW142_H
#include <SDL2/SDL.h>

void whatsnew142_first_turn(void);
int  whatsnew142_is_open(void);
// 1 while the card is still going to appear this session (not seen and not
// decided) or is open. app.c uses it to NOT open the global diagnostic
// presentation before it: the card already invites to the diagnostic, and two
// notices in a row about the same thing is one too many.
int  whatsnew142_pending(void);
void whatsnew142_event(const SDL_Event *e);
void whatsnew142_update(float dt, Uint32 now);
void whatsnew142_draw(Uint32 now);
void whatsnew142_open(void);
// 1 only once after "Rodar o diagnostico": the caller opens the screen.
int  whatsnew142_asked_diagnostics(void);

#endif
