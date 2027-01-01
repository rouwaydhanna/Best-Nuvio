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
  SCREEN_FIND, SCREEN_YOURS,  // 2.0: three places instead of five
  SCREEN_LIVE                 // Live TV, only while it is on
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
// The same with black instead of a photograph: for leaving a video, whose frame
// cannot be photographed.
void app_snap_black(void);
// The photograph of what `draw` paints: the player's own screen while there is no
// video in it yet, for the page that comes back under it.
int  app_snap_of(void (*draw)(Uint32 now));
// The photograph of one part of the screen: the rest stays live while it fades.
int  app_snap_area(float x, float y, float w, float h);
// The Sources sheet, which covers everything, about to show another list.
int  app_snap_sheet(void);
// "Not ready yet": whoever is under the fade calls it while its picture is still
// decoding. The photograph waits for it, a moment at most.
void app_snap_wait(void);
// 1 while the photograph is still on screen.
int  app_snap_active(void);
// Keep the photograph whole for this frame (the video plane is being moved under it).
void app_snap_hold(void);
// The photograph is still whole: whatever settles now settles out of sight.
int  app_snap_held(void);
// The same, and the photograph covers the whole screen (not an app_snap_area).
int  app_snap_held_whole(void);
// How much of what is under the photograph shows, 0..1 before the easing (1: none is on).
float app_snap_progress(void);

// Test door: opens the title (imdb) as if it came from a recommendation.
void app_open_title(const char *imdb);
#endif
