// 1.6 "designed" placeholder for a title with no artwork: a stable, muted tint
// per title (hash of the name), a soft veil and, optionally, the name set at
// the bottom left like a title card. Shared by Home, Search, Discover, See all
// and Library so a missing poster looks the same everywhere.
#ifndef MISSING_ART_H
#define MISSING_ART_H
#include "gfx.h"

void art_hue(const char *title_text, float *r, float *g, float *b);
// `nome`: 1 = typeset the name inside (only when the tile is portrait).
void art_missing_draw(GfxRect r, float radius, const char *title_text, int name_str,
                           float alpha);

#endif
