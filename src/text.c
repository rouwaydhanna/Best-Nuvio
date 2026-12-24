#include "text.h"
#include "lang.h"
#include "gfx.h"
#include "layout.h"
#include "milestone.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

// How many lines of text are kept at the same time.
//
// 256 hit the limit when the title page gained the comments section: each card
// is ~7 lines (name, five of text and the footer) and they coexist with
// episodes, cast, tabs, synopsis and the two meta lines. Past the ceiling, the
// LRU evicts lines that the SCREEN ITSELF is still going to draw in the same
// frame; they come back through the TXT_BY_FRAME queue, two at a time, and are
// evicted again. It is this loop that shows up as the text "flickering".
//
// 512 does not change the lookup cost (probing starts from the hash and stops
// at the first hole) nor the rasterization cost. It costs texture memory for
// lines that are not on screen — the price of not re-rasterizing the ones that
// are.
#define MAX_LINES 512

typedef struct {
  char key2[288];
  unsigned long hash;   // FNV-1a of the key, to skip the strcmp
  TxtLine line;
  unsigned long use;
  unsigned long frameUse;
  int busy;
} Entry;

// Factor between the BUFFER pixel and the layout pixel. Fonts are opened at
// `corpo * escala` and the cached line stores the measurement DIVIDED by it, so
// everything else in the app keeps measuring in 1920x1080 while the glyph has
// the screen's real resolution.
//
// Without this the text was rasterized at 1080p and scaled up 2x on the 4K TV —
// which is exactly the blur the owner saw comparing with the web app, where the
// browser rasterizes at devicePixelRatio.
static float scaleTxt = 1.0f;
static TTF_Font *sources[TXT_NSOURCES];

// The TTF files of the four weights, READ ONCE and kept alive as long as the
// app lives: the FreeType faces read from them on demand, so freeing here would
// be reading freed memory at the first new glyph. They are ~1,6 MB in total.
// `ownerWeight` marks which pointers are owned: weights that point to the same
// file share the buffer and only one of them frees it.
static unsigned char *bytesWeight[4];
static size_t         sizeWeight[4];
static int            ownerWeight[4];
// The editorial family does not follow the interface's font choice. The four
// weights stay alive until txt_end because the SDL_ttf faces read the
// buffer.
static unsigned char *bytesCond[4];
static size_t         sizeCond[4];
// Each style's RWops. Kept because we open with freesrc=0 (the buffer is
// shared, the font cannot close it) and someone has to close it in
// txt_end.
static SDL_RWops     *rwSource[TXT_NSOURCES];
static char baseSources[512];
static int sourceAppChosen;
static int sourceAppReady;
// 1.6: the TXT_COND_* styles use Roboto Condensed only when this is on
// (Settings > Look > "Fonte dos títulos"). Off, they use the interface
// font, so every screen speaks one typeface.
static int editorialOn = 1;

// Reads the whole file into a new buffer. NULL if it does not open.
static unsigned char *readAll(const char *path_str, size_t *size) {
  FILE *f = fopen(path_str, "rb");
  unsigned char *b;
  long n;
  *size = 0;
  if (!f) return NULL;
  if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
  n = ftell(f);
  if (n <= 0) { fclose(f); return NULL; }
  rewind(f);
  b = malloc((size_t)n);
  if (!b) { fclose(f); return NULL; }
  if (fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); fclose(f); return NULL; }
  fclose(f);
  *size = (size_t)n;
  return b;
}
// The alternatives are only opened for the 16 subtitle styles and on demand.
// Opening the whole matrix (all families x all of the app's styles) would spend
// memory on a weak TV for a preference that affects four lines at most.
#define TXT_SUB_N (TXT_SUB_200 - TXT_SUB_50 + 1)
static TTF_Font *sourcesSubAlt[TXT_FAMILY_N][TXT_SUB_N];
static TTF_Font *sourcesSubInter[TXT_SUB_N];
static SDL_RWops *rwSubInter[TXT_SUB_N];
static unsigned char *bytesSubInter;
static size_t sizeSubInter;
static unsigned char sourceSubTried[TXT_FAMILY_N][TXT_SUB_N];
static int noticeFallback[TXT_FAMILY_N];
static TTF_Font *sourcesNetflix[2][TXT_SUB_N];
static SDL_RWops *rwNetflix[2][TXT_SUB_N];
static unsigned char *bytesNetflix[2];
static size_t sizeNetflix[2];
static char pathNetflix[2][512];
static unsigned char netflixTried[2][TXT_SUB_N];
const char *const TXT_FAMILIES_PT[TXT_FAMILY_N] = {
  "Inter", "LG Display", "Droid Sans", "Netflix Sans",
  "DM Sans", "Open Sans", "Roboto Condensed"
};

static Entry cache[MAX_LINES];

// How many NEW lines can be rasterized per frame.
//
// Measured on the device: entering the detail page rasterizes 12 lines at once
// and costs 12 ms — a whole frame, and the hitch shows up exactly in the
// transition that is meant to be smooth. Rasterizing in a trickle makes the
// text settle one or two frames later, which nobody sees; the hitch, everybody
// sees.
// 2 and not 4: with 4 the worst frame measured 6 ms on text alone, and the goal
// here is that NO part alone eats more than a third of the frame.
// FOUR, and the number is MEASURED and not chosen.
//
// It was two, and the ceiling exists for a real reason: rasterizing costs, and a
// new screen asks for dozens of never-seen lines at once. But with two, OPENING
// A MODAL left most of the text blank for several frames — lines come in two at
// a time and, on a slower device, that reads as "the text vanishes". That was
// the owner's report on Tizen, and the same thing the options modal photo showed
// with an empty line.
//
// MEASURED on the LG OLED65C9 before touching it: "texto 2.5ms em 2 linhas",
// worst frame 23,6 ms, 0 janks. Four lines cost ~5 ms in the frame where the
// screen opens, and ONLY in that one — in steady state the telemetry says "texto
// 0.0ms em 0 linhas". The jank counter is what decides whether this number can
// go higher; if it leaves zero when opening a screen, the right thing is to go
// back to three, not to ignore it.
#define TXT_BY_FRAME 4
static int rastInThisFrame;
#define TXT_SHORT_BY_FRAME 16
static int rastShortInThisFrame;
static unsigned long frameTxt = 1;

static int boostFrame, boostNext;
unsigned long txt_refused = 0;
void txt_new_frame(void) {
  rastInThisFrame = 0; rastShortInThisFrame = 0; boostFrame = boostNext; boostNext = 0; frameTxt++;
}
void txt_boost(int n) { if (n > boostFrame) boostFrame = n; }
void txt_boost_next(int n) { if (n > boostNext) boostNext = n; }

void txt_prune_inactive(unsigned frames) {
  for (int i = 0; i < MAX_LINES; i++) {
    if (!cache[i].busy || frameTxt - cache[i].frameUse <= frames) continue;
    if (cache[i].line.tex) {
      gfx_tex_forget(cache[i].line.tex);
      glDeleteTextures(1, &cache[i].line.tex);
    }
    memset(&cache[i], 0, sizeof cache[i]);
  }
}
static unsigned long clock_ = 1;
int    txt_rasterized = 0;
// How many lines were EVICTED to make room for others. Zero is the healthy
// state. If it goes back up with the screen still, the table filled up again and
// the text will flicker — it is better to read that off a counter than to find
// out from the complaint of whoever is looking at the screen.
int    txt_dumps = 0;
double txt_ms = 0.0;

// Weight per style. The embedded families use real-weight files when available
// (Inter Display does not include SemiBold: it uses Medium in that case).
// Synthetic bold (TTF_SetFontStyle) only comes in
// for the FALLBACK families (LG, Droid), which have no Bold file of their own.
// This matters because synthetic bold fattens the strokes without redrawing
// anything, and next to a real Bold the difference shows right away in large
// titles.
//
// The plain embedded Inter widens the interface lines by around 10% relative to
// Inter Display. The latter matches better the compact look of the Home and
// card references. The plain Inter stays in the subtitles.
enum { WEIGHT_REGULAR, WEIGHT_MEDIUM, WEIGHT_SEMIBOLD, WEIGHT_BOLD, WEIGHT_N };
static const struct { int body_text, weight; } STYLES[TXT_NSOURCES] = {
  { NV_FT_TITLE1,  WEIGHT_BOLD   },   // movie title on the detail screen
  // WAS WEIGHT_REGULAR, because of the spaced header of the Apple app's title page.
  // That header NO LONGER EXISTS: the web's detail screen is a scrollable
  // document with no fixed header, and the Apple app's one left the port. Today
  // TXT_TITLE2 is used only by "Biblioteca" (.library-page-title 56/600) and
  // by the empty-state titles of search and library — all THREE at weight 600 on
  // the web. Regular was off by 200 downward on all of them.
  { NV_FT_TITLE2,  WEIGHT_SEMIBOLD }, // .library-page-title e estados vazios
  { NV_FT_TITLE3,  WEIGHT_BOLD   },   // nome dentro do card destaque
  { NV_FT_HEADLINE, WEIGHT_SEMIBOLD }, // cabecalho de fileira
  { NV_FT_BODY,     WEIGHT_MEDIUM },   // button label, episode title
  { NV_FT_CALLOUT,  WEIGHT_MEDIUM },   // genre line
  { NV_FT_CAPTION,  WEIGHT_REGULAR },  // sinopse, texto corrido
  { NV_FT_CAPTION2, WEIGHT_REGULAR },  // creditos, datas, rotulos
  // Below the 23px minimum that tvOS establishes for TEXT — but this is not text
  // to read, it is a content-rating badge, which on the device really is the
  // size of an icon.
  { NV_FT_MINI,     WEIGHT_BOLD    },  // badge de classificacao
  // Player, from the web app: title at 700 and body at 400 (.player-title has
  // font-weight 700; .player-subtitle and .player-time-label do not declare a
  // weight and inherit the normal one).
  { NV_FT_PLR_TITLE, WEIGHT_BOLD    },
  { NV_FT_PLR_BODY,  WEIGHT_REGULAR },
  { NV_FT_ROW_TITLE, WEIGHT_SEMIBOLD },// .home-row-title (600)
  { NV_FT_HERO_SEC,   WEIGHT_SEMIBOLD },// .home-modern-hero-secondary (600)
  { NV_FT_DET_BUTTON, WEIGHT_SEMIBOLD },// .series-primary-btn (600)
  { NV_FT_DET_META,  WEIGHT_REGULAR },
  { NV_FT_DET_SIN,   WEIGHT_REGULAR },
  { NV_FT_DET_META2, WEIGHT_REGULAR },
  { NV_FT_HERO_META, WEIGHT_MEDIUM  },   // .home-modern-hero-meta-line (21/500)
  { NV_FT_HERO_SIN,  WEIGHT_REGULAR },   // .home-hero-description (22/400)
  { NV_FT_PG_CLOCK, WEIGHT_SEMIBOLD},  // .player-clock (26/600)
  { NV_FT_PG_END,     WEIGHT_REGULAR },  // .player-ends-at (20/400)
  { NV_FT_PG_LABEL,  WEIGHT_SEMIBOLD},  // .player-parental-label (22/600)
  { NV_FT_PG_GRAV,    WEIGHT_REGULAR },  // .player-parental-severity (22/400)
  { 36, WEIGHT_REGULAR },             // headers of the official player's panels
  { 24, WEIGHT_BOLD },                // episode/source inside the list
  { 28, WEIGHT_MEDIUM },              // titulo no card Continuar assistindo
  { 23, WEIGHT_REGULAR },             // season and episode name
  { 20, WEIGHT_MEDIUM },              // remaining time on the card badge
  { 110, WEIGHT_BOLD },               // real position in the ranking
  // Same 4,4vh as the Enhanced HTML overlay at 1920x1080: 48 px at 100%.
  // Before, 100% opened at 40 px, so the percentage did not match the web app.
  { 24, WEIGHT_REGULAR }, { 29, WEIGHT_REGULAR }, { 34, WEIGHT_REGULAR },
  { 38, WEIGHT_REGULAR }, { 43, WEIGHT_REGULAR }, { 48, WEIGHT_REGULAR },
  { 53, WEIGHT_REGULAR }, { 58, WEIGHT_REGULAR }, { 62, WEIGHT_REGULAR },
  { 67, WEIGHT_REGULAR }, { 72, WEIGHT_REGULAR }, { 77, WEIGHT_REGULAR },
  { 82, WEIGHT_REGULAR }, { 86, WEIGHT_REGULAR }, { 91, WEIGHT_REGULAR },
  { 96, WEIGHT_REGULAR },
  { 31, WEIGHT_MEDIUM },              // names in the player's Cast and Filmography
  { 156, WEIGHT_BOLD }, { 82, WEIGHT_BOLD }, { 56, WEIGHT_BOLD }, { 46, WEIGHT_BOLD },
  { 42, WEIGHT_BOLD }, { 36, WEIGHT_BOLD }, { 34, WEIGHT_BOLD },
  { 38, WEIGHT_MEDIUM }, { 34, WEIGHT_MEDIUM }, { 30, WEIGHT_MEDIUM }, { 28, WEIGHT_MEDIUM },
  { 29, WEIGHT_BOLD }, { 24, WEIGHT_MEDIUM },
  { NV_FT_TITLE1, WEIGHT_BOLD }, { NV_FT_TITLE2, WEIGHT_SEMIBOLD },
  { NV_FT_TITLE3, WEIGHT_BOLD }, { NV_FT_HEADLINE, WEIGHT_SEMIBOLD },
  { NV_FT_CALLOUT, WEIGHT_MEDIUM }, { NV_FT_CAPTION, WEIGHT_REGULAR },
  { NV_FT_CAPTION2, WEIGHT_REGULAR }, { NV_FT_MINI, WEIGHT_BOLD },
  { NV_FT_PLR_BODY, WEIGHT_REGULAR },
  { NV_FT_ROW_TITLE, WEIGHT_SEMIBOLD },
  { NV_FT_HERO_SEC, WEIGHT_SEMIBOLD },
  { NV_FT_HERO_META, WEIGHT_MEDIUM },
  { NV_FT_HERO_SIN, WEIGHT_REGULAR },
  { NV_FT_DET_BUTTON, WEIGHT_SEMIBOLD },
  { NV_FT_DET_META, WEIGHT_REGULAR },
  { NV_FT_DET_SIN, WEIGHT_REGULAR },
  { NV_FT_DET_META2, WEIGHT_REGULAR },
  { 36, WEIGHT_REGULAR }, { 24, WEIGHT_BOLD },
  { 28, WEIGHT_MEDIUM }, { 23, WEIGHT_REGULAR },
  { 20, WEIGHT_MEDIUM }, { NV_FT_PG_END, WEIGHT_REGULAR },
  { NV_FT_BODY, WEIGHT_MEDIUM },
};

typedef struct {
  TTF_Font *face[TXT_NSOURCES];
  SDL_RWops *rw[TXT_NSOURCES];
  unsigned char *bytes[WEIGHT_N];
  size_t size[WEIGHT_N];
  int owner[WEIGHT_N];
} SourcesApp;

static void closeSourcesApp(SourcesApp *f) {
  for (int i = 0; i < TXT_NSOURCES; i++) {
    if (f->face[i]) TTF_CloseFont(f->face[i]);
    if (f->rw[i]) SDL_FreeRW(f->rw[i]);
  }
  for (int p = 0; p < WEIGHT_N; p++) if (f->owner[p]) free(f->bytes[p]);
  memset(f, 0, sizeof *f);
}

// Opens all the faces BEFORE touching the current ones: if a file is missing
// from the package, the previous choice stays fully functional.
static int openSourcesApp(int choice, SourcesApp *f) {
  static const char *const names[3][WEIGHT_N] = {
    { "InterDisplay-Regular.ttf", "InterDisplay-Medium.ttf",
      "InterDisplay-Medium.ttf", "InterDisplay-Bold.ttf" },
    { "DMSans-Regular.ttf", "DMSans-Medium.ttf", "DMSans-Bold.ttf", "DMSans-Bold.ttf" },
    { "OpenSans-Regular.ttf", "OpenSans-SemiBold.ttf", "OpenSans-SemiBold.ttf", "OpenSans-Bold.ttf" },
  };
  static const char *const lg[WEIGHT_N] = {
    "/usr/share/fonts/LG_Display-Light.ttf", "/usr/share/fonts/LG_Display-Regular.ttf",
    "/usr/share/fonts/LG_Display-Regular.ttf",
    "/usr/share/fonts/LG_Display-Regular.ttf" };
  static const char *const droid[WEIGHT_N] = {
    "/usr/share/fonts/DroidSans.ttf", "/usr/share/fonts/DroidSans.ttf",
    "/usr/share/fonts/DroidSans.ttf", "/usr/share/fonts/DroidSans.ttf" };
  char path_str[WEIGHT_N][512];
  const char *file[WEIGHT_N];
  memset(f, 0, sizeof *f);
  if (choice < 0 || choice > 4) return 0;
  for (int p = 0; p < WEIGHT_N; p++) {
    if (choice < 3) {
      snprintf(path_str[p], sizeof path_str[p], "%sfonts/%s", baseSources, names[choice][p]);
      file[p] = path_str[p];
    } else file[p] = choice == 3 ? lg[p] : droid[p];
    int prev;
    for (prev = 0; prev < p; prev++)
      if (!strcmp(file[p], file[prev])) break;
    if (prev < p) {
      f->bytes[p] = f->bytes[prev];
      f->size[p] = f->size[prev];
      continue;
    }
    f->bytes[p] = readAll(file[p], &f->size[p]);
    if (!f->bytes[p]) { closeSourcesApp(f); return 0; }
    f->owner[p] = 1;
  }
  for (int i = 0; i < TXT_NSOURCES; i++) {
    int weight = STYLES[i].weight;
    int editorial = editorialOn && i >= TXT_COND_TITLE1 && bytesCond[weight];
    const unsigned char *bytes = editorial ? bytesCond[weight] : f->bytes[weight];
    size_t size = editorial ? sizeCond[weight] : f->size[weight];
    f->rw[i] = SDL_RWFromConstMem(bytes, (int)size);
    if (!f->rw[i]) { closeSourcesApp(f); return 0; }
    f->face[i] = TTF_OpenFontRW(f->rw[i], 0,
                   (int)(STYLES[i].body_text * scaleTxt + 0.5f));
    if (!f->face[i]) { closeSourcesApp(f); return 0; }
    if (!editorial && choice >= 3 && weight >= WEIGHT_SEMIBOLD)
      TTF_SetFontStyle(f->face[i], TTF_STYLE_BOLD);
  }
  return 1;
}

static void clearLines(void) {
  for (int i = 0; i < MAX_LINES; i++) {
    if (cache[i].busy && cache[i].line.tex) {
      gfx_tex_forget(cache[i].line.tex);
      glDeleteTextures(1, &cache[i].line.tex);
    }
  }
  memset(cache, 0, sizeof cache);
  rastInThisFrame = 0;
}

static void enableSourcesApp(SourcesApp *new_one) {
  SourcesApp old = {0};
  for (int i = 0; i < TXT_NSOURCES; i++) {
    old.face[i] = sources[i]; old.rw[i] = rwSource[i];
    sources[i] = new_one->face[i]; rwSource[i] = new_one->rw[i];
    new_one->face[i] = NULL; new_one->rw[i] = NULL;
  }
  for (int p = 0; p < WEIGHT_N; p++) {
    old.bytes[p] = bytesWeight[p]; old.size[p] = sizeWeight[p];
    old.owner[p] = ownerWeight[p];
    bytesWeight[p] = new_one->bytes[p]; sizeWeight[p] = new_one->size[p];
    ownerWeight[p] = new_one->owner[p];
    new_one->bytes[p] = NULL; new_one->size[p] = 0; new_one->owner[p] = 0;
  }
  closeSourcesApp(&old);
}

// FALLBACK FOR WHAT INTER DOES NOT HAVE.
//
// Inter covers Latin, and only that. A Japanese title in an actor's filmography
// (the new person screen shows several) came out as a row of little squares —
// the font does not have the glyph and SDL_ttf draws .notdef without
// complaining. The TV ships /usr/share/fonts/DroidSansFallback.ttf, which
// covers CJK; we open it ON DEMAND, at the style's same size, and only for the
// lines that need it.
//
// It is not per-glyph fallback (that would require composing the line character
// by character and losing kerning): the WHOLE line goes to the fallback when
// the first non-ASCII character does not exist in the main font. A mixed title
// "Deadpool & ウルヴァリン" would come out entirely in the fallback, which is
// ugly but legible — and it is the rare case; the common one is for the line to
// be entirely in a single script.
// One fallback PER SCRIPT. The first version had a single file, chosen as "the
// CJK one", and an Iranian actress's name was still in little squares:
// DroidSansFallback has no Arabic. The TV ships a separate file for each script
// family, and that is why the choice is by codepoint range.
typedef enum { ESC_CJK, ESC_ARABIC, ESC_CYRILLIC_ETC, ESC_N } Write;
static TTF_Font *fallbacks[ESC_N][TXT_NSOURCES];
static char pathFallback[ESC_N][512];

// First codepoint OUTSIDE ASCII, or 0. Decodes UTF-8 by hand because it is the
// only place in the app that needs this and pulling in a library for three
// lines does not pay off.
static Uint32 firstNotAscii(const char *s) {
  const unsigned char *p = (const unsigned char *)s;
  for (; *p; p++) {
    if (*p < 0x80) continue;
    if ((*p & 0xE0) == 0xC0 && p[1])
      return (Uint32)((*p & 0x1F) << 6 | (p[1] & 0x3F));
    if ((*p & 0xF0) == 0xE0 && p[1] && p[2])
      return (Uint32)((*p & 0x0F) << 12 | (p[1] & 0x3F) << 6 | (p[2] & 0x3F));
    if ((*p & 0xF8) == 0xF0) return 0x10000;   // outside the BMP: we do not handle
    return 0;
  }
  return 0;
}

// A DECORATIVE codepoint: symbol, arrow, pictogram, emoji, variation selector.
// It belongs to no script and so cannot decide which font the WHOLE LINE is
// drawn with.
//
// WHY THIS EXISTS, with Inter's coverage MEASURED and not assumed.
//
// sourceOf sends the whole line to the fallback font when the first non-ASCII
// character does not exist in Inter. The rule is right for scripts
// ("Deadpool & ウルヴァリン" comes out legible in DroidSansFallback) and WRONG
// for symbols. The font names that addons return are full of decoration, and a
// symbol that Inter does not have was enough for the WHOLE font list to switch
// to DroidSansFallback, which is a CJK font: its Latin is heavier and with
// other hinting, which on screen reads exactly like issue #7 — "all the text
// shows up in bold, the information is pixelated". It was also extra work
// (opening a second font file per style and rasterizing with a much larger
// font) on the screen that the same report describes as slow.
//
// CHECKED on the old embedded Inter Display, by TTF_GlyphIsProvided:
//   HAS      ← ↑ → ↓  •  …  –  —  " '  ★  ▶  ✓  ·
//   DOES NOT ⚡  ⚙  ⭐
// That is, what dropped the line were the ones Inter does not have — and "⚡" is
// the most common in Torrentio and AIOStreams names. The arrows and the "▶" that
// the interface ITSELF uses in its labels always passed, and still pass: this
// function decides by available glyph, not by codepoint range.
//
// Emoji had the OTHER symptom, not this one: sourceOf returns the main font for
// a codepoint outside the BMP, so "💾" and "🇧🇷" never switched the line's font —
// they came out as the .notdef rectangle. Both cases die here.
static int decorative(Uint32 cp) {
  if (cp >= 0x2000  && cp <= 0x2BFF)  return 1;  // pontuacao, setas, simbolos, dingbats
  if (cp >= 0x2E00  && cp <= 0x2E7F)  return 1;  // pontuacao suplementar
  if (cp >= 0xFE00  && cp <= 0xFE0F)  return 1;  // seletores de variacao
  if (cp >= 0x1F000 && cp <= 0x1FAFF) return 1;  // emoji e pictogramas
  return 0;
}

// Decodes a UTF-8 codepoint and says how many bytes it took. An invalid
// sequence returns the raw byte with size 1, so the loop never hangs.
static Uint32 decodes(const unsigned char *p, int *n) {
  if (*p < 0x80) { *n = 1; return *p; }
  if ((*p & 0xE0) == 0xC0 && p[1]) { *n = 2; return (Uint32)((*p & 0x1F) << 6 | (p[1] & 0x3F)); }
  if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) { *n = 3;
    return (Uint32)((*p & 0x0F) << 12 | (p[1] & 0x3F) << 6 | (p[2] & 0x3F)); }
  if ((*p & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) { *n = 4;
    return (Uint32)((*p & 0x07) << 18 | (p[1] & 0x3F) << 12 |
                    (p[2] & 0x3F) << 6 | (p[3] & 0x3F)); }
  *n = 1; return *p;
}

// Removes from the line the decorative characters that the main font DOES NOT
// HAVE, and only those.
//
// Without this there would be two bad outcomes: keeping the character and
// drawing the .notdef rectangle (which is what happened with emoji, even today),
// or switching the font of the whole line (which is what happened with BMP
// symbols). Removing is the third: "⚡ 1080p · 4.2 GB" is still "1080p · 4.2 GB",
// in Inter, with no little square.
//
// What the font HAS stays: en-dash, ellipsis, curly quotes and the "·" itself
// are in Inter and pass through intact — the decision is by available glyph,
// not by range. Emoji outside the BMP always go: TTF_GlyphIsProvided takes a
// Uint16 and cannot reach those codepoints, and none of this app's fonts have
// them.
//
// COST: one pass per line, and it only happens when the line has a non-ASCII
// byte — the common path exits at the first comparison. The rasterized line is
// cached by text.c, but the cache KEY is built from the already-cleaned text,
// so this pass runs per frame; that is why the fast exit matters.
static const char *noDecorativeNoGlyph(TxtStyle style, const char *s,
                                         char *dst, size_t size) {
  const unsigned char *p = (const unsigned char *)s;
  size_t k = 0;
  int some = 0;
  for (; *p; p++) if (*p >= 0x80) { some = 1; break; }
  if (!some) return s;
  // Line bigger than the buffer: stays as it is. Cutting visible text to fit in a
  // buffer of mine would trade a visual defect for loss of information.
  if (strlen(s) + 1 > size) return s;
  p = (const unsigned char *)s;
  while (*p) {
    int n = 1;
    Uint32 cp = decodes(p, &n);
    int take_out = 0;
    if (decorative(cp))
      take_out = cp >= 0x10000 ||
              !TTF_GlyphIsProvided(sources[style], (Uint16)cp);
    if (!take_out) { int i; for (i = 0; i < n; i++) dst[k++] = (char)p[i]; }
    p += n;
  }
  dst[k] = 0;
  // Double spaces and spaces at the edge are leftovers of what was removed, not of
  // the text.
  { size_t r = 0, w = 0;
    while (dst[r] == ' ') r++;
    for (; dst[r]; r++) {
      if (dst[r] == ' ' && w && dst[w - 1] == ' ') continue;
      dst[w++] = dst[r];
    }
    while (w && dst[w - 1] == ' ') w--;
    dst[w] = 0; }
  return dst;
}

// Which fallback covers this codepoint. The ranges are the usual Unicode ones;
// whatever is not Arabic/Hebrew or CJK falls to the third, which is
// DroidSansFallback (it covers Cyrillic, Greek, Thai and more).
static Write writeOf(Uint32 cp) {
  if (cp >= 0x0590 && cp <= 0x07FF) return ESC_ARABIC;       // hebraico + arabe
  if (cp >= 0xFB50 && cp <= 0xFEFF) return ESC_ARABIC;       // formas de apresentacao
  if (cp >= 0x2E80 && cp <= 0x9FFF) return ESC_CJK;
  if (cp >= 0xAC00 && cp <= 0xD7AF) return ESC_CJK;         // hangul
  if (cp >= 0xF900 && cp <= 0xFAFF) return ESC_CJK;
  return ESC_CYRILLIC_ETC;
}

// Font with which line `s` should be drawn. Returns the main one when it copes
// — which is the case for the overwhelming majority of lines.
static TTF_Font *sourceOf(TxtStyle style, const char *s) {
  Uint32 cp = firstNotAscii(s);
  Write e;
  if (!cp || cp >= 0x10000) return sources[style];
  // Portuguese and Spanish accents are in Inter; only what it really does not
  // have falls to the fallback.
  if (TTF_GlyphIsProvided(sources[style], (Uint16)cp)) return sources[style];
  e = writeOf(cp);
  if (!pathFallback[e][0]) return sources[style];
  if (!fallbacks[e][style])
    fallbacks[e][style] = TTF_OpenFont(pathFallback[e],
                                       (int)(STYLES[style].body_text * scaleTxt + 0.5f));
  return fallbacks[e][style] ? fallbacks[e][style] : sources[style];
}

static TTF_Font *sourceSubtitleOf(TxtStyle style, const char *s,
                                TxtFamily family, int emphasis) {
  int i;
  const char *path_str;
  // "Inter" in subtitles is still Inter even when the menus use DM
  // Sans or Open Sans. Opens only the subtitle sizes actually used.
  if (family == TXT_FAMILY_INTER && sourceAppChosen != 0 &&
      style >= TXT_SUB_50 && style <= TXT_SUB_200) {
    i = style - TXT_SUB_50;
    if (!sourcesSubInter[i]) {
      if (!bytesSubInter) {
        char inter[512];
        snprintf(inter, sizeof inter, "%sfonts/Inter-Regular.ttf", baseSources);
        bytesSubInter = readAll(inter, &sizeSubInter);
      }
      if (bytesSubInter) {
        rwSubInter[i] = SDL_RWFromConstMem(bytesSubInter, (int)sizeSubInter);
        sourcesSubInter[i] = rwSubInter[i] ? TTF_OpenFontRW(rwSubInter[i], 0,
            (int)(STYLES[style].body_text * scaleTxt + 0.5f)) : NULL;
        if (!sourcesSubInter[i] && rwSubInter[i]) {
          SDL_FreeRW(rwSubInter[i]); rwSubInter[i] = NULL;
        }
      }
    }
    if (sourcesSubInter[i]) {
      Uint32 cp = firstNotAscii(s);
      if (!cp || cp >= 0x10000 || TTF_GlyphIsProvided(sourcesSubInter[i], (Uint16)cp))
        return sourcesSubInter[i];
    }
    return sourceOf(style, s);
  }
  if (family == TXT_FAMILY_NETFLIX &&
      style >= TXT_SUB_50 && style <= TXT_SUB_200) {
    int weight = (emphasis & TXT_ENF_BOLD) ? 1 : 0;
    i = style - TXT_SUB_50;
    if (sourcesNetflix[weight][i]) return sourcesNetflix[weight][i];
    if (!netflixTried[weight][i]) {
      netflixTried[weight][i] = 1;
      if (!bytesNetflix[weight])
        bytesNetflix[weight] = readAll(pathNetflix[weight], &sizeNetflix[weight]);
      if (bytesNetflix[weight]) {
        SDL_RWops *rw = SDL_RWFromConstMem(bytesNetflix[weight], (int)sizeNetflix[weight]);
        TTF_Font *f = rw ? TTF_OpenFontRW(rw, 0,
            (int)(STYLES[style].body_text * scaleTxt + 0.5f)) : NULL;
        if (f) { sourcesNetflix[weight][i] = f; rwNetflix[weight][i] = rw; }
        else if (rw) SDL_FreeRW(rw);
      }
      if (!sourcesNetflix[weight][i] && !noticeFallback[TXT_FAMILY_NETFLIX]) {
        printf("Netflix Sans unavailable; subtitles using the app font\n");
        noticeFallback[TXT_FAMILY_NETFLIX] = 1;
      }
    }
    if (sourcesNetflix[weight][i]) {
      Uint32 cp = firstNotAscii(s);
      if (!cp || cp >= 0x10000 ||
          TTF_GlyphIsProvided(sourcesNetflix[weight][i], (Uint16)cp))
        return sourcesNetflix[weight][i];
      // Scripts that Netflix Sans does not cover stay legible in the fallback.
      return sourceOf(style, s);
    }
    return sourceOf(style, s);
  }
  if (family <= TXT_FAMILY_INTER || family >= TXT_FAMILY_N ||
      style < TXT_SUB_50 || style > TXT_SUB_200)
    return sourceOf(style, s);
  i = style - TXT_SUB_50;
  if (sourcesSubAlt[family][i]) return sourcesSubAlt[family][i];
  if (sourceSubTried[family][i]) return sourceOf(style, s);
  sourceSubTried[family][i] = 1;
  char embedded[600];
  if (family >= TXT_FAMILY_DMSANS) {
    static const char *const fpath[] = { "DMSans-Regular.ttf", "OpenSans-Regular.ttf",
                                       "RobotoCondensed-Regular.ttf" };
    snprintf(embedded, sizeof embedded, "%sfonts/%s", baseSources,
             fpath[family - TXT_FAMILY_DMSANS]);
    path_str = embedded;
  } else
    path_str = family == TXT_FAMILY_LG
            ? "/usr/share/fonts/LG_Display-Regular.ttf"
            : "/usr/share/fonts/DroidSans.ttf";
  sourcesSubAlt[family][i] = TTF_OpenFont(
      path_str, (int)(STYLES[style].body_text * scaleTxt + 0.5f));
  if (!sourcesSubAlt[family][i]) {
    if (!noticeFallback[family]) {
      printf("subtitle font %s unavailable; using the app font\n",
             TXT_FAMILIES_PT[family]);
      noticeFallback[family] = 1;
    }
    return sourceOf(style, s);
  }
  return sourcesSubAlt[family][i];
}

int txt_start(const char *dirResources, float scale) {
  if (scale < 0.5f) scale = 1.0f;
  scaleTxt = scale;
  if (TTF_Init() != 0) { printf("TTF_Init: %s\n", TTF_GetError()); return 0; }
  // The three interface families ship embedded; LG and Droid stay as a
  // fallback if the package is installed without fonts/.
  baseSources[0] = 0;
  if (dirResources && *dirResources) {
    snprintf(baseSources, sizeof baseSources, "%s/", dirResources);
  } else {
    char *bp = SDL_GetBasePath();
    if (bp) { snprintf(baseSources, sizeof baseSources, "%s", bp); SDL_free(bp); }
  }
  snprintf(pathNetflix[0], sizeof pathNetflix[0],
           "%sfonts/NetflixSans-Regular.otf", baseSources);
  snprintf(pathNetflix[1], sizeof pathNetflix[1],
           "%sfonts/NetflixSans-Medium.otf", baseSources);
  { static const char *const names[WEIGHT_N] = {
      "RobotoCondensed-Regular.ttf", "RobotoCondensed-Medium.ttf",
      "RobotoCondensed-SemiBold.ttf", "RobotoCondensed-Bold.ttf" };
    for (int p = 0; p < WEIGHT_N; p++) {
      char path_str[512];
      snprintf(path_str, sizeof path_str, "%sfonts/%s", baseSources, names[p]);
      bytesCond[p] = readAll(path_str, &sizeCond[p]);
      if (!bytesCond[p])
        printf("editorial font unavailable: %s; using the app font\n", path_str);
    }
  }

  // Path of the CJK fallback. On the TV it is DroidSansFallback; on the Mac, the
  // system font that covers CJK — there this is only so the preview does not lie.
  // Width 5, not 4: the Arabic row has four candidates plus the NULL, and the
  // loop below stops at the NULL. With [4] the terminator was silently dropped
  // and the Arabic search kept reading into the Cyrillic row.
  { const char *cand[ESC_N][5] = {
      /* ESC_CJK          */ { "/usr/share/fonts/LG_Display_JP.ttf",
                               "/usr/share/fonts/DroidSansFallback.ttf",
                               "/System/Library/Fonts/Hiragino Sans GB.ttc", NULL },
      /* ESC_ARABIC        */ { "/usr/share/fonts/DroidNaskh-Regular.ttf",
                               "/usr/share/fonts/LG_Display_Urdu.ttf",
                               "/System/Library/Fonts/Supplemental/GeezaPro.ttc",
                               "/System/Library/Fonts/Supplemental/Arial Unicode.ttf", NULL },
      /* ESC_CYRILLIC_ETC */ { "/usr/share/fonts/DroidSansFallback.ttf",
                               "/usr/share/fonts/DroidSans.ttf",
                               "/System/Library/Fonts/Supplemental/Arial Unicode.ttf", NULL },
    };
    const char *nameEsc[ESC_N] = { "CJK", "arabe", "resto" };
    for (int e = 0; e < ESC_N; e++) {
      for (int i = 0; cand[e][i]; i++) {
        FILE *fr = fopen(cand[e][i], "rb");
        if (fr) { fclose(fr);
                  snprintf(pathFallback[e], sizeof pathFallback[e], "%s", cand[e][i]);
                  break; }
      }
      printf("fallback %s: %s\n", nameEsc[e],
             pathFallback[e][0] ? pathFallback[e] : "none");
    } }

  milestone("fontes: inicio");
  int candidates[] = { sourceAppChosen, 0, 3, 4 };
  const char *const names[] = { "Inter Display", "DM Sans", "Open Sans", "LG Display", "DroidSans" };
  for (int c = 0; c < 4; c++) {
    if (c > 0 && candidates[c] == candidates[0]) continue;
    SourcesApp new_one;
    if (!openSourcesApp(candidates[c], &new_one)) continue;
    enableSourcesApp(&new_one);
    sourceAppChosen = candidates[c] < 3 ? candidates[c] : 0;
    sourceAppReady = 1;
    printf("font: %s (%d styles, up to 4 reads)\n", names[candidates[c]], TXT_NSOURCES);
    milestone("fontes: prontas");
    return 1;
  }
  printf("txt: no font loaded\n");
  milestone("fontes: nenhuma carregou");
  return 0;
}

int txt_set_source_app(int choice) {
  if (choice < 0 || choice > 2) return 0;
  if (!sourceAppReady) { sourceAppChosen = choice; return 1; }
  if (sourceAppChosen == choice) return 1;
  SourcesApp new_one;
  if (!openSourcesApp(choice, &new_one)) return 0;
  clearLines();
  enableSourcesApp(&new_one);
  sourceAppChosen = choice;
  printf("app font: %s\n", choice == 0 ? "Inter Display" : choice == 1 ? "DM Sans" : "Open Sans");
  return 1;
}

int txt_set_editorial(int on) {
  on = on ? 1 : 0;
  if (!sourceAppReady) { editorialOn = on; return 1; }
  if (editorialOn == on) return 1;
  int prev = editorialOn;
  editorialOn = on;
  SourcesApp new_one;
  if (!openSourcesApp(sourceAppChosen, &new_one)) { editorialOn = prev; return 0; }
  clearLines();
  enableSourcesApp(&new_one);
  printf("title font: %s\n", on ? "condensed" : "da interface");
  return 1;
}

void txt_end(void) {
  clearLines();
  // ORDER: the font first, the RWops after, the buffer last. The FreeType face
  // still references the stream, and the stream, the bytes.
  for (int i = 0; i < TXT_NSOURCES; i++) {
    if (sources[i]) TTF_CloseFont(sources[i]);
    sources[i] = NULL;
    if (rwSource[i]) SDL_FreeRW(rwSource[i]);
    rwSource[i] = NULL;
    for (int e = 0; e < ESC_N; e++) {
      if (fallbacks[e][i]) TTF_CloseFont(fallbacks[e][i]);
      fallbacks[e][i] = NULL;
    }
  }
  for (int p = 0; p < WEIGHT_N; p++) {
    if (ownerWeight[p]) free(bytesWeight[p]);
    bytesWeight[p] = NULL; sizeWeight[p] = 0; ownerWeight[p] = 0;
    free(bytesCond[p]); bytesCond[p] = NULL; sizeCond[p] = 0;
  }
  for (int f = 1; f < TXT_FAMILY_N; f++)
    for (int i = 0; i < TXT_SUB_N; i++)
      if (sourcesSubAlt[f][i]) TTF_CloseFont(sourcesSubAlt[f][i]);
  for (int i = 0; i < TXT_SUB_N; i++) {
    if (sourcesSubInter[i]) TTF_CloseFont(sourcesSubInter[i]);
    if (rwSubInter[i]) SDL_FreeRW(rwSubInter[i]);
    sourcesSubInter[i] = NULL; rwSubInter[i] = NULL;
  }
  free(bytesSubInter); bytesSubInter = NULL; sizeSubInter = 0;
  for (int p = 0; p < 2; p++) {
    for (int i = 0; i < TXT_SUB_N; i++) {
      if (sourcesNetflix[p][i]) TTF_CloseFont(sourcesNetflix[p][i]);
      if (rwNetflix[p][i]) SDL_FreeRW(rwNetflix[p][i]);
      sourcesNetflix[p][i] = NULL; rwNetflix[p][i] = NULL;
      netflixTried[p][i] = 0;
    }
    free(bytesNetflix[p]); bytesNetflix[p] = NULL; sizeNetflix[p] = 0;
  }
  TTF_Quit();
  sourceAppReady = 0;
}

// `enfase` is the TXT_ENF_* combination requested by the ASS SUBTITLE, and only
// by it.
//
// BOLD AND ITALIC HERE ARE SYNTHETIC, and that is a choice and not an
// oversight: the package does not embed Inter Italic. SDL_ttf slants and
// fattens the glyph on its own, which is worse than a designed face and better
// than losing the distinction: in an anime ASS the italic is what separates
// thought from speech, and the bold is what separates the sign from the
// dialogue.
//
// THE EMPHASIS GOES INTO THE CACHE KEY. Without that the same sentence in
// italic and in roman would share the same texture, and which of the two the
// screen shows would depend on who rasterized first.
// The webOS Enhanced uses three text-shadows with blur 2/6/12 px. Blurring a
// texture once per line of dialogue (and keeping it in the cache) costs less
// than dozens of offset quads on EVERY frame of an old TV.
static void blurAlpha(const Uint8 *src, Uint8 *middle, Uint8 *dst,
                         int w, int h, int radius) {
  int window = radius * 2 + 1;
  for (int y = 0; y < h; y++) {
    int sum = 0;
    for (int k = 0; k <= radius && k < w; k++) sum += src[y * w + k];
    for (int x = 0; x < w; x++) {
      middle[y * w + x] = (Uint8)((sum + window / 2) / window);
      if (x - radius >= 0) sum -= src[y * w + x - radius];
      if (x + radius + 1 < w) sum += src[y * w + x + radius + 1];
    }
  }
  for (int x = 0; x < w; x++) {
    int sum = 0;
    for (int k = 0; k <= radius && k < h; k++) sum += middle[k * w + x];
    for (int y = 0; y < h; y++) {
      dst[y * w + x] = (Uint8)((sum + window / 2) / window);
      if (y - radius >= 0) sum -= middle[(y - radius) * w + x];
      if (y + radius + 1 < h) sum += middle[(y + radius + 1) * w + x];
    }
  }
}

static SDL_Surface *shadowSubtitle(SDL_Surface *glyphs) {
  // The shadow is already blurred. Keeping it in layout units avoids four times
  // more pixels and CPU on a 4K TV, while the light text stays sharp.
  const int pad = 20;
  const int textW = (int)(glyphs->w / scaleTxt + .5f);
  const int textH = (int)(glyphs->h / scaleTxt + .5f);
  const int w = textW + 2 * pad, h = textH + 2 * pad;
  const size_t n = (size_t)w * (size_t)h;
  static const int opacities[3] = { 242, 199, 115 }; // .95, .78, .45
  static const int radii[3] = { 1, 3, 6 };            // blur CSS 2, 6, 12
  static const int offsets[3] = { 1, 3, 6 };
  Uint8 *origin = calloc(n, 1), *middle = malloc(n), *blur = malloc(n);
  Uint8 *alpha = calloc(n, 1);
  SDL_Surface *result = NULL;
  if (!origin || !middle || !blur || !alpha) goto end_pos;
  for (int y = 0; y < textH; y++) for (int x = 0; x < textW; x++) {
    int x0 = (int)(x * scaleTxt), x1 = (int)((x + 1) * scaleTxt);
    int y0 = (int)(y * scaleTxt), y1 = (int)((y + 1) * scaleTxt);
    int sum = 0, pixels = 0;
    if (x1 <= x0) x1 = x0 + 1;
    if (y1 <= y0) y1 = y0 + 1;
    if (x1 > glyphs->w) x1 = glyphs->w;
    if (y1 > glyphs->h) y1 = glyphs->h;
    for (int sy = y0; sy < y1; sy++) {
      const Uint32 *line = (const Uint32 *)((const Uint8 *)glyphs->pixels + sy * glyphs->pitch);
      for (int sx = x0; sx < x1; sx++) {
        sum += (int)((line[sx] >> glyphs->format->Ashift) & 255);
        pixels++;
      }
    }
    origin[(y + pad) * w + x + pad] = pixels ? (Uint8)((sum + pixels/2) / pixels) : 0;
  }
  for (int layer = 0; layer < 3; layer++) {
    int radius = radii[layer];
    int dy = offsets[layer];
    blurAlpha(origin, middle, blur, w, h, radius);
    for (int y = dy; y < h; y++) for (int x = 0; x < w; x++) {
      size_t pos = (size_t)y * w + x;
      int layerAlpha = (blur[(size_t)(y - dy) * w + x] * opacities[layer] + 127) / 255;
      alpha[pos] += (Uint8)(((255 - alpha[pos]) * layerAlpha + 127) / 255);
    }
  }
  result = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ABGR8888);
  if (result) for (int y = 0; y < h; y++) {
    Uint32 *line = (Uint32 *)((Uint8 *)result->pixels + y * result->pitch);
    for (int x = 0; x < w; x++) line[x] = (Uint32)alpha[(size_t)y * w + x] << result->format->Ashift;
  }
end_pos:
  free(origin); free(middle); free(blur); free(alpha);
  return result;
}

static TxtLine lineFamily(TxtStyle style, const char *s, int r, int g,
                             int b, int a, TxtFamily family, int emphasis,
                             int shadow) {
  TxtLine empty = {0, 0, 0};
  char clean[1024];
  if (!s || !*s || style < 0 || style >= TXT_NSOURCES || !sources[style]) return empty;

  if (family < TXT_FAMILY_INTER || family >= TXT_FAMILY_N)
    family = TXT_FAMILY_INTER;

  // BEFORE THE cache KEY, so that the cleaned line is the stored line: two
  // entries that differ only by an emoji nobody draws become the same one, which
  // also relieves the table on the fonts screen.
  // ONLY ON THE MAIN FAMILY. The cleanup asks fontes[estilo] whether the glyph
  // exists, and the subtitle families use another font vector (sourcesSubAlt):
  // applying the same test there would remove from a subtitle a symbol that ITS
  // font has. The screen that motivated this — the fonts list — uses the app's
  // font.
  if (family == TXT_FAMILY_INTER && (style < TXT_SUB_50 || style > TXT_SUB_200)) {
    s = noDecorativeNoGlyph(style, s, clean, sizeof clean);
    if (!*s) return empty;
  }

  char key2[288];
  snprintf(key2, sizeof key2, "%d:%d:%d:%d|%02x%02x%02x|%.234s", (int)family,
           (int)style, emphasis & 3, !!shadow, r & 255, g & 255, b & 255, s);

  // Hash of the key to avoid the strcmp on almost every entry: the lookup
  // runs for EVERY line of EVERY frame, and comparing 288 bytes hundreds of
  // times per frame costs more than the drawing.
  unsigned long h = 2166136261UL;
  { const char *p = key2;
    for (; *p; p++) { h ^= (unsigned char)*p; h *= 16777619UL; } }

  // Probing from h % MAX_LINES, and not a sweep of the 256 entries.
  // This lookup runs for EVERY line of EVERY frame; the full sweep cost on
  // average 128 comparisons per hit. Probing from the hash point the hit comes
  // out in the first few cells, and the search STOPS at the first empty slot:
  // whatever was inserted by this same rule is never after a hole.
  //
  // LRU eviction can open a hole in the middle of an old chain; the effect is at
  // most one re-rasterization of that line (which goes in again closer to the
  // hash), never a wrong result — the key is checked by strcmp anyway.
  int free_ = -1;
  for (int k = 0; k < MAX_LINES; k++) {
    int i = (int)((h + (unsigned long)k) % MAX_LINES);
    if (!cache[i].busy) { free_ = i; break; }
    if (cache[i].hash == h && strcmp(cache[i].key2, key2) == 0) {
      cache[i].use = ++clock_;
      cache[i].frameUse = frameTxt;
      return cache[i].line;
    }
  }

  // Budget exceeded: returns empty and tries again on the next frame. The
  // line shows up one frame late instead of stalling the current one.
  // SHORT LINES HAVE THEIR OWN, LARGER BUDGET. The ceiling above was measured
  // on lines of words; a single letter or digit costs a fraction of that. The
  // Search keyboard is 36 one-character keys plus three words, and at four per
  // frame it visibly built itself row by row for ~10 frames after the screen
  // opened. Up to TXT_SHORT_BY_FRAME lines of at most 5 bytes go through per
  // frame without touching the normal budget: that also covers what changes in
  // place, the clock and the counters, which went blank for a frame or two.
  if (strlen(s) <= 5) {
    if (rastShortInThisFrame >= TXT_SHORT_BY_FRAME) { txt_refused++; return empty; }
    rastShortInThisFrame++;
  } else {
    if (rastInThisFrame >= TXT_BY_FRAME + boostFrame) { txt_refused++; return empty; }
    rastInThisFrame++;
  }
  int slot = free_;
  if (slot < 0) {
    // Table full: only now is the full sweep for the LRU worth it. That
    // happens at most TXT_BY_FRAME times per frame, not per line.
    unsigned long smaller = ~0UL;
    for (int i = 0; i < MAX_LINES; i++)
      if (cache[i].busy && cache[i].frameUse != frameTxt &&
          cache[i].use < smaller) {
        smaller = cache[i].use;
        slot = i;
      }
  }
  if (slot < 0) return empty;
  if (cache[slot].busy) txt_dumps++;
  if (cache[slot].busy && cache[slot].line.tex) {
    // warns gfx: the name can be reused by glGenTextures right below
    gfx_tex_forget(cache[slot].line.tex);
    glDeleteTextures(1, &cache[slot].line.tex);
  }

  Uint64 t0 = SDL_GetPerformanceCounter();
  SDL_Color color = { (Uint8)r, (Uint8)g, (Uint8)b, (Uint8)a };
  TTF_Font *source2 = sourceSubtitleOf(style, s, family, emphasis);
  // ADDS to the style the font already has, and RESTORES afterwards. The
  // fallback families are born with TTF_STYLE_BOLD on (see txt_start);
  // zeroing here would take away from them the weight the whole app counts on.
  int styleAnt = TTF_GetFontStyle(source2);
  if (emphasis) {
    int new_one = styleAnt;
    if ((emphasis & TXT_ENF_BOLD) &&
        (family != TXT_FAMILY_NETFLIX ||
         style < TXT_SUB_50 || style > TXT_SUB_200 ||
         source2 != sourcesNetflix[1][style - TXT_SUB_50]))
      new_one |= TTF_STYLE_BOLD;
    if (emphasis & TXT_ENF_ITALIC) new_one |= TTF_STYLE_ITALIC;
    if (new_one != styleAnt) TTF_SetFontStyle(source2, new_one);
  }
  SDL_Surface *sf = TTF_RenderUTF8_Blended(source2, s, color);
  if (emphasis) TTF_SetFontStyle(source2, styleAnt);
  if (!sf) return empty;
  SDL_Surface *cv = SDL_ConvertSurfaceFormat(sf, SDL_PIXELFORMAT_ABGR8888, 0);
  SDL_FreeSurface(sf);
  if (!cv) return empty;
  if (shadow) {
    SDL_Surface *smooth = shadowSubtitle(cv);
    SDL_FreeSurface(cv);
    if (!smooth) return empty;
    cv = smooth;
  }

  GLuint t; glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, cv->w, cv->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, cv->pixels);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_forget(0);  // the upload's bind went through outside gfx_rect

  cache[slot].busy = 1;
  cache[slot].hash = h;
  strncpy(cache[slot].key2, key2, sizeof cache[slot].key2 - 1);
  // Measured in LAYOUT units, not buffer pixels.
  cache[slot].line.tex = t;
  cache[slot].line.w = (int)(cv->w / (shadow ? 1.f : scaleTxt) + 0.5f);
  cache[slot].line.h = (int)(cv->h / (shadow ? 1.f : scaleTxt) + 0.5f);
  txt_rasterized++;
  txt_ms += (double)(SDL_GetPerformanceCounter() - t0) * 1000.0 / (double)SDL_GetPerformanceFrequency();
  cache[slot].use = ++clock_;
  cache[slot].frameUse = frameTxt;
  SDL_FreeSurface(cv);
  return cache[slot].line;
}

TxtLine txt_line(TxtStyle style, const char *s, int r, int g, int b, int a) {
  return lineFamily(style, i18n(s), r, g, b, a, TXT_FAMILY_INTER, 0, 0);
}

TxtLine txt_line_family(TxtStyle style, const char *s, int r, int g,
                           int b, int a, TxtFamily family) {
  return lineFamily(style, i18n(s), r, g, b, a, family, 0, 0);
}

void txt_draw_ink(TxtStyle style, const char *s, float maxW, int rest, int focused,
                  float f, float x, float y, float alpha) {
  int k, c[2] = { rest, focused };
  float w[2];
  if (f < 0.01f || rest == focused) f = rest == focused ? 1.0f : 0.0f;
  if (f > 0.99f) f = 1.0f;
  w[0] = 1.0f - f; w[1] = f;
  for (k = 0; k < 2; k++) {
    if (w[k] <= 0.0f) continue;
    txt_draw_alpha(maxW > 0.0f ? txt_line_cut(style, s, c[k], c[k], c[k], 255, maxW)
                               : txt_line(style, s, c[k], c[k], c[k], 255), x, y, alpha * w[k]);
  }
}
void txt_draw(TxtLine l, float x, float y) { txt_draw_alpha(l, x, y, 1.0f); }

// SNAPPING TO THE SCREEN PIXEL.
//
// The glyph's texture has exactly the resolution it will be drawn at, but the
// CORNER landed on a fractional coordinate all the time: centering
// (`(r.h - l.h) * 0.5f`), stacks anchored to the bottom, scroll springs. With
// the corner at 478.4 GL_LINEAR samples BETWEEN two texels and each letter comes
// out spread over two pixel columns — the whole text is half a pixel out of
// focus, across the whole screen, all the time.
//
// That is what was left of the "blur" after 4K proved impossible: it is not
// lacking resolution, it is the text not landing on top of the pixel. The web
// does not have this problem because the browser already positions glyphs on
// the device grid.
//
// The rounding is done on the DRAWABLE grid and not on the layout one: on the
// retina Mac half a layout pixel is a whole screen pixel, and rounding on the
// wrong grid would throw the text out of place instead of settling it.
//
// Only TEXT snaps. Snapping cards and art would turn the springs into visible
// steps; the glyph does not suffer from that because the letter itself does not
// deform, it just moves from one pixel to the next.
static float fits(float v) {
  float e = scaleTxt;
  return (float)((int)(v * e + (v < 0.0f ? -0.5f : 0.5f))) / e;
}

void txt_draw_alpha(TxtLine l, float x, float y, float alpha) {
  if (!l.tex) return;
  GfxRect r = { fits(x), fits(y), (float)l.w, (float)l.h };
  gfx_rect(r, l.tex, GFX_TEXT, 0, 0, 0, 0.0f, 1, 1, 1, alpha);
}

float txt_tracking(TxtStyle style, const char *s, int r, int g, int b,
                   float x, float y, float alpha, float tracking) {
  if (!s || !*s) return 0.0f;
  float larg = 0.0f;
  // Walks by UTF-8 CHARACTER, not by byte: cutting in the middle of an accent
  // produces an invalid glyph, and the LG's font returns an empty rectangle.
  for (const unsigned char *p = (const unsigned char *)s; *p; ) {
    int n = 1;
    if      ((*p & 0xF8) == 0xF0) n = 4;
    else if ((*p & 0xF0) == 0xE0) n = 3;
    else if ((*p & 0xE0) == 0xC0) n = 2;
    char c[5]; int k = 0;
    while (k < n && p[k]) { c[k] = (char)p[k]; k++; }
    c[k] = 0; p += k ? k : 1;

    TxtLine l = txt_line(style, c, r, g, b, 255);
    if (x >= 0.0f && l.w) txt_draw_alpha(l, x + larg, y, alpha);
    larg += l.w + tracking;
  }
  return larg > 0.0f ? larg - tracking : 0.0f;
}

// Declared in text.h from the start and NEVER implemented. Nobody called it,
// so the link went through; the first call broke the ARM build with
// "undefined reference". On the Mac this does NOT show up: `cc -fsyntax-only` on
// a loose file links nothing.
TxtLine txt_line_cut(TxtStyle style, const char *s, int r, int g, int b,
                         int a, float maxW) {
  return txt_line_cut_family(style, s, r, g, b, a, maxW,
                                 TXT_FAMILY_INTER);
}

static TxtLine cutFamily(TxtStyle style, const char *s, int r, int g,
                             int b, int a, float maxW, TxtFamily family,
                             int emphasis, int shadow) {
  // Translate BEFORE cutting: the cut measures the width and inserts the
  // ellipsis, and measuring the Portuguese to draw the English puts the ellipsis
  // in the wrong place — or cuts a text that would have fit whole.
  TxtLine l;
  s = i18n(s);
  l = lineFamily(style, s, r, g, b, a, family, emphasis, shadow);
  if (!s || !*s || (float)l.w <= maxW) return l;
  char buf[512];
  size_t n = strlen(s);
  if (n >= sizeof buf - 4) n = sizeof buf - 4;
  memcpy(buf, s, n); buf[n] = 0;
  // Cuts by WORD while there is room; only when a single word is left does it
  // cut in the middle of it. Always cutting by character leaves half a word
  // before the ellipsis, and that reads as corrupted text, not as a cut.
  while (n > 0) {
    size_t cut = n;
    while (cut > 0 && buf[cut - 1] != ' ') cut--;
    if (cut > 1) n = cut - 1; else n--;
    // never stop in the middle of a UTF-8 character: half a character becomes tofu
    while (n > 0 && ((unsigned char)buf[n] & 0xC0) == 0x80) n--;
    buf[n] = 0;
    if (!n) break;
    char t[520];
    snprintf(t, sizeof t, "%s\xe2\x80\xa6", buf);
    l = lineFamily(style, t, r, g, b, a, family, emphasis, shadow);
    if ((float)l.w <= maxW) return l;
  }
  return lineFamily(style, "\xe2\x80\xa6", r, g, b, a, family, emphasis, shadow);
}

TxtLine txt_line_cut_family(TxtStyle style, const char *s, int r, int g,
                                 int b, int a, float maxW,
                                 TxtFamily family) {
  return cutFamily(style, s, r, g, b, a, maxW, family, 0, 0);
}

TxtLine txt_line_cut_emphasis(TxtStyle style, const char *s, int r, int g,
                                int b, int a, float maxW, TxtFamily family,
                                int emphasis) {
  return cutFamily(style, s, r, g, b, a, maxW, family, emphasis, 0);
}

TxtLine txt_line_shadow_emphasis(TxtStyle style, const char *s, float maxW,
                                 TxtFamily family, int emphasis) {
  // The texture includes 20 px of margin on each side for the blur. The width
  // limit is still the TEXT's, not the enlarged texture's.
  return cutFamily(style, s, 0, 0, 0, 255, maxW + 40.f,
                      family, emphasis, 1);
}

float txt_measure_emphasis(TxtStyle style, const char *s, TxtFamily family,
                        int emphasis) {
  if (!s || !*s || style < 0 || style >= TXT_NSOURCES) return 0.f;
  TTF_Font *source2 = sourceSubtitleOf(style, s, family, emphasis);
  if (!source2) return 0.f;
  int before = TTF_GetFontStyle(source2), new_one = before, w = 0;
  if ((emphasis & TXT_ENF_BOLD) &&
      (family != TXT_FAMILY_NETFLIX ||
       style < TXT_SUB_50 || style > TXT_SUB_200 ||
       source2 != sourcesNetflix[1][style - TXT_SUB_50]))
    new_one |= TTF_STYLE_BOLD;
  if (emphasis & TXT_ENF_ITALIC) new_one |= TTF_STYLE_ITALIC;
  if (new_one != before) TTF_SetFontStyle(source2, new_one);
  TTF_SizeUTF8(source2, s, &w, NULL);
  if (new_one != before) TTF_SetFontStyle(source2, before);
  return w / scaleTxt;
}

float txt_block(TxtStyle style, const char *s, int r, int g, int b,
                float x, float y, float larg, float leading, float alpha, int maxLines) {
  // Same reason as the cut: the line break is done on the final text.
  s = i18n(s);
  if (!s || !*s) return 0.0f;
  char line[512]; line[0] = 0;
  float used = 0.0f;
  int nLines = 0;
  const char *p = s;
  while (*p && (maxLines <= 0 || nLines < maxLines)) {
    // pega a proxima palavra
    const char *ini = p;
    int line_break;
    while (*p && *p != ' ' && *p != '\n') p++;
    size_t np = (size_t)(p - ini);
    // HARD BREAK AT \n, and this is the fix of a defect seen in a photo.
    //
    // This loop separated words ONLY by space. A \n in the middle of the text
    // became part of the "word", reached TTF_RenderUTF8_Blended whole and came
    // out as .notdef — the little square. Whoever wrote the Settings help footer
    // ("Navegar\nOK Abrir\nVoltar Ir para as categorias") saw three lines in the
    // code and a single running line with two squares on the TV. The reporter of
    // issue #12 photographed exactly that and I read the photo as untranslated
    // text, which was something else: they are two defects on the same screen.
    line_break = (*p == '\n');
    while (*p == ' ' || *p == '\n') { if (*p == '\n') line_break = 1; p++; }

    char attempt[512];
    size_t nl = strlen(line);
    if (nl + np + 2 >= sizeof attempt) break;
    memcpy(attempt, line, nl);
    if (nl) attempt[nl++] = ' ';
    memcpy(attempt + nl, ini, np);
    attempt[nl + np] = 0;

    TxtLine m = txt_line(style, attempt, r, g, b, 255);
    if (m.w > larg && line[0]) {
      // did not fit: closes the current line and restarts with the word
      TxtLine l;
      if (maxLines > 0 && nLines + 1 >= maxLines) {
        // THE LAST LINE SAYS THE TEXT GOES ON. It used to stop on whatever word
        // came last ("What follows is part chase, part"), which reads as broken
        // text. Words leave until the ellipsis fits.
        for (;;) {
          size_t k = strlen(line);
          char *sp;
          while (k && strchr(" ,;:.-", line[k - 1])) line[--k] = 0;
          snprintf(attempt, sizeof attempt, "%s\xe2\x80\xa6", line);
          l = txt_line(style, attempt, r, g, b, 255);
          sp = strrchr(line, ' ');
          if (l.w <= larg || !sp) break;
          *sp = 0;
        }
        txt_draw_alpha(l, x, y + used, alpha);
        return used + leading;
      }
      l = txt_line(style, line, r, g, b, 255);
      txt_draw_alpha(l, x, y + used, alpha);
      used += leading; nLines++;
      memcpy(line, ini, np); line[np] = 0;
    } else {
      memcpy(line, attempt, nl + np + 1);
    }
    // Closes the line HERE when the TEXT asked for it, instead of waiting for the
    // width to run out. `linha` can be empty (two \n in a row): then the blank
    // line is drawn on purpose — it is the gap that whoever wrote the text asked
    // for.
    if (line_break && (maxLines <= 0 || nLines < maxLines)) {
      if (line[0]) {
        TxtLine l = txt_line(style, line, r, g, b, 255);
        txt_draw_alpha(l, x, y + used, alpha);
      }
      used += leading; nLines++;
      line[0] = 0;
    }
  }
  if (line[0] && (maxLines <= 0 || nLines < maxLines)) {
    TxtLine l = txt_line(style, line, r, g, b, 255);
    txt_draw_alpha(l, x, y + used, alpha);
    used += leading;
  }
  return used;
}

float txt_name(const char *s, float x, float base, float larg, float alpha) {
  TxtLine l;
  float h;
  if (!s || !*s) return 0.0f;
  l = txt_line(TXT_COND_TITLE1, s, 255, 255, 255, 255);
  if ((float)l.w <= larg) { txt_draw_alpha(l, x, base - (float)l.h, alpha); return (float)l.h; }
  h = txt_block(TXT_COND_TITLE2, s, 255, 255, 255, x, 0.0f, larg, 64.0f, 0.0f, 2);
  if (alpha > 0.0f) txt_block(TXT_COND_TITLE2, s, 255, 255, 255, x, base - h, larg, 64.0f, alpha, 2);
  return h;
}

// Breaks the same as txt_block, but positions each line by the RIGHT EDGE. The
// duplication with txt_block is small and deliberate: unifying the two would
// require an alignment parameter in all the calls, and only this case needs it.
float txt_block_dir(TxtStyle style, const char *s, int r, int g, int b,
                    float xDir, float y, float larg, float leading,
                    float alpha, int maxLines) {
  // Same reason as the cut: the line break is done on the final text.
  s = i18n(s);
  if (!s || !*s) return 0.0f;
  char line[512]; line[0] = 0;
  float used = 0.0f;
  int nLines = 0;
  const char *p = s;
  while (*p && (maxLines <= 0 || nLines < maxLines)) {
    const char *ini = p;
    int line_break;
    while (*p && *p != ' ' && *p != '\n') p++;
    size_t np = (size_t)(p - ini);
    // HARD BREAK AT \n, and this is the fix of a defect seen in a photo.
    //
    // This loop separated words ONLY by space. A \n in the middle of the text
    // became part of the "word", reached TTF_RenderUTF8_Blended whole and came
    // out as .notdef — the little square. Whoever wrote the Settings help footer
    // ("Navegar\nOK Abrir\nVoltar Ir para as categorias") saw three lines in the
    // code and a single running line with two squares on the TV. The reporter of
    // issue #12 photographed exactly that and I read the photo as untranslated
    // text, which was something else: they are two defects on the same screen.
    line_break = (*p == '\n');
    while (*p == ' ' || *p == '\n') { if (*p == '\n') line_break = 1; p++; }

    char attempt[512];
    size_t nl = strlen(line);
    if (nl + np + 2 >= sizeof attempt) break;
    memcpy(attempt, line, nl);
    if (nl) attempt[nl++] = ' ';
    memcpy(attempt + nl, ini, np);
    attempt[nl + np] = 0;

    TxtLine m = txt_line(style, attempt, r, g, b, 255);
    if (m.w > larg && line[0]) {
      TxtLine l = txt_line(style, line, r, g, b, 255);
      if (xDir >= 0.0f) txt_draw_alpha(l, xDir - l.w, y + used, alpha);
      used += leading; nLines++;
      if (maxLines > 0 && nLines >= maxLines) return used;
      memcpy(line, ini, np); line[np] = 0;
    } else {
      memcpy(line, attempt, nl + np + 1);
    }
    // Closes the line HERE when the TEXT asked for it, instead of waiting for the
    // width to run out. `linha` can be empty (two \n in a row): then the blank
    // line is drawn on purpose — it is the gap that whoever wrote the text asked
    // for.
    if (line_break && (maxLines <= 0 || nLines < maxLines)) {
      if (line[0]) {
        TxtLine l = txt_line(style, line, r, g, b, 255);
        if (xDir >= 0.0f) txt_draw_alpha(l, xDir - l.w, y + used, alpha);
      }
      used += leading; nLines++;
      line[0] = 0;
    }
  }
  if (line[0] && (maxLines <= 0 || nLines < maxLines)) {
    TxtLine l = txt_line(style, line, r, g, b, 255);
    if (xDir >= 0.0f) txt_draw_alpha(l, xDir - l.w, y + used, alpha);
    used += leading;
  }
  return used;
}
