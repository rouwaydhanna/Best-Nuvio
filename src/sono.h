#ifndef NV_SONO_H
#define NV_SONO_H
#include <SDL.h>

// SLEEP TIMER and "STILL WATCHING?" (sono.c). Both answer the same worry on a
// TV: falling asleep with the app playing episode after episode all night.
//
// Sleep timer: chosen in the player's Playback panel. After N minutes the
// player pauses (and the TV's own screensaver/power rules take over from
// there); "End of episode" lets the current episode finish and stops the
// autoplay countdown instead of starting the next one.
//
// Still watching: after SONO_AUTO_MAX episodes started by the countdown with
// no key pressed in between, the next countdown does not fire. The panel asks
// instead, and OK plays on.

#define SONO_AUTO_MAX 3

void        sono_tecla(void);                 // any key press, anywhere
void        sono_ciclar(Uint32 agora);        // OK on the Playback panel row
const char *sono_rotulo(Uint32 agora);        // "Sleep timer: 30 min (12 left)"
int         sono_ligado(void);
int         sono_venceu(Uint32 agora);        // 1 once, when the minutes ran out
int         sono_fim_episodio(void);          // "End of episode" is armed
void        sono_desligar(void);
void        sono_auto_avancou(void);          // the countdown started an episode
int         sono_perguntar(void);             // ask "Still watching?" instead

#endif
