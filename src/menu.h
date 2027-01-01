// Top navigation: profile on the left, expanding central capsule, settings and
// clock on the right.
//
// It isn't a screen: it's a layer that appears ON TOP of the content and takes
// the D-pad while visible. That's why the API departs from the screen pattern
// in two points, on purpose:
// - it has no menu_encerrar: text and icons use the caches of text.c and gfx.c;
// the module owns no independent allocations.
// - it has no menu_quer_sair: closing the menu never closes the app. Back here
// returns focus to the content, and whoever decides to exit is still Home.
//
// On Home, UP on the spotlight enters the bar; LEFT/RIGHT go through the
// destinations and the avatar, OK picks and DOWN returns focus to the content.
#ifndef NV_MENU_H
#define NV_MENU_H
#include <SDL2/SDL.h>
#include "gfx.h"

// Stable destination IDs. Settings has its own icon on the right; the avatar
// opens the profile list. Legacy IDs stay for internal calls.
typedef enum {
  MENU_START,
  MENU_EXPLORE,
  MENU_GUIDE,
  MENU_FETCH,
  MENU_LIBRARY,
  // Schedule comes after Library in the visible bar.
  MENU_SCHEDULE,
  MENU_PROFILE,
  MENU_SETTINGS,
  MENU_DISCOVER,
  MENU_LIVE,        // Live TV, only while it is on (Settings > Live TV)
  MENU_N
} MenuDest;

// Resets destination and animation. Only needed if the app reinitializes the
// UI.
int  menu_start(void);

// Expands the bar and hands focus to it. Calling it already open does nothing.
void menu_open(void);
// Closes without choosing: the highlight goes back to the current destination.
void menu_close(void);

// 1 while the bar owns the D-pad. The remote's OK returns focus to the content;
// with a mouse, the capsule stays open until the cursor leaves it.
int  menu_is_open(void);
// The compact destinations stay visible on the main screens.
int  menu_visible(void);

// Destination in effect (a MenuDest). menu_set_dest exists for the app to
// impose the initial state or react to a navigation that didn't come from the
// bar.
int  menu_dest(void);
void menu_set_dest(int dest);
// 1 a single time, on the frame the user chose a destination DIFFERENT from the
// one in effect. Consumes the flag: whoever reads, handles. Without it the app
// would have to keep the previous destination just to find out it changed.
int  menu_changed_dest(void);
// Selecting another profile in the menu returns slot+1 (zero = no request).
int  menu_asked_swap_profile(void);
int  menu_asked_manage_profiles(void);
// 1 once when the bell (notifications) was chosen; the app opens avisos.
int  menu_asked_notices(void);
// THE FILM IN THE CORNER (player.h). app.c says each frame whether there is one: it
// gets a play button of its own, left of the bell, and choosing it asks for the
// full screen. menu_on_corner: 1 while the focus is on that button.
void menu_set_corner(int yes);
int  menu_on_corner(void);
int  menu_asked_corner(void);

const char *menu_label(int dest);

void menu_event(const SDL_Event *e);
void menu_update(float dt, Uint32 now);
// Desenhe por ultimo: a barra flutua sobre o conteudo.
void menu_draw(Uint32 now);

// The clock, the bell and Settings of the 2.0 bar: where they are, and 1 when the bar was
// drawn just now. The second draws them without their glass, on what island.c grows there.
int  menu_capsule(GfxRect *r);
void menu_capsule_draw(float a);
#endif
