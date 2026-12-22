// Screen router.
//
// Until now main.c decided alone between home and detail, with an if. With
// menu, search, library, settings and player, that if would become a tangle
// where each screen needs to know about the others. Here the rule lives in one
// place: there is a CURRENT screen, a return STACK, and each screen just says
// "I want out" or "open this title".
#ifndef NV_APP_H
#define NV_APP_H
#include <SDL2/SDL.h>

// SCREEN_LOGIN and SCREEN_CHOICE_PROFILE are the exception to the priority order:
// when either of them is active NOTHING else draws or receives keys. Without an
// account there is no user catalog, no addons and no progress — letting the home
// show up behind would be showing the package's sample content as if it were
// theirs.
//
// SCREEN_CHOICE_PROFILE is the ACCOUNT's profile choice; SCREEN_PROFILE, which
// already existed, is the Trakt statistics screen. Similar names, different
// things.
typedef enum {
  SCREEN_LOGIN, SCREEN_CHOICE_PROFILE,
  SCREEN_HOME, SCREEN_EXPLORE, SCREEN_GUIDE, SCREEN_SEARCH, SCREEN_LIBRARY, SCREEN_PROFILE, SCREEN_SETTINGS, SCREEN_DIAGNOSTICS,
  SCREEN_PLAYER, SCREEN_SOCIAL, SCREEN_ADDONS, SCREEN_SCHEDULE, SCREEN_DISCOVER,
  SCREEN_FIND, SCREEN_YOURS   // 2.0: three places instead of five
} Screen_;

int  app_start(const char *dirArt);
void app_event(const SDL_Event *e);
void app_update(float dt, Uint32 now);
void app_draw(Uint32 now);
int  app_wants_quit(void);
void app_end(void);

// Photographs what is on screen and fades it out over whatever is drawn from the
// next frame on. Call it BEFORE changing the state. 0 = no fade (reduced
// motion, video on screen): the caller keeps its own entrance.
int  app_snap_screen(void);

// Test door: opens the title (imdb) as if it came from a recommendation.
void app_open_title(const char *imdb);
#endif
