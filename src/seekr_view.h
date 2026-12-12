#ifndef NV_SEEKR_VIEW_H
#define NV_SEEKR_VIEW_H
#include "seekr.h"
#include "gfx.h"
GfxRect seekr_view_rail(float y);
void seekr_view_draw(const SeekrPreview frames[SEEKR_PREVIEWS],double pos2,
                        double duration,float y,float alpha,float r,float g,float b,
                        float grows);   // 0..1: how far the bar has swelled for seeking
#endif
