// Card labels shared by every poster grid (Roro, 09/12: Search, Discover and
// collections should label their cards like Home): watched check top-right,
// availability badge top-left (available.h), "New episode" bottom centre
// (new_episode.h). Home draws the same three pieces.
#ifndef NV_CARD_LABEL_H
#define NV_CARD_LABEL_H
#include "catalog.h"

// The dark watched disc with the check, top-right of the card.
void card_watched_draw(const CatItem *ci, float x, float y, float w, float alpha);
// The same disc alone, diameter `d`, corner at (x,y).
void card_watched_disc(float x, float y, float d, float alpha);
// All three labels over a card at (x,y,w,h). foco 0..1 as on Home.
void card_labels(const CatItem *ci, float x, float y, float w, float h, float focus, float alpha);
#endif
