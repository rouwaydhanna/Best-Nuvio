// Card labels shared by every poster grid (Roro, 09/12: Search, Discover and
// collections should label their cards like Home): watched check top-right,
// availability badge top-left (disponivel.h), "New episode" bottom centre
// (novoep.h). Home draws the same three pieces.
#ifndef NV_CARTAOROT_H
#define NV_CARTAOROT_H
#include "catalogo.h"

// The dark watched disc with the check, top-right of the card.
void cartao_visto_desenhar(const CatItem *ci, float x, float y, float w, float alfa);
// All three labels over a card at (x,y,w,h). foco 0..1 as on Home.
void cartao_rotulos(const CatItem *ci, float x, float y, float w, float h, float foco, float alfa);
#endif
