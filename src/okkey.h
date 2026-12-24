// THE OK THAT OPENED A PAGE IS NOT A PRESS ON THAT PAGE.
//
// Lists that open a title when OK goes down hand the rest of that press to the new
// page: the repeats of a held key first, the release last. The title page took them
// for a press of its own, and its first button is Play, so holding OK on a poster
// started the film. A page keeps okkey_opening() as it opens and ignores OK while
// okkey_is() says it is still that press.
#ifndef NV_OKKEY_H
#define NV_OKKEY_H
#include <SDL2/SDL.h>

void okkey_event(const SDL_Event *e);   // every event, before anyone uses it
unsigned okkey_opening(void);           // the press that is still down, or 0
int  okkey_is(unsigned press);          // the latest press is that one
#endif
