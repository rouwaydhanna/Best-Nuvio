// PAUSE PANEL — the overlay the web app raises when the movie sits paused.
//
// WHERE IT LIVES ON THE WEB: inside playerScreen.js, and not in the file that has
// its name. There is a js/ui/screens/player/pauseOverlay.js of 16 lines that
// creates a <div> that says "Paused" and that NOBODY imports — a dead shell from
// an earlier version. The real feature is the methods schedulePauseOverlay,
// canShowPauseOverlay, buildPauseOverlayMeta and renderPauseOverlay, and this
// module came out of them.
//
// THE RULES, one by one, with the source line:
//
//   playerScreen.js:567   PAUSE_OVERLAY_DELAY_MS = 5000. The panel does NOT come up at
//                         the instant of the pause: it comes up five seconds later. A short pause
//                         (getting up, grabbing water) doesn't deserve a sheet in the
//                         face; a long pause is someone who stopped to read.
//   playerScreen.js:568   MAX_PAUSE_OVERLAY_CAST = 8 cast names.
//   playerScreen.js:7299  canShowPauseOverlay: only with the setting on, only
//                         paused, and with NO other sheet open. The panel is
//                         last in the queue — anything the user opened on
//                         purpose wins.
//   playerScreen.js:7381  the 5s clock restarts from zero on every state change;
//                         if the condition no longer holds when it fires, it doesn't
//                         come up.
//   playerScreen.js:7397  with the panel up, any condition that drops brings it
//                         down immediately.
//   playerScreen.js:7459  buildPauseOverlayMeta() WITHOUT data: the panel is built from
//                         what is already known about the title and comes up anyway. There is never
//                         a "loading" here — half a sheet is better than an empty
//                         sheet waiting on the network.
//   playerScreen.js:22212 OK/Play with the panel up: brings the panel down AND
//                         resumes. Any other key: brings the panel down,
//                         brings the controls back and REARMS the 5s (:22218).
//
// WHAT WAS LEFT OUT, and why:
//
//   - NETWORK HYDRATION (hydratePauseOverlayMeta, :7264). The web asks all the
//     addons for the meta when the panel is about to come up. Here the title already came whole
//     in the CatItem when the detail page opened — title, genre, meta,
//     synopsis and even eight cast names — and extras.c has already talked to Trakt.
//     Making a new query to rewrite what is in memory would be network
//     on top of a paused app, which is exactly when it isn't needed.
//   - The title logo is shared with the player and appears when it is already
//     loaded. Until then, the name in text takes the same place.
//   - "Are you still watching?" (:7154). It's another feature that shares the same
//     <div> on the web (stillWatchingPromptVisible), with a countdown and two
//     buttons. It's not the pause panel and is not ported here.
#ifndef NV_PAUSE_SCREEN_H
#define NV_PAUSE_SCREEN_H
#include <SDL2/SDL.h>

// What `pause_screen_event` returns. The module doesn't touch playback: whoever pauses
// and resumes is still the player, otherwise there would be two owners of the
// `tocando` state.
enum { PAUSE_SCREEN_FREE = 0,     // didn't consume it: handle the key normally
       PAUSE_SCREEN_CONSUMED = 1,  // the panel came down and the key dies here
       PAUSE_SCREEN_RESUME = 2 }; // the panel came down and the player should resume playing

// Once per frame, BEFORE drawing. `canRaise` is the translation of
// canShowPauseOverlay (:7299) and it's the player that builds it, being the only one that knows
// which sheets are open. `idx` is the catalog item being played and
// `lineEp` the "T1 · E4 · Nome" line the player already builds (empty for a movie).
void pause_screen_update(float dt, Uint32 now, int canRaise, int idx,
                      const char *lineEp);

// 1 from the frame the panel appears until the frame it disappears completely.
int  pause_screen_visible(void);
void pause_screen_defer(void);   // a key was pressed: restart the 5 s wait
// Quick info: raise the panel on the next frame the player is paused, without
// the 5 s wait and even with the setting off. The player pauses first.
void pause_screen_already(void);

// Only call with the panel up. See the enum above.
int  pause_screen_event(const SDL_Event *e);

// The panel uses the whole screen as in Enhanced webOS. `baseY` stays in the
// signature for old callers, but takes no part in the geometry.
void pause_screen_draw(Uint32 now, float baseY);

// End of playback: zeroes the clock and the panel. Without this the next movie
// would open with the previous one's timer already half run.
void pause_screen_close(void);

#endif
