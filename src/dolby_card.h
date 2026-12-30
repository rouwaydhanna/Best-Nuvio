// Settings > This TV > "Dolby Vision test": does a player of Roroflix's own show Dolby
// Vision on this TV, and does TrueHD sound keep time with it? The TV half, and why this
// exists, are in dolby_out.h.
#ifndef NV_DOLBY_CARD_H
#define NV_DOLBY_CARD_H
#include <SDL2/SDL.h>

void dolby_card_dir(const char *dirArt);    // where the clips are; reads nothing yet
void dolby_card_open(void);
int  dolby_card_is_open(void);
void dolby_card_event(const SDL_Event *e);
void dolby_card_update(float dt);
void dolby_card_draw(void);                 // also while it fades away
void dolby_card_dismiss(void);              // the page behind it, or the whole app, is going away
#endif
