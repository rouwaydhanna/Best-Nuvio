// SERVERS THAT CAN'T PROVE WHO THEY ARE. net.c checks and refuses; this remembers which ones
// the person allowed, puts a refusal into words, and has the card with all of them (Settings >
// This TV > Blocked servers).
#ifndef NV_TRUSTED_H
#define NV_TRUSTED_H
#include <SDL2/SDL.h>

void trusted_start(const char *dirArt);   // after data_start and settings_dir, before any request
void trusted_step(void);                  // once a frame: writes down what changed

int  trusted_ours(const char *host);      // one of the app's own services: never to be allowed
int  trusted_count(int *allowed);         // refused now, and allowed
// The alert for the bell, about an add-on, a list of channels or a service of the app.
// 0 = nothing to say. Like devmode_notice.
int  trusted_notice(char *id, unsigned nId, char *title, unsigned nTitle, char *text, unsigned nText);
int  trusted_can_allow(void);             // what that alert is about can be allowed
void trusted_allow(void);                 // ... and now it is

void trusted_card_open(void);
int  trusted_card_is_open(void);
void trusted_card_event(const SDL_Event *e);
void trusted_card_update(float dt);
void trusted_card_draw(void);
void trusted_card_dismiss(void);
#endif
