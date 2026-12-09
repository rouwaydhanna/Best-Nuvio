#include "text.h"
#include "idioma.h"
#include "gfx.h"
#include "layout.h"
#include "marco.h"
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
// frame; they come back through the TXT_POR_QUADRO queue, two at a time, and are
// evicted again. It is this loop that shows up as the text "flickering".
//
// 512 does not change the lookup cost (probing starts from the hash and stops
// at the first hole) nor the rasterization cost. It costs texture memory for
// lines that are not on screen — the price of not re-rasterizing the ones that
// are.
#define MAX_LINHAS 512

typedef struct {
  char chave[288];
  unsigned long hash;   // FNV-1a of the key, to skip the strcmp
  TxtLinha linha;
  unsigned long uso;
  unsigned long quadroUso;
  int ocupado;
} Entrada;

// Factor between the BUFFER pixel and the layout pixel. Fonts are opened at
// `corpo * escala` and the cached line stores the measurement DIVIDED by it, so
// everything else in the app keeps measuring in 1920x1080 while the glyph has
// the screen's real resolution.
//
// Without this the text was rasterized at 1080p and scaled up 2x on the 4K TV —
// which is exactly the blur the owner saw comparing with the web app, where the
// browser rasterizes at devicePixelRatio.
static float escalaTxt = 1.0f;
static TTF_Font *fontes[TXT_NFONTES];

// The TTF files of the four weights, READ ONCE and kept alive as long as the
// app lives: the FreeType faces read from them on demand, so freeing here would
// be reading freed memory at the first new glyph. They are ~1,6 MB in total.
// `donoPeso` marks which pointers are owned: weights that point to the same
// file share the buffer and only one of them frees it.
static unsigned char *bytesPeso[4];
static size_t         tamPeso[4];
static int            donoPeso[4];
// The editorial family does not follow the interface's font choice. The four
// weights stay alive until txt_encerrar because the SDL_ttf faces read the
// buffer.
static unsigned char *bytesCond[4];
static size_t         tamCond[4];
// Each style's RWops. Kept because we open with freesrc=0 (the buffer is
// shared, the font cannot close it) and someone has to close it in
// txt_encerrar.
static SDL_RWops     *rwFonte[TXT_NFONTES];
static char baseFontes[512];
static int fonteAppEscolhida;
static int fonteAppPronta;
// 1.6: the TXT_COND_* styles use Roboto Condensed only when this is on
// (Settings > Appearance > "Fonte dos títulos"). Off, they use the interface
// font, so every screen speaks one typeface.
static int editorialLigado = 1;

// Reads the whole file into a new buffer. NULL if it does not open.
static unsigned char *lerTudo(const char *caminho, size_t *tam) {
  FILE *f = fopen(caminho, "rb");
  unsigned char *b;
  long n;
  *tam = 0;
  if (!f) return NULL;
  if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
  n = ftell(f);
  if (n <= 0) { fclose(f); return NULL; }
  rewind(f);
  b = malloc((size_t)n);
  if (!b) { fclose(f); return NULL; }
  if (fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); fclose(f); return NULL; }
  fclose(f);
  *tam = (size_t)n;
  return b;
}
// The alternatives are only opened for the 16 subtitle styles and on demand.
// Opening the whole matrix (all families x all of the app's styles) would spend
// memory on a weak TV for a preference that affects four lines at most.
#define TXT_LEG_N (TXT_LEG_200 - TXT_LEG_50 + 1)
static TTF_Font *fontesLegAlt[TXT_FAMILIA_N][TXT_LEG_N];
static TTF_Font *fontesLegInter[TXT_LEG_N];
static SDL_RWops *rwLegInter[TXT_LEG_N];
static unsigned char *bytesLegInter;
static size_t tamLegInter;
static unsigned char fonteLegTentada[TXT_FAMILIA_N][TXT_LEG_N];
static int avisoFallback[TXT_FAMILIA_N];
static TTF_Font *fontesNetflix[2][TXT_LEG_N];
static SDL_RWops *rwNetflix[2][TXT_LEG_N];
static unsigned char *bytesNetflix[2];
static size_t tamNetflix[2];
static char caminhoNetflix[2][512];
static unsigned char netflixTentada[2][TXT_LEG_N];
const char *const TXT_FAMILIAS_PT[TXT_FAMILIA_N] = {
  "Inter", "LG Display", "Droid Sans", "Netflix Sans",
  "DM Sans", "Open Sans", "Roboto Condensed"
};

static Entrada cache[MAX_LINHAS];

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
#define TXT_POR_QUADRO 4
static int rastNesteQuadro;
#define TXT_CURTAS_POR_QUADRO 16
static int rastCurtasNesteQuadro;
static unsigned long quadroTxt = 1;

static int reforcoQuadro;
unsigned long txt_recusadas = 0;
void txt_novo_quadro(void) {
  rastNesteQuadro = 0; rastCurtasNesteQuadro = 0; reforcoQuadro = 0; quadroTxt++;
}
void txt_reforco(int n) { if (n > reforcoQuadro) reforcoQuadro = n; }

void txt_podar_inativas(unsigned quadros) {
  for (int i = 0; i < MAX_LINHAS; i++) {
    if (!cache[i].ocupado || quadroTxt - cache[i].quadroUso <= quadros) continue;
    if (cache[i].linha.tex) {
      gfx_tex_esquecer(cache[i].linha.tex);
      glDeleteTextures(1, &cache[i].linha.tex);
    }
    memset(&cache[i], 0, sizeof cache[i]);
  }
}
static unsigned long relogio = 1;
int    txt_rasterizadas = 0;
// How many lines were EVICTED to make room for others. Zero is the healthy
// state. If it goes back up with the screen still, the table filled up again and
// the text will flicker — it is better to read that off a counter than to find
// out from the complaint of whoever is looking at the screen.
int    txt_despejos = 0;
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
enum { PESO_REGULAR, PESO_MEDIUM, PESO_SEMIBOLD, PESO_BOLD, PESO_N };
static const struct { int corpo, peso; } ESTILOS[TXT_NFONTES] = {
  { NV_FT_TITULO1,  PESO_BOLD   },   // movie title on the detail screen
  // WAS PESO_REGULAR, because of the spaced header of the Apple app's title page.
  // That header NO LONGER EXISTS: the web's detail screen is a scrollable
  // document with no fixed header, and the Apple app's one left the port. Today
  // TXT_TITULO2 is used only by "Biblioteca" (.library-page-title 56/600) and
  // by the empty-state titles of search and library — all THREE at weight 600 on
  // the web. Regular was off by 200 downward on all of them.
  { NV_FT_TITULO2,  PESO_SEMIBOLD }, // .library-page-title e estados vazios
  { NV_FT_TITULO3,  PESO_BOLD   },   // nome dentro do card destaque
  { NV_FT_HEADLINE, PESO_SEMIBOLD }, // cabecalho de fileira
  { NV_FT_BODY,     PESO_MEDIUM },   // button label, episode title
  { NV_FT_CALLOUT,  PESO_MEDIUM },   // linha de genero
  { NV_FT_CAPTION,  PESO_REGULAR },  // sinopse, texto corrido
  { NV_FT_CAPTION2, PESO_REGULAR },  // creditos, datas, rotulos
  // Below the 23px minimum that tvOS establishes for TEXT — but this is not text
  // to read, it is a content-rating badge, which on the device really is the
  // size of an icon.
  { NV_FT_MINI,     PESO_BOLD    },  // badge de classificacao
  // Player, from the web app: title at 700 and body at 400 (.player-title has
  // font-weight 700; .player-subtitle and .player-time-label do not declare a
  // weight and inherit the normal one).
  { NV_FT_PLR_TITULO, PESO_BOLD    },
  { NV_FT_PLR_CORPO,  PESO_REGULAR },
  { NV_FT_ROW_TITULO, PESO_SEMIBOLD },// .home-row-title (600)
  { NV_FT_HERO_SEC,   PESO_SEMIBOLD },// .home-modern-hero-secondary (600)
  { NV_FT_DET_BOTAO, PESO_SEMIBOLD },// .series-primary-btn (600)
  { NV_FT_DET_META,  PESO_REGULAR },
  { NV_FT_DET_SIN,   PESO_REGULAR },
  { NV_FT_DET_META2, PESO_REGULAR },
  { NV_FT_HERO_META, PESO_MEDIUM  },   // .home-modern-hero-meta-line (21/500)
  { NV_FT_HERO_SIN,  PESO_REGULAR },   // .home-hero-description (22/400)
  { NV_FT_PG_RELOGIO, PESO_SEMIBOLD},  // .player-clock (26/600)
  { NV_FT_PG_FIM,     PESO_REGULAR },  // .player-ends-at (20/400)
  { NV_FT_PG_ROTULO,  PESO_SEMIBOLD},  // .player-parental-label (22/600)
  { NV_FT_PG_GRAV,    PESO_REGULAR },  // .player-parental-severity (22/400)
  { 36, PESO_REGULAR },             // headers of the official player's panels
  { 24, PESO_BOLD },                // episode/source inside the list
  { 28, PESO_MEDIUM },              // titulo no card Continuar assistindo
  { 23, PESO_REGULAR },             // season and episode name
  { 20, PESO_MEDIUM },              // remaining time on the card badge
  { 110, PESO_BOLD },               // real position in the ranking
  // Same 4,4vh as the Enhanced HTML overlay at 1920x1080: 48 px at 100%.
  // Before, 100% opened at 40 px, so the percentage did not match the web app.
  { 24, PESO_REGULAR }, { 29, PESO_REGULAR }, { 34, PESO_REGULAR },
  { 38, PESO_REGULAR }, { 43, PESO_REGULAR }, { 48, PESO_REGULAR },
  { 53, PESO_REGULAR }, { 58, PESO_REGULAR }, { 62, PESO_REGULAR },
  { 67, PESO_REGULAR }, { 72, PESO_REGULAR }, { 77, PESO_REGULAR },
  { 82, PESO_REGULAR }, { 86, PESO_REGULAR }, { 91, PESO_REGULAR },
  { 96, PESO_REGULAR },
  { NV_FT_TITULO1, PESO_BOLD }, { NV_FT_TITULO2, PESO_SEMIBOLD },
  { NV_FT_TITULO3, PESO_BOLD }, { NV_FT_HEADLINE, PESO_SEMIBOLD },
  { NV_FT_CALLOUT, PESO_MEDIUM }, { NV_FT_CAPTION, PESO_REGULAR },
  { NV_FT_CAPTION2, PESO_REGULAR }, { NV_FT_MINI, PESO_BOLD },
  { NV_FT_PLR_CORPO, PESO_REGULAR },
  { NV_FT_ROW_TITULO, PESO_SEMIBOLD },
  { NV_FT_HERO_SEC, PESO_SEMIBOLD },
  { NV_FT_HERO_META, PESO_MEDIUM },
  { NV_FT_HERO_SIN, PESO_REGULAR },
  { NV_FT_DET_BOTAO, PESO_SEMIBOLD },
  { NV_FT_DET_META, PESO_REGULAR },
  { NV_FT_DET_SIN, PESO_REGULAR },
  { NV_FT_DET_META2, PESO_REGULAR },
  { 36, PESO_REGULAR }, { 24, PESO_BOLD },
  { 28, PESO_MEDIUM }, { 23, PESO_REGULAR },
  { 20, PESO_MEDIUM }, { NV_FT_PG_FIM, PESO_REGULAR },
  { NV_FT_BODY, PESO_MEDIUM },
};

typedef struct {
  TTF_Font *face[TXT_NFONTES];
  SDL_RWops *rw[TXT_NFONTES];
  unsigned char *bytes[PESO_N];
  size_t tam[PESO_N];
  int dono[PESO_N];
} FontesApp;

static void fecharFontesApp(FontesApp *f) {
  for (int i = 0; i < TXT_NFONTES; i++) {
    if (f->face[i]) TTF_CloseFont(f->face[i]);
    if (f->rw[i]) SDL_FreeRW(f->rw[i]);
  }
  for (int p = 0; p < PESO_N; p++) if (f->dono[p]) free(f->bytes[p]);
  memset(f, 0, sizeof *f);
}

// Opens all the faces BEFORE touching the current ones: if a file is missing
// from the package, the previous choice stays fully functional.
static int abrirFontesApp(int escolha, FontesApp *f) {
  static const char *const nomes[3][PESO_N] = {
    { "InterDisplay-Regular.ttf", "InterDisplay-Medium.ttf",
      "InterDisplay-Medium.ttf", "InterDisplay-Bold.ttf" },
    { "DMSans-Regular.ttf", "DMSans-Medium.ttf", "DMSans-Bold.ttf", "DMSans-Bold.ttf" },
    { "OpenSans-Regular.ttf", "OpenSans-SemiBold.ttf", "OpenSans-SemiBold.ttf", "OpenSans-Bold.ttf" },
  };
  static const char *const lg[PESO_N] = {
    "/usr/share/fonts/LG_Display-Light.ttf", "/usr/share/fonts/LG_Display-Regular.ttf",
    "/usr/share/fonts/LG_Display-Regular.ttf",
    "/usr/share/fonts/LG_Display-Regular.ttf" };
  static const char *const droid[PESO_N] = {
    "/usr/share/fonts/DroidSans.ttf", "/usr/share/fonts/DroidSans.ttf",
    "/usr/share/fonts/DroidSans.ttf", "/usr/share/fonts/DroidSans.ttf" };
  char caminho[PESO_N][512];
  const char *arquivo[PESO_N];
  memset(f, 0, sizeof *f);
  if (escolha < 0 || escolha > 4) return 0;
  for (int p = 0; p < PESO_N; p++) {
    if (escolha < 3) {
      snprintf(caminho[p], sizeof caminho[p], "%sfonts/%s", baseFontes, nomes[escolha][p]);
      arquivo[p] = caminho[p];
    } else arquivo[p] = escolha == 3 ? lg[p] : droid[p];
    int anterior;
    for (anterior = 0; anterior < p; anterior++)
      if (!strcmp(arquivo[p], arquivo[anterior])) break;
    if (anterior < p) {
      f->bytes[p] = f->bytes[anterior];
      f->tam[p] = f->tam[anterior];
      continue;
    }
    f->bytes[p] = lerTudo(arquivo[p], &f->tam[p]);
    if (!f->bytes[p]) { fecharFontesApp(f); return 0; }
    f->dono[p] = 1;
  }
  for (int i = 0; i < TXT_NFONTES; i++) {
    int peso = ESTILOS[i].peso;
    int editorial = editorialLigado && i >= TXT_COND_TITULO1 && bytesCond[peso];
    const unsigned char *bytes = editorial ? bytesCond[peso] : f->bytes[peso];
    size_t tam = editorial ? tamCond[peso] : f->tam[peso];
    f->rw[i] = SDL_RWFromConstMem(bytes, (int)tam);
    if (!f->rw[i]) { fecharFontesApp(f); return 0; }
    f->face[i] = TTF_OpenFontRW(f->rw[i], 0,
                   (int)(ESTILOS[i].corpo * escalaTxt + 0.5f));
    if (!f->face[i]) { fecharFontesApp(f); return 0; }
    if (!editorial && escolha >= 3 && peso >= PESO_SEMIBOLD)
      TTF_SetFontStyle(f->face[i], TTF_STYLE_BOLD);
  }
  return 1;
}

static void limparLinhas(void) {
  for (int i = 0; i < MAX_LINHAS; i++) {
    if (cache[i].ocupado && cache[i].linha.tex) {
      gfx_tex_esquecer(cache[i].linha.tex);
      glDeleteTextures(1, &cache[i].linha.tex);
    }
  }
  memset(cache, 0, sizeof cache);
  rastNesteQuadro = 0;
}

static void ativarFontesApp(FontesApp *novo) {
  FontesApp antigo = {0};
  for (int i = 0; i < TXT_NFONTES; i++) {
    antigo.face[i] = fontes[i]; antigo.rw[i] = rwFonte[i];
    fontes[i] = novo->face[i]; rwFonte[i] = novo->rw[i];
    novo->face[i] = NULL; novo->rw[i] = NULL;
  }
  for (int p = 0; p < PESO_N; p++) {
    antigo.bytes[p] = bytesPeso[p]; antigo.tam[p] = tamPeso[p];
    antigo.dono[p] = donoPeso[p];
    bytesPeso[p] = novo->bytes[p]; tamPeso[p] = novo->tam[p];
    donoPeso[p] = novo->dono[p];
    novo->bytes[p] = NULL; novo->tam[p] = 0; novo->dono[p] = 0;
  }
  fecharFontesApp(&antigo);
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
typedef enum { ESC_CJK, ESC_ARABE, ESC_CIRILICO_ETC, ESC_N } Escrita;
static TTF_Font *reservas[ESC_N][TXT_NFONTES];
static char caminhoReserva[ESC_N][512];

// First codepoint OUTSIDE ASCII, or 0. Decodes UTF-8 by hand because it is the
// only place in the app that needs this and pulling in a library for three
// lines does not pay off.
static Uint32 primeiroNaoAscii(const char *s) {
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
// fonteDe sends the whole line to the fallback font when the first non-ASCII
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
// Emoji had the OTHER symptom, not this one: fonteDe returns the main font for
// a codepoint outside the BMP, so "💾" and "🇧🇷" never switched the line's font —
// they came out as the .notdef rectangle. Both cases die here.
static int decorativo(Uint32 cp) {
  if (cp >= 0x2000  && cp <= 0x2BFF)  return 1;  // pontuacao, setas, simbolos, dingbats
  if (cp >= 0x2E00  && cp <= 0x2E7F)  return 1;  // pontuacao suplementar
  if (cp >= 0xFE00  && cp <= 0xFE0F)  return 1;  // seletores de variacao
  if (cp >= 0x1F000 && cp <= 0x1FAFF) return 1;  // emoji e pictogramas
  return 0;
}

// Decodes a UTF-8 codepoint and says how many bytes it took. An invalid
// sequence returns the raw byte with size 1, so the loop never hangs.
static Uint32 decodifica(const unsigned char *p, int *n) {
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
static const char *semDecorativoSemGlifo(TxtEstilo estilo, const char *s,
                                         char *dst, size_t tam) {
  const unsigned char *p = (const unsigned char *)s;
  size_t k = 0;
  int algum = 0;
  for (; *p; p++) if (*p >= 0x80) { algum = 1; break; }
  if (!algum) return s;
  // Line bigger than the buffer: stays as it is. Cutting visible text to fit in a
  // buffer of mine would trade a visual defect for loss of information.
  if (strlen(s) + 1 > tam) return s;
  p = (const unsigned char *)s;
  while (*p) {
    int n = 1;
    Uint32 cp = decodifica(p, &n);
    int tirar = 0;
    if (decorativo(cp))
      tirar = cp >= 0x10000 ||
              !TTF_GlyphIsProvided(fontes[estilo], (Uint16)cp);
    if (!tirar) { int i; for (i = 0; i < n; i++) dst[k++] = (char)p[i]; }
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
static Escrita escritaDe(Uint32 cp) {
  if (cp >= 0x0590 && cp <= 0x07FF) return ESC_ARABE;       // hebraico + arabe
  if (cp >= 0xFB50 && cp <= 0xFEFF) return ESC_ARABE;       // formas de apresentacao
  if (cp >= 0x2E80 && cp <= 0x9FFF) return ESC_CJK;
  if (cp >= 0xAC00 && cp <= 0xD7AF) return ESC_CJK;         // hangul
  if (cp >= 0xF900 && cp <= 0xFAFF) return ESC_CJK;
  return ESC_CIRILICO_ETC;
}

// Font with which line `s` should be drawn. Returns the main one when it copes
// — which is the case for the overwhelming majority of lines.
static TTF_Font *fonteDe(TxtEstilo estilo, const char *s) {
  Uint32 cp = primeiroNaoAscii(s);
  Escrita e;
  if (!cp || cp >= 0x10000) return fontes[estilo];
  // Portuguese and Spanish accents are in Inter; only what it really does not
  // have falls to the fallback.
  if (TTF_GlyphIsProvided(fontes[estilo], (Uint16)cp)) return fontes[estilo];
  e = escritaDe(cp);
  if (!caminhoReserva[e][0]) return fontes[estilo];
  if (!reservas[e][estilo])
    reservas[e][estilo] = TTF_OpenFont(caminhoReserva[e],
                                       (int)(ESTILOS[estilo].corpo * escalaTxt + 0.5f));
  return reservas[e][estilo] ? reservas[e][estilo] : fontes[estilo];
}

static TTF_Font *fonteLegendaDe(TxtEstilo estilo, const char *s,
                                TxtFamilia familia, int enfase) {
  int i;
  const char *caminho;
  // "Inter" in subtitles is still Inter even when the menus use DM
  // Sans or Open Sans. Opens only the subtitle sizes actually used.
  if (familia == TXT_FAMILIA_INTER && fonteAppEscolhida != 0 &&
      estilo >= TXT_LEG_50 && estilo <= TXT_LEG_200) {
    i = estilo - TXT_LEG_50;
    if (!fontesLegInter[i]) {
      if (!bytesLegInter) {
        char inter[512];
        snprintf(inter, sizeof inter, "%sfonts/Inter-Regular.ttf", baseFontes);
        bytesLegInter = lerTudo(inter, &tamLegInter);
      }
      if (bytesLegInter) {
        rwLegInter[i] = SDL_RWFromConstMem(bytesLegInter, (int)tamLegInter);
        fontesLegInter[i] = rwLegInter[i] ? TTF_OpenFontRW(rwLegInter[i], 0,
            (int)(ESTILOS[estilo].corpo * escalaTxt + 0.5f)) : NULL;
        if (!fontesLegInter[i] && rwLegInter[i]) {
          SDL_FreeRW(rwLegInter[i]); rwLegInter[i] = NULL;
        }
      }
    }
    if (fontesLegInter[i]) {
      Uint32 cp = primeiroNaoAscii(s);
      if (!cp || cp >= 0x10000 || TTF_GlyphIsProvided(fontesLegInter[i], (Uint16)cp))
        return fontesLegInter[i];
    }
    return fonteDe(estilo, s);
  }
  if (familia == TXT_FAMILIA_NETFLIX &&
      estilo >= TXT_LEG_50 && estilo <= TXT_LEG_200) {
    int peso = (enfase & TXT_ENF_NEGRITO) ? 1 : 0;
    i = estilo - TXT_LEG_50;
    if (fontesNetflix[peso][i]) return fontesNetflix[peso][i];
    if (!netflixTentada[peso][i]) {
      netflixTentada[peso][i] = 1;
      if (!bytesNetflix[peso])
        bytesNetflix[peso] = lerTudo(caminhoNetflix[peso], &tamNetflix[peso]);
      if (bytesNetflix[peso]) {
        SDL_RWops *rw = SDL_RWFromConstMem(bytesNetflix[peso], (int)tamNetflix[peso]);
        TTF_Font *f = rw ? TTF_OpenFontRW(rw, 0,
            (int)(ESTILOS[estilo].corpo * escalaTxt + 0.5f)) : NULL;
        if (f) { fontesNetflix[peso][i] = f; rwNetflix[peso][i] = rw; }
        else if (rw) SDL_FreeRW(rw);
      }
      if (!fontesNetflix[peso][i] && !avisoFallback[TXT_FAMILIA_NETFLIX]) {
        printf("Netflix Sans indisponivel; legenda usando fonte do app\n");
        avisoFallback[TXT_FAMILIA_NETFLIX] = 1;
      }
    }
    if (fontesNetflix[peso][i]) {
      Uint32 cp = primeiroNaoAscii(s);
      if (!cp || cp >= 0x10000 ||
          TTF_GlyphIsProvided(fontesNetflix[peso][i], (Uint16)cp))
        return fontesNetflix[peso][i];
      // Scripts that Netflix Sans does not cover stay legible in the fallback.
      return fonteDe(estilo, s);
    }
    return fonteDe(estilo, s);
  }
  if (familia <= TXT_FAMILIA_INTER || familia >= TXT_FAMILIA_N ||
      estilo < TXT_LEG_50 || estilo > TXT_LEG_200)
    return fonteDe(estilo, s);
  i = estilo - TXT_LEG_50;
  if (fontesLegAlt[familia][i]) return fontesLegAlt[familia][i];
  if (fonteLegTentada[familia][i]) return fonteDe(estilo, s);
  fonteLegTentada[familia][i] = 1;
  char embutida[600];
  if (familia >= TXT_FAMILIA_DMSANS) {
    static const char *const arq[] = { "DMSans-Regular.ttf", "OpenSans-Regular.ttf",
                                       "RobotoCondensed-Regular.ttf" };
    snprintf(embutida, sizeof embutida, "%sfonts/%s", baseFontes,
             arq[familia - TXT_FAMILIA_DMSANS]);
    caminho = embutida;
  } else
    caminho = familia == TXT_FAMILIA_LG
            ? "/usr/share/fonts/LG_Display-Regular.ttf"
            : "/usr/share/fonts/DroidSans.ttf";
  fontesLegAlt[familia][i] = TTF_OpenFont(
      caminho, (int)(ESTILOS[estilo].corpo * escalaTxt + 0.5f));
  if (!fontesLegAlt[familia][i]) {
    if (!avisoFallback[familia]) {
      printf("fonte de legenda %s indisponivel; usando fonte do app\n",
             TXT_FAMILIAS_PT[familia]);
      avisoFallback[familia] = 1;
    }
    return fonteDe(estilo, s);
  }
  return fontesLegAlt[familia][i];
}

int txt_iniciar(const char *dirRecursos, float escala) {
  if (escala < 0.5f) escala = 1.0f;
  escalaTxt = escala;
  if (TTF_Init() != 0) { printf("TTF_Init: %s\n", TTF_GetError()); return 0; }
  // The three interface families ship embedded; LG and Droid stay as a
  // fallback if the package is installed without fonts/.
  baseFontes[0] = 0;
  if (dirRecursos && *dirRecursos) {
    snprintf(baseFontes, sizeof baseFontes, "%s/", dirRecursos);
  } else {
    char *bp = SDL_GetBasePath();
    if (bp) { snprintf(baseFontes, sizeof baseFontes, "%s", bp); SDL_free(bp); }
  }
  snprintf(caminhoNetflix[0], sizeof caminhoNetflix[0],
           "%sfonts/NetflixSans-Regular.otf", baseFontes);
  snprintf(caminhoNetflix[1], sizeof caminhoNetflix[1],
           "%sfonts/NetflixSans-Medium.otf", baseFontes);
  { static const char *const nomes[PESO_N] = {
      "RobotoCondensed-Regular.ttf", "RobotoCondensed-Medium.ttf",
      "RobotoCondensed-SemiBold.ttf", "RobotoCondensed-Bold.ttf" };
    for (int p = 0; p < PESO_N; p++) {
      char caminho[512];
      snprintf(caminho, sizeof caminho, "%sfonts/%s", baseFontes, nomes[p]);
      bytesCond[p] = lerTudo(caminho, &tamCond[p]);
      if (!bytesCond[p])
        printf("fonte editorial indisponivel: %s; usando fonte do app\n", caminho);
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
      /* ESC_ARABE        */ { "/usr/share/fonts/DroidNaskh-Regular.ttf",
                               "/usr/share/fonts/LG_Display_Urdu.ttf",
                               "/System/Library/Fonts/Supplemental/GeezaPro.ttc",
                               "/System/Library/Fonts/Supplemental/Arial Unicode.ttf", NULL },
      /* ESC_CIRILICO_ETC */ { "/usr/share/fonts/DroidSansFallback.ttf",
                               "/usr/share/fonts/DroidSans.ttf",
                               "/System/Library/Fonts/Supplemental/Arial Unicode.ttf", NULL },
    };
    const char *nomeEsc[ESC_N] = { "CJK", "arabe", "resto" };
    for (int e = 0; e < ESC_N; e++) {
      for (int i = 0; cand[e][i]; i++) {
        FILE *fr = fopen(cand[e][i], "rb");
        if (fr) { fclose(fr);
                  snprintf(caminhoReserva[e], sizeof caminhoReserva[e], "%s", cand[e][i]);
                  break; }
      }
      printf("reserva %s: %s\n", nomeEsc[e],
             caminhoReserva[e][0] ? caminhoReserva[e] : "nenhuma");
    } }

  marco("fontes: inicio");
  int candidatos[] = { fonteAppEscolhida, 0, 3, 4 };
  const char *const nomes[] = { "Inter Display", "DM Sans", "Open Sans", "LG Display", "DroidSans" };
  for (int c = 0; c < 4; c++) {
    if (c > 0 && candidatos[c] == candidatos[0]) continue;
    FontesApp novo;
    if (!abrirFontesApp(candidatos[c], &novo)) continue;
    ativarFontesApp(&novo);
    fonteAppEscolhida = candidatos[c] < 3 ? candidatos[c] : 0;
    fonteAppPronta = 1;
    printf("fonte: %s (%d estilos, ate 4 leituras)\n", nomes[candidatos[c]], TXT_NFONTES);
    marco("fontes: prontas");
    return 1;
  }
  printf("txt: nenhuma fonte carregou\n");
  marco("fontes: nenhuma carregou");
  return 0;
}

int txt_definir_fonte_app(int escolha) {
  if (escolha < 0 || escolha > 2) return 0;
  if (!fonteAppPronta) { fonteAppEscolhida = escolha; return 1; }
  if (fonteAppEscolhida == escolha) return 1;
  FontesApp novo;
  if (!abrirFontesApp(escolha, &novo)) return 0;
  limparLinhas();
  ativarFontesApp(&novo);
  fonteAppEscolhida = escolha;
  printf("fonte do app: %s\n", escolha == 0 ? "Inter Display" : escolha == 1 ? "DM Sans" : "Open Sans");
  return 1;
}

int txt_definir_editorial(int ligado) {
  ligado = ligado ? 1 : 0;
  if (!fonteAppPronta) { editorialLigado = ligado; return 1; }
  if (editorialLigado == ligado) return 1;
  int anterior = editorialLigado;
  editorialLigado = ligado;
  FontesApp novo;
  if (!abrirFontesApp(fonteAppEscolhida, &novo)) { editorialLigado = anterior; return 0; }
  limparLinhas();
  ativarFontesApp(&novo);
  printf("fonte dos titulos: %s\n", ligado ? "condensada" : "da interface");
  return 1;
}

void txt_encerrar(void) {
  limparLinhas();
  // ORDER: the font first, the RWops after, the buffer last. The FreeType face
  // still references the stream, and the stream, the bytes.
  for (int i = 0; i < TXT_NFONTES; i++) {
    if (fontes[i]) TTF_CloseFont(fontes[i]);
    fontes[i] = NULL;
    if (rwFonte[i]) SDL_FreeRW(rwFonte[i]);
    rwFonte[i] = NULL;
    for (int e = 0; e < ESC_N; e++) {
      if (reservas[e][i]) TTF_CloseFont(reservas[e][i]);
      reservas[e][i] = NULL;
    }
  }
  for (int p = 0; p < PESO_N; p++) {
    if (donoPeso[p]) free(bytesPeso[p]);
    bytesPeso[p] = NULL; tamPeso[p] = 0; donoPeso[p] = 0;
    free(bytesCond[p]); bytesCond[p] = NULL; tamCond[p] = 0;
  }
  for (int f = 1; f < TXT_FAMILIA_N; f++)
    for (int i = 0; i < TXT_LEG_N; i++)
      if (fontesLegAlt[f][i]) TTF_CloseFont(fontesLegAlt[f][i]);
  for (int i = 0; i < TXT_LEG_N; i++) {
    if (fontesLegInter[i]) TTF_CloseFont(fontesLegInter[i]);
    if (rwLegInter[i]) SDL_FreeRW(rwLegInter[i]);
    fontesLegInter[i] = NULL; rwLegInter[i] = NULL;
  }
  free(bytesLegInter); bytesLegInter = NULL; tamLegInter = 0;
  for (int p = 0; p < 2; p++) {
    for (int i = 0; i < TXT_LEG_N; i++) {
      if (fontesNetflix[p][i]) TTF_CloseFont(fontesNetflix[p][i]);
      if (rwNetflix[p][i]) SDL_FreeRW(rwNetflix[p][i]);
      fontesNetflix[p][i] = NULL; rwNetflix[p][i] = NULL;
      netflixTentada[p][i] = 0;
    }
    free(bytesNetflix[p]); bytesNetflix[p] = NULL; tamNetflix[p] = 0;
  }
  TTF_Quit();
  fonteAppPronta = 0;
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
static void desfocarAlfa(const Uint8 *src, Uint8 *meio, Uint8 *dst,
                         int w, int h, int raio) {
  int janela = raio * 2 + 1;
  for (int y = 0; y < h; y++) {
    int soma = 0;
    for (int k = 0; k <= raio && k < w; k++) soma += src[y * w + k];
    for (int x = 0; x < w; x++) {
      meio[y * w + x] = (Uint8)((soma + janela / 2) / janela);
      if (x - raio >= 0) soma -= src[y * w + x - raio];
      if (x + raio + 1 < w) soma += src[y * w + x + raio + 1];
    }
  }
  for (int x = 0; x < w; x++) {
    int soma = 0;
    for (int k = 0; k <= raio && k < h; k++) soma += meio[k * w + x];
    for (int y = 0; y < h; y++) {
      dst[y * w + x] = (Uint8)((soma + janela / 2) / janela);
      if (y - raio >= 0) soma -= meio[(y - raio) * w + x];
      if (y + raio + 1 < h) soma += meio[(y + raio + 1) * w + x];
    }
  }
}

static SDL_Surface *sombraLegenda(SDL_Surface *glifos) {
  // The shadow is already blurred. Keeping it in layout units avoids four times
  // more pixels and CPU on a 4K TV, while the light text stays sharp.
  const int pad = 20;
  const int textoW = (int)(glifos->w / escalaTxt + .5f);
  const int textoH = (int)(glifos->h / escalaTxt + .5f);
  const int w = textoW + 2 * pad, h = textoH + 2 * pad;
  const size_t n = (size_t)w * (size_t)h;
  static const int opacidades[3] = { 242, 199, 115 }; // .95, .78, .45
  static const int raios[3] = { 1, 3, 6 };            // blur CSS 2, 6, 12
  static const int deslocamentos[3] = { 1, 3, 6 };
  Uint8 *origem = calloc(n, 1), *meio = malloc(n), *blur = malloc(n);
  Uint8 *alfa = calloc(n, 1);
  SDL_Surface *resultado = NULL;
  if (!origem || !meio || !blur || !alfa) goto fim;
  for (int y = 0; y < textoH; y++) for (int x = 0; x < textoW; x++) {
    int x0 = (int)(x * escalaTxt), x1 = (int)((x + 1) * escalaTxt);
    int y0 = (int)(y * escalaTxt), y1 = (int)((y + 1) * escalaTxt);
    int soma = 0, pixels = 0;
    if (x1 <= x0) x1 = x0 + 1;
    if (y1 <= y0) y1 = y0 + 1;
    if (x1 > glifos->w) x1 = glifos->w;
    if (y1 > glifos->h) y1 = glifos->h;
    for (int sy = y0; sy < y1; sy++) {
      const Uint32 *linha = (const Uint32 *)((const Uint8 *)glifos->pixels + sy * glifos->pitch);
      for (int sx = x0; sx < x1; sx++) {
        soma += (int)((linha[sx] >> glifos->format->Ashift) & 255);
        pixels++;
      }
    }
    origem[(y + pad) * w + x + pad] = pixels ? (Uint8)((soma + pixels/2) / pixels) : 0;
  }
  for (int camada = 0; camada < 3; camada++) {
    int raio = raios[camada];
    int dy = deslocamentos[camada];
    desfocarAlfa(origem, meio, blur, w, h, raio);
    for (int y = dy; y < h; y++) for (int x = 0; x < w; x++) {
      size_t pos = (size_t)y * w + x;
      int camadaAlfa = (blur[(size_t)(y - dy) * w + x] * opacidades[camada] + 127) / 255;
      alfa[pos] += (Uint8)(((255 - alfa[pos]) * camadaAlfa + 127) / 255);
    }
  }
  resultado = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ABGR8888);
  if (resultado) for (int y = 0; y < h; y++) {
    Uint32 *linha = (Uint32 *)((Uint8 *)resultado->pixels + y * resultado->pitch);
    for (int x = 0; x < w; x++) linha[x] = (Uint32)alfa[(size_t)y * w + x] << resultado->format->Ashift;
  }
fim:
  free(origem); free(meio); free(blur); free(alfa);
  return resultado;
}

static TxtLinha linhaFamilia(TxtEstilo estilo, const char *s, int r, int g,
                             int b, int a, TxtFamilia familia, int enfase,
                             int sombra) {
  TxtLinha vazia = {0, 0, 0};
  char limpo[1024];
  if (!s || !*s || estilo < 0 || estilo >= TXT_NFONTES || !fontes[estilo]) return vazia;

  if (familia < TXT_FAMILIA_INTER || familia >= TXT_FAMILIA_N)
    familia = TXT_FAMILIA_INTER;

  // BEFORE THE cache KEY, so that the cleaned line is the stored line: two
  // entries that differ only by an emoji nobody draws become the same one, which
  // also relieves the table on the fonts screen.
  // ONLY ON THE MAIN FAMILY. The cleanup asks fontes[estilo] whether the glyph
  // exists, and the subtitle families use another font vector (fontesLegAlt):
  // applying the same test there would remove from a subtitle a symbol that ITS
  // font has. The screen that motivated this — the fonts list — uses the app's
  // font.
  if (familia == TXT_FAMILIA_INTER && (estilo < TXT_LEG_50 || estilo > TXT_LEG_200)) {
    s = semDecorativoSemGlifo(estilo, s, limpo, sizeof limpo);
    if (!*s) return vazia;
  }

  char chave[288];
  snprintf(chave, sizeof chave, "%d:%d:%d:%d|%02x%02x%02x|%.234s", (int)familia,
           (int)estilo, enfase & 3, !!sombra, r & 255, g & 255, b & 255, s);

  // Hash of the key to avoid the strcmp on almost every entry: the lookup
  // runs for EVERY line of EVERY frame, and comparing 288 bytes hundreds of
  // times per frame costs more than the drawing.
  unsigned long h = 2166136261UL;
  { const char *p = chave;
    for (; *p; p++) { h ^= (unsigned char)*p; h *= 16777619UL; } }

  // Probing from h % MAX_LINHAS, and not a sweep of the 256 entries.
  // This lookup runs for EVERY line of EVERY frame; the full sweep cost on
  // average 128 comparisons per hit. Probing from the hash point the hit comes
  // out in the first few cells, and the search STOPS at the first empty slot:
  // whatever was inserted by this same rule is never after a hole.
  //
  // LRU eviction can open a hole in the middle of an old chain; the effect is at
  // most one re-rasterization of that line (which goes in again closer to the
  // hash), never a wrong result — the key is checked by strcmp anyway.
  int livre = -1;
  for (int k = 0; k < MAX_LINHAS; k++) {
    int i = (int)((h + (unsigned long)k) % MAX_LINHAS);
    if (!cache[i].ocupado) { livre = i; break; }
    if (cache[i].hash == h && strcmp(cache[i].chave, chave) == 0) {
      cache[i].uso = ++relogio;
      cache[i].quadroUso = quadroTxt;
      return cache[i].linha;
    }
  }

  // Budget exceeded: returns empty and tries again on the next frame. The
  // line shows up one frame late instead of stalling the current one.
  // SHORT LINES HAVE THEIR OWN, LARGER BUDGET. The ceiling above was measured
  // on lines of words; a single letter or digit costs a fraction of that. The
  // Search keyboard is 36 one-character keys plus three words, and at four per
  // frame it visibly built itself row by row for ~10 frames after the screen
  // opened. Up to TXT_CURTAS_POR_QUADRO lines of at most 3 bytes go through per
  // frame without touching the normal budget.
  if (strlen(s) <= 3) {
    if (rastCurtasNesteQuadro >= TXT_CURTAS_POR_QUADRO) { txt_recusadas++; return vazia; }
    rastCurtasNesteQuadro++;
  } else {
    if (rastNesteQuadro >= TXT_POR_QUADRO + reforcoQuadro) { txt_recusadas++; return vazia; }
    rastNesteQuadro++;
  }
  int slot = livre;
  if (slot < 0) {
    // Table full: only now is the full sweep for the LRU worth it. That
    // happens at most TXT_POR_QUADRO times per frame, not per line.
    unsigned long menor = ~0UL;
    for (int i = 0; i < MAX_LINHAS; i++)
      if (cache[i].ocupado && cache[i].quadroUso != quadroTxt &&
          cache[i].uso < menor) {
        menor = cache[i].uso;
        slot = i;
      }
  }
  if (slot < 0) return vazia;
  if (cache[slot].ocupado) txt_despejos++;
  if (cache[slot].ocupado && cache[slot].linha.tex) {
    // warns gfx: the name can be reused by glGenTextures right below
    gfx_tex_esquecer(cache[slot].linha.tex);
    glDeleteTextures(1, &cache[slot].linha.tex);
  }

  Uint64 t0 = SDL_GetPerformanceCounter();
  SDL_Color cor = { (Uint8)r, (Uint8)g, (Uint8)b, (Uint8)a };
  TTF_Font *fonte = fonteLegendaDe(estilo, s, familia, enfase);
  // ADDS to the style the font already has, and RESTORES afterwards. The
  // fallback families are born with TTF_STYLE_BOLD on (see txt_iniciar);
  // zeroing here would take away from them the weight the whole app counts on.
  int estiloAnt = TTF_GetFontStyle(fonte);
  if (enfase) {
    int novo = estiloAnt;
    if ((enfase & TXT_ENF_NEGRITO) &&
        (familia != TXT_FAMILIA_NETFLIX ||
         estilo < TXT_LEG_50 || estilo > TXT_LEG_200 ||
         fonte != fontesNetflix[1][estilo - TXT_LEG_50]))
      novo |= TTF_STYLE_BOLD;
    if (enfase & TXT_ENF_ITALICO) novo |= TTF_STYLE_ITALIC;
    if (novo != estiloAnt) TTF_SetFontStyle(fonte, novo);
  }
  SDL_Surface *sf = TTF_RenderUTF8_Blended(fonte, s, cor);
  if (enfase) TTF_SetFontStyle(fonte, estiloAnt);
  if (!sf) return vazia;
  SDL_Surface *cv = SDL_ConvertSurfaceFormat(sf, SDL_PIXELFORMAT_ABGR8888, 0);
  SDL_FreeSurface(sf);
  if (!cv) return vazia;
  if (sombra) {
    SDL_Surface *suave = sombraLegenda(cv);
    SDL_FreeSurface(cv);
    if (!suave) return vazia;
    cv = suave;
  }

  GLuint t; glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, cv->w, cv->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, cv->pixels);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_esquecer(0);  // the upload's bind went through outside gfx_rect

  cache[slot].ocupado = 1;
  cache[slot].hash = h;
  strncpy(cache[slot].chave, chave, sizeof cache[slot].chave - 1);
  // Measured in LAYOUT units, not buffer pixels.
  cache[slot].linha.tex = t;
  cache[slot].linha.w = (int)(cv->w / (sombra ? 1.f : escalaTxt) + 0.5f);
  cache[slot].linha.h = (int)(cv->h / (sombra ? 1.f : escalaTxt) + 0.5f);
  txt_rasterizadas++;
  txt_ms += (double)(SDL_GetPerformanceCounter() - t0) * 1000.0 / (double)SDL_GetPerformanceFrequency();
  cache[slot].uso = ++relogio;
  cache[slot].quadroUso = quadroTxt;
  SDL_FreeSurface(cv);
  return cache[slot].linha;
}

TxtLinha txt_linha(TxtEstilo estilo, const char *s, int r, int g, int b, int a) {
  return linhaFamilia(estilo, i18n(s), r, g, b, a, TXT_FAMILIA_INTER, 0, 0);
}

TxtLinha txt_linha_familia(TxtEstilo estilo, const char *s, int r, int g,
                           int b, int a, TxtFamilia familia) {
  return linhaFamilia(estilo, i18n(s), r, g, b, a, familia, 0, 0);
}

void txt_desenhar(TxtLinha l, float x, float y) { txt_desenhar_alpha(l, x, y, 1.0f); }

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
static float encaixa(float v) {
  float e = escalaTxt;
  return (float)((int)(v * e + (v < 0.0f ? -0.5f : 0.5f))) / e;
}

void txt_desenhar_alpha(TxtLinha l, float x, float y, float alpha) {
  if (!l.tex) return;
  GfxRect r = { encaixa(x), encaixa(y), (float)l.w, (float)l.h };
  gfx_rect(r, l.tex, GFX_TEXTO, 0, 0, 0, 0.0f, 1, 1, 1, alpha);
}

float txt_tracking(TxtEstilo estilo, const char *s, int r, int g, int b,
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

    TxtLinha l = txt_linha(estilo, c, r, g, b, 255);
    if (x >= 0.0f && l.w) txt_desenhar_alpha(l, x + larg, y, alpha);
    larg += l.w + tracking;
  }
  return larg > 0.0f ? larg - tracking : 0.0f;
}

// Declared in text.h from the start and NEVER implemented. Nobody called it,
// so the link went through; the first call broke the ARM build with
// "undefined reference". On the Mac this does NOT show up: `cc -fsyntax-only` on
// a loose file links nothing.
TxtLinha txt_linha_corta(TxtEstilo estilo, const char *s, int r, int g, int b,
                         int a, float maxW) {
  return txt_linha_corta_familia(estilo, s, r, g, b, a, maxW,
                                 TXT_FAMILIA_INTER);
}

static TxtLinha cortaFamilia(TxtEstilo estilo, const char *s, int r, int g,
                             int b, int a, float maxW, TxtFamilia familia,
                             int enfase, int sombra) {
  // Translate BEFORE cutting: the cut measures the width and inserts the
  // ellipsis, and measuring the Portuguese to draw the English puts the ellipsis
  // in the wrong place — or cuts a text that would have fit whole.
  TxtLinha l;
  s = i18n(s);
  l = linhaFamilia(estilo, s, r, g, b, a, familia, enfase, sombra);
  if (!s || !*s || (float)l.w <= maxW) return l;
  char buf[512];
  size_t n = strlen(s);
  if (n >= sizeof buf - 4) n = sizeof buf - 4;
  memcpy(buf, s, n); buf[n] = 0;
  // Cuts by WORD while there is room; only when a single word is left does it
  // cut in the middle of it. Always cutting by character leaves half a word
  // before the ellipsis, and that reads as corrupted text, not as a cut.
  while (n > 0) {
    size_t corte = n;
    while (corte > 0 && buf[corte - 1] != ' ') corte--;
    if (corte > 1) n = corte - 1; else n--;
    // never stop in the middle of a UTF-8 character: half a character becomes tofu
    while (n > 0 && ((unsigned char)buf[n] & 0xC0) == 0x80) n--;
    buf[n] = 0;
    if (!n) break;
    char t[520];
    snprintf(t, sizeof t, "%s\xe2\x80\xa6", buf);
    l = linhaFamilia(estilo, t, r, g, b, a, familia, enfase, sombra);
    if ((float)l.w <= maxW) return l;
  }
  return linhaFamilia(estilo, "\xe2\x80\xa6", r, g, b, a, familia, enfase, sombra);
}

TxtLinha txt_linha_corta_familia(TxtEstilo estilo, const char *s, int r, int g,
                                 int b, int a, float maxW,
                                 TxtFamilia familia) {
  return cortaFamilia(estilo, s, r, g, b, a, maxW, familia, 0, 0);
}

TxtLinha txt_linha_corta_enfase(TxtEstilo estilo, const char *s, int r, int g,
                                int b, int a, float maxW, TxtFamilia familia,
                                int enfase) {
  return cortaFamilia(estilo, s, r, g, b, a, maxW, familia, enfase, 0);
}

TxtLinha txt_linha_sombra_enfase(TxtEstilo estilo, const char *s, float maxW,
                                 TxtFamilia familia, int enfase) {
  // The texture includes 20 px of margin on each side for the blur. The width
  // limit is still the TEXT's, not the enlarged texture's.
  return cortaFamilia(estilo, s, 0, 0, 0, 255, maxW + 40.f,
                      familia, enfase, 1);
}

float txt_medir_enfase(TxtEstilo estilo, const char *s, TxtFamilia familia,
                        int enfase) {
  if (!s || !*s || estilo < 0 || estilo >= TXT_NFONTES) return 0.f;
  TTF_Font *fonte = fonteLegendaDe(estilo, s, familia, enfase);
  if (!fonte) return 0.f;
  int antes = TTF_GetFontStyle(fonte), novo = antes, w = 0;
  if ((enfase & TXT_ENF_NEGRITO) &&
      (familia != TXT_FAMILIA_NETFLIX ||
       estilo < TXT_LEG_50 || estilo > TXT_LEG_200 ||
       fonte != fontesNetflix[1][estilo - TXT_LEG_50]))
    novo |= TTF_STYLE_BOLD;
  if (enfase & TXT_ENF_ITALICO) novo |= TTF_STYLE_ITALIC;
  if (novo != antes) TTF_SetFontStyle(fonte, novo);
  TTF_SizeUTF8(fonte, s, &w, NULL);
  if (novo != antes) TTF_SetFontStyle(fonte, antes);
  return w / escalaTxt;
}

float txt_bloco(TxtEstilo estilo, const char *s, int r, int g, int b,
                float x, float y, float larg, float leading, float alpha, int maxLinhas) {
  // Same reason as the cut: the line break is done on the final text.
  s = i18n(s);
  if (!s || !*s) return 0.0f;
  char linha[512]; linha[0] = 0;
  float usado = 0.0f;
  int nLinhas = 0;
  const char *p = s;
  while (*p && (maxLinhas <= 0 || nLinhas < maxLinhas)) {
    // pega a proxima palavra
    const char *ini = p;
    int quebra;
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
    quebra = (*p == '\n');
    while (*p == ' ' || *p == '\n') { if (*p == '\n') quebra = 1; p++; }

    char tentativa[512];
    size_t nl = strlen(linha);
    if (nl + np + 2 >= sizeof tentativa) break;
    memcpy(tentativa, linha, nl);
    if (nl) tentativa[nl++] = ' ';
    memcpy(tentativa + nl, ini, np);
    tentativa[nl + np] = 0;

    TxtLinha m = txt_linha(estilo, tentativa, r, g, b, 255);
    if (m.w > larg && linha[0]) {
      // did not fit: closes the current line and restarts with the word
      TxtLinha l = txt_linha(estilo, linha, r, g, b, 255);
      txt_desenhar_alpha(l, x, y + usado, alpha);
      usado += leading; nLinhas++;
      if (maxLinhas > 0 && nLinhas >= maxLinhas) return usado;
      memcpy(linha, ini, np); linha[np] = 0;
    } else {
      memcpy(linha, tentativa, nl + np + 1);
    }
    // Closes the line HERE when the TEXT asked for it, instead of waiting for the
    // width to run out. `linha` can be empty (two \n in a row): then the blank
    // line is drawn on purpose — it is the gap that whoever wrote the text asked
    // for.
    if (quebra && (maxLinhas <= 0 || nLinhas < maxLinhas)) {
      if (linha[0]) {
        TxtLinha l = txt_linha(estilo, linha, r, g, b, 255);
        txt_desenhar_alpha(l, x, y + usado, alpha);
      }
      usado += leading; nLinhas++;
      linha[0] = 0;
    }
  }
  if (linha[0] && (maxLinhas <= 0 || nLinhas < maxLinhas)) {
    TxtLinha l = txt_linha(estilo, linha, r, g, b, 255);
    txt_desenhar_alpha(l, x, y + usado, alpha);
    usado += leading;
  }
  return usado;
}

// Breaks the same as txt_bloco, but positions each line by the RIGHT EDGE. The
// duplication with txt_bloco is small and deliberate: unifying the two would
// require an alignment parameter in all the calls, and only this case needs it.
float txt_bloco_dir(TxtEstilo estilo, const char *s, int r, int g, int b,
                    float xDir, float y, float larg, float leading,
                    float alpha, int maxLinhas) {
  // Same reason as the cut: the line break is done on the final text.
  s = i18n(s);
  if (!s || !*s) return 0.0f;
  char linha[512]; linha[0] = 0;
  float usado = 0.0f;
  int nLinhas = 0;
  const char *p = s;
  while (*p && (maxLinhas <= 0 || nLinhas < maxLinhas)) {
    const char *ini = p;
    int quebra;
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
    quebra = (*p == '\n');
    while (*p == ' ' || *p == '\n') { if (*p == '\n') quebra = 1; p++; }

    char tentativa[512];
    size_t nl = strlen(linha);
    if (nl + np + 2 >= sizeof tentativa) break;
    memcpy(tentativa, linha, nl);
    if (nl) tentativa[nl++] = ' ';
    memcpy(tentativa + nl, ini, np);
    tentativa[nl + np] = 0;

    TxtLinha m = txt_linha(estilo, tentativa, r, g, b, 255);
    if (m.w > larg && linha[0]) {
      TxtLinha l = txt_linha(estilo, linha, r, g, b, 255);
      if (xDir >= 0.0f) txt_desenhar_alpha(l, xDir - l.w, y + usado, alpha);
      usado += leading; nLinhas++;
      if (maxLinhas > 0 && nLinhas >= maxLinhas) return usado;
      memcpy(linha, ini, np); linha[np] = 0;
    } else {
      memcpy(linha, tentativa, nl + np + 1);
    }
    // Closes the line HERE when the TEXT asked for it, instead of waiting for the
    // width to run out. `linha` can be empty (two \n in a row): then the blank
    // line is drawn on purpose — it is the gap that whoever wrote the text asked
    // for.
    if (quebra && (maxLinhas <= 0 || nLinhas < maxLinhas)) {
      if (linha[0]) {
        TxtLinha l = txt_linha(estilo, linha, r, g, b, 255);
        if (xDir >= 0.0f) txt_desenhar_alpha(l, xDir - l.w, y + usado, alpha);
      }
      usado += leading; nLinhas++;
      linha[0] = 0;
    }
  }
  if (linha[0] && (maxLinhas <= 0 || nLinhas < maxLinhas)) {
    TxtLinha l = txt_linha(estilo, linha, r, g, b, 255);
    if (xDir >= 0.0f) txt_desenhar_alpha(l, xDir - l.w, y + usado, alpha);
    usado += leading;
  }
  return usado;
}
