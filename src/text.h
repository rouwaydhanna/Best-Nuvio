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
  TXT_TITLE1, TXT_TITLE2, TXT_TITLE3, TXT_HEADLINE,
  TXT_BODY, TXT_CALLOUT, TXT_CAPTION, TXT_CAPTION2, TXT_MINI,
  // The two player ones come from the web app, not from the tvOS scale. They stay
  // at the END of the enum on purpose: the ESTILOS table in text.c is indexed by
  // this order, and inserting in the middle silently shifts all the following
  // styles.
  TXT_PLR_TITLE, TXT_PLR_BODY, TXT_ROW_TITLE, TXT_HERO_SEC,
  // DETAIL screen, measured on the web app. They do not reuse any tvOS style
  // because none matches: the synopsis there is 26/400 and TXT_CAPTION here is
  // 22/400 — four pixels that change how many lines fit in the block.
  TXT_DET_BUTTON,   // .series-primary-btn      25 / 600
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
  TXT_PG_CLOCK, TXT_PG_END, TXT_PG_LABEL, TXT_PG_GRAV,
  TXT_PANEL_TITLE, TXT_PANEL_ITEM,
  TXT_CW_TITLE, TXT_CW_META, TXT_CW_BADGE,
  TXT_RANK,
  // External subtitle: 50%..200%, in steps of 10. The C9 firmware offers only
  // five steps; these fonts belong to the app's own overlay.
  TXT_SUB_50, TXT_SUB_60, TXT_SUB_70, TXT_SUB_80,
  TXT_SUB_90, TXT_SUB_100, TXT_SUB_110, TXT_SUB_120,
  TXT_SUB_130, TXT_SUB_140, TXT_SUB_150, TXT_SUB_160,
  TXT_SUB_170, TXT_SUB_180, TXT_SUB_190, TXT_SUB_200,
  TXT_PLR_PERSON,   // names in the player's Cast and Filmography, read from the sofa
  // The player's controls (deck.c), made to be read from the sofa: nothing under 28.
  TXT_DK_HUGE,      // the minutes left and the time while seeking: digit by digit
  TXT_DK_NAME, TXT_DK_VALUE, TXT_DK_TITLE, TXT_DK_WORD, TXT_DK_TIME, TXT_DK_CARD,
  TXT_DK_TEXT, TXT_DK_END, TXT_DK_LABEL, TXT_DK_SUB,
  TXT_TW_WORD, TXT_TW_SUB,   // the buttons of the title page (title_word.c), a step smaller
  // Roboto Condensed on the content surfaces: Home, details, collections,
  // Explore, Library and Schedule. Own IDs prevent the menus' font from
  // altering these texts or reusing cache textures with another face.
  TXT_COND_TITLE1, TXT_COND_TITLE2, TXT_COND_TITLE3,
  TXT_COND_HEADLINE, TXT_COND_CALLOUT, TXT_COND_CAPTION,
  TXT_COND_CAPTION2, TXT_COND_MINI, TXT_COND_PLR_BODY,
  TXT_COND_ROW_TITLE, TXT_COND_HERO_SEC, TXT_COND_HERO_META,
  TXT_COND_HERO_SIN, TXT_COND_DET_BUTTON, TXT_COND_DET_META,
  TXT_COND_DET_SIN, TXT_COND_DET_META2, TXT_COND_PANEL_TITLE,
  TXT_COND_PANEL_ITEM, TXT_COND_CW_TITLE, TXT_COND_CW_META,
  TXT_COND_CW_BADGE, TXT_COND_PG_END, TXT_COND_BODY,
  TXT_NSOURCES
} TxtStyle;

typedef struct { GLuint tex; int w, h; } TxtLine;

// Alternative families used ONLY by the external subtitle renderer.
// The historical value INTER identifies the interface's main font, which can now
// be Inter, DM Sans or Open Sans; the subtitle choice remains separate.
typedef enum {
  TXT_FAMILY_INTER = 0,
  TXT_FAMILY_LG,
  TXT_FAMILY_DROID,
  TXT_FAMILY_NETFLIX,
  // Bundled in deploy/app/fonts (the UI fonts), offered for subtitles too.
  TXT_FAMILY_DMSANS,
  TXT_FAMILY_OPENSANS,
  TXT_FAMILY_ROBOTO_COND,
  TXT_FAMILY_N
} TxtFamily;

extern const char *const TXT_FAMILIES_PT[TXT_FAMILY_N];

// Instrumentation: how many lines were RASTERIZED (did not come from the cache)
// in the frame and how long that cost. Rasterizing text is the most expensive
// operation that happens inside a frame, and without a counter there is no way
// to know whether a jank came from there or from the texture upload.
extern int    txt_rasterized;
// Evictions from the line cache. Nonzero with the screen still = the table does
// not fit what the screen draws, and the text flickers.
extern int    txt_dumps;
extern double txt_ms;

// `dirResources` is the folder that contains fonts/. On the device it is the
// app's folder; on the Mac, the package's folder — without this parameter the
// font was only searched next to the executable, and running locally fell
// straight to the fallback.
// `escala` is the ratio between the buffer and the layout canvas (2 on a 4K TV,
// 1 at 1080p). The fonts are opened at that size and the returned line still
// measures in layout units — see text.c.
int  txt_start(const char *dirResources, float scale);
void txt_end(void);
// 0 Inter Display (shown as Inter), 1 DM Sans, 2 Open Sans.
// Before txt_start it chooses the startup font; afterwards
// it swaps the faces and invalidates the already-rasterized lines.
// Returns 0 if the chosen family's files cannot be opened.
int  txt_set_source_app(int choice);
// 1 = TXT_COND_* styles use the condensed editorial family (classic look);
// 0 = they use the interface font (1.6). Safe before txt_start.
int  txt_set_editorial(int on);

// Returns a cached line. Color in 0..255. Never returns NULL; on failure, w/h = 0.
// Resets the frame's rasterization budget. Call once per frame, before drawing;
// without it the budget runs out and the text vanishes.
void txt_new_frame(void);
// Lines refused so far because the per-frame raster budget ran out (they come
// back empty and are retried next frame). A screen compares the value before
// and after drawing a block to know whether the block came out COMPLETE, and
// keeps it hidden until it does, instead of letting it fill in line by line.
extern unsigned long txt_refused;
// Lets this frame rasterize up to `n` more long lines than TXT_BY_FRAME.
// For a block that is still hidden while it warms up: it shows sooner, and
// the extra cost lands on frames where nothing new is on screen yet.
void txt_boost(int n);
// The same for the NEXT frame: txt_new_frame clears the one above.
void txt_boost_next(int n);
// Discards textures of lines not recently used; useful before opening panels
// during the video, when the Home is no longer visible.
void txt_prune_inactive(unsigned frames);

TxtLine txt_line(TxtStyle style, const char *s, int r, int g, int b, int a);

// Same as txt_line, but picks one of the safe families for the subtitle. If the
// system font does not exist (for example in the Mac preview), it falls back to
// the embedded Inter and logs the fallback once.
TxtLine txt_line_family(TxtStyle style, const char *s, int r, int g,
                           int b, int a, TxtFamily family);

// A line that NEVER exceeds `maxW`: cuts by word (or by character, if a single
// word already overflows) and closes with "…". Content that comes from outside
// (addon name, TMDB genre) has no guaranteed length, and without a cut it
// invades the neighboring column — which is what showed up in the Top 10 and in
// the tracks sheet.
TxtLine txt_line_cut(TxtStyle style, const char *s, int r, int g, int b,
                         int a, float maxW);
TxtLine txt_line_cut_family(TxtStyle style, const char *s, int r, int g,
                                 int b, int a, float maxW, TxtFamily family);

// EMPHASIS for subtitles. Netflix Sans uses real Regular or Medium; only the
// italic is still synthetic, since there is no italic face in the package.
#define TXT_ENF_BOLD 1
#define TXT_ENF_ITALIC 2
TxtLine txt_line_cut_emphasis(TxtStyle style, const char *s, int r, int g,
                                int b, int a, float maxW, TxtFamily family,
                                int emphasis);
// Text-shadow of the Enhanced HTML overlay: 0/1/2, 0/3/6 and 0/6/12.
// The texture includes a 20 px margin; draw at (x-20,y-20).
TxtLine txt_line_shadow_emphasis(TxtStyle style, const char *s, float maxW,
                                 TxtFamily family, int emphasis);
// Measures a line without rasterizing or taking up the cache; used to break long
// subtitles at the overlay's width, like the web app's white-space: pre-wrap.
float txt_measure_emphasis(TxtStyle style, const char *s, TxtFamily family,
                        int emphasis);

// Desenha no canto superior esquerdo (x,y).
void txt_draw(TxtLine l, float x, float y);
void txt_draw_alpha(TxtLine l, float x, float y, float alpha);
// Text whose gray follows a focus spring: the resting ink and the focused ink
// are two cached rasters, crossfaded by `f`. Flipping the colour at the middle
// of the spring reads as a flicker. `maxW` 0 = no cut.
void txt_draw_ink(TxtStyle style, const char *s, float maxW, int rest, int focused,
                  float f, float x, float y, float alpha);

// Draws with SPACING between letters (tracking) and returns the total width.
// SDL_ttf has no tracking, and the tvOS page title depends on it: without the
// wide spacing the same text in capitals looks like shouting, not like a
// header. Pass x = -1 to only measure, without drawing.
float txt_tracking(TxtStyle style, const char *s, int r, int g, int b,
                   float x, float y, float alpha, float tracking);

// Draws text BROKEN into lines that fit in `larg`, returning the height used.
// Without this, any variable-size text (episode synopsis, title name) leaks into
// the neighboring column — there is no "write short enough" when the content
// comes from outside.
float txt_block(TxtStyle style, const char *s, int r, int g, int b,
                float x, float y, float larg, float leading, float alpha, int maxLines);

// The name of a title that has no logo, standing on `base` as the logo would: one
// line when it fits in `larg`, two smaller ones when it does not. Returns the height;
// alpha 0 only measures.
float txt_name(const char *s, float x, float base, float larg, float alpha);

// Same block, but RIGHT-ALIGNED: each line ends at `xDir`. The credits in the
// bottom right corner need this — left-aligned, they end up with a ragged edge
// against the card's margin.
float txt_block_dir(TxtStyle style, const char *s, int r, int g, int b,
                    float xDir, float y, float larg, float leading,
                    float alpha, int maxLines);

#endif
