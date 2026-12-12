// Addons via QR on the phone and local order of catalogs/collections on the Home.
#ifndef NV_ADDONS_UI_H
#define NV_ADDONS_UI_H
#include <SDL2/SDL.h>

void addons_ui_open(void);
void addons_ui_open_plugins(void);
void addons_ui_event(const SDL_Event *e);
void addons_ui_update(float dt, Uint32 now);
void addons_ui_draw(Uint32 now);
int  addons_ui_wants_quit(void);
int  addons_ui_modal_is_open(void);
int  addons_ui_reorder_total(void); // linhas escolhidas, para diagnostico/teste
int  addons_ui_reorder_contains(const char *key2);
void addons_ui_modal_draw(Uint32 now);

#endif
