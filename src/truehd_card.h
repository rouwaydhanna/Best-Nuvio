// Settings > This TV > "TrueHD sound test": can this TV hand Dolby TrueHD to the
// soundbar unchanged? The TV half, and why this exists, are in truehd_out.h.
#ifndef NV_TRUEHD_CARD_H
#define NV_TRUEHD_CARD_H
#include <SDL2/SDL.h>

void truehd_card_dir(const char *dirArt);   // where the clip is; reads nothing yet
void truehd_card_open(void);
int  truehd_card_is_open(void);
void truehd_card_event(const SDL_Event *e);
void truehd_card_update(float dt);
void truehd_card_draw(void);                // also while it fades away
void truehd_card_dismiss(void);             // the page behind it, or the whole app, is going away
#endif
