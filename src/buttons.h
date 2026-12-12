// THE SINGLE TABLE OF BUTTONS (owner, 21/09/2026: "buttons and badge — every
// detail"). Until now each modal drew its own pill with its own numbers:
// 64 px in notices.c and update.c, 86 in ctxmenu.c, 72 in detail.c, 76 in the
// Saved panel; rest at 0.176, 0.20 or 0.133 depending on the file. The
// PRODUCT record asks for a single vocabulary — if "save" has two faces,
// one is wrong. This is the face.
//
//   PRIMARY     72 px high (the Play measure in detail.c), pill radius
//               (0.5), TXT_DET_BUTTON 25/500. Rest: surface 0.14/0.15/
//               0.17 (the panel's tinted gray, one step above it) with
//               text 235. Focus: highlight color, ink by settings_accent_ink
//               (white except light highlight) and the diffuse glow GFX_SHADOW 0.35
//               behind — the same light as the side menu's pill.
//   SECONDARY   56 px, same radius and same text size. Rest: NO core,
//               1.5 px outline at 22% white, text 235. Focus: same as the
//               primary. The secondary is lower AND lighter on purpose:
//               the hierarchy comes from scale and weight, not from a second color.
//   DISC        round button with icon only (the three on the title screen):
//               rest 0.14/0.15/0.17, focus highlight + ink + glow.
//
// `foco` is the SPRING (0..1), not a boolean: the background interpolates, the text switches
// in a STEP at 0.5 — the color is part of the text.c cache key
// and a color per frame would rasterize a new texture every frame (see ctxmenu.c).
//
// The icon is a name from deploy/app/art/icones (gfx_icon): "mais", "visto",
// "avancar", "recomendar", ... NULL = no icon. It goes to the LEFT of the label
// and the pair (icon + label) stays centered in the pill.
#ifndef NV_BUTTONS_H
#define NV_BUTTONS_H
#include "gfx.h"

#define BUTTON_H_PRIMARY   72.0f
#define BUTTON_H_SECONDARY 56.0f
#define BUTTON_PAD_X        36.0f   // folga lateral do primario
#define BUTTON_PAD_X2       28.0f   // do secundario (mais baixo, menos ar)
#define BUTTON_ICON        26.0f   // side of the icon inside the pill
#define BUTTON_ICON_GAP    14.0f   // from the icon to the label
#define BUTTON_GAP          16.0f   // entre botoes lado a lado

// Width that button_pill will occupy, for whoever aligns to the right or
// stacks several: it is the same calculation, so it never diverges from the drawing.
float button_width(const char *label2, const char *icon, int primary);

// Draws the pill in `r` (the height comes from the caller, so the rect is
// the same as the focus test; use BOTAO_H_*). `alinhar`: 0 centers the pair in the
// button, 1 pushes it left with BUTTON_PAD_X (list rows, like the poster's
// menu, where the labels have to align with each other).
void button_pill(GfxRect r, const char *label2, const char *icon,
                  float focus, int primary, int align, float a);

// Only the primary's SURFACE (light + fill rest->highlight), for a
// row that carries more than icon and label — the friend's, with their photo. Returns
// the text color in 0..255 for THIS focus: the highlight's ink from 0.5,
// the resting 235 before. That way the custom row and the pill never diverge.
int  button_surface(GfxRect r, float focus, float a);

// Round button with icon only. `r` is the disc's square.
void button_disk(GfxRect r, const char *icon, float focus, float a);

// Only the diffuse light behind a focused button, for whoever already has the pill
// drawn in another way (the Play in detail.c, which grows on focus).
void button_light(GfxRect r, float focus, float a);

#endif
