// ADDING CHANNELS to Live TV, and the ones that were added. A page over whatever is on
// screen: a QR code to paste a link or a login on the phone (phone_link.h), or typing it here;
// then the channels are read and the countries wanted are chosen. And "My channels": every
// source with its countries, and the way to remove it.
//
// Reading and keeping belong to live_store.h. This only asks, shows and answers, and keeps the
// store going while it is up. It belongs to no screen: whoever opens it passes the keys and
// draws it last, like phone_card.h.
#ifndef NV_LIVE_ADD_H
#define NV_LIVE_ADD_H
#include <SDL2/SDL.h>

void live_add_open(void);              // the code for the phone
void live_add_sources_open(void);      // what was added. With nothing there: the code
int  live_add_is_open(void);
void live_add_event(const SDL_Event *e);
void live_add_update(float dt);        // every frame, also closed: it is what makes it fade
void live_add_draw(Uint32 now);        // also while it fades away
void live_add_dismiss(void);           // the page behind it is going away
// How many channels were kept just now, once; 0 = nothing new. The list itself comes from the
// store a moment later.
int  live_add_kept(void);

// Pure, for tests/live_add.c.
const char *live_add_number(int n, int english, char *dst, unsigned size);   // 5,633 / 5.633
// What a source is called on screen: its host, and the file of a public list. Never a login.
void live_add_name(const char *url, int kind, char *dst, unsigned size);
#endif
