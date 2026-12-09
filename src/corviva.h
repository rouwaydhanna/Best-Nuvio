// LIVE COLOR: the "Dinâmica" theme of "Cor de destaque" (owner, 25/09/2026: "the accent
// color is the hero's predominant color [...] it is going to be a living interface").
//
// Three pieces, and only three:
//   1. EXTRACTION (corviva_extrair): a highlight color and a base color from
//      the pixels that tex_cache.c's decode thread ALREADY has in hand. There is no
//      read-back from the GPU nor extra decode: it is the same surface that
//      becomes a texture, sampled on a 32x18 grid.
//   2. WHO COMMANDS THE COLOR (corviva_definir): home, detail and player say, in
//      the draw, which art is the title on stage's. The request of HIGHEST
//      priority in the frame wins (the player beats the detail, which beats the home), and
//      only after it stays still for 150 ms — scrolling the highlight fast does not
//      flash the whole interface.
//   3. MOTION (corviva_quadro): once per frame, in the main loop, the
//      current color walks to the target in 450 ms with smooth exit, interpolated in
//      OKLab. ajustes_acento() only READS the result — the hot path stays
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
// ambient light ("Dinâmica imersiva", gfx_ambiente).
//
// This module does NOT depend on settings, gfx or SDL: the caller passes the mode and the
// clock. It is what lets tests/corviva.sh compile only it.
#ifndef NV_CORVIVA_H
#define NV_CORVIVA_H

// Mode, in the order of the "Cor de destaque" options that turn it on. Each one contains
// the previous.
#define CORVIVA_DESLIGADA  0
#define CORVIVA_SIMPLES    1   // "Dinâmica": only the highlight follows the art
#define CORVIVA_ESTILIZADA 2   // "Dinâmica estilizada": highlight + tinted base
#define CORVIVA_GRADIENTE  3   // "Dinâmica gradiente": + highlight surfaces as a gradient
#define CORVIVA_IMERSIVA   4   // "Dinâmica imersiva": + the art's color leaking as light

// Priority of the requester (the higher wins within the same frame).
#define CORVIVA_HOME     1
#define CORVIVA_DETALHE  2
#define CORVIVA_PLAYER   3

typedef struct {
  int   ok;           // 0 = art with no usable color (gray, black and white)
  int   transparente; // >= 20% of the samples transparent: it is a LOGO
  float acento[3];    // sRGB 0..1, already with lightness/chroma at the limit
  float base[3];      // sRGB 0..1, o fundo escuro tingido (estilizado em diante)
  float grad[3][3];   // three gradient stops, from lightest to darkest
  float regiao[4][3]; // light from left, right, top and bottom (immersive)
} CorvivaPaleta;

// Pixels R,G,B,A (SDL's ABGR8888 on little endian), `pitch` in bytes. Pure:
// no state, no allocation. Returns p->ok.
int  corviva_extrair(const unsigned char *px, int w, int h, int pitch,
                     CorvivaPaleta *p);
// Stores the palette of `chave` (the art's url, the same as the texture cache's).
// May be called from ANY thread: the decode thread is the one that calls it.
void corviva_anotar(const char *chave, const CorvivaPaleta *p);
// The already-recorded palette of `chave`, without requesting anything or touching the scene: 1 if there is one.
// It is what the 1.4.8 card preview (novidades148.c) uses to show three
// titles with the colors of each without changing the interface color.
int  corviva_paleta(const char *chave, CorvivaPaleta *p);
// Says which art is on stage this frame. From the draw thread. Cheap: a string
// hash and a comparison; calling it every frame is the expected use.
void corviva_definir(const char *chave, int prioridade);
// The LOGO of the same title (the clearlogo's url). It counts together with the request of the same
// priority; with "Cor da logo" on, the highlight and the gradient come from it, and the
// art keeps the base and the ambient light. A white/black logo falls back to the art.
void corviva_definir_logo(const char *chave, int prioridade);
// Once per frame, before the draw. `dt` in seconds.
void corviva_quadro(float dt, int modo, int usarLogo, int reduzido);

// The current color (animated). Only makes sense with the mode on.
void corviva_acento(float *r, float *g, float *b);
// Current background: NV_COR_FUNDO (#0D0D0D) outside the stylized mode. It is this vector that
// NV_COR_FUNDO_R/G/B read (layout.h), and gfx.c passes it to the highlight's and the
// detail's ramps — that is why the tinted background does not require editing each screen.
extern float nv_cor_fundo_viva[3];
// The SAME highlight that corviva_acento returns, and its gradient: gfx.c paints as a
// gradient every GFX_COR/GFX_ANEL whose color is EXACTLY nv_acento_viva when
// nv_grad_ativo — and that is how the highlight surfaces of ~40 files become a
// gradient with none of them changing. See gfx_rect.
extern float nv_acento_viva[3];
extern float nv_grad_viva[3][3];
extern int   nv_grad_ativo;
// Ambient light (immersive): the four region colors, the strength 0..1 (fades in and
// out with the mode) and the clock in seconds for the "breathing" (0 with
// reduced animations: the light stays still).
extern float nv_ambiente_viva[4][3];
extern float nv_ambiente_forca;
extern float nv_tempo_viva;

// corviva.txt: load at startup (after dados_iniciar) and save when
// there is news. Saving limits itself to once every 20 s.
void corviva_carregar(void);
void corviva_gravar_se_preciso(int forcar);

// For the tests: conversions and the retarget count.
void corviva_srgb_para_oklab(const float rgb[3], float lab[3]);
void corviva_oklab_para_srgb(const float lab[3], float rgb[3]);
float corviva_contraste(const float a[3], const float b[3]);   // WCAG, >= 1
int  corviva_retargets(void);
void corviva_zerar(void);

// 1.6 "Fundo preto (OLED)": the neutral background becomes true black and an
// art-tinted one sits much closer to black. Set by ajustes.c.
void corviva_fundo_oled(int ligado);

#endif
