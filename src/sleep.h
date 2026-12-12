#ifndef NV_SLEEP_H
#define NV_SLEEP_H
#include <SDL.h>

// SLEEP TIMER and "STILL WATCHING?" (sleep.c). Both answer the same worry on a
// TV: falling asleep with the app playing episode after episode all night.
//
// Sleep timer: chosen in the player's Playback panel. After N minutes the
// player pauses (and the TV's own screensaver/power rules take over from
// there); "End of episode" lets the current episode finish and stops the
// autoplay countdown instead of starting the next one.
//
// Still watching: after SLEEP_AUTO_MAX episodes started by the countdown with
// no key pressed in between, the next countdown does not fire. The panel asks
// instead, and OK plays on.

#define SLEEP_AUTO_MAX 3

void        sleep_key(void);                 // any key press, anywhere
void        sleep_cycle(Uint32 now);        // OK on the Playback panel row
const char *sleep_label(Uint32 now);        // "Sleep timer: 30 min (12 left)"
int         sleep_on(void);
int         sleep_won(Uint32 now);        // 1 once, when the minutes ran out
int         sleep_end_episode(void);          // "End of episode" is armed
void        sleep_disable(void);
void        sleep_auto_advanced(void);          // the countdown started an episode
int         sleep_ask(void);             // ask "Still watching?" instead

#endif
