// 1.6 "designed" placeholder for a title with no artwork: a stable, muted tint
// per title (hash of the name), a soft veil and, optionally, the name set at
// the bottom left like a title card. Shared by Home, Search, Discover, See all
// and Library so a missing poster looks the same everywhere.
#ifndef ARTEAUSENTE_H
#define ARTEAUSENTE_H
#include "gfx.h"

void arte_matiz(const char *titulo, float *r, float *g, float *b);
// `nome`: 1 = typeset the name inside (only when the tile is portrait).
void arte_ausente_desenhar(GfxRect r, float raio, const char *titulo, int nome,
                           float alpha);

#endif
