// Text: SDL_ttf rasterizes to a texture, with a cache by (font,size,string).
// Without a cache, each frame would rasterize the same row titles again —
// text rasterization is expensive and the content here changes little.
#ifndef NV_TEXT_H
#define NV_TEXT_H
#include "gl_compat.h"

// tvOS scale. Each style carries size AND weight: on the device the difference
// between a title and a subtitle comes from the weight as much as from the size,
// and using a single weight flattens the whole hierarchy — it is what made the
// screen look "everything the same size, some bigger".
typedef enum {
  TXT_TITULO1, TXT_TITULO2, TXT_TITULO3, TXT_HEADLINE,
  TXT_BODY, TXT_CALLOUT, TXT_CAPTION, TXT_CAPTION2, TXT_MINI,
  // The two player ones come from the web app, not from the tvOS scale. They stay
  // at the END of the enum on purpose: the ESTILOS table in text.c is indexed by
  // this order, and inserting in the middle silently shifts all the following
  // styles.
  TXT_PLR_TITULO, TXT_PLR_CORPO, TXT_ROW_TITULO, TXT_HERO_SEC,
  // DETAIL screen, measured on the web app. They do not reuse any tvOS style
  // because none matches: the synopsis there is 26/400 and TXT_CAPTION here is
  // 22/400 — four pixels that change how many lines fit in the block.
  TXT_DET_BOTAO,   // .series-primary-btn      25 / 600
  TXT_DET_META,    // .series-detail-support   25 / 400
  TXT_DET_SIN,     // .series-detail-description 26 / 400
  TXT_DET_META2,   // .detail-meta-row.secondary 23 / 400
  // HERO meta line: 21 / 500, rgb(179,179,179). It is not TXT_CAPTION
  // (22/400) nor TXT_CALLOUT (28/500) — one gets the weight wrong, the other the
  // size, and the line ended up either too faded or too heavy against the art.
  TXT_HERO_META,
  // Hero synopsis: .home-hero-description, 22/400 solid white. TXT_CAPTION has
  // the same size but is gray — the color comes from whoever draws, the style
  // does not.
  TXT_HERO_SIN,
  // Top corner of the PLAYER, from the web's #playerUiRoot block:
  //   .player-clock          26 / 600
  //   .player-ends-at        20 / 400
  //   .player-parental-label 22 / 600
  //   .player-parental-severity and .player-parental-separator 22 / 400
  TXT_PG_RELOGIO, TXT_PG_FIM, TXT_PG_ROTULO, TXT_PG_GRAV,
  TXT_PAINEL_TITULO, TXT_PAINEL_ITEM,
  TXT_CW_TITULO, TXT_CW_META, TXT_CW_BADGE,
  TXT_RANK,
  // External subtitle: 50%..200%, in steps of 10. The C9 firmware offers only
  // five steps; these fonts belong to the app's own overlay.
  TXT_LEG_50, TXT_LEG_60, TXT_LEG_70, TXT_LEG_80,
  TXT_LEG_90, TXT_LEG_100, TXT_LEG_110, TXT_LEG_120,
  TXT_LEG_130, TXT_LEG_140, TXT_LEG_150, TXT_LEG_160,
  TXT_LEG_170, TXT_LEG_180, TXT_LEG_190, TXT_LEG_200,
  // Roboto Condensed on the content surfaces: Home, details, collections,
  // Explore, Library and Schedule. Own IDs prevent the menus' font from
  // altering these texts or reusing cache textures with another face.
  TXT_COND_TITULO1, TXT_COND_TITULO2, TXT_COND_TITULO3,
  TXT_COND_HEADLINE, TXT_COND_CALLOUT, TXT_COND_CAPTION,
  TXT_COND_CAPTION2, TXT_COND_MINI, TXT_COND_PLR_CORPO,
  TXT_COND_ROW_TITULO, TXT_COND_HERO_SEC, TXT_COND_HERO_META,
  TXT_COND_HERO_SIN, TXT_COND_DET_BOTAO, TXT_COND_DET_META,
  TXT_COND_DET_SIN, TXT_COND_DET_META2, TXT_COND_PAINEL_TITULO,
  TXT_COND_PAINEL_ITEM, TXT_COND_CW_TITULO, TXT_COND_CW_META,
  TXT_COND_CW_BADGE, TXT_COND_PG_FIM, TXT_COND_BODY,
  TXT_NFONTES
} TxtEstilo;

typedef struct { GLuint tex; int w, h; } TxtLinha;

// Alternative families used ONLY by the external subtitle renderer.
// The historical value INTER identifies the interface's main font, which can now
// be Inter, DM Sans or Open Sans; the subtitle choice remains separate.
typedef enum {
  TXT_FAMILIA_INTER = 0,
  TXT_FAMILIA_LG,
  TXT_FAMILIA_DROID,
  TXT_FAMILIA_NETFLIX,
  // Bundled in deploy/app/fonts (the UI fonts), offered for subtitles too.
  TXT_FAMILIA_DMSANS,
  TXT_FAMILIA_OPENSANS,
  TXT_FAMILIA_ROBOTO_COND,
  TXT_FAMILIA_N
} TxtFamilia;

extern const char *const TXT_FAMILIAS_PT[TXT_FAMILIA_N];

// Instrumentation: how many lines were RASTERIZED (did not come from the cache)
// in the frame and how long that cost. Rasterizing text is the most expensive
// operation that happens inside a frame, and without a counter there is no way
// to know whether a jank came from there or from the texture upload.
extern int    txt_rasterizadas;
// Evictions from the line cache. Nonzero with the screen still = the table does
// not fit what the screen draws, and the text flickers.
extern int    txt_despejos;
extern double txt_ms;

// `dirRecursos` is the folder that contains fonts/. On the device it is the
// app's folder; on the Mac, the package's folder — without this parameter the
// font was only searched next to the executable, and running locally fell
// straight to the fallback.
// `escala` is the ratio between the buffer and the layout canvas (2 on a 4K TV,
// 1 at 1080p). The fonts are opened at that size and the returned line still
// measures in layout units — see text.c.
int  txt_iniciar(const char *dirRecursos, float escala);
void txt_encerrar(void);
// 0 Inter Display (shown as Inter), 1 DM Sans, 2 Open Sans.
// Before txt_iniciar it chooses the startup font; afterwards
// it swaps the faces and invalidates the already-rasterized lines.
// Returns 0 if the chosen family's files cannot be opened.
int  txt_definir_fonte_app(int escolha);
// 1 = TXT_COND_* styles use the condensed editorial family (classic look);
// 0 = they use the interface font (1.6). Safe before txt_iniciar.
int  txt_definir_editorial(int ligado);

// Returns a cached line. Color in 0..255. Never returns NULL; on failure, w/h = 0.
// Resets the frame's rasterization budget. Call once per frame, before drawing;
// without it the budget runs out and the text vanishes.
void txt_novo_quadro(void);
// Lines refused so far because the per-frame raster budget ran out (they come
// back empty and are retried next frame). A screen compares the value before
// and after drawing a block to know whether the block came out COMPLETE, and
// keeps it hidden until it does, instead of letting it fill in line by line.
extern unsigned long txt_recusadas;
// Lets this frame rasterize up to `n` more long lines than TXT_POR_QUADRO.
// For a block that is still hidden while it warms up: it shows sooner, and
// the extra cost lands on frames where nothing new is on screen yet.
void txt_reforco(int n);
// Discards textures of lines not recently used; useful before opening panels
// during the video, when the Home is no longer visible.
void txt_podar_inativas(unsigned quadros);

TxtLinha txt_linha(TxtEstilo estilo, const char *s, int r, int g, int b, int a);

// Same as txt_linha, but picks one of the safe families for the subtitle. If the
// system font does not exist (for example in the Mac preview), it falls back to
// the embedded Inter and logs the fallback once.
TxtLinha txt_linha_familia(TxtEstilo estilo, const char *s, int r, int g,
                           int b, int a, TxtFamilia familia);

// A line that NEVER exceeds `maxW`: cuts by word (or by character, if a single
// word already overflows) and closes with "…". Content that comes from outside
// (addon name, TMDB genre) has no guaranteed length, and without a cut it
// invades the neighboring column — which is what showed up in the Top 10 and in
// the tracks sheet.
TxtLinha txt_linha_corta(TxtEstilo estilo, const char *s, int r, int g, int b,
                         int a, float maxW);
TxtLinha txt_linha_corta_familia(TxtEstilo estilo, const char *s, int r, int g,
                                 int b, int a, float maxW, TxtFamilia familia);

// EMPHASIS for subtitles. Netflix Sans uses real Regular or Medium; only the
// italic is still synthetic, since there is no italic face in the package.
#define TXT_ENF_NEGRITO 1
#define TXT_ENF_ITALICO 2
TxtLinha txt_linha_corta_enfase(TxtEstilo estilo, const char *s, int r, int g,
                                int b, int a, float maxW, TxtFamilia familia,
                                int enfase);
// Text-shadow of the Enhanced HTML overlay: 0/1/2, 0/3/6 and 0/6/12.
// The texture includes a 20 px margin; draw at (x-20,y-20).
TxtLinha txt_linha_sombra_enfase(TxtEstilo estilo, const char *s, float maxW,
                                 TxtFamilia familia, int enfase);
// Measures a line without rasterizing or taking up the cache; used to break long
// subtitles at the overlay's width, like the web app's white-space: pre-wrap.
float txt_medir_enfase(TxtEstilo estilo, const char *s, TxtFamilia familia,
                        int enfase);

// Desenha no canto superior esquerdo (x,y).
void txt_desenhar(TxtLinha l, float x, float y);
void txt_desenhar_alpha(TxtLinha l, float x, float y, float alpha);

// Draws with SPACING between letters (tracking) and returns the total width.
// SDL_ttf has no tracking, and the tvOS page title depends on it: without the
// wide spacing the same text in capitals looks like shouting, not like a
// header. Pass x = -1 to only measure, without drawing.
float txt_tracking(TxtEstilo estilo, const char *s, int r, int g, int b,
                   float x, float y, float alpha, float tracking);

// Draws text BROKEN into lines that fit in `larg`, returning the height used.
// Without this, any variable-size text (episode synopsis, title name) leaks into
// the neighboring column — there is no "write short enough" when the content
// comes from outside.
float txt_bloco(TxtEstilo estilo, const char *s, int r, int g, int b,
                float x, float y, float larg, float leading, float alpha, int maxLinhas);

// Same block, but RIGHT-ALIGNED: each line ends at `xDir`. The credits in the
// bottom right corner need this — left-aligned, they end up with a ragged edge
// against the card's margin.
float txt_bloco_dir(TxtEstilo estilo, const char *s, int r, int g, int b,
                    float xDir, float y, float larg, float leading,
                    float alpha, int maxLinhas);

#endif
