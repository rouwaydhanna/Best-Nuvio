// AGENDA screen — the TIMELINE of the series being followed.
//
// ---------------------------------------------------------------------------
// THE "LESS INK, MORE AIR" STEP (Sep/2026)
//
// The structure did not change — station, axis, content — because it was
// already the right answer to the screen's question. What changed was the
// WEIGHT of each piece, in the direction of the request "more elegant, more
// minimalist":
//   - the axis got thinner (2px, alpha 0.22) and the nodes shrank (13/21): the
//     timeline holds the screen without shouting;
//   - the small labels (day of the week, months, "sem data" / no date) became
//     spaced caps — the voice that only "HOJE" (TODAY) had, extended to the whole screen;
//   - the top-right corner, empty forever, gained today's date in full: the
//     only calendar piece that the station does not give;
//   - the focus slab got a 26px corner and more breathing room around the poster;
//   - the row's three lines of text breathe more (7/6 instead of 5/4).
// No new strings: the header date is composed of pieces that already exist
// translated (agenda_semana_nome, desc_data_extenso).
//
// ---------------------------------------------------------------------------
// WHY AN AXIS, and not the list of pills that was here
//
// The screen's question is temporal ("what comes out, and when"). The previous
// version was already right not to be a grid of posters, but it answered with a
// STACK OF PILLS of equal height: seven dark rectangles, seven loose dates on
// the left, and nothing saying those dates are on the same line of time. The
// owner saw the capture and asked for "the agenda to be more elegant, like a
// timeline, calendar, minimalist, but with a lot of useful information".
//
// So the screen became what it already wanted to be:
//
//   HOJE  ──────────────────────────────  setembro 2026
//    qui
//     18  ●  [cartaz]  Fundacao            Ultimo episodio em 12 de     (~)
//  hoje   │            T3E9 · The Last...  setembro de 2026          Lembrete
//         │            Final da temp...    Gaal e Salvor chegam a       ativo
//         │                                Trantor no dia em que o
//     19  ●  [cartaz]  The Last of Us      Imperio anuncia o fim da…
//  amanha │            T2E4 · Day One
//
// Three fixed columns and an axis between them: the STATION (day of the week,
// day numeral, how long is left), the AXIS with one node per series, and the
// CONTENT. The numeral and the node stay at the SAME y — it is what makes the
// date column read as a calendar rather than as a label.
//
// MINIMALIST IS ABOUT INK, NOT ABOUT INFORMATION. The unfocused row shows three
// texts (title, episode, support) and no background rectangle: what draws the
// structure is the 3px axis, not seven boxes. The FOCUSED row is the only one
// that gets a surface.
//
// ---------------------------------------------------------------------------
// THE FOCUSED ROW NO LONGER GROWS, it FILLS what it already had empty
//
// Until now the focused row opened 86px at the bottom to fit the synopsis, and
// the result was a 254px-tall slab with the bottom third empty and the ENTIRE
// RIGHT HALF empty. The owner looked at the screen and said: "when it's
// selected it doesn't look good, it clashes, it's too big with no information,
// we could make it smaller and put more information on the right side".
//
// Both complaints have ONE fix, and that is why it is this one: the content that
// was at the bottom moved to the right. The focused row now has the SAME height
// as the unfocused one (177px, measured: 153 of poster + 12 of breathing room
// on both sides), the right column stopped being dead space, and the screen
// stopped pushing three rows down every time the focus moves one step — which
// was, from 3 m away, the movement that drew the most attention on this screen.
//
// The content column became TWO sub-columns of fixed width in both states (58% /
// 42% of what is left after the poster and the alarm-clock strip):
//
//   LEFT   title, T<n>E<n> · name, milestone · network · duration · seasons
//   RIGHT  when the PREVIOUS episode aired, and the synopsis of the next
//
// The left width is the SAME focused or not. Shrinking the column only on focus
// would make the title start fitting/not fitting depending on focus, and a title
// that changes its ellipsis on receiving focus reads as a defect.
//
// WHAT WAS REJECTED ON THE RIGHT, and why:
//   - repeating network/duration/seasons: they are already on the left's third
//     line, and the request was "more information", not "the same twice";
//   - repeating the milestone ("Final da temporada"): it is the reason someone
//     sets the reminder and so has to appear ALSO on the unfocused row —
//     taking it off the left to decorate the right would lose information where
//     it counts most;
//   - repeating the full date: the numeral, the day of the week and "em 3 dias"
//     are already in the station, 300px away;
//   - filling the right with anything when the series has neither synopsis nor
//     previous episode: then the column stays EMPTY. See PRODUCT.md — metadata
//     is not invented to plug a space. The row stays at 177px, which is the
//     right size for what it says.
//
// What was LEFT is what the left never said: the synopsis of the next episode
// (which only existed in the focused state and lived at the bottom) and the
// DATE OF THE PREVIOUS EPISODE, which was already in the cache (`dataUlt`) and
// was only used when there was no next one — and it is the answer to "am I up
// to date with this series?".
//
// ---------------------------------------------------------------------------
// FOCUS: light surface FILLED with DARK text, no outline — the same rule as
// the side menu and the Settings rows. Light text on a light surface has
// already vanished twice in this repository. The text color change is a STEP
// at f > 0.5 and not a continuous blend: txt_linha caches by color, and
// interpolating would generate a new texture per frame.
//
// The filled surface covers only the CONTENT column. Filling the whole row, the
// axis and the day numeral vanished inside it and the screen stopped being a
// calendar precisely on the row the owner is looking at.
//
// ---------------------------------------------------------------------------
// WHAT THE ROW SAYS, and where each piece comes from
//
// All text on this screen comes out of the /tv/<id> body that agenda.c ALREADY
// DOWNLOADS. No new request, no new API, nothing made up:
//   title/poster     local catalog
//   T<n>E<n> · name  next_episode_to_air
//   milestone        next_episode_to_air.episode_type ("Final da temporada")
//   network/duration networks[0].name, runtime / episode_run_time
//   seasons          number_of_seasons
//   synopsis         next_episode_to_air.overview — only on the FOCUSED row
//   previous         last_episode_to_air.air_date — only on the FOCUSED row, in
//                    the right column, and only when there is a future date
//                    (without it the left column already spends the second
//                    line on the same phrase — see desenhaConteudo)
//
// The owner also asked for "news about the series" and "important quotes".
// There is no source for either in this app: there is no news API wired in
// here, and TMDB has no quote endpoint. What exists is the episode's
// MILESTONE, which is literally "what matters on this date" said by the source
// itself — premiere, season finale, return of the mid-season. It is the
// closest one can get without making things up, and making things up is what
// PRODUCT.md forbids.
//
// NO DATE does not become a date. Series that are ended, canceled or with no
// announcement fall after a separator, with a DASHED axis and the status in
// place of the numeral. "A definir" (TBD) written where a day should be is
// invented metadata.
#include "imdbep.h"
#include "agendaui.h"
#include "agenda.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "layout.h"
#include "ajustes.h"
#include "idioma.h"
#include "noticias.h"
#include "catalogo.h"
#include "badges.h"
#include "descoberta.h"
#include "historico.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

// Reserves the height of the top menu, as on the other main screens.
#define AG_TOPO        138.0f
// The station starts at the same column as HOJE; the axis comes right after it.
#define AG_CHIP_W       88.0f
#define AG_EIXO_GAP      8.0f
#define AG_TEXTO_DATA_W AG_CHIP_W
// 2px and not 3: the axis holds the structure of the whole screen, and from 3 m
// a 2px stroke with low alpha reads as a staff line — 3px read as a drawn ruler.
#define AG_EIXO_W        2.0f
#define AG_CONT_GAP     48.0f
// Smaller nodes (they were 16/25): with the thin axis, the 16 disc covered the
// line; 13 is the diameter at which the filled disc can still be told apart
// from the hollow ring of "sem data" (no date) without enlarging, and today's
// goes down with it to keep the proportion.
#define AG_NO_D         13.0f
#define AG_NO_HOJE      21.0f
#define AG_TRACO        10.0f   // dash and gap of the dashed axis
// Calendar red (#e53935), fixed so that HOJE stays HOJE even when the user
// switches the focus theme to white, blue or violet.
#define AG_HOJE_R        0.898f
#define AG_HOJE_G        0.224f
#define AG_HOJE_B        0.208f

// ROW HEIGHT — it comes from the POSTER, and not the other way around.
//
// It was 126, with the 70x105 poster leaving 10.5 px at the top and bottom. At
// that size the poster was shorter than the text block beside it (title in
// TXT_COND_HEADLINE + episode + support measure ~99) and read as a supporting
// thumbnail, not as the series' art — which is what the owner saw ("make the
// agenda poster bigger to look prettier"). Then it was 168 with a 144 poster,
// and now it is 177 with a 153 poster, always with 12 of breathing room on both
// sides. The poster is the tallest element in the row, which is what makes it
// become the art.
//
// 177 IS THE HEIGHT OF BOTH STATES. Until now the focused row added 86px more to
// open the synopsis at the bottom and went to 254; the synopsis changed place
// (see the long note at the top) and the row stopped growing. On screen that is
// worth more than the 9px the poster charged: in the 758px between listaTopo
// and listaBase 4.0 rows fit instead of 4.2, but none of them jumps place when
// the focus moves.
//
// THE NUMERAL AND THE NODE NEED NO ADJUSTMENT. Both are drawn at
// `y + AG_LINHA_H * 0.5` (see agendaui_desenhar), so they follow the new height
// on their own — the numeral/node alignment, which is what makes the date
// column read as a calendar, is structural and not a literal repeated in three places.
#define AG_LINHA_H     177.0f
#define AG_LINHA_GAP    12.0f
// The card ends at the content's right margin, together with the month ruler
// and the header date. The previous fixed limit left an empty column much
// bigger than the left margin. 16 is the card's inset behind the poster.
#define AG_CARTAO_PAD    16.0f
// The FOURTH LINE (quote/synopsis) starts AG_EXTRA_SOBE above the base of the
// 177 — the three-line block is shorter than the poster and there is room left
// below it — and at most AG_CIT_MAX lines: the quote is a headline, and a
// headline that needs three lines is a paragraph.
#define AG_EXTRA_SOBE    20.0f
#define AG_CIT_MAX          2
// The pitch of the running-text lines (quote, synopsis) and the cap of the wrap
// cache (AG_SIN_MAX, also the size of agQuebra's buffer — whoever asks for more
// lines than that receives AG_SIN_MAX).
#define AG_SIN_LD       30.0f
#define AG_SIN_MAX         3
#define AG_FAIXA_H      72.0f   // cabecalho de mes / separador
#define AG_HOJE_H       68.0f   // brings HOJE closer to the header without squeezing the cards
// The poster is what makes the series recognizable before reading the name, and
// from 3 m it has to be sized for that. 102x153, 2:3 like every poster in the app.
//
// 102 IS THE FREE CEILING, not an eyeballed rounding. tex_obter_larg decides
// the decoding ceiling by capDeLargura: ceil32(width x scale x 1.25), with a
// FLOOR OF 128. On the TV (scale 1) any draw width up to 102 falls on the same
// floor of 128 — 102 x 1.25 = 127.5, which rounds to 128. The first real step
// is 103: 128.75 raises the ceiling to 160 and the art with it.
//
// MEASURED with tex_estatisticas in this screen's captures (the `[tex]` that
// tests/agenda_shot.c prints per photo), and the three numbers are from real
// runs, not from back-of-the-envelope math:
//
//   poster 96   capture -hoje: 5 hot textures, 277 KB
//   poster 102  capture -hoje: 5 hot textures, 277 KB   <- the same byte
//   poster 103  capture -hoje: 5 hot textures, 386 KB   <- +109 KB (+39%)
//
// That is: +6px of art per row cost ZERO, and the 7th pixel costs 109 KB. (On
// -semdata the same step goes from 192 to 300 KB.) One pixel of width cannot
// be seen from 3 m; 109 KB on a TV that already runs near the texture ceiling
// can be seen when the next row's art does not load.
#define AG_CARTAZ_W    102.0f
#define AG_CARTAZ_H    153.0f
// Poster corner in PIXELS, converted here. The radius of gfx_cor/gfx_rect is a
// fraction of the rectangle's HEIGHT, not of the shorter side: the fragment
// normalizes with `p = (uv-0.5) * vec2(asp,1.0)`, so the vertical half-extent
// is always 0.5 and `raio * h` is the radius in pixels (see FS_SDF in gfx.c and
// section 5 of DESIGN.md).
//
// WHAT WAS HERE WAS WRONG, and the comment said the opposite of the code: it
// divided by AG_CARTAZ_W "because the radius is a fraction of the shorter
// side". On the 96x144 that asked for 10/96 = 0.104 of the HEIGHT, i.e. a 15 px
// corner — 50% more than the 10 px the comment claimed to have checked in the
// capture. Dividing by the height, the number becomes what is written. 12 and
// not 10 because the poster grew: the earlier corner/height proportion
// (10/144) kept at 153 gives 10.6, and 12 is the corner of the rest of the
// app's posters at this size.
#define AG_CARTAZ_RAIO (12.0f / AG_CARTAZ_H)
// THE BELL'S DISC is its column, fixed on every row so the text ends at the
// same x on all of them — the calendar discipline of this screen. 120 fits the
// 60 disc with room to spare and the caption on two lines (see desenhaConteudo).
#define AG_SINO         60.0f
#define AG_SINO_COL    120.0f

void agendaui_cor_lembrete(int ligado, int sobreClaro,
                           float *r, float *g, float *b) {
  // The clock stopped being a colored disc: the difference between the states now
  // lies in the ring's diameter/thickness and in the caption, so the drawing can
  // be white and quiet like the reference. On focus, the ink still respects the
  // global rule for the rare white highlight theme.
  if (sobreClaro) {
    *r = *g = *b = ajustes_acento_tinta(NULL, NULL, NULL);
    return;
  }
  if (ligado) { *r = *g = *b = 1.0f; return; }
  *r = *g = *b = 170.0f / 255.0f;
}

void agendaui_despertador(GfxRect r, int ligado, float cr, float cg, float cb,
                          float a, Uint32 agora, Uint32 desde) {
  float s = r.w < r.h ? r.w : r.h;
  (void)ligado; (void)agora; (void)desde;
  if (s <= 0.0f || a <= 0.001f) return;
  // The hand-made clock looked like a font symbol. The Lucide bell lives in a
  // rasterized asset, like the app's other glyphs; with no outer frame it
  // breathes and does not look like a button inside another button. The glyph
  // grows to take up the presence that used to come from the circle, without introducing a fill.
  { GfxRect glifo = { r.x + s * 0.04f, r.y, s * 0.92f, s * 0.92f };
    gfx_icone(glifo, "sino", cr, cg, cb, a); }
}

// THE WORD WRAP, in one place, for whoever MEASURES and whoever DRAWS. It fills
// up to `max - 1` whole lines and returns how many came out; what is left stays
// in *resto and goes through txt_linha_corta, which knows how to close with "…".
//
// THE COLOR ENTERS THE MEASUREMENT on purpose. The width does not depend on it,
// but txt_linha's cache is indexed by (style, text, color): measuring in a
// color that will not be drawn rasterizes a second copy of every line prefix.
// Whoever measures passes the SAME color as whoever draws.
// THE WRAP IS REMEMBERED. agQuebra measures word by word with txt_linha, and
// the focused row calls it twice per frame (measure and draw) for the synopsis
// or the quote — on the C9 this was ~11 ms of CPU per frame in
// agendaui_desenhar (des=11.5 with gfx=0.0 in nuvio-fps.txt of 09/21/2026),
// and the idle screen sat at 30 fps. Eight entries are enough: the focus is on
// one row, and the text/width/style only change when it moves.
#define AGQ_CACHE 8
typedef struct {
  unsigned hash; float larg; int estilo, max, r, g, b, n;
  char linhas[AG_SIN_MAX][512];
  size_t restoOff;   // offset of `resto` inside `s`
  int vivo;
} AgQuebra;
static AgQuebra agqCache[AGQ_CACHE];
static int agqProx;
static unsigned agqHash(const char *s) {
  unsigned h = 2166136261u;
  while (*s) { h ^= (unsigned char)*s++; h *= 16777619u; }
  return h;
}
static int agQuebraCru(TxtEstilo estilo, const char *s, float larg, int max,
                       char linhas[][512], const char **resto, int r, int g, int b);
static int agQuebra(TxtEstilo estilo, const char *s, float larg, int max,
                    char linhas[][512], const char **resto,
                    int r, int g, int b) {
  unsigned h; int i, n;
  *resto = "";
  if (!s || !s[0] || larg <= 0.0f || max <= 0) return 0;
  // The list may be measured before txt_iniciar. A measurement of zero width
  // would make the whole phrase fit and it would be stored in the cache after the font opens.
  if (!txt_linha(estilo, "Hg", r, g, b, 255).w) return 0;
  if (max > AG_SIN_MAX) max = AG_SIN_MAX;
  h = agqHash(s);
  for (i = 0; i < AGQ_CACHE; i++) {
    AgQuebra *c = &agqCache[i];
    if (c->vivo && c->hash == h && c->larg == larg && c->estilo == (int)estilo &&
        c->max == max && c->r == r && c->g == g && c->b == b) {
      int k;
      for (k = 0; k < c->n; k++) memcpy(linhas[k], c->linhas[k], strlen(c->linhas[k]) + 1);
      *resto = s + c->restoOff;
      return c->n;
    }
  }
  n = agQuebraCru(estilo, s, larg, max, linhas, resto, r, g, b);
  // Even with the main font open, an initial rasterization may fail
  // temporarily. Do not memorize a line that only "fit" by measuring zero.
  for (i = 0; i < n; i++) {
    int w = txt_linha(estilo, linhas[i], r, g, b, 255).w;
    if (w <= 0 || (float)w > larg + 1.0f) {
      *resto = "";
      return 0;
    }
  }
  { AgQuebra *c = &agqCache[agqProx]; int k;
    agqProx = (agqProx + 1) % AGQ_CACHE;
    c->vivo = 1; c->hash = h; c->larg = larg; c->estilo = (int)estilo; c->max = max;
    c->r = r; c->g = g; c->b = b; c->n = n;
    for (k = 0; k < n; k++) memcpy(c->linhas[k], linhas[k], strlen(linhas[k]) + 1);
    // `resto` may be the literal "" (nothing left): store the end of `s`.
    c->restoOff = (**resto) ? (size_t)(*resto - s) : strlen(s); }
  return n;
}
static int agQuebraCru(TxtEstilo estilo, const char *s, float larg, int max,
                       char linhas[][512], const char **resto,
                       int r, int g, int b) {
  const char *p = s;
  int n = 0;
  *resto = "";
  if (!s || !s[0] || larg <= 0.0f || max <= 0) return 0;
  while (*p && n < max - 1) {
    char *l = linhas[n];
    l[0] = 0;
    while (*p) {
      const char *ini = p;
      char tent[512];
      size_t nl = strlen(l), np;
      while (*p && *p != ' ' && *p != '\n') p++;
      np = (size_t)(p - ini);
      if (nl + np + 2 >= sizeof tent) { p = ini; break; }
      memcpy(tent, l, nl);
      if (nl) tent[nl++] = ' ';
      memcpy(tent + nl, ini, np);
      tent[nl + np] = 0;
      // THE MEASUREMENT IS THE SAME ONE THAT WILL DRAW. Estimating by average glyph
      // width is wrong on proper names and capitals, and the error shows up as a
      // line overflowing the column — which is the defect this cut exists to avoid.
      if ((float)txt_linha(estilo, tent, r, g, b, 255).w > larg && l[0]) {
        p = ini;
        break;
      }
      memcpy(l, tent, nl + np + 1);
      while (*p == ' ' || *p == '\n') p++;
    }
    if (!l[0]) break;
    n++;
    if (!*p) break;
  }
  *resto = p;
  return n;
}

int agendaui_sinopse_linhas(TxtEstilo estilo, const char *s, float larg,
                            int maxLinhas, int r, int g, int b) {
  char linhas[AG_SIN_MAX][512];
  const char *resto;
  int n;
  if (maxLinhas > AG_SIN_MAX) maxLinhas = AG_SIN_MAX;
  n = agQuebra(estilo, s, larg, maxLinhas, linhas, &resto, r, g, b);
  return n + (resto[0] ? 1 : 0);
}

int agendaui_sinopse(TxtEstilo estilo, const char *s, float x, float y,
                     float larg, float leading, int maxLinhas,
                     int r, int g, int b, float alpha) {
  char linhas[AG_SIN_MAX][512];
  const char *resto;
  int n, i;
  if (maxLinhas > AG_SIN_MAX) maxLinhas = AG_SIN_MAX;
  n = agQuebra(estilo, s, larg, maxLinhas, linhas, &resto, r, g, b);
  for (i = 0; i < n; i++) {
    TxtLinha l = txt_linha_corta(estilo, linhas[i], r, g, b, 255, larg);
    txt_desenhar_alpha(l, x, y + leading * (float)i, alpha);
  }
  if (resto[0]) {
    TxtLinha l = txt_linha_corta(estilo, resto, r, g, b, 255, larg);
    txt_desenhar_alpha(l, x, y + leading * (float)n, alpha);
    n++;
  }
  return n;
}

// The frame's clock and the instant of the last reminder toggle, stored for the
// alarm clock. They live here instead of traveling by parameter because
// desenhaLinha already receives five, and the clock belongs to the FRAME, not to the row.
static Uint32 relogio, trocaEm;

static int   foco;
static int   versaoVista;   // agenda_versao() da ultima montagem; ver agendaui_atualizar
static float animFoco[AG_MAX];
static float scrollY;
// Speed of the scroll's 2nd-order spring (anim_mola2): soft start and
// exponential tail, the SAME curve that the home measures. The 1st-order one
// that was here started at full speed and the first frame already jumped 12%.
static float velY;
static int   sair;
// CONTEXT MENU (hold OK on a row): open the title, see the latest news,
// turn the reminder on/off. A short tap is still the reminder, which is the
// screen's action. `ctxAberto` 1 = menu, 2 = news panel.
static int    ctxAberto, ctxFoco, ctxItem, notFoco;
static float  ctxA;
static Uint32 okDesde;
static char   pediuAbrir[40];
static char   pediuTipo[8];   // "movie"/"tv" for a "tmdb:<n>" in pediuAbrir

// --- TWO TABS: UP NEXT | WATCH HISTORY ------------------------------------------
//
// Roro, 12/12/2026, after 1.6.26 put the history ABOVE today: "inside the
// schedule there should be two tabs where you can choose between up next or
// watch history ... both downward scrolling: in up next you go in future
// order, in watch history you go in past order". The month and year stay
// pinned at the top of the list while it scrolls, and in the history the DAY
// stays pinned too (several episodes are often watched the same day — "kind of
// like how Trakt does it").
//
// `aba` 0 = Up next (the timeline as it always was), 1 = Watch history
// (historico.c, Trakt /sync/history, newest first). `naAbas` = the focus is on
// the two pills above the list: Left/Right switch, Down enters the list, Up
// goes to the menu. Each tab keeps its own focus and scroll.
static int      aba, naAbas;
static float    animAba[2];
static HistItem hist[HIST_MAX];
static char     histPoster[HIST_MAX][512];
static int      nH, histVersaoVista = -1, focoH;
static float    animH[HIST_MAX + 1];
static float    scrollH, velH;
// Pill rectangles of the tabs, measured in the drawing (x, width).
static float    abaX[2], abaW[2];

// Where the list starts to scroll, and where it ends. The header takes the top
// and does not scroll along: on a TV, losing the screen title when going down
// one row makes the person forget where they are.
static float topoLista = AG_TOPO + 214.0f;
static float listaTopo(void) { return topoLista; }
static float listaBase(void) { return NV_TELA_H - NV_MARGEM_Y; }

// The row of the "sem data prevista" (no date expected) separator: the FIRST
// row in the list that has no future date. -1 when all have one (or when the list is empty).
static int indiceSeparador(void) {
  int i;
  for (i = 0; i < agenda_n(); i++) {
    const AgItem *it = agenda_lista(i);
    if (!it) continue;
    if (!it->dataProx[0] || agenda_dias(it->dataProx) < 0) return i;
  }
  return -1;
}

static int temData(const AgItem *it) {
  return it && it->dataProx[0] && agenda_dias(it->dataProx) >= 0;
}

static float alturaExtra(const AgItem *it);

// THE ROW HAS ONE HEIGHT, focused or not.
//
// It was `AG_LINHA_H + animFoco[i] * 86` — the focused row opened at the bottom
// for the synopsis. The function still exists, with the same name, because it
// is what yDe/alturaDoc/the scroll call: if the height goes back to depending
// on the state, this is where it goes back, and not spread across three
// computations that may disagree.
//
// WHAT CHANGED WITH THAT, besides the size: the scroll stopped having a moving
// target. The `alvoY` of agendaui_atualizar was recomputed every frame because
// the focused row's height was running together with the spring, and the result
// from 3 m was the whole list sliding on every D-pad step. Now the document has
// a fixed height and only the focus moves.
//
// IT GREW AGAIN, and on purpose (Sep/2026): the quote of the latest news moved
// to a FOURTH LINE below the three (the right column that housed it collided
// with the bell — owner's photo), and the focused row opens what alturaExtra
// measures for it to fit. The scroll's moving target that the note above
// describes still holds, but now it is a step of 34 to 68 px on a single row,
// not 86 on all of them; and the guard by animFoco spares the computation on
// the resting rows — without it yDe would make n*n calls per frame.
static float alturaLinha(int i) {
  if (i < 0 || i >= AG_MAX || animFoco[i] < 0.002f) return AG_LINHA_H;
  return AG_LINHA_H + animFoco[i] * alturaExtra(agenda_lista(i));
}

// The BANDS that open row `i`: the origin one ("HOJE"), the month one when the
// month changes, and the "sem data prevista" one. ONE function both measures and
// draws, so the scroll's math cannot disagree with the drawing — that is how
// the previous version's separator came out 24px out of place. alturaFaixas is
// the same call with `desenhar` = 0.
static float faixas(int i, float xChipDir, float xEixo, float xCont, float xDir,
                    float y, int desenhar);

static float alturaFaixas(int i) {
  return faixas(i, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0);
}

// y of the TOP OF ROW `i` (already after its bands) in DOCUMENT coordinates,
// before the scroll. O(n) per call and O(n2) per frame; with the cap of 120
// items that is 14 thousand float sums, which do not show up in any measurement.
static float yDe(int i) {
  float y = 0.0f;
  int j;
  for (j = 0; j < i; j++) y += alturaFaixas(j) + alturaLinha(j) + AG_LINHA_GAP;
  return y + alturaFaixas(i);
}

static float alturaDoc(void) {
  int n = agenda_n();
  if (n <= 0) return 0.0f;
  return yDe(n - 1) + alturaLinha(n - 1);
}

// --- HISTORY LAYOUT ---------------------------------------------------------------
// Newest first, top to bottom. A MONTH band opens the first row and every row
// whose month differs from the one above; a new DAY gets a little more air
// than a row of the same day, so the day groups read as groups.
#define AG_DIA_GAP 22.0f
static int histNovoMes(int k) {
  return k == 0 || agenda_mes(hist[k].data) != agenda_mes(hist[k - 1].data) ||
         agenda_ano(hist[k].data) != agenda_ano(hist[k - 1].data);
}
static int histNovoDia(int k) {
  return k == 0 || strcmp(hist[k].data, hist[k - 1].data) != 0;
}
static float histFaixas(int k) {
  return (histNovoMes(k) ? AG_FAIXA_H : 0.0f) +
         (k > 0 && histNovoDia(k) && !histNovoMes(k) ? AG_DIA_GAP : 0.0f);
}
// Top of row k (after its bands) in document coordinates. Computed once per
// list change (histLayout): with "Load more" the list reaches hundreds of rows
// and the drawing asks for every row's y each frame.
static float yHDoc[HIST_MAX + 1], faixaHDoc[HIST_MAX + 1];
static void histLayout(void) {
  float y = 0.0f;
  int k;
  for (k = 0; k < nH; k++) {
    faixaHDoc[k] = histFaixas(k);
    y += faixaHDoc[k];
    yHDoc[k] = y;
    y += AG_LINHA_H + AG_LINHA_GAP;
  }
  // The "Load more" row sits after the last one.
  faixaHDoc[nH] = 0.0f;
  yHDoc[nH] = y + 8.0f;
}
static float yH(int k) { return (k >= 0 && k <= nH) ? yHDoc[k] : 0.0f; }
#define AG_MAIS_H 96.0f
// Rows the history tab can focus: the watched rows plus "Load more" when
// Trakt may have older pages.
static int histTemMais(void) { return nH > 0 && historico_tem_mais(); }
static int histFocaveis(void) { return nH + (histTemMais() ? 1 : 0); }
static float alturaDocH(void) {
  if (nH <= 0) return 0.0f;
  return histTemMais() ? yH(nH) + AG_MAIS_H : yH(nH - 1) + AG_LINHA_H;
}

// Takes the history module's latest list. Posters: the catalog's when the title
// is there (the same art as the rest of the app), else metahub by IMDb id.
static void histSincronizar(void) {
  int v = historico_versao(), k, i;
  if (v == histVersaoVista) return;
  histVersaoVista = v;
  nH = historico_copiar(hist, HIST_MAX);
  for (k = 0; k < nH; k++) {
    histPoster[k][0] = 0;
    i = cat_indice_por_imdb(hist[k].imdb);
    const AgItem *r = agenda_registro(hist[k].imdb);
    if (i >= 0 && cat_item(i) && cat_item(i)->poster[0])
      snprintf(histPoster[k], sizeof histPoster[k], "%s", cat_item(i)->poster);
    else if (r && r->poster[0])   // a followed show: the Schedule's own poster
      snprintf(histPoster[k], sizeof histPoster[k], "%s", r->poster);
    else if (!strncmp(hist[k].imdb, "tt", 2))
      snprintf(histPoster[k], sizeof histPoster[k],
               "https://images.metahub.space/poster/medium/%s/img", hist[k].imdb);
  }
  histLayout();
  if (focoH >= histFocaveis()) focoH = histFocaveis() > 0 ? histFocaveis() - 1 : 0;
}

int agendaui_iniciar(void) {
  int i;
  sair = 0;
  foco = 0;
  scrollY = 0.0f; velY = 0.0f;
  ctxAberto = 0; ctxFoco = 0; ctxA = 0.0f; okDesde = 0; notFoco = 0;
  for (i = 0; i < AG_MAX; i++) animFoco[i] = 0.0f;
  for (i = 0; i <= HIST_MAX; i++) animH[i] = 0.0f;
  focoH = 0; scrollH = 0.0f; velH = 0.0f;
  naAbas = 0;
  historico_pedir();
  histVersaoVista = -1;
  histSincronizar();
  agenda_iniciar();
  agenda_montar();
  versaoVista = agenda_versao();
  // One network pass per screen opening, and only for the followed series with a
  // missing or old record. See the long note in agenda.c: this is the only
  // request of the feature that does not come for free.
  agenda_atualizar_seguidas();
  // The headlines of each title, on their own thread and with a 6 h cache: it is
  // what the row's quote and the context menu's panel show.
  { int i, n = agenda_n();
    for (i = 0; i < n && i < 16; i++) {
      const AgItem *it = agenda_lista(i);
      if (it && it->imdb[0] && it->titulo[0]) noticias_pedir(it->imdb, it->titulo, it->rede, 1);
    } }
  return 1;
}

int agendaui_quer_sair(void) { int s = sair; sair = 0; return s; }

static void alternarLembrete(void) {
  const AgItem *it = agenda_lista(foco);
  if (it && it->imdb[0]) {
    agenda_alternar_lembrete(it->imdb);
    trocaEm = SDL_GetTicks();
    // Rebuilds so the reminder's state returns to the row in the same frame. The
    // order does not change (the key is the date), so the focus stays where it was.
    agenda_montar();
  }
}

#define CTX_N 3
static int ctxOpcoes(const AgItem *it) { return (it && agenda_pode_lembrar(it->imdb)) ? CTX_N : CTX_N - 1; }

void agendaui_evento(const SDL_Event *e) {
  SDL_Keycode k;
  int n = agenda_n();
  int volta = 0;
  k = e->key.keysym.sym;
  volta = (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE || k == SDLK_DELETE);
  // HOLDING OK opens the context menu; the short tap is decided on KEYUP, as on
  // the home (NV_HOLD_MS): only there is it known how long it lasted.
  if (e->type == SDL_KEYUP && (k == SDLK_RETURN || k == SDLK_KP_ENTER)) {
    Uint32 dur = okDesde ? SDL_GetTicks() - okDesde : 0;
    int era = okDesde != 0;
    okDesde = 0;
    if (!era || ctxAberto) return;
    if (naAbas) return;
    if (aba == 1) {
      // A WATCHED row: OK (short or held) opens the title — the show for an
      // episode. There is no reminder to set on the past. The last row is
      // "Load more" when Trakt has older pages.
      const HistItem *h = focoH < nH ? &hist[focoH] : NULL;
      if (!h && focoH == nH) { historico_mais(); return; }
      if (h) {
        snprintf(pediuAbrir, sizeof pediuAbrir, "%s", h->imdb);
        snprintf(pediuTipo, sizeof pediuTipo, "%s", h->filme ? "movie" : "tv");
      }
      return;
    }
    if (dur >= NV_HOLD_MS) {
      const AgItem *it = agenda_lista(foco);
      if (!it) return;
      ctxAberto = 1; ctxFoco = 0; ctxItem = foco;
      noticias_pedir(it->imdb, it->titulo, it->rede, 1);
    } else alternarLembrete();
    return;
  }
  if (e->type != SDL_KEYDOWN) return;
  if (ctxAberto == 2) {
    int nn = noticias_n(agenda_lista(ctxItem) ? agenda_lista(ctxItem)->imdb : "");
    if (volta) { ctxAberto = 1; return; }
    if (k == SDLK_DOWN && notFoco < nn - 1) notFoco++;
    else if (k == SDLK_UP && notFoco > 0) notFoco--;
    return;
  }
  if (ctxAberto == 1) {
    const AgItem *it = agenda_lista(ctxItem);
    int no = ctxOpcoes(it);
    if (volta) { ctxAberto = 0; return; }
    if (k == SDLK_DOWN && ctxFoco < no - 1) ctxFoco++;
    else if (k == SDLK_UP && ctxFoco > 0) ctxFoco--;
    else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      if (e->key.repeat) return;
      if (ctxFoco == 0 && it) { snprintf(pediuAbrir, sizeof pediuAbrir, "%s", it->imdb); pediuTipo[0] = 0; ctxAberto = 0; }
      else if (ctxFoco == 1) { ctxAberto = 2; notFoco = 0; }
      else { foco = ctxItem; alternarLembrete(); ctxAberto = 0; }
    }
    return;
  }
  if (volta) { sair = 1; return; }
  if (naAbas) {
    // THE TAB PILLS. Moving the focus switches the tab at once, as the Home's
    // top bar does: there is no "focused but not chosen" tab to explain.
    int cheia = aba == 0 ? n > 0 : nH > 0;
    if (k == SDLK_LEFT && aba > 0) aba--;
    else if (k == SDLK_RIGHT && aba < 1) { aba++; historico_pedir(); }
    else if (k == SDLK_UP) sair = 1;
    else if ((k == SDLK_DOWN || k == SDLK_RETURN || k == SDLK_KP_ENTER) && cheia) naAbas = 0;
    return;
  }
  if (aba == 1) {
    if (k == SDLK_UP && focoH == 0) naAbas = 1;
    else if (k == SDLK_UP) focoH--;
    else if (k == SDLK_DOWN && focoH < histFocaveis() - 1) focoH++;
    else if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && !e->key.repeat) okDesde = SDL_GetTicks();
    return;
  }
  if (k == SDLK_UP && foco == 0) { naAbas = 1; return; }
  if (k == SDLK_DOWN && foco < n - 1) foco++;
  else if (k == SDLK_UP && foco > 0) foco--;
  else if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && !e->key.repeat) okDesde = SDL_GetTicks();
  // Left at the edge stays on the Agenda; the menu is above.
}

const char *agendaui_pediu_abrir(void) {
  static char s[40];
  if (!pediuAbrir[0]) return NULL;
  snprintf(s, sizeof s, "%s", pediuAbrir);
  pediuAbrir[0] = 0;
  return s;
}
int agendaui_menu_aberto(void) { return ctxAberto != 0; }
const char *agendaui_pediu_tipo(void) { return pediuTipo[0] ? pediuTipo : "tv"; }

void agendaui_atualizar(float dt, Uint32 agora) {
  int i, n;
  float alvoY, topo, base, y, h;
  (void)agora;
  // THE THREAD FINISHED: rebuild, so what it brought shows up RIGHT AWAY. Until
  // now the result only came in on the next opening of the screen — the owner
  // opened the Agenda, the thread filled in name, poster and date in the cache,
  // and the screen stayed on "TV Show" and the gray rectangle until they left
  // and came back. The order may change (the series gained a date), so the focus
  // follows the TITLE, not the index.
  { int v = agenda_versao();
    if (v != versaoVista) {
      char id[24] = "";
      const AgItem *f = agenda_lista(foco);
      versaoVista = v;
      if (f) snprintf(id, sizeof id, "%s", f->imdb);
      agenda_montar();
      for (i = 0; id[0] && i < agenda_n(); i++)
        if (!strcmp(agenda_lista(i)->imdb, id)) { foco = i; break; }
    } }
  histSincronizar();
  n = agenda_n();
  // REDUCE ANIMATIONS: the target goes in directly, with no spring, both for
  // focus and for scroll. Same shape as ajustes.c — the final state is the same
  // and nothing on the screen depends on being halfway. It still holds now that
  // the row no longer grows: what the spring still moves is the SCROLL, and it
  // is what whoever turns on the setting asked not to slide.
  int reduz = ajustes_animacoes_reduzidas();
  ctxA = reduz ? (ctxAberto ? 1.0f : 0.0f) : anim_mola(ctxA, ctxAberto ? 1.0f : 0.0f, dt, 18.0f);
  if (foco >= n) foco = n > 0 ? n - 1 : 0;
  if (focoH >= histFocaveis()) focoH = histFocaveis() > 0 ? histFocaveis() - 1 : 0;
  // An empty tab has nothing to focus: the focus waits on the pills.
  if ((aba == 0 && n == 0) || (aba == 1 && nH == 0)) naAbas = 1;
  for (i = 0; i < 2; i++) {
    float a = (naAbas && aba == i) ? 1.0f : 0.0f;
    animAba[i] = reduz ? a : anim_mola(animAba[i], a, dt,
                                       a > animAba[i] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  }
  for (i = 0; i < histFocaveis(); i++) {
    float a = (!naAbas && aba == 1 && focoH == i) ? 1.0f : 0.0f;
    animH[i] = reduz ? a
                     : anim_mola(animH[i], a, dt,
                                 a > animH[i] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  }
  for (i = 0; i < n && i < AG_MAX; i++) {
    float a = (!naAbas && aba == 0 && i == foco) ? 1.0f : 0.0f;
    animFoco[i] = reduz ? a
                        : anim_mola(animFoco[i], a, dt,
                                    a > animFoco[i] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  }
  // MINIMUM SCROLL for the focused row to fit, and not "align to top": aligning
  // pushes the header out on the first descent. Same rule as the Library — see
  // note 2 at the top of biblioteca.c.
  //
  // Take the row's BANDS into account too: scrolling just enough for the row to
  // appear would leave the month header off screen, and the month is what gives
  // meaning to the numeral right below it.
  topo = listaTopo(); base = listaBase();
  // The pinned month strip covers the top of the list once it scrolls, so a
  // row coming in from above must land BELOW it — except at the very top,
  // where its own band is there and nothing is pinned.
  { float pin = AG_FAIXA_H - 16.0f;   // AG_PIN, defined further down
    // UP NEXT
    y = yDe(foco) - alturaFaixas(foco);
    h = alturaFaixas(foco) + alturaLinha(foco);
    alvoY = scrollY;
    if (y - alvoY < 0.0f) alvoY = y;
    if (alvoY > 0.0f && y + alturaFaixas(foco) - alvoY < pin) alvoY = y + alturaFaixas(foco) - pin;
    if (y + h - alvoY > base - topo) alvoY = y + h - (base - topo);
    { float maxY = alturaDoc() - (base - topo);
      if (maxY < 0.0f) maxY = 0.0f;
      if (alvoY > maxY) alvoY = maxY;
      if (alvoY < 0.0f) alvoY = 0.0f; }
    scrollY = anim_mola2_reduzida(&velY, scrollY, alvoY, dt, NV_MOLA2_SCROLL, reduz);
    // WATCH HISTORY
    alvoY = scrollH;
    if (nH > 0) {
      y = yH(focoH) - faixaHDoc[focoH];
      h = faixaHDoc[focoH] + (focoH < nH ? AG_LINHA_H : AG_MAIS_H);
      if (y - alvoY < 0.0f) alvoY = y;
      if (yH(focoH) - alvoY < pin) alvoY = yH(focoH) - pin;   // header always pinned
      if (y + h - alvoY > base - topo) alvoY = y + h - (base - topo);
      if (focoH == 0) alvoY = 0.0f;
    }
    { float maxY = alturaDocH() - (base - topo);
      if (maxY < 0.0f) maxY = 0.0f;
      if (alvoY > maxY) alvoY = maxY;
      if (alvoY < 0.0f) alvoY = 0.0f; }
    scrollH = anim_mola2_reduzida(&velH, scrollH, alvoY, dt, NV_MOLA2_SCROLL, reduz); }
}

// UPPERCASE that does not break accents. The month name comes in lowercase from
// agenda.c (the SAME as desc_data_extenso) and the calendar header wants
// capitals; toupper() byte by byte would turn the 0xC3 of "marco" (March) into garbage.
// The rule for the Latin-1 block is just one: 0xC3 0xAn/0xBn -> 0xC3 (0xAn - 0x20).
static void maiusc(char *dst, size_t tam, const char *s) {
  size_t i = 0, o = 0;
  if (!tam) return;
  dst[0] = 0;
  if (!s) return;
  while (s[i] && o + 3 < tam) {
    unsigned char c = (unsigned char)s[i];
    if (c == 0xC3 && (unsigned char)s[i + 1] >= 0xA0 &&
                     (unsigned char)s[i + 1] <= 0xBE) {
      dst[o++] = (char)0xC3;
      dst[o++] = (char)((unsigned char)s[i + 1] - 0x20);
      i += 2;
      continue;
    }
    dst[o++] = (c >= 'a' && c <= 'z') ? (char)(c - 32) : (char)c;
    i++;
  }
  dst[o] = 0;
}

// "setembro de 2026" in capitals, ready for the header.
static void rotuloMes(const char *iso, char *dst, size_t tam) {
  char nome[48];
  int m = agenda_mes(iso), a = agenda_ano(iso);
  dst[0] = 0;
  if (m < 1) return;
  // i18n here and not in the drawing: the string comes out composed with the year
  // and would never match a key in the table (see idioma.h). The month name is translated on its own.
  maiusc(nome, sizeof nome, i18n(agenda_mes_nome(m)));
  snprintf(dst, tam, "%s %d", nome, a);
}

// A 1px ruler crossing the content column. It is this screen's only horizontal
// line: what separates the series is space, not a stroke.
static void regua(float x0, float x1, float y, float lum, float a) {
  GfxRect r = { x0, y, x1 - x0, 1.0f };
  if (r.w <= 0.0f) return;
  gfx_cor(r, 0.0f, lum, lum, lum, a);
}

// `y` is the top of the BAND (before the row). Returns the height taken.
static float faixas(int i, float xChipDir, float xEixo, float xCont, float xDir,
                    float y, int desenhar) {
  const AgItem *it = agenda_lista(i), *ant = i > 0 ? agenda_lista(i - 1) : NULL;
  float usado = 0.0f;
  char rot[80];

  if (i == 0) {
    // THE ORIGIN OF THE AXIS. "Hoje" (Today) needs to be drawn even when no series
    // premieres today: without it the column's first numeral has nothing to be
    // read against, and "18" alone does not say whether a day or a year is missing.
    float ar, ag, ab, yl = y + AG_HOJE_H - 26.0f;
    ajustes_acento(&ar, &ag, &ab);
    if (desenhar) {
      const char *hj = i18n("HOJE");
      float xHoje = xChipDir - AG_CHIP_W;
      // SPACED. "HOJE" with 4 letters at size 21 is a blur from three meters; the
      // spacing is what makes four capitals read as a section label and not as
      // a cut-off word. The whole date column starts at this x.
      // THIS BAND'S MONTH IS THE FIRST ROW'S, and not today's.
      //
      // A defect that the owner photographed was born here: "SETEMBRO 2026" with
      // no row under it, and right after "OUTUBRO 2026" with the first series.
      // This band wrote TODAY's month, and the month-turn header just below
      // compared the first row against today — so, whenever the next premiere
      // fell in a following month, TWO headers came out and the top one had no
      // content at all. A section header with an empty section is a promise the
      // screen does not keep.
      //
      // Writing the FIRST row's month here, this band becomes its header, and the
      // turn comparison becomes only between neighboring rows (see the `muda`
      // block further on). With no date at all in the list, there is no month to
      // announce and the label disappears — the "HOJE" and the ruler suffice as the origin.
      rot[0] = 0;
      if (temData(it)) rotuloMes(it->dataProx, rot, sizeof rot);
      txt_tracking(TXT_COND_CAPTION2, hj, (int)(AG_HOJE_R * 255.0f + 0.5f),
                   (int)(AG_HOJE_G * 255.0f + 0.5f), (int)(AG_HOJE_B * 255.0f + 0.5f),
                   xHoje, yl - 26.0f, 1.0f, 2.4f);
      if (rot[0])
        txt_tracking(TXT_COND_CAPTION2, rot, 132, 134, 142, xCont, yl - 26.0f,
                     1.0f, 2.0f);
      regua(xEixo, xDir, yl, ar * 0.9f, 0.30f);
      { GfxRect no = { xEixo - AG_NO_HOJE * 0.5f, yl - AG_NO_HOJE * 0.5f,
                       AG_NO_HOJE, AG_NO_HOJE };
        gfx_cor(no, 0.5f, AG_HOJE_R, AG_HOJE_G, AG_HOJE_B, 1.0f); }
    }
    usado += AG_HOJE_H;
  }

  if (i == indiceSeparador()) {
    float yl = y + usado + AG_FAIXA_H - 22.0f;
    if (desenhar) {
      // Spaced caps, like the month headers: it is a section label, not a
      // sentence — and one voice for all the labels on the screen.
      maiusc(rot, sizeof rot, i18n("Sem data prevista"));
      txt_tracking(TXT_COND_CAPTION2, rot, 132, 134, 142, xCont, yl - 26.0f,
                   1.0f, 2.0f);
      // DASHED, like the axis from here down: time has just been interrupted, and a
      // continuous ruler would say that the count goes on.
      { float x = xEixo;
        while (x < xDir) {
          float w = AG_TRACO;
          if (x + w > xDir) w = xDir - x;
          regua(x, x + w, yl, 0.62f, 0.18f);
          x += AG_TRACO * 2.0f;
        } }
    }
    usado += AG_FAIXA_H;
  }

  // THE MONTH TURN IS BETWEEN NEIGHBORING ROWS, and only that. The `i == 0` that
  // existed here compared the first row against TODAY and duplicated the header
  // that the origin band already draws — it was half of the empty-month defect;
  // the other half was up above. The first row has no turn by definition: its
  // month is the screen's opening month.
  if (temData(it) && i > 0 && temData(ant)) {
    int muda = agenda_mes(it->dataProx) != agenda_mes(ant->dataProx) ||
               agenda_ano(it->dataProx) != agenda_ano(ant->dataProx);
    if (muda) {
      float yl = y + usado + AG_FAIXA_H - 22.0f;
      if (desenhar) {
        rotuloMes(it->dataProx, rot, sizeof rot);
        txt_tracking(TXT_COND_CAPTION2, rot, 132, 134, 142, xCont, yl - 26.0f,
                     1.0f, 2.0f);
        regua(xEixo, xDir, yl, 0.62f, 0.10f);
      }
      usado += AG_FAIXA_H;
    }
  }
  return usado;
}

// THE STATION: day of the week, day numeral, how long is left. All start at the
// same x as HOJE so the column follows the margin of the Agenda title.
//
// With no date, the numeral gives way to the STATUS. Never a dash, never "a definir" (TBD).
static void desenhaEstacao(const AgItem *it, float xEsq, float yCentro,
                           int hoje, float f) {
  char falta[64];
  int d = temData(it) ? agenda_dias(it->dataProx) : AG_SEM_DATA;
  float ar, ag, ab;
  ajustes_acento(&ar, &ag, &ab);

  if (d == AG_SEM_DATA) {
    const char *sit;
    TxtLinha t, t2 = {0};
    char primeira[64];
    switch (it->situacao) {
      case AG_ENCERRADA: sit = i18n("Encerrada"); break;
      case AG_CANCELADA: sit = i18n("Cancelada"); break;
      case AG_PRODUCAO:  sit = i18n("Em produção"); break;
      default:           sit = i18n("Sem data"); break;
    }
    if (it->filme && it->lanc == AG_LANC_EM_CARTAZ) sit = i18n("Nos cinemas");
    t = txt_linha(TXT_COND_CAPTION2, sit, 150, 152, 160, 255);
    if ((float)t.w > AG_TEXTO_DATA_W) {
      const char *div = strrchr(sit, ' ');
      if (div && (size_t)(div - sit) < sizeof primeira) {
        memcpy(primeira, sit, (size_t)(div - sit));
        primeira[div - sit] = 0;
        t = txt_linha_corta(TXT_COND_CAPTION2, primeira, 150, 152, 160, 255, AG_TEXTO_DATA_W);
        t2 = txt_linha_corta(TXT_COND_CAPTION2, div + 1, 150, 152, 160, 255, AG_TEXTO_DATA_W);
      } else {
        t = txt_linha_corta(TXT_COND_CAPTION2, sit, 150, 152, 160, 255, AG_TEXTO_DATA_W);
      }
    }
    { float y = yCentro - ((float)t.h + (t2.h ? (float)t2.h + 2.0f : 0.0f)) * 0.5f;
      txt_desenhar(t, xEsq, y);
      if (t2.h) txt_desenhar(t2, xEsq, y + (float)t.h + 2.0f); }
    return;
  }

  { // The whole stack is measured before drawing and centered on the axis node: the
    // three bodies change height with the font, and stacking by a fixed offset has
    // already put the subtitle on top of the title's "g" elsewhere in this file.
    char num[8];
    char semM[20], primeira[64];
    TxtLinha sem, dia, fal, fal2 = {0};
    // THE NUMERAL IS ALWAYS WHITE, including on today's date: owner's request. Red
    // already appears three times in the same column (the HOJE label, the axis
    // node and the "hoje" below) and tinting the size-48 body too made today's
    // station become a red block that drew more attention than the focused row.
    // The day is still marked — by the node and by the label, not by the number.
    int cN = f > 0.5f ? 246 : 232, cNg = cN, cNb = cN;
    (void)hoje;
    float alt, y;
    snprintf(num, sizeof num, "%d", agenda_dia(it->dataProx));
    agenda_falta(it->dataProx, falta, sizeof falta);
    // The day of the week in SPACED CAPS, the voice of the month labels. The height
    // comes from a probe ("Hg", with ascender and descender): measuring the real
    // string would make the baseline wobble between rows ("TER" has no
    // descender, the box of "SAB" differs), and the stack is centered by the sum
    // of the three heights — unstable height here is a numeral off the line.
    maiusc(semM, sizeof semM,
           i18n(agenda_semana_nome(agenda_semana(it->dataProx))));
    sem = txt_linha(TXT_COND_CAPTION2, "Hg", 118, 120, 128, 255);
    dia = txt_linha(TXT_COND_TITULO3, num, cN, cNg, cNb, 255);
    // "hoje" and "amanha" come out in the highlight color: they are the only two
    // answers that make someone change what they were going to watch tonight.
    { int cr = d == 0 ? (int)(AG_HOJE_R * 255.0f + 0.5f) :
                d == 1 ? (int)(ar * 255.0f + 0.5f) : 146;
      int cg = d == 0 ? (int)(AG_HOJE_G * 255.0f + 0.5f) :
                d == 1 ? (int)(ag * 255.0f + 0.5f) : 148;
      int cb = d == 0 ? (int)(AG_HOJE_B * 255.0f + 0.5f) :
                d == 1 ? (int)(ab * 255.0f + 0.5f) : 156;
      fal = txt_linha(TXT_COND_CAPTION2, falta, cr, cg, cb, 255);
      // Deadlines like "em 7 semanas" (in 7 weeks) stay on two lines, without losing the unit.
      if ((float)fal.w > AG_TEXTO_DATA_W) {
        const char *div = strrchr(falta, ' ');
        if (div && (size_t)(div - falta) < sizeof primeira) {
          memcpy(primeira, falta, (size_t)(div - falta));
          primeira[div - falta] = 0;
          fal = txt_linha_corta(TXT_COND_CAPTION2, primeira, cr, cg, cb, 255, AG_TEXTO_DATA_W);
          fal2 = txt_linha_corta(TXT_COND_CAPTION2, div + 1, cr, cg, cb, 255, AG_TEXTO_DATA_W);
        } else {
          fal = txt_linha_corta(TXT_COND_CAPTION2, falta, cr, cg, cb, 255, AG_TEXTO_DATA_W);
        }
      }
    }
    alt = (float)sem.h + 2.0f + (float)dia.h + 2.0f + (float)fal.h +
          (fal2.h ? (float)fal2.h + 2.0f : 0.0f);
    y = yCentro - alt * 0.5f;
    txt_tracking(TXT_COND_CAPTION2, semM, 118, 120, 128, xEsq, y, 1.0f, 1.8f);
    y += (float)sem.h + 2.0f;
    txt_desenhar(dia, xEsq, y); y += (float)dia.h + 2.0f;
    txt_desenhar(fal, xEsq, y);
    if (fal2.h) txt_desenhar(fal2, xEsq, y + (float)fal.h + 2.0f);
  }
}

// Second line of the content: the episode. Empty when there is nothing true to
// say — and then the line disappears.
static void linhaEpisodio(const AgItem *it, char *dst, size_t tam) {
  dst[0] = 0;
  // A MOVIE: which release the day is. Its theatrical day that passed is not
  // "the last episode".
  if (it->filme) {
    if (it->dataProx[0] && it->lanc == AG_LANC_CINEMA)
      snprintf(dst, tam, "%s", i18n("Filme · estreia nos cinemas"));
    else if (it->dataProx[0] && it->lanc == AG_LANC_DIGITAL)
      snprintf(dst, tam, "%s", i18n("Filme · chega ao streaming"));
    else if (it->lanc == AG_LANC_EM_CARTAZ)
      snprintf(dst, tam, "%s", i18n("Filme · nos cinemas, streaming sem data"));
    else
      snprintf(dst, tam, "%s", i18n("Filme"));
    return;
  }
  if (it->dataProx[0] && it->temporada > 0 && it->episodio > 0) {
    if (it->nomeEp[0])
      snprintf(dst, tam, i18n("T%dE%d · %s"), it->temporada, it->episodio, it->nomeEp);
    else
      snprintf(dst, tam, i18n("T%dE%d"), it->temporada, it->episodio);
    return;
  }
  if (it->dataUlt[0]) {
    char q[64];
    agenda_quando(it->dataUlt, q, sizeof q);
    if (q[0]) snprintf(dst, tam, i18n("Último episódio em %s"), q);
    return;
  }
  // NO DATE, NOT EVEN THE LAST'S, after all the sources (owner's request,
  // 09/22/2026: "notify in the agenda too so the user knows"). The empty line
  // left the card with only the name and looked like a loading defect; this
  // phrase says what is true — no source confirmed a day. While the thread is
  // still fetching the phrase is left out: there "no date" would just mean "has
  // not arrived yet". A known status (ended, canceled) is already written in the station.
  if (it->situacao == AG_DESCONHECIDA && !agenda_atualizando())
    snprintf(dst, tam, "%s", i18n("Sem data confirmada"));
}

// --- WHAT THE CATALOG ADDS TO THE ROW ---------------------------------------
//
// The /tv/<id> body (agenda.h) gives network, duration, seasons, episode name
// and synopsis. Three things the owner asked for ("more information") it does
// NOT give, but the local catalog already has for every followed series: the
// GENRE (CatItem.genero, "Programa de TV · Drama · Misterio"), the YEAR (the
// four digits of CatItem.meta, "2022 · 3 temporadas") and the RATING
// (CatItem.nota, 0..100, the same one that the home and the detail show with
// the IMDb mark). Zero network requests: cat_indice_por_imdb is an in-memory lookup.
static const CatItem *agendaCatalogoItem(const AgItem *it) {
  int i;
  if (!it || !it->imdb[0]) return NULL;
  i = cat_indice_por_imdb(it->imdb);
  return i >= 0 ? cat_item(i) : NULL;
}

// The YEAR is the first four consecutive digits of `meta`. "" when there is
// none — and then the badge disappears, never "----".
static void agendaCatalogoAno(const CatItem *ci, char *dst, size_t tam) {
  const char *p;
  dst[0] = 0;
  if (!ci) return;
  for (p = ci->meta; p[0] && p[1] && p[2] && p[3]; p++)
    if (p[0] >= '1' && p[0] <= '2' && p[1] >= '0' && p[1] <= '9' &&
        p[2] >= '0' && p[2] <= '9' && p[3] >= '0' && p[3] <= '9') {
      snprintf(dst, tam, "%.4s", p); return;
    }
}

// THE FIRST REAL GENRE. The first segment of `genero` is the type
// ("Programa de TV", "Filme") and does not count — see the note in catalogo.c:1259;
// the second is the main genre. Just one, because the row already says network,
// duration and seasons and from 3 m three genres become a sentence nobody reads.
static void agendaCatalogoGenero(const CatItem *ci, char *dst, size_t tam) {
  const char *p, *fim;
  size_t n = 0;
  dst[0] = 0;
  if (!ci || !ci->genero[0]) return;
  p = strstr(ci->genero, "\xc2\xb7");
  if (!p) return;
  p += 2;
  while (*p == ' ') p++;
  fim = strstr(p, "\xc2\xb7");
  if (!fim) fim = p + strlen(p);
  while (fim > p && fim[-1] == ' ') fim--;
  while (p < fim && n + 1 < tam) dst[n++] = *p++;
  dst[n] = 0;
}

// Third line: the MILESTONE first, then network · duration · seasons · genre.
// The milestone goes in front because it is the only thing on this line that
// changes from one episode to the next — "Final da temporada" is the reason
// someone sets the reminder. The genre closes the line: it is what changes least.
static void linhaApoio(const AgItem *it, char *dst, size_t tam) {
  char marco[64], apoio[240], genero[80];
  dst[0] = 0;
  agenda_marco(it, marco, sizeof marco);
  agenda_apoio(it, apoio, sizeof apoio);
  agendaCatalogoGenero(agendaCatalogoItem(it), genero, sizeof genero);
  // Without a catalog (series that came from progress or from a reminder), the
  // genre that the agenda thread brought from TMDB or Cinemeta. The catalog's
  // wins when it exists: it is what the rest of the app shows for the same title.
  if (!genero[0] && it->genero[0]) snprintf(genero, sizeof genero, "%s", it->genero);
  if (genero[0]) {
    size_t n = strlen(apoio);
    if (n) snprintf(apoio + n, sizeof apoio - n, " \xc2\xb7 %s", genero);
    else   snprintf(apoio, sizeof apoio, "%s", genero);
  }
  if (marco[0] && apoio[0]) snprintf(dst, tam, "%s \xc2\xb7 %s", marco, apoio);
  else if (marco[0])        snprintf(dst, tam, "%s", marco);
  else                      snprintf(dst, tam, "%s", apoio);
}

// THE FOURTH LINE, only on the focused row: the latest headline as a quote
// (owner, 09/21/2026: "below, in the form of a quote, the latest news and
// written hold to read more") or, with no headline, the synopsis of the next
// episode. `noticia` says which of the two came out — it is what decides
// whether the hold-OK hint appears.
static int linhaExtra(const AgItem *it, char *dst, size_t tam, int *noticia) {
  const Noticia *nt;
  *noticia = 0;
  dst[0] = 0;
  if (!it) return 0;
  nt = noticias_item(it->imdb, 0);
  if (nt && nt->titulo[0]) {
    snprintf(dst, tam, "\xe2\x80\x9c%s\xe2\x80\x9d", nt->titulo);
    *noticia = 1;
    return 1;
  }
  if (it->sinopse[0]) { snprintf(dst, tam, "%s", it->sinopse); return 1; }
  return 0;
}

// --- THE CARD'S MEASUREMENTS, in one place ---------------------------------
//
// The card goes from xCont - AG_CARTAO_PAD to xDir. Inside it, from left to
// right: poster, 26 of gap, the TEXT, 20 of slack and the BELL COLUMN
// (AG_SINO_COL, fixed). Whoever measures the height (alturaLinha, for the
// scroll) and whoever draws (desenhaConteudo) call the SAME computation —
// separate, they have already disagreed in this file and the symptom was text
// running under the icon.
typedef struct {
  float xCartao, wCartao;   // o retangulo pintado
  float xTexto, wTexto;     // the text column (title, episode, support, quote)
  float xSino;              // center of the bell column
} AgMedidas;

static AgMedidas medidas(float xCont, float xDir) {
  AgMedidas m;
  float fim = xDir;
  m.xCartao = xCont - AG_CARTAO_PAD;
  m.wCartao = fim - m.xCartao;
  m.xTexto  = xCont + AG_CARTAZ_W + 26.0f;
  m.wTexto  = fim - AG_CARTAO_PAD - AG_SINO_COL - 20.0f - m.xTexto;
  if (m.wTexto < 220.0f) m.wTexto = 220.0f;
  m.xSino   = fim - AG_CARTAO_PAD - AG_SINO_COL * 0.5f;
  return m;
}

// The computation of agendaui_desenhar, repeated here so alturaLinha needs no
// parameter: xCont and xDir come only from ajustes and layout.h.
static AgMedidas medidasDaTela(void) {
  float x = ajustes_conteudo_x();
  float xCont = x + AG_CHIP_W + AG_EIXO_GAP + AG_CONT_GAP;
  return medidas(xCont, NV_TELA_W - NV_MARGEM_X);
}

// HOW MUCH THE FOCUSED ROW GROWS to fit the fourth line: 0 without a quote or
// synopsis. Measured with the SAME width and color that the drawing uses, so
// agQuebra's entry is the same (a measurement in a different color would
// rasterize a second copy of every prefix — see agQuebra's note).
static float alturaExtra(const AgItem *it) {
  char extra[300];
  int noticia, n;
  AgMedidas m;
  int qc = ajustes_tinta_foco2();
  if (!linhaExtra(it, extra, sizeof extra, &noticia)) return 0.0f;
  m = medidasDaTela();
  n = agendaui_sinopse_linhas(TXT_COND_CAPTION, extra, m.wTexto, AG_CIT_MAX, qc, qc, qc);
  if (n < 1) n = 1;
  // 12 of gap above, the lines at pitch AG_SIN_LD, 8 up to the hint (only with
  // news), 16 of breathing room up to the card's edge — minus the 20 that the
  // fourth line already gains by starting above the base of the 177 (see desenhaConteudo).
  return 12.0f + AG_SIN_LD * (float)(n - 1) + 26.0f
       + (noticia ? 8.0f + 26.0f : 0.0f) + 16.0f - AG_EXTRA_SOBE;
}

// --- THE BELL -----------------------------------------------------------------
//
// THE SAME DRAWING as the detail's reminder button (desenhaLembrete in
// detail.c, 09/21/2026), at the row's size: a DISC with the bell glyph on top,
// and the state goes by the disc's color — not by waves, shaking or ears.
//
//   OFF, unfocused            no disc; only the bell outline in gray 170,
//                             the gray floor on dark (owner's rule)
//   ON, unfocused             FILLED disc in the highlight color, bell in the
//                             ink that contrasts with it (ajustes_acento_tinta)
//                             — the same "armed" as the detail
//   OFF, focused              on the highlight pill: the bell in the secondary
//                             ink, no disc
//   ON, focused               the INVERTED disc: highlight ink as background and
//                             the bell in the highlight color. A highlight
//                             disc on the highlight pill would vanish; inverted
//                             it is still "the disc", which is the signal.
// Four states, and in none of them is the signal just color: on has a DISC, off
// does not. It is what survives "reduce animations" and whoever cannot tell green from gray.
//
// The glyph takes 0.54 of the disc (32 px in 60): in the detail it is 0.333 of
// 96, but there the disc is a button among buttons; here it is the only thing
// in the column and from 3 m a 20 px bell inside 60 read as a dot.
static void desenhaSino(float cx, float cy, int ligado, int emFoco, float a) {
  float ar, ag, ab, tinta = ajustes_acento_tinta(&ar, &ag, &ab);
  float g = AG_SINO * 0.54f;
  GfxRect disco = { cx - AG_SINO * 0.5f, cy - AG_SINO * 0.5f, AG_SINO, AG_SINO };
  GfxRect ic = { cx - g * 0.5f, cy - g * 0.5f, g, g };
  float cr, cg, cb;
  if (ligado && emFoco) {
    gfx_cor(disco, 0.5f, tinta, tinta, tinta, a);
    cr = ar; cg = ag; cb = ab;
  } else if (ligado) {
    gfx_cor(disco, 0.5f, ar, ag, ab, a);
    cr = cg = cb = tinta;
  } else if (emFoco) {
    cr = cg = cb = (float)ajustes_tinta_foco2() / 255.0f;
  } else {
    cr = cg = cb = 170.0f / 255.0f;
  }
  agendaui_despertador(ic, ligado, cr, cg, cb, a, relogio, trocaEm);
}

// THE ROW'S CONTENT: the card, the poster, three lines of text (four when
// focused) and the bell column.
//
// THE CARD EXISTS IN BOTH STATES (owner, 09/21/2026, looking at the capture
// with the rows running to the edge: "reduce the width of each list item").
// Unfocused it is the 0.10/0.11/0.13 surface of the badges (badges.h), with the
// same corner as the focus pill; focused it is the PILL IN THE HIGHLIGHT COLOR
// with the diffuse light behind (GFX_SOMBRA at 0.35 — the same as the side menu
// and the detail's buttons). Text on the highlight goes in the ink from
// ajustes_tinta_foco.
//
// The light uses 0.6 of height slack and not the menu's 0.9 because the pill
// here is wide: the menu's blotch at this width would become half the screen.
//
// THE THREE LINES stay CENTERED on the base 177, focused or not — the fourth
// line (quote) comes in BELOW them, starting AG_EXTRA_SOBE above the base of
// the 177, and it alone makes the card grow. Centering the whole block on the
// new height would make title and poster jump 40 px up on every focus step,
// which is the movement that is seen most from 3 m.
static void desenhaConteudo(const AgItem *it, float xCont, float xDir,
                            float y, float h, float f) {
  AgMedidas m = medidas(xCont, xDir);
  char ep[220], apoio[300], extra[300], ano[8];
  const CatItem *ci = agendaCatalogoItem(it);
  int noticia = 0, temExtra;
  int emFoco = f > 0.5f;
  int c  = emFoco ? ajustes_tinta_foco()  : 246;
  int c2 = emFoco ? ajustes_tinta_foco2() : 190;
  int c3 = emFoco ? ajustes_tinta_foco2() : 170;
  float x = xCont, tx = m.xTexto, textW = m.wTexto;
  float yb, blocoH, apoioW, selosW = 0.0f, imdbW = 0.0f, l3h;
  TxtLinha t, l2, l3;
  GfxRect card = { m.xCartao, y, m.wCartao, h };

  // THE SURFACE. The corner is that of the badges and the menu (20 px over the
  // base height) and stays in pixels: with the row growing, `20 / h` keeps the radius.
  gfx_cor(card, 20.0f / h, 0.10f, 0.11f, 0.13f, 1.0f);
  if (f > 0.01f) {
    float ar, ag, ab;
    GfxRect luz = { card.x - card.h * 0.6f, card.y - card.h * 0.6f,
                    card.w + card.h * 1.2f, card.h * 2.2f };
    ajustes_acento(&ar, &ag, &ab);
    gfx_rect(luz, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.35f * f);
    gfx_cor(card, 20.0f / h, ar, ag, ab, f);
  }

  { GfxRect cz = { x, y + (AG_LINHA_H - AG_CARTAZ_H) * 0.5f,
                   AG_CARTAZ_W, AG_CARTAZ_H };
    GLuint tex = it->poster[0] ? tex_obter_larg(it->poster, AG_CARTAZ_W) : 0;
    if (tex) {
      gfx_tex_aspect_atual = AG_CARTAZ_W / AG_CARTAZ_H;
      gfx_rect(cz, tex, GFX_CARD, 0, 0, 0, AG_CARTAZ_RAIO, 0, 0, 0, 1.0f);
      gfx_tex_aspect_atual = 0.0f;
    } else {
      // Without a poster, a neutral rectangle — and not the title's initial: the row
      // already has the name written beside it, and the letter would be noise.
      gfx_cor(cz, AG_CARTAZ_RAIO, 0.18f, 0.19f, 0.21f, 1.0f);
    } }

  linhaEpisodio(it, ep, sizeof ep);
  linhaApoio(it, apoio, sizeof apoio);
  agendaCatalogoAno(ci, ano, sizeof ano);
  // THE YEAR closes the support text as one more segment, and not as a badge: the
  // neutral badge has the SAME 0.10/0.11/0.13 background as the card and
  // vanished on the unfocused row (capture of 09/22) — a badge that only exists
  // on focus reads as a defect. THE IMDb MARK with the rating comes AFTER the
  // text, and the text is cut so it always fits — a cut-off mark does not exist.
  if (ano[0]) {
    size_t n = strlen(apoio);
    if (n) snprintf(apoio + n, sizeof apoio - n, " \xc2\xb7 %s", ano);
    else   snprintf(apoio, sizeof apoio, "%s", ano);
  }
  if (ci && imdbep_nota_item(ci) > 0) imdbW = badge_imdb_largura(imdbep_nota_item(ci));
  selosW = imdbW > 0.0f ? imdbW + BADGE_GAP : 0.0f;
  apoioW = textW - selosW;
  if (apoioW < 180.0f) apoioW = 180.0f;
  t  = txt_linha_corta(TXT_COND_HEADLINE, it->titulo[0] ? it->titulo : i18n(it->filme ? "Filme" : "Série"),
                       c, c, c, 255, textW);
  l2 = ep[0] ? txt_linha_corta(TXT_COND_CAPTION, ep, c2, c2, c2, 255, textW)
             : (TxtLinha){ 0, 0, 0 };
  l3 = apoio[0] ? txt_linha_corta(TXT_COND_CAPTION2, apoio, c3, c3, c3, 255, apoioW)
                : (TxtLinha){ 0, 0, 0 };
  // The third line has the BADGE's height when there is a badge: the text centers on it.
  l3h = selosW > 0.0f ? BADGE_H : (float)l3.h;

  blocoH = (float)t.h + (l2.h ? 7.0f + (float)l2.h : 0.0f)
                      + (l3h > 0.0f ? 6.0f + l3h : 0.0f);
  yb = y + (AG_LINHA_H - blocoH) * 0.5f;
  txt_desenhar(t, tx, yb); yb += (float)t.h;
  if (l2.h) { yb += 7.0f; txt_desenhar(l2, tx, yb); yb += (float)l2.h; }
  if (l3h > 0.0f) {
    float sx = tx;
    yb += 6.0f;
    if (l3.h) { txt_desenhar(l3, tx, yb + (l3h - (float)l3.h) * 0.5f); sx += (float)l3.w + BADGE_GAP; }
    if (imdbW > 0.0f) badge_imdb(sx, yb, imdbep_nota_item(ci), emFoco, 1.0f);
    yb += l3h;
  }

  // --- THE FOURTH LINE, only on focus --------------------------------------
  temExtra = emFoco && linhaExtra(it, extra, sizeof extra, &noticia);
  if (temExtra) {
    int qc = ajustes_tinta_foco2();
    float yq = y + AG_LINHA_H - AG_EXTRA_SOBE + 12.0f;
    int n = agendaui_sinopse(TXT_COND_CAPTION, extra, tx, yq, textW, AG_SIN_LD,
                             AG_CIT_MAX, qc, qc, qc, f);
    if (noticia) {
      TxtLinha dica = txt_linha(TXT_COND_CAPTION2, i18n("Segure OK para ler mais"), qc, qc, qc, 255);
      txt_desenhar_alpha(dica, tx, yq + AG_SIN_LD * (float)(n - 1) + 26.0f + 8.0f, f);
    }
  }

  // --- THE BELL COLUMN --------------------------------------------------------
  //
  // OUT OF FOCUS it only appears ON: a dimmed bell on every row would be a field
  // of noise, and what matters from afar is which few rows are marked. ON THE
  // FOCUSED ROW it appears in both states with the caption
  // ("Lembrete ativo" / "Lembrar-me"): it is the row that OK will hit, and
  // there the off state stops being noise and becomes the button's target.
  //
  // THE CAPTION WRAPS TO TWO LINES inside the 120 column: "Lembrete ativo"
  // measures ~153 in TXT_COND_CAPTION2, and cutting at "Lembrete a…" would leave
  // the same word in both states. Icon and caption centered on the SAME axis,
  // the column's, and the whole pair centered on the base 177.
  { int pode = agenda_pode_lembrar(it->imdb);
    int mostra = it->lembrete || (emFoco && pode);
    if (mostra) {
      char lin[AG_SIN_MAX][512];
      const char *resto = "";
      int nl = 0, k, cl = ajustes_tinta_foco2();
      float alt = AG_SINO, yl;
      if (emFoco && pode)
        nl = agQuebra(TXT_COND_CAPTION2, it->lembrete ? i18n("Lembrete ativo") : i18n("Lembrar-me"),
                      AG_SINO_COL, 2, lin, &resto, cl, cl, cl) + (resto[0] ? 1 : 0);
      if (nl) alt += 8.0f + 24.0f * (float)nl;
      yl = y + (AG_LINHA_H - alt) * 0.5f;
      desenhaSino(m.xSino, yl + AG_SINO * 0.5f, it->lembrete, emFoco, 1.0f);
      yl += AG_SINO + 8.0f;
      for (k = 0; k < nl; k++) {
        TxtLinha l = (k < nl - 1 || !resto[0])
                   ? txt_linha(TXT_COND_CAPTION2, lin[k], cl, cl, cl, 255)
                   : txt_linha_corta(TXT_COND_CAPTION2, resto, cl, cl, cl, 255, AG_SINO_COL);
        txt_desenhar_alpha(l, m.xSino - (float)l.w * 0.5f, yl + 24.0f * (float)k, f);
      }
    } }
}

// AN EXACT RING IS TWO CONCENTRIC DISCS, and not GFX_ANEL.
//
// GFX_ANEL outlines the SAME rounded-rectangle SDF as the rest of the shader,
// and at a small diameter the 0.5 radius does not manage to close the curve:
// the 20px "sem data" node came out with a STRAIGHT top, bottom and sides and
// four rounded corners — a squircle, not a circle. It is photographed in the
// -semdata capture, enlarged. The comment that was here blamed the THICKNESS
// and thinned the ring; thinning does not fix the shape, it only makes the
// defect smaller. And the limit is higher than it seems — the same squircle
// has already appeared in a 124px ring on another screen of this repository.
// So the rule is: GFX_ANEL is not for circles, at any size.
//
// Two discs solve it exactly at any diameter, because gfx_cor with radius 0.5
// on a SQUARE is a real circle (the SDF becomes a capsule that closes on both
// axes). The outer one takes the ring's color, the inner one takes the PAGE
// BACKGROUND color — and that fixes for free a second defect of the same
// capture: the dashed axis crossed the interior of the ring and made the "sem
// data" look like an "O" cut in half.
//
// The inner disc may be opaque because the node NEVER falls on the light
// surface: the focused row's slab starts at xCont - 16 and the axis is 48px
// before it (AG_CONT_GAP). Behind the node there is always the screen background.
#define AG_FUNDO 0.051f   // #0D0D0D, the same as glClearColor and DESIGN.md

static void aneis(float xEixo, float y, float d, float esp,
                  float r, float g, float b, float a) {
  float di = d - esp * 2.0f;
  GfxRect fora   = { xEixo - d * 0.5f,  y - d * 0.5f,  d,  d  };
  GfxRect dentro = { xEixo - di * 0.5f, y - di * 0.5f, di, di };
  if (d <= 0.0f) return;
  gfx_cor(fora, 0.5f, r, g, b, a);
  if (di > 0.0f) gfx_cor(dentro, 0.5f, AG_FUNDO, AG_FUNDO, AG_FUNDO, 1.0f);
}

// The axis NODE. Filled disc for a confirmed date, HOLLOW RING for what has no
// date: the difference stays legible without color, which is the rule of this whole screen.
static void desenhaNo(float xEixo, float y, const AgItem *it, int hoje, float f) {
  float ar, ag, ab, d = AG_NO_D + f * 5.0f;
  float lum = 0.52f + f * 0.40f;
  GfxRect no;
  ajustes_acento(&ar, &ag, &ab);
  if (hoje) d = AG_NO_HOJE;
  no.w = no.h = d;
  no.x = xEixo - d * 0.5f;
  no.y = y - d * 0.5f;
  if (!temData(it)) {
    // 3px thick on a 17 to 25 node: thin enough to read as an outline and not as a
    // doughnut, thick enough to survive the downscale of a TV that is not at native 1080.
    aneis(xEixo, y, d + 4.0f, 3.0f, lum, lum, lum, 0.9f);
    return;
  }
  if (hoje) {
    // TODAY'S AURA: a wide, faded ring around the node. It is the only point on
    // the screen with two concentric elements, and so the eye lands on it before
    // reading any word — which is exactly the job of an anchor.
    //
    // DRAWN BEFORE THE NODE, unlike how it was: the aura's inner disc is opaque,
    // so it would erase the node if it came after.
    aneis(xEixo, y, d * 1.9f, 3.0f,
          AG_HOJE_R, AG_HOJE_G, AG_HOJE_B, 0.38f);
  }
  if (hoje) gfx_cor(no, 0.5f, AG_HOJE_R, AG_HOJE_G, AG_HOJE_B, 1.0f);
  else if (f > 0.5f) gfx_cor(no, 0.5f, ar, ag, ab, 1.0f);
  else                  gfx_cor(no, 0.5f, lum, lum, lum, 1.0f);
}

// THE AXIS. Solid up to the separator, dashed after it — and the dashes are
// not decoration: below that point there is no time, only status.
static void desenhaEixo(float xEixo, float y0, float y1, int tracejado) {
  // ONLY WHAT IS ON SCREEN. The axis runs from "today" to the end of the
  // document, and a 32-series document is thousands of pixels tall; dashed,
  // that was hundreds of rectangles per frame, almost all outside the clip —
  // the idle screen sat at 46 fps on the C9 (measured 21/09/2026) while home
  // does 60. The gfx_recorte clip already hides the excess; here we just avoid paying for it.
  if (y0 < -AG_TRACO * 2.0f) y0 = -AG_TRACO * 2.0f + fmodf(y0, AG_TRACO * 2.0f);
  if (y1 > NV_TELA_H + AG_TRACO * 2.0f) y1 = NV_TELA_H + AG_TRACO * 2.0f;
  if (y1 <= y0) return;
  if (!tracejado) {
    GfxRect r = { xEixo - AG_EIXO_W * 0.5f, y0, AG_EIXO_W, y1 - y0 };
    gfx_cor(r, 0.0f, 0.70f, 0.71f, 0.76f, 0.22f);
    return;
  }
  { float y = y0;
    while (y < y1) {
      float h = AG_TRACO;
      GfxRect r;
      if (y + h > y1) h = y1 - y;
      r.x = xEixo - AG_EIXO_W * 0.5f; r.y = y;
      r.w = AG_EIXO_W; r.h = h;
      gfx_cor(r, 0.0f, 0.70f, 0.71f, 0.76f, 0.22f);
      y += AG_TRACO * 2.0f;
    } }
}

// --- context menu and news ----------------------------------------------------
//
// Central card with three rows (open the title / latest news / reminder)
// and, behind it, a panel of Google News headlines (noticias.h): headline,
// outlet and day only — the TV cannot open links, so it is reading, not an index.
//
// IN THE LANGUAGE OF THE FLOATING PANELS (menu.c, 21/09/2026): nearly opaque
// surface 0.055/0.058/0.068 with a 28 corner, light in the accent colour
// entering from the top (gfx_luz_canto, clipped by the corner itself) and the
// focused row as an accent PILL with the diffuse smear behind it (GFX_SOMBRA 0,35).
// It used to be a flat 0.075 slab with a pill that had no light — the only
// panel in the app that still did not speak the menu's language.
#define AGC_W     760.0f
#define AGC_LINHA  84.0f
#define AGN_W    1180.0f
#define AGN_LINHA 108.0f
static void painelFlutuante(GfxRect r, float ar, float ag, float ab, float a) {
  gfx_cor(r, 28.0f / r.h, 0.055f, 0.058f, 0.068f, 0.96f * a);
  gfx_luz_canto(r, 28.0f / r.h, r.w * 0.5f, 0.0f, r.w * 0.9f, ar, ag, ab, 0.22f * a);
}
// The focus pill of the rows in both panels: light behind, accent-colour pill
// on top. The radius is 16 px over the row height, as it was.
static void pilulaFoco(GfxRect lr, float ar, float ag, float ab, float a) {
  GfxRect luz = { lr.x - lr.h * 0.9f, lr.y - lr.h * 0.9f, lr.w + lr.h * 1.8f, lr.h * 2.8f };
  gfx_rect(luz, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.35f * a);
  gfx_cor(lr, 16.0f / lr.h, ar, ag, ab, a);
}
static void desenhaContexto(float a) {
  const AgItem *it = agenda_lista(ctxItem);
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  float ar, ag, ab, tinta = ajustes_acento_tinta(&ar, &ag, &ab);
  int tf = ajustes_tinta_foco(), tf2 = ajustes_tinta_foco2();
  if (!it) return;
  gfx_cor(tela, 0.0f, 0.0f, 0.0f, 0.0f, 0.62f * a);
  if (ctxAberto == 2) {
    int n = noticias_n(it->imdb), i;
    int resp = noticias_respondeu(it->imdb);
    float h = 150.0f + (float)(n > 0 ? n : 1) * AGN_LINHA + 40.0f;
    float maxH = NV_TELA_H - 2.0f * NV_MARGEM_Y;
    GfxRect r;
    TxtLinha t;
    float y;
    if (h > maxH) h = maxH;
    r = (GfxRect){ (NV_TELA_W - AGN_W) * 0.5f, (NV_TELA_H - h) * 0.5f + (1.0f - a) * 24.0f, AGN_W, h };
    painelFlutuante(r, ar, ag, ab, a);
    t = txt_linha_corta(TXT_COND_TITULO2, it->titulo, 246, 247, 250, 255, AGN_W - 96.0f);
    txt_desenhar_alpha(t, r.x + 48.0f, r.y + 40.0f, a);
    t = txt_linha(TXT_COND_CAPTION, i18n("Últimas notícias · Google News"), 150, 153, 162, 255);
    txt_desenhar_alpha(t, r.x + 48.0f, r.y + 40.0f + 58.0f, a);
    y = r.y + 150.0f;
    if (!resp) {
      t = txt_linha(TXT_COND_BODY, i18n("Procurando…"), 170, 174, 184, 255);
      txt_desenhar_alpha(t, r.x + 48.0f, y + 30.0f, a);
    } else if (n == 0) {
      t = txt_linha(TXT_COND_BODY, i18n("Nada publicado recentemente sobre este título."), 170, 174, 184, 255);
      txt_desenhar_alpha(t, r.x + 48.0f, y + 30.0f, a);
    }
    gfx_recorte(r.x, y, r.w, r.y + r.h - 24.0f - y);
    { int vis = (int)((r.y + r.h - 24.0f - y) / AGN_LINHA);
      int ini = notFoco - vis + 1; if (ini < 0) ini = 0;
      for (i = ini; i < n; i++) {
        const Noticia *nt = noticias_item(it->imdb, i);
        float ly = y + (float)(i - ini) * AGN_LINHA;
        int f = (i == notFoco);
        GfxRect lr = { r.x + 32.0f, ly, r.w - 64.0f, AGN_LINHA - 10.0f };
        if (!nt) continue;
        if (ly > r.y + r.h) break;
        if (f) pilulaFoco(lr, ar, ag, ab, a);
        t = txt_linha_corta(TXT_COND_CALLOUT, nt->titulo, f ? tf : 238, f ? tf : 240, f ? tf : 244, 255, lr.w - 40.0f);
        txt_desenhar_alpha(t, lr.x + 20.0f, ly + 14.0f, a);
        { char sub[140];
          if (nt->data[0] && nt->fonte[0]) snprintf(sub, sizeof sub, "%s · %s", nt->data, nt->fonte);
          else snprintf(sub, sizeof sub, "%s%s", nt->data, nt->fonte);
          t = txt_linha_corta(TXT_COND_CAPTION, sub, f ? tf2 : 150, f ? tf2 : 153, f ? tf2 : 162, 255, lr.w - 40.0f);
          txt_desenhar_alpha(t, lr.x + 20.0f, ly + 14.0f + 40.0f, a); }
      } }
    gfx_sem_recorte();
    (void)tinta;
    return;
  }
  { int no = ctxOpcoes(it), i;
    const char *rot[CTX_N];
    float h = 118.0f + (float)no * AGC_LINHA + 24.0f;
    GfxRect r = { (NV_TELA_W - AGC_W) * 0.5f, (NV_TELA_H - h) * 0.5f + (1.0f - a) * 24.0f, AGC_W, h };
    TxtLinha t;
    rot[0] = i18n("Abrir o título");
    rot[1] = i18n("Últimas notícias");
    rot[2] = it->lembrete ? i18n("Desligar o lembrete") : i18n("Lembrar-me");
    painelFlutuante(r, ar, ag, ab, a);
    t = txt_linha_corta(TXT_COND_TITULO3, it->titulo, 246, 247, 250, 255, AGC_W - 96.0f);
    txt_desenhar_alpha(t, r.x + 48.0f, r.y + 36.0f, a);
    for (i = 0; i < no; i++) {
      int f = (i == ctxFoco);
      GfxRect lr = { r.x + 24.0f, r.y + 118.0f + (float)i * AGC_LINHA, r.w - 48.0f, AGC_LINHA - 10.0f };
      if (f) pilulaFoco(lr, ar, ag, ab, a);
      t = txt_linha(TXT_COND_CALLOUT, rot[i], f ? tf : 238, f ? tf : 240, f ? tf : 244, 255);
      txt_desenhar_alpha(t, lr.x + 28.0f, lr.y + (lr.h - t.h) * 0.5f, a);
    } }
}

// --- THE PAST ROWS -------------------------------------------------------------
//
// The same station / node / card as an upcoming row, so the two halves read as
// one timeline, with what the past does not need left out: no bell (there is
// nothing to remind), no news line, no growth on focus. OK opens the title.

// The station's third line on a watched day: the MONTH, short ("SEP"), and
// the year too when it is not this year ("SEP 2025"). Roro: "it's not entirely
// clear what month it was" — the day numeral alone did not say.
static void mesCurto(const char *iso, char *dst, size_t tam) {
  char m[48];
  int ano = agenda_ano(iso);
  dst[0] = 0;
  if (agenda_mes(iso) < 1) return;
  maiusc(m, sizeof m, i18n(agenda_mes_nome(agenda_mes(iso))));
  m[3] = 0;   // the first three letters are ASCII in both languages
  if (ano && ano != agenda_ano(agenda_hoje())) snprintf(dst, tam, "%s %d", m, ano);
  else snprintf(dst, tam, "%s", m);
}

static void desenhaEstacaoHist(const HistItem *h, float xEsq, float yCentro, float f) {
  char num[8], semM[20], ha[48];
  TxtLinha sem, dia, fal, fal2 = {0};
  int cN = f > 0.5f ? 246 : 200;
  float alt, y;
  if (!h->data[0]) return;
  snprintf(num, sizeof num, "%d", agenda_dia(h->data));
  maiusc(semM, sizeof semM, i18n(agenda_semana_nome(agenda_semana(h->data))));
  mesCurto(h->data, ha, sizeof ha);
  sem = txt_linha(TXT_COND_CAPTION2, "Hg", 118, 120, 128, 255);
  // The past's numeral is a step dimmer than the future's: the eye should land
  // on what is coming, the history is there when looked for.
  dia = txt_linha(TXT_COND_TITULO3, num, cN, cN, cN, 255);
  fal = txt_linha(TXT_COND_CAPTION2, ha, 146, 148, 156, 255);
  // "4 days ago" does not fit the 88 px column: two lines, split at the last
  // space, as the upcoming station does with "in 7 weeks".
  if ((float)fal.w > AG_TEXTO_DATA_W) {
    char primeira[48];
    const char *div = strrchr(ha, ' ');
    if (div && (size_t)(div - ha) < sizeof primeira) {
      memcpy(primeira, ha, (size_t)(div - ha));
      primeira[div - ha] = 0;
      fal  = txt_linha_corta(TXT_COND_CAPTION2, primeira, 146, 148, 156, 255, AG_TEXTO_DATA_W);
      fal2 = txt_linha_corta(TXT_COND_CAPTION2, div + 1, 146, 148, 156, 255, AG_TEXTO_DATA_W);
    } else {
      fal = txt_linha_corta(TXT_COND_CAPTION2, ha, 146, 148, 156, 255, AG_TEXTO_DATA_W);
    }
  }
  alt = (float)sem.h + 2.0f + (float)dia.h + 2.0f + (float)fal.h +
        (fal2.h ? (float)fal2.h + 2.0f : 0.0f);
  y = yCentro - alt * 0.5f;
  txt_tracking(TXT_COND_CAPTION2, semM, 118, 120, 128, xEsq, y, 1.0f, 1.8f);
  y += (float)sem.h + 2.0f;
  txt_desenhar(dia, xEsq, y); y += (float)dia.h + 2.0f;
  txt_desenhar(fal, xEsq, y);
  if (fal2.h) txt_desenhar(fal2, xEsq, y + (float)fal.h + 2.0f);
}

// A smaller, dimmer filled node: a day that happened.
static void desenhaNoHist(float xEixo, float y, float f, int primeiroDoDia) {
  float ar, ag, ab, d = (primeiroDoDia ? AG_NO_D : AG_NO_D - 5.0f) + f * 5.0f;
  float lum = (primeiroDoDia ? 0.52f : 0.40f) + f * 0.40f;
  GfxRect no = { xEixo - d * 0.5f, y - d * 0.5f, d, d };
  ajustes_acento(&ar, &ag, &ab);
  if (f > 0.5f) gfx_cor(no, 0.5f, ar, ag, ab, 1.0f);
  else          gfx_cor(no, 0.5f, lum, lum, lum, 1.0f);
}

static void desenhaConteudoHist(int k, float xCont, float xDir, float y, float f) {
  const HistItem *h = &hist[k];
  AgMedidas m = medidas(xCont, xDir);
  char ep[220], apoio[200], tmp[64];
  int emFoco = f > 0.5f;
  int c  = emFoco ? ajustes_tinta_foco()  : 236;
  int c2 = emFoco ? ajustes_tinta_foco2() : 180;
  int c3 = emFoco ? ajustes_tinta_foco2() : 160;
  // No bell column on the past: the text takes the card's whole width.
  float textW = m.xCartao + m.wCartao - AG_CARTAO_PAD - m.xTexto, yb, blocoH;
  TxtLinha t, l2, l3;
  GfxRect card = { m.xCartao, y, m.wCartao, AG_LINHA_H };

  gfx_cor(card, 20.0f / AG_LINHA_H, 0.10f, 0.11f, 0.13f, 1.0f);
  if (f > 0.01f) {
    float ar, ag, ab;
    GfxRect luz = { card.x - card.h * 0.6f, card.y - card.h * 0.6f,
                    card.w + card.h * 1.2f, card.h * 2.2f };
    ajustes_acento(&ar, &ag, &ab);
    gfx_rect(luz, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.35f * f);
    gfx_cor(card, 20.0f / AG_LINHA_H, ar, ag, ab, f);
  }
  { GfxRect cz = { xCont, y + (AG_LINHA_H - AG_CARTAZ_H) * 0.5f, AG_CARTAZ_W, AG_CARTAZ_H };
    GLuint tex = histPoster[k][0] ? tex_obter_larg(histPoster[k], AG_CARTAZ_W) : 0;
    if (tex) {
      gfx_tex_aspect_atual = AG_CARTAZ_W / AG_CARTAZ_H;
      gfx_rect(cz, tex, GFX_CARD, 0, 0, 0, AG_CARTAZ_RAIO, 0, 0, 0, 1.0f);
      gfx_tex_aspect_atual = 0.0f;
    } else {
      gfx_cor(cz, AG_CARTAZ_RAIO, 0.18f, 0.19f, 0.21f, 1.0f);
    } }

  // Line 2: the episode, or "Movie".
  if (h->filme) snprintf(ep, sizeof ep, "%s", i18n("Filme"));
  else if (h->nomeEp[0])
    snprintf(ep, sizeof ep, i18n("T%dE%d · %s"), h->temporada, h->episodio, h->nomeEp);
  else snprintf(ep, sizeof ep, i18n("T%dE%d"), h->temporada, h->episodio);
  // Line 3: watched at · runtime · year.
  apoio[0] = 0;
  if (h->hora[0]) snprintf(apoio, sizeof apoio, i18n("Assistido às %s"), h->hora);
  if (h->duracao > 0) {
    size_t n = strlen(apoio);
    snprintf(tmp, sizeof tmp, i18n("%d min"), h->duracao);
    snprintf(apoio + n, sizeof apoio - n, "%s%s", n ? " \xc2\xb7 " : "", tmp);
  }
  if (h->ano > 0) {
    size_t n = strlen(apoio);
    snprintf(apoio + n, sizeof apoio - n, "%s%d", n ? " \xc2\xb7 " : "", h->ano);
  }
  t  = txt_linha_corta(TXT_COND_HEADLINE, h->titulo, c, c, c, 255, textW);
  l2 = txt_linha_corta(TXT_COND_CAPTION, ep, c2, c2, c2, 255, textW);
  l3 = apoio[0] ? txt_linha_corta(TXT_COND_CAPTION2, apoio, c3, c3, c3, 255, textW)
                : (TxtLinha){ 0, 0, 0 };
  blocoH = (float)t.h + 7.0f + (float)l2.h + (l3.h ? 6.0f + (float)l3.h : 0.0f);
  yb = y + (AG_LINHA_H - blocoH) * 0.5f;
  txt_desenhar(t, m.xTexto, yb); yb += (float)t.h + 7.0f;
  txt_desenhar(l2, m.xTexto, yb); yb += (float)l2.h;
  if (l3.h) { yb += 6.0f; txt_desenhar(l3, m.xTexto, yb); }
}

// A TAB PILL: dark at rest, the accent dimmed when it is the chosen tab, the
// full accent with its glow when focused (the Library's pills, biblioteca.c).
// Returns the text ink.
static int desenhaAba(GfxRect r, float f, int escolhida) {
  float ar, ag, ab, raio = 0.5f;
  ajustes_acento(&ar, &ag, &ab);
  if (f > 0.01f) {
    GfxRect luz = { r.x - r.h * 0.9f, r.y - r.h * 0.9f, r.w + r.h * 1.8f, r.h * 2.8f };
    gfx_rect(luz, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.35f * f);
  }
  if (escolhida) {
    float k = 0.55f + 0.45f * f;
    gfx_cor(r, raio, ar * k, ag * k, ab * k, 1.0f);
    return ajustes_tinta_foco();
  }
  if (f > 0.01f) gfx_cor(r, raio, ar, ag, ab, f);
  gfx_cor(r, raio, 0.133f, 0.133f, 0.133f, 1.0f - f);
  return f > 0.5f ? ajustes_tinta_foco() : 200;
}

// THE PINNED MONTH, a header ABOVE the list, not a strip over it.
//
// 1.6.27 painted an opaque #0D0D0D strip across the screen for rows to slide
// under, and on Roro's TV (whose page background is not #0D0D0D: theme colour
// and the backdrop behind) it read as "a horizontal coloured bar across the
// whole screen" that does not fit. Now nothing is painted: the label and the
// ruler sit exactly where a month band puts them, and the LIST IS CLIPPED just
// under the ruler, so the rows disappear at that line instead of under a
// slab. At the top of the list the header and the first band coincide, so the
// hand-over does not move a pixel.
#define AG_PIN (AG_FAIXA_H - 16.0f)
static void desenhaMesFixo(const char *rot, float xEixo, float xCont,
                           float xDir, float topo) {
  txt_tracking(TXT_COND_CAPTION2, rot, 132, 134, 142, xCont,
               topo + AG_FAIXA_H - 22.0f - 26.0f, 1.0f, 2.0f);
  regua(xEixo, xDir, topo + AG_FAIXA_H - 22.0f, 0.62f, 0.10f);
}

// "LOAD MORE": a pill at the end of the history, the Library's button look.
static void desenhaMais(float xCont, float y, float f) {
  const char *rot = historico_buscando() ? i18n("Carregando…") : i18n("Carregar mais histórico");
  TxtLinha l = txt_linha(TXT_COND_CALLOUT, rot, 255, 255, 255, 255);
  GfxRect r = { xCont - AG_CARTAO_PAD, y + 12.0f, (float)l.w + 96.0f, AG_MAIS_H - 24.0f };
  int cor = desenhaAba(r, f, 0);
  TxtLinha lc = txt_linha(TXT_COND_CALLOUT, rot, cor, cor, cor, 255);
  txt_desenhar(lc, r.x + (r.w - (float)lc.w) * 0.5f, r.y + (r.h - (float)lc.h) * 0.5f);
}

// THE WATCH HISTORY TAB: header lines, then the list — newest first, grouped by
// day, the day's station pinned while its rows scroll, the month pinned above.
static void desenhaAbaHistorico(float x, float xDir, float yc, Uint32 agora) {
  float xChipDir = x + AG_CHIP_W, xEixo = xChipDir + AG_EIXO_GAP;
  float xCont = xEixo + AG_CONT_GAP, topo, base = listaBase();
  float pin = AG_PIN;
  int est = historico_estado(), k;
  char sub[200];
  (void)agora;
  if (nH > 0)
    snprintf(sub, sizeof sub, i18n("Do seu histórico do Trakt · %d itens"), nH);
  else if (est == HIST_SEM_CONTA)
    snprintf(sub, sizeof sub, "%s", i18n("Conecte o Trakt em Ajustes para ver o que você assistiu"));
  else if (est == HIST_CARREGANDO)
    snprintf(sub, sizeof sub, "%s", i18n("Carregando seu histórico do Trakt…"));
  else if (est == HIST_ERRO)
    snprintf(sub, sizeof sub, "%s", i18n("Não foi possível ler seu histórico do Trakt"));
  else
    snprintf(sub, sizeof sub, "%s", i18n("Nada no seu histórico do Trakt ainda"));
  { TxtLinha l = txt_linha_corta(TXT_COND_BODY, sub, 156, 156, 160, 255, xDir - x);
    txt_desenhar(l, x, yc);
    yc += (float)l.h + 12.0f; }
  { TxtLinha l = txt_linha(TXT_COND_CAPTION, i18n("Mais recentes primeiro · OK abre o título"),
                           120, 122, 130, 255);
    txt_desenhar(l, x, yc);
    yc += (float)l.h + 8.0f; }
  topoLista = yc + 8.0f;
  topo = listaTopo();
  if (nH == 0) return;

  { AgMedidas m = medidas(xCont, xDir); xDir = m.xCartao + m.wCartao; }
  // The list lives under the pinned month header (see desenhaMesFixo).
  gfx_recorte(0, topo + pin, NV_TELA_W, base - topo - pin);

  // The axis: from the first row's node to the last one's.
  { float y0 = topo + yH(0) + AG_LINHA_H * 0.5f - scrollH;
    float y1 = topo + yH(nH - 1) + AG_LINHA_H * 0.5f - scrollH;
    if (y1 > y0) desenhaEixo(xEixo, y0, y1, 0); }

  for (k = 0; k < nH; k++) {
    float y = topo + yH(k) - scrollH, hf = faixaHDoc[k];
    if (y - hf > base || y + AG_LINHA_H < topo) continue;
    if (histNovoMes(k)) {
      char rot[80];
      float yl = y - hf + AG_FAIXA_H - 22.0f;
      rotuloMes(hist[k].data, rot, sizeof rot);
      txt_tracking(TXT_COND_CAPTION2, rot, 132, 134, 142, xCont, yl - 26.0f, 1.0f, 2.0f);
      regua(xEixo, xDir, yl, 0.62f, 0.10f);
    }
    desenhaNoHist(xEixo, y + AG_LINHA_H * 0.5f, animH[k], histNovoDia(k));
    desenhaConteudoHist(k, xCont, xDir, y, animH[k]);
  }
  if (histTemMais()) {
    float y = topo + yH(nH) - scrollH;
    if (y < base && y + AG_MAIS_H > topo) desenhaMais(xCont, y, animH[nH]);
  }

  // THE DAY'S STATION, once per day group, PINNED: it rides at the top of the
  // list while the group's rows scroll under it and leaves with the group's
  // last row — so a day with five episodes still says which day it was.
  for (k = 0; k < nH; k++) {
    int b = k, g;
    float cTop, cBot, linha, c, f = 0.0f;
    if (!histNovoDia(k)) continue;
    while (b + 1 < nH && !histNovoDia(b + 1)) b++;
    cTop = topo + yH(k) + AG_LINHA_H * 0.5f - scrollH;
    cBot = topo + yH(b) + AG_LINHA_H * 0.5f - scrollH;
    linha = topo + pin + AG_LINHA_H * 0.5f;
    c = cTop < linha ? (cBot < linha ? cBot : linha) : cTop;
    if (c - AG_LINHA_H * 0.5f > base || c + AG_LINHA_H * 0.5f < topo) continue;
    for (g = k; g <= b; g++) if (animH[g] > f) f = animH[g];
    desenhaEstacaoHist(&hist[k], x, c, f);
  }

  gfx_sem_recorte();
  // THE PINNED MONTH: the month of the topmost row still below the header.
  { int topoK = nH - 1;
    char rot[80];
    for (k = 0; k < nH; k++)
      if (topo + yH(k) + AG_LINHA_H - scrollH > topo + pin) { topoK = k; break; }
    rotuloMes(hist[topoK].data, rot, sizeof rot);
    desenhaMesFixo(rot, xEixo, xCont, xDir, topo);
  }
}

void agendaui_desenhar(Uint32 agora) {
  float x = ajustes_conteudo_x();
  float xDir = NV_TELA_W - NV_MARGEM_X;
  float xChipDir = x + AG_CHIP_W;
  float xEixo = xChipDir + AG_EIXO_GAP;
  float xCont = xEixo + AG_CONT_GAP;
  int n = agenda_n(), i, sep = indiceSeparador();
  float topo, base = listaBase();
  float yc = AG_TOPO;
  relogio = agora;

  // HEADER STACKED BY MEASURED HEIGHT, not by hard-coded offsets: the
  // TXT_COND_TITULO1 is upper case and the "48 + 74" that used to be here put the subtitle
  // ON TOP OF the "g" in "Agenda". A fixed offset is only right for one font.
  { TxtLinha t = txt_linha(TXT_COND_TITULO1, i18n("Agenda"), 255, 255, 255, 255);
    txt_desenhar(t, x, yc);
    // THE TWO TABS, on the title's line: right after the word, centred on its
    // height. A row of their own would take 80 px from the list, which on this
    // screen is a whole card.
    { const char *rot[2] = { i18n("A seguir"), i18n("Histórico") };
      float px = x + (float)t.w + 40.0f, ph = 60.0f;
      int a;
      for (a = 0; a < 2; a++) {
        TxtLinha l = txt_linha(TXT_COND_CALLOUT, rot[a], 255, 255, 255, 255);
        GfxRect r = { px, yc + ((float)t.h - ph) * 0.5f + 4.0f, (float)l.w + 64.0f, ph };
        int cor = desenhaAba(r, animAba[a], aba == a);
        TxtLinha lc = txt_linha(TXT_COND_CALLOUT, rot[a], cor, cor, cor, 255);
        abaX[a] = r.x; abaW[a] = r.w;
        txt_desenhar(lc, r.x + (r.w - (float)lc.w) * 0.5f, r.y + (r.h - (float)lc.h) * 0.5f);
        px += r.w + 16.0f;
      } }
    // TODAY'S DATE in the top-right corner, with its baseline aligned to the
    // title's. That quadrant had always been empty, and the full-length date is the
    // one piece of calendar the season does not give: "in 6 days" does not say
    // which day of the week TODAY falls on. Spaced caps, the voice of the month
    // labels; composed of pieces that are already translated (txt_tracking does not
    // translate the whole string — see text.c), so no new i18n key.
    { const char *hj = agenda_hoje();
      int ds = agenda_semana(hj);
      if (ds >= 0) {
        char sem[24], ext[64], extM[64], rot[120];
        TxtLinha m;
        float w;
        maiusc(sem, sizeof sem, i18n(agenda_semana_nome(ds)));
        desc_data_extenso(hj, ext, sizeof ext);
        // `maiusc` clears the destination before writing; do not pass the same buffer
        // as source and destination, or the date vanishes and only "DIA ·" is left.
        maiusc(extM, sizeof extM, ext);
        snprintf(rot, sizeof rot, "%s \xc2\xb7 %s", sem, extM);
        // "Hg" only for the box height of CAPTION2 (see desenhaEstacao).
        m = txt_linha(TXT_COND_CAPTION2, "Hg", 118, 120, 128, 255);
        w = txt_tracking(TXT_COND_CAPTION2, rot, 118, 120, 128,
                         -1.0f, 0.0f, 1.0f, 2.0f);
        txt_tracking(TXT_COND_CAPTION2, rot, 118, 120, 128, xDir - w,
                     yc + (float)t.h - (float)m.h, 1.0f, 2.0f);
      } }
    yc += (float)t.h + 6.0f; }

  if (aba == 1) {
    desenhaAbaHistorico(x, xDir, yc, agora);
    return;
  }

  { char sub[200];
    int comData = 0;
    for (i = 0; i < n; i++)
      if (temData(agenda_lista(i))) comData++;
    // THE LINE THAT SAYS WHAT THIS SCREEN DOES NOT DO. A TV has no notifications:
    // neither webOS nor Tizen deliver anything to a closed app, and this app has no
    // background service. Promising an alert would be a lie, so the screen tells
    // the truth once, in the place where the person will set the first reminder.
    if (n == 0)
      snprintf(sub, sizeof sub, "%s",
               i18n("Salve uma série ou filme, ou comece a assistir, para aparecer aqui"));
    else if (comData == 1)
      snprintf(sub, sizeof sub, i18n("%d título com data confirmada · %d na agenda"), comData, n);
    else
      snprintf(sub, sizeof sub, i18n("%d títulos com data confirmada · %d na agenda"), comData, n);
    { TxtLinha l = txt_linha_corta(TXT_COND_BODY, sub, 156, 156, 160, 255, xDir - x);
      txt_desenhar(l, x, yc);
      yc += (float)l.h + 12.0f; } }

  { TxtLinha l = txt_linha(TXT_COND_CAPTION,
                           i18n("OK marca o lembrete. A TV não avisa sozinha: o aviso aparece quando você abrir o app no dia."),
                           120, 122, 130, 255);
    txt_desenhar(l, x, yc);
    yc += (float)l.h + 8.0f; }

  // THE SOURCE NOTICE, only when TMDB is off AND the list is missing data. Without
  // TMDB the feed falls back to Trakt and Cinemeta (agenda.c, "AS TRES FONTES"), which
  // have no network or season milestone and sometimes not even a date — and the owner asked
  // that the screen say so instead of the person thinking the Agenda broke.
  // Two sentences because there are two causes with different ways out: setting
  // switched off can be fixed in Ajustes (the path is the one from ajustes.c: section
  // "Integracoes", block and key "TMDB"); a build with no key at all cannot, and
  // sending the person to a setting that does not fix anything would be lying.
  // It fits between the legend and the list, both shifted below the top menu.
  { const char *chave = desc_chave_tmdb_reserva();   /* ver fioAgenda em agenda.c */
    int falta = 0;
    if (!chave || !chave[0]) {
      for (i = 0; i < n && !falta; i++) {
        const AgItem *it = agenda_lista(i);
        if (it && (!it->poster[0] || !it->titulo[0] ||
                   (!it->dataProx[0] && !it->dataUlt[0] && it->situacao == AG_DESCONHECIDA)))
          falta = 1;
      }
    }
    if (falta) {
      const char *res = desc_chave_tmdb_reserva();
      const char *msg = (res && res[0])
        ? i18n("TMDB desligado: datas e cartazes vêm do Cinemeta e podem faltar em algumas séries · Ajustes › Integrações › TMDB")
        : i18n("Sem chave do TMDB: datas e cartazes vêm do Cinemeta e podem faltar em algumas séries");
      // Muted amber and not the accent red: it is information, not an error, and
      // red is already the "HOJE" on the timeline right below.
      TxtLinha l = txt_linha_corta(TXT_COND_CAPTION, msg, 214, 178, 110, 255, xDir - x);
      txt_desenhar(l, x, yc);
      yc += (float)l.h;
    } }

  // The HOJE band follows the real end of the header, with or without the TMDB notice.
  // The previous fixed height left a visible gap, mostly without the notice.
  topoLista = yc + 8.0f;
  topo = listaTopo();

  // EMPTY STATE: the alarm clock OFF, big and dimmed, where the list
  // will go. A screen with only two grey sentences does not say whether it is
  // empty or broken; the icon says what the screen is about before the person reads.
  if (n == 0) {
    float lado = 220.0f;
    GfxRect ic = { x + (xDir - x - lado) * 0.5f,
                   topo + (base - topo - lado) * 0.5f - 40.0f, lado, lado };
    agendaui_despertador(ic, 0, 0.30f, 0.30f, 0.30f, 0.55f, agora, 0);
    return;
  }

  // The rules of the bands (HOJE, month, separator) end where the card ends.
  { AgMedidas m = medidas(xCont, xDir); xDir = m.xCartao + m.wCartao; }

  // Scrolled, the list goes under the pinned month header (desenhaMesFixo);
  // at the top the HOJE band is the header.
  { int fixo = scrollY > 0.5f;
    gfx_recorte(0, topo + (fixo ? AG_PIN : 0.0f), NV_TELA_W,
                base - topo - (fixo ? AG_PIN : 0.0f)); }

  // THE AXIS FIRST, behind everything. In two parts: solid from the origin to the
  // last dated node, dashed from there to the end. Drawing it per row would make the
  // axis show seams at the month bands.
  { float yIni = topo + yDe(0) - alturaFaixas(0) + AG_HOJE_H - 26.0f - scrollY;
    float yFim = topo + yDe(n - 1) + AG_LINHA_H * 0.5f - scrollY;
    float yCorte = yFim;
    if (sep >= 0) yCorte = topo + yDe(sep) - alturaFaixas(sep) - scrollY;
    if (yCorte < yIni) yCorte = yIni;
    if (yCorte > yFim) yCorte = yFim;
    desenhaEixo(xEixo, yIni, yCorte, 0);
    desenhaEixo(xEixo, yCorte, yFim, 1); }

  for (i = 0; i < n && i < AG_MAX; i++) {
    const AgItem *it = agenda_lista(i);
    float hFaixa = alturaFaixas(i);
    float y = topo + yDe(i) - scrollY;
    float h = alturaLinha(i);
    int hoje;
    if (!it) continue;
    if (y - hFaixa > base || y + h < topo) continue;
    faixas(i, xChipDir, xEixo, xCont, xDir, y - hFaixa, 1);
    hoje = temData(it) && agenda_dias(it->dataProx) == 0;
    // Numeral and node sit at the centre of the BASE 177, not of the live height: the
    // fourth line opens downward and the numeral must stay at the height of the
    // poster and the title, otherwise the station drops when focus arrives.
    desenhaEstacao(it, x, y + AG_LINHA_H * 0.5f, hoje, animFoco[i]);
    desenhaNo(xEixo, y + AG_LINHA_H * 0.5f, it, hoje, animFoco[i]);
    desenhaConteudo(it, xCont, xDir, y, h, animFoco[i]);
  }
  gfx_sem_recorte();
  // THE PINNED MONTH: the topmost visible row's month (or "No date expected"
  // past the separator), once the list has scrolled.
  if (scrollY > 0.5f) {
    char rot[80] = "";
    int topoI = n - 1;
    for (i = 0; i < n; i++)
      if (topo + yDe(i) + alturaLinha(i) - scrollY > topo + AG_PIN) { topoI = i; break; }
    { const AgItem *it = agenda_lista(topoI);
      if (temData(it)) rotuloMes(it->dataProx, rot, sizeof rot);
      else maiusc(rot, sizeof rot, i18n("Sem data prevista")); }
    desenhaMesFixo(rot, xEixo, xCont, xDir, topo);
  }
  if (ctxA > 0.01f) desenhaContexto(ctxA);
}
