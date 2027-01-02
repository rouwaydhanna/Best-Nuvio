// NORDVPN IS SWITCHED ON FOR ALL OF ROROFLIX AND THERE IS NO WAY THROUGH IT. Nothing is sent
// then (nord.h), so somebody has to say so: this card, by itself after a few seconds, and the
// alert under the clock for when it was closed. The only way back to the normal connection is
// a button here, and it lasts until the next start.
#ifndef NV_NORD_DOWN_H
#define NV_NORD_DOWN_H
#include <SDL2/SDL.h>

// Once a frame. `quiet` = not now: a film plays on from what it has, or nobody is looking.
// 1 = the way is open again after having been shut: what failed meanwhile can be asked for.
int  nord_down_step(float dt, unsigned now, int quiet);
void nord_down_open(void);
int  nord_down_is_open(void);
int  nord_down_event(const SDL_Event *e);   // 1 = it was for the card
void nord_down_draw(void);
// The alert, like trusted_notice: 0 = nothing to say.
int  nord_down_notice(char *id, unsigned nId, char *title, unsigned nTitle, char *text, unsigned nText);
const char *nord_down_action(void);         // the alert's button
void nord_down_act(void);
#endif
