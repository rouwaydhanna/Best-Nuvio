#ifndef NV_RESUME_H
#define NV_RESUME_H
#include "catalog.h"
#include "gfx.h"

// Content over the cover; the home remains responsible for image and focus.
void resume_draw(const CatItem *item, GfxRect card, float radius);
#endif
