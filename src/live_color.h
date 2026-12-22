// LIVE COLOR: the "Dinâmica" theme of "Cor de destaque" (owner, 25/09/2026: "the accent
// color is the hero's predominant color [...] it is going to be a living interface").
//
// Three pieces, and only three:
//   1. EXTRACTION (live_color_extract): a highlight color and a base color from
//      the pixels that tex_cache.c's decode thread ALREADY has in hand. There is no
//      read-back from the GPU nor extra decode: it is the same surface that
//      becomes a texture, sampled on a 32x18 grid.
//   2. WHO COMMANDS THE COLOR (live_color_set): home, detail and player say, in
//      the draw, which art is the title on stage's. The request of HIGHEST
//      priority in the frame wins (the player beats the detail, which beats the home), and
//      only after it stays still for 150 ms — scrolling the highlight fast does not
//      flash the whole interface.
//   3. MOTION (live_color_frame): once per frame, in the main loop, the
//      current color walks to the target in 450 ms with smooth exit, interpolated in
//      OKLab. settings_accent() only READS the result — the hot path stays
//      three copied floats.
//
// Outside home, detail and player (Settings, guide, search, library) nobody
// requests anything, and the color STAYS the last title's: it is what keeps "live" from turning into
// "flashing" when opening Settings. With no title at all yet (first startup),
// it is the default color (white) — but the last title survives shutdown in
// corviva.txt, so the first frame of the next startup is already born colored.
//
// AFTER THE OWNER'S REPORT (25/09/2026, "the colors are too similar, it is not
// picking right"), three more things: the highlight can come from the title's LOGO
// ("Cor da logo"), the highlight surfaces can be a GRADIENT of its
// colors ("Dinâmica gradiente") and the art's colors can LEAK into the interface as
// ambient light ("Dinâmica imersiva", gfx_ambient).
//
// This module does NOT depend on settings, gfx or SDL: the caller passes the mode and the
// clock. It is what lets tests/live_color.sh compile only it.
#ifndef NV_LIVE_COLOR_H
#define NV_LIVE_COLOR_H

// Mode, in the order of the "Cor de destaque" options that turn it on. Each one contains
// the previous.
#define LIVE_COLOR_OFF  0
#define LIVE_COLOR_SIMPLE    1   // "Dinâmica": only the highlight follows the art
#define LIVE_COLOR_STYLED 2   // "Dinâmica estilizada": highlight + tinted base
#define LIVE_COLOR_GRADIENT  3   // "Dinâmica gradiente": + highlight surfaces as a gradient
#define LIVE_COLOR_IMMERSIVE   4   // "Dinâmica imersiva": + the art's color leaking as light

// Priority of the requester (the higher wins within the same frame).
#define LIVE_COLOR_HOME     1
#define LIVE_COLOR_DETAIL  2
#define LIVE_COLOR_PLAYER   3

typedef struct {
  int   ok;           // 0 = art with no usable color (gray, black and white)
  int   transparent; // >= 20% of the samples transparent: it is a LOGO
  float accent[3];    // sRGB 0..1, already with lightness/chroma at the limit
  float base[3];      // sRGB 0..1, o fundo escuro tingido (estilizado em diante)
  float grad[3][3];   // three gradient stops, from lightest to darkest
  float region[4][3]; // light from left, right, top and bottom (immersive)
} LiveColorPalette;

// Pixels R,G,B,A (SDL's ABGR8888 on little endian), `pitch` in bytes. Pure:
// no state, no allocation. Returns p->ok.
int  live_color_extract(const unsigned char *px, int w, int h, int pitch,
                     LiveColorPalette *p);
// Stores the palette of `chave` (the art's url, the same as the texture cache's).
// May be called from ANY thread: the decode thread is the one that calls it.
void live_color_annotate(const char *key2, const LiveColorPalette *p);
// The already-recorded palette of `chave`, without requesting anything or touching the scene: 1 if there is one.
// It is what the 1.4.8 card preview (whatsnew148.c) uses to show three
// titles with the colors of each without changing the interface color.
int  live_color_palette(const char *key2, LiveColorPalette *p);
// Says which art is on stage this frame. From the draw thread. Cheap: a string
// hash and a comparison; calling it every frame is the expected use.
void live_color_set(const char *key2, int priority);
// The LOGO of the same title (the clearlogo's url). It counts together with the request of the same
// priority; with "Cor da logo" on, the highlight and the gradient come from it, and the
// art keeps the base and the ambient light. A white/black logo falls back to the art.
void live_color_set_logo(const char *key2, int priority);
// Once per frame, before the draw. `dt` in seconds.
void live_color_frame(float dt, int mode, int useLogo, int reduced);

// The current color (animated). Only makes sense with the mode on.
void live_color_accent(float *r, float *g, float *b);
// Current background: NV_COR_FUNDO (#0D0D0D) outside the stylized mode. It is this vector that
// NV_COLOR_BG_R/G/B read (layout.h), and gfx.c passes it to the highlight's and the
// detail's ramps — that is why the tinted background does not require editing each screen.
extern float nv_color_bg_live[3];
// The SAME highlight that live_color_accent returns, and its gradient: gfx.c paints as a
// gradient every GFX_COLOR/GFX_RING whose color is EXACTLY nv_accent_live when
// nv_grad_active — and that is how the highlight surfaces of ~40 files become a
// gradient with none of them changing. See gfx_rect.
extern float nv_accent_live[3];
extern float nv_grad_live[3][3];
extern int   nv_grad_active;
// Ambient light (immersive): the four region colors, the strength 0..1 (fades in and
// out with the mode) and the clock in seconds for the "breathing" (0 with
// reduced animations: the light stays still).
extern float nv_ambient_live[4][3];
extern float nv_ambient_force;
extern float nv_time_live;

// corviva.txt: load at startup (after data_start) and save when
// there is news. Saving limits itself to once every 20 s.
void live_color_load(void);
void live_color_write_if_need(int force);

// For the tests: conversions and the retarget count.
void live_color_srgb_to_oklab(const float rgb[3], float lab[3]);
void live_color_oklab_to_srgb(const float lab[3], float rgb[3]);
float live_color_contrast(const float a[3], const float b[3]);   // WCAG, >= 1
int  live_color_retargets(void);
void live_color_reset(void);

// 1.6 "Fundo preto (OLED)": the neutral background becomes true black and an
// art-tinted one sits much closer to black. Set by settings.c.
void live_color_bg_oled(int on);
// 2.0 "Color" and "Color from": `amount` 0..1 scales the tint and the ambient
// light (1 = Rich); `fixed` (sRGB, or NULL) replaces the art as their source.
// The highlight color isn't touched. Only matters with LIVE_COLOR_IMMERSIVE.
void live_color_tint(float amount, const float *fixed);

#endif
