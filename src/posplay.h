// THE NEXT EPISODE CARD: what appears when an episode is ending, with a countdown that
// plays it. WHEN it appears is the player's to say (player_rule_card).
//
// Films have nothing of the kind: "More like this" used to come up over their last
// minutes, and Roro never picks another film from there (2026-12-27).
#ifndef NV_POSPLAY_H
#define NV_POSPLAY_H
#include <SDL2/SDL.h>

// Called per frame by the player, with the current position and duration. `window`: 0 =
// not yet, 1 = the card may come up (it counts down in the last seconds), 2 = the credits
// are rolling (it counts down at once).
void posplay_update(float dt, Uint32 now, double posSec, double durSec,
                       int idxCatalog, int window);
int  posplay_visible(void);
// 0 did not consume; 1 consumed; 2 consumed AND the player must show the
// controls (it is DOWN: takes the panel out of the way and gives back the time
// bar).
int  posplay_event(const SDL_Event *e);
// `baseY` is the line ABOVE which the panel fits entirely — the top of what
// the player already draws. Anchoring by the base, and not by a fixed y, is
// what keeps the panel from falling on top of the time bar.
void posplay_draw(Uint32 now, float baseY);
// Closes and zeroes. Called when the player opens something else.
void posplay_close(void);

// The next episode was asked for: season and episode, consumed once.
int  posplay_asked_episode(int *season, int *episode2);
#endif
