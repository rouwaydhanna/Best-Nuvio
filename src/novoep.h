// "New episode" tag on Home posters (Roro's pick, 2026-12-07).
//
// A series poster gets a small red "New episode" pill at the bottom when:
//   - the person follows the series (in their list, has watched episodes of it,
//     or asked for a reminder), and
//   - an episode aired in the last NV_NOVOEP_DIAS days (agenda cache, see
//     agenda_ep_recente), and
//   - that episode is not marked watched (vistoep).
// With Trakt linked and the watched map not loaded yet, nothing is drawn: a tag
// that shows and then vanishes after the sync is worse than one that waits.
#ifndef NV_NOVOEP_H
#define NV_NOVOEP_H
#include <SDL2/SDL.h>
#include "catalogo.h"

#define NV_NOVOEP_DIAS 7

// 1 = draw the tag for this card. Memoised per id; cheap to call per frame.
int  novoep_tem(const CatItem *ci);
// Draws the pill centred at the bottom of the card (x, y, w, h); `alfa` fades
// it (the open card passes 1 - abre so it gives way to the logo and facts).
void novoep_desenhar(const CatItem *ci, float x, float y, float w, float h, float alfa);
// Pure rule, for tests: followed + aired episode known + watched state.
// visto: -1 unknown, 0 not watched, 1 watched.
int  novoep_regra(int segue, int temEp, int visto, int mapaPronto);

#endif
