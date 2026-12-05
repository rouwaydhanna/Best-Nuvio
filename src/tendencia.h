// TREND: how much a title ROSE or FELL in a row since the last
// visit, for the card opened on the home to say "↑ 3" / "↓ 2" / "Novo".
//
// Owner's request (20/09/2026): "when opening the card, put more information,
// like rating, whether it rose or fell in trending — things useful for decision
// making". No addon sends the change: Cinemeta and Trakt return
// today's ORDER and nothing else. The change comes from comparing today's order with that of a
// previous visit, and it is this module that stores the previous one.
//
// TWO FILES per row (CatFileira key), in dados_dir()/tendencia/:
//   <hash>.hoje      "YYYY-MM-DD\n" + one imdb per line, the day's order
//   <hash>.anterior  the same, from the last DIFFERENT day
// When publishing a row on a new day, .hoje becomes .anterior and the new list
// becomes .hoje. The changes are always against .anterior — republishing the same
// row ten times on the same day resets nothing.
//
// The calculation is per day because that is what can be explained ("since yesterday" or "since
// the last time"); comparing with the previous publication from 30 min ago would say
// "same" almost always.
#ifndef NV_TENDENCIA_H
#define NV_TENDENCIA_H
#include "catalogo.h"

// Records the order of a published row. Called from catalogo.c on every
// cat_definir_tudo; reads/writes a file — never from the draw loop.
void tend_registrar(const CatFileira *f, const CatItem *itens);

// Change of `imdb` in row `chave`: 1 when known, with *delta in
// positions (positive = rose) and *novo = 1 when the title was not in the
// previous list (delta stays 0). 0 = no history for this row.
int  tend_delta(const char *chave, const char *imdb, int *delta, int *novo);

// Date of the previous list ("YYYY-MM-DD") or "" — for the card to say "desde 19/09".
const char *tend_desde(const char *chave);

#endif
