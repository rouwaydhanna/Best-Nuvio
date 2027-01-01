// Settings > Live TV > "NordVPN", once there is a login: does this TV get into another country
// with it? Four answers, one after the other. What it asks is in nord.h.
#ifndef NV_NORD_CARD_H
#define NV_NORD_CARD_H
#include <SDL2/SDL.h>

void nord_card_open(void);             // starts the test
int  nord_card_is_open(void);
void nord_card_event(const SDL_Event *e);
void nord_card_update(float dt);
void nord_card_draw(void);             // also while it fades away
void nord_card_dismiss(void);          // the page behind it is going away
int  nord_card_change(void);           // "Change login" was chosen. Consumed on read
#endif
