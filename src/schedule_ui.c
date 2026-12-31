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
// translated (schedule_week_name, desc_data_long).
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
// at f > 0.5 and not a continuous blend: txt_line caches by color, and
// interpolating would generate a new texture per frame.
//
// The filled surface covers only the CONTENT column. Filling the whole row, the
// axis and the day numeral vanished inside it and the screen stopped being a
// calendar precisely on the row the owner is looking at.
//
// ---------------------------------------------------------------------------
// WHAT THE ROW SAYS, and where each piece comes from
//
// All text on this screen comes out of the /tv/<id> body that schedule.c ALREADY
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
//                    line on the same phrase — see drawContent)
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
#include "imdb_ep.h"
#include "schedule_ui.h"
#include "eyes.h"
#include "schedule.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "layout.h"
#include "settings.h"
#include "lang.h"
#include "news.h"
#include "catalog.h"
#include "badges.h"
#include "discovery.h"
#include "history.h"
#include "app.h"
#include "card_open.h"
#include "coming_up.h"
#include "live_color.h"
#include "pointer.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

// Reserves the height of the top menu, as on the other main screens.
#define AG_TOP        138.0f
// The station starts at the same column as HOJE; the axis comes right after it.
#define AG_CHIP_W      104.0f   // "tomorrow" is one word and does not break in two
#define AG_AXIS_GAP      8.0f
#define AG_TEXT_DATA_W AG_CHIP_W
// 2px and not 3: the axis holds the structure of the whole screen, and from 3 m
// a 2px stroke with low alpha reads as a staff line — 3px read as a drawn ruler.
#define AG_AXIS_W        2.0f
#define AG_CONT_GAP     48.0f
// Smaller nodes (they were 16/25): with the thin axis, the 16 disc covered the
// line; 13 is the diameter at which the filled disc can still be told apart
// from the hollow ring of "sem data" (no date) without enlarging, and today's
// goes down with it to keep the proportion.
#define AG_NO_D         13.0f
#define AG_NO_TODAY      21.0f
#define AG_DASH        10.0f   // dash and gap of the dashed axis
// Calendar red (#e53935), fixed so that HOJE stays HOJE even when the user
// switches the focus theme to white, blue or violet.
#define AG_TODAY_R        0.898f
#define AG_TODAY_G        0.224f
#define AG_TODAY_B        0.208f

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
// worth more than the 9px the poster charged: in the 758px between listTop
// and listBase 4.0 rows fit instead of 4.2, but none of them jumps place when
// the focus moves.
//
// THE NUMERAL AND THE NODE NEED NO ADJUSTMENT. Both are drawn at
// `y + AG_LINE_H * 0.5` (see schedule_ui_draw), so they follow the new height
// on their own — the numeral/node alignment, which is what makes the date
// column read as a calendar, is structural and not a literal repeated in three places.
#define AG_LINE_H     177.0f
#define AG_LINE_GAP    12.0f
// The card ends at the content's right margin, together with the month ruler
// and the header date. The previous fixed limit left an empty column much
// bigger than the left margin. 16 is the card's inset behind the poster.
#define AG_CARD_PAD    16.0f
// The FOURTH LINE (quote/synopsis) starts AG_EXTRA_UP above the base of the
// 177 — the three-line block is shorter than the poster and there is room left
// below it — and at most AG_CIT_MAX lines: the quote is a headline, and a
// headline that needs three lines is a paragraph.
#define AG_EXTRA_UP    20.0f
#define AG_CIT_MAX          2
// The pitch of the running-text lines (quote, synopsis) and the cap of the wrap
// cache (AG_SIN_MAX, also the size of agBreak's buffer — whoever asks for more
// lines than that receives AG_SIN_MAX).
#define AG_SIN_LD       30.0f
#define AG_SIN_MAX         3
#define AG_TRACK_H      72.0f   // cabecalho de mes / separador
#define AG_TODAY_H       68.0f   // brings HOJE closer to the header without squeezing the cards
// The poster is what makes the series recognizable before reading the name, and
// from 3 m it has to be sized for that. 102x153, 2:3 like every poster in the app.
//
// 102 IS THE FREE CEILING, not an eyeballed rounding. tex_get_larg decides
// the decoding ceiling by capOfWidth: ceil32(width x scale x 1.25), with a
// FLOOR OF 128. On the TV (scale 1) any draw width up to 102 falls on the same
// floor of 128 — 102 x 1.25 = 127.5, which rounds to 128. The first real step
// is 103: 128.75 raises the ceiling to 160 and the art with it.
//
// MEASURED with tex_stats in this screen's captures (the `[tex]` that
// tests/schedule_shot.c prints per photo), and the three numbers are from real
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
#define AG_POSTER_W    102.0f
#define AG_POSTER_H    153.0f
// Poster corner in PIXELS, converted here. The radius of gfx_color/gfx_rect is a
// fraction of the rectangle's HEIGHT, not of the shorter side: the fragment
// normalizes with `p = (uv-0.5) * vec2(asp,1.0)`, so the vertical half-extent
// is always 0.5 and `raio * h` is the radius in pixels (see FS_SDF in gfx.c and
// section 5 of DESIGN.md).
//
// WHAT WAS HERE WAS WRONG, and the comment said the opposite of the code: it
// divided by AG_POSTER_W "because the radius is a fraction of the shorter
// side". On the 96x144 that asked for 10/96 = 0.104 of the HEIGHT, i.e. a 15 px
// corner — 50% more than the 10 px the comment claimed to have checked in the
// capture. Dividing by the height, the number becomes what is written. 12 and
// not 10 because the poster grew: the earlier corner/height proportion
// (10/144) kept at 153 gives 10.6, and 12 is the corner of the rest of the
// app's posters at this size.
#define AG_POSTER_RADIUS (12.0f / AG_POSTER_H)
// THE BELL'S DISC is its column, fixed on every row so the text ends at the
// same x on all of them — the calendar discipline of this screen. 120 fits the
// 60 disc with room to spare and the caption on two lines (see drawContent).
#define AG_BELL         60.0f
#define AG_BELL_COL    120.0f

void schedule_ui_color_reminder(int on, int aboutLight,
                           float *r, float *g, float *b) {
  // The clock stopped being a colored disc: the difference between the states now
  // lies in the ring's diameter/thickness and in the caption, so the drawing can
  // be white and quiet like the reference. On focus, the ink still respects the
  // global rule for the rare white highlight theme.
  if (aboutLight) {
    *r = *g = *b = settings_accent_ink(NULL, NULL, NULL);
    return;
  }
  if (on) { *r = *g = *b = 1.0f; return; }
  *r = *g = *b = 170.0f / 255.0f;
}

void schedule_ui_alarm(GfxRect r, int on, float cr, float cg, float cb,
                          float a, Uint32 now, Uint32 since) {
  float s = r.w < r.h ? r.w : r.h;
  (void)on; (void)now; (void)since;
  if (s <= 0.0f || a <= 0.001f) return;
  // The hand-made clock looked like a font symbol. The Lucide bell lives in a
  // rasterized asset, like the app's other glyphs; with no outer frame it
  // breathes and does not look like a button inside another button. The glyph
  // grows to take up the presence that used to come from the circle, without introducing a fill.
  { GfxRect glyph = { r.x + s * 0.04f, r.y, s * 0.92f, s * 0.92f };
    gfx_icon(glyph, "sino", cr, cg, cb, a); }
}

// THE WORD WRAP, in one place, for whoever MEASURES and whoever DRAWS. It fills
// up to `max - 1` whole lines and returns how many came out; what is left stays
// in *resto and goes through txt_line_cut, which knows how to close with "…".
//
// THE COLOR ENTERS THE MEASUREMENT on purpose. The width does not depend on it,
// but txt_line's cache is indexed by (style, text, color): measuring in a
// color that will not be drawn rasterizes a second copy of every line prefix.
// Whoever measures passes the SAME color as whoever draws.
// THE WRAP IS REMEMBERED. agBreak measures word by word with txt_line, and
// the focused row calls it twice per frame (measure and draw) for the synopsis
// or the quote — on the C9 this was ~11 ms of CPU per frame in
// schedule_ui_draw (des=11.5 with gfx=0.0 in nuvio-fps.txt of 09/21/2026),
// and the idle screen sat at 30 fps. Eight entries are enough: the focus is on
// one row, and the text/width/style only change when it moves.
#define AGQ_CACHE 8
typedef struct {
  unsigned hash; float larg; int style, max, r, g, b, n;
  char lines[AG_SIN_MAX][512];
  size_t restOff;   // offset of `resto` inside `s`
  int live;
} AgBreak;
static AgBreak agqCache[AGQ_CACHE];
static int agqNext;
static unsigned agqHash(const char *s) {
  unsigned h = 2166136261u;
  while (*s) { h ^= (unsigned char)*s++; h *= 16777619u; }
  return h;
}
static int agBreakRaw(TxtStyle style, const char *s, float larg, int max,
                       char lines[][512], const char **rest, int r, int g, int b);
static int agBreak(TxtStyle style, const char *s, float larg, int max,
                    char lines[][512], const char **rest,
                    int r, int g, int b) {
  unsigned h; int i, n;
  *rest = "";
  if (!s || !s[0] || larg <= 0.0f || max <= 0) return 0;
  // The list may be measured before txt_start. A measurement of zero width
  // would make the whole phrase fit and it would be stored in the cache after the font opens.
  if (!txt_line(style, "Hg", r, g, b, 255).w) return 0;
  if (max > AG_SIN_MAX) max = AG_SIN_MAX;
  h = agqHash(s);
  for (i = 0; i < AGQ_CACHE; i++) {
    AgBreak *c = &agqCache[i];
    if (c->live && c->hash == h && c->larg == larg && c->style == (int)style &&
        c->max == max && c->r == r && c->g == g && c->b == b) {
      int k;
      for (k = 0; k < c->n; k++) memcpy(lines[k], c->lines[k], strlen(c->lines[k]) + 1);
      *rest = s + c->restOff;
      return c->n;
    }
  }
  n = agBreakRaw(style, s, larg, max, lines, rest, r, g, b);
  // Even with the main font open, an initial rasterization may fail
  // temporarily. Do not memorize a line that only "fit" by measuring zero.
  for (i = 0; i < n; i++) {
    int w = txt_line(style, lines[i], r, g, b, 255).w;
    if (w <= 0 || (float)w > larg + 1.0f) {
      *rest = "";
      return 0;
    }
  }
  { AgBreak *c = &agqCache[agqNext]; int k;
    agqNext = (agqNext + 1) % AGQ_CACHE;
    c->live = 1; c->hash = h; c->larg = larg; c->style = (int)style; c->max = max;
    c->r = r; c->g = g; c->b = b; c->n = n;
    for (k = 0; k < n; k++) memcpy(c->lines[k], lines[k], strlen(lines[k]) + 1);
    // `resto` may be the literal "" (nothing left): store the end of `s`.
    c->restOff = (**rest) ? (size_t)(*rest - s) : strlen(s); }
  return n;
}
static int agBreakRaw(TxtStyle style, const char *s, float larg, int max,
                       char lines[][512], const char **rest,
                       int r, int g, int b) {
  const char *p = s;
  int n = 0;
  *rest = "";
  if (!s || !s[0] || larg <= 0.0f || max <= 0) return 0;
  while (*p && n < max - 1) {
    char *l = lines[n];
    l[0] = 0;
    while (*p) {
      const char *ini = p;
      char try[512];
      size_t nl = strlen(l), np;
      while (*p && *p != ' ' && *p != '\n') p++;
      np = (size_t)(p - ini);
      if (nl + np + 2 >= sizeof try) { p = ini; break; }
      memcpy(try, l, nl);
      if (nl) try[nl++] = ' ';
      memcpy(try + nl, ini, np);
      try[nl + np] = 0;
      // THE MEASUREMENT IS THE SAME ONE THAT WILL DRAW. Estimating by average glyph
      // width is wrong on proper names and capitals, and the error shows up as a
      // line overflowing the column — which is the defect this cut exists to avoid.
      if ((float)txt_line(style, try, r, g, b, 255).w > larg && l[0]) {
        p = ini;
        break;
      }
      memcpy(l, try, nl + np + 1);
      while (*p == ' ' || *p == '\n') p++;
    }
    if (!l[0]) break;
    n++;
    if (!*p) break;
  }
  *rest = p;
  return n;
}

int schedule_ui_synopsis_lines(TxtStyle style, const char *s, float larg,
                            int maxLines, int r, int g, int b) {
  char lines[AG_SIN_MAX][512];
  const char *rest;
  int n;
  if (maxLines > AG_SIN_MAX) maxLines = AG_SIN_MAX;
  n = agBreak(style, s, larg, maxLines, lines, &rest, r, g, b);
  return n + (rest[0] ? 1 : 0);
}

int schedule_ui_synopsis(TxtStyle style, const char *s, float x, float y,
                     float larg, float leading, int maxLines,
                     int r, int g, int b, float alpha) {
  char lines[AG_SIN_MAX][512];
  const char *rest;
  int n, i;
  if (maxLines > AG_SIN_MAX) maxLines = AG_SIN_MAX;
  n = agBreak(style, s, larg, maxLines, lines, &rest, r, g, b);
  for (i = 0; i < n; i++) {
    TxtLine l = txt_line_cut(style, lines[i], r, g, b, 255, larg);
    txt_draw_alpha(l, x, y + leading * (float)i, alpha);
  }
  if (rest[0]) {
    TxtLine l = txt_line_cut(style, rest, r, g, b, 255, larg);
    txt_draw_alpha(l, x, y + leading * (float)n, alpha);
    n++;
  }
  return n;
}

// The frame's clock and the instant of the last reminder toggle, stored for the
// alarm clock. They live here instead of traveling by parameter because
// drawLine already receives five, and the clock belongs to the FRAME, not to the row.
static Uint32 clock_, swapEm;

static int   focus;
static int   versionView;   // schedule_version() of the last build; see schedule_ui_update
static float animFocus[AG_MAX];
static float scrollY;
// Speed of the scroll's 2nd-order spring (anim_spring2): soft start and
// exponential tail, the SAME curve that the home measures. The 1st-order one
// that was here started at full speed and the first frame already jumped 12%.
static float velY;
static int   quit;
// CONTEXT MENU (hold OK on a row): open the title, see the latest news,
// turn the reminder on/off. A short tap is still the reminder, which is the
// screen's action. `ctxIsOpen` 1 = menu, 2 = news panel.
static int    ctxIsOpen, ctxFocus, ctxItem, notFocus;
static float  ctxA;
static Uint32 okSince;
static char   askedOpen[40];
static char   askedKind[8];   // "movie"/"tv" for a "tmdb:<n>" in askedOpen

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
// (history.c, Trakt /sync/history, newest first). `inTabs` = the focus is on
// the two pills above the list: Left/Right switch, Down enters the list, Up
// goes to the menu. Each tab keeps its own focus and scroll.
static int      tab, inTabs;
static float    animTab[2];
static HistItem hist[HIST_MAX];
static char     histPoster[HIST_MAX][512];
static int      nH, histVersionView = -1, focusH;
static float    animH[HIST_MAX + 1];
static float    scrollH, velH;
// Pill rectangles of the tabs, measured in the drawing (x, width).
static float    tabX[2], tabW[2];

// Where the list starts to scroll, and where it ends. The header takes the top
// and does not scroll along: on a TV, losing the screen title when going down
// one row makes the person forget where they are.
static float topList = AG_TOP + 214.0f;
static float listTop(void) { return topList; }
static float listBase(void) { return NV_SCREEN_H - NV_MARGIN_Y; }

// The row of the "sem data prevista" (no date expected) separator: the FIRST
// row in the list that has no future date. -1 when all have one (or when the list is empty).
static int indexSeparator(void) {
  int i;
  for (i = 0; i < schedule_n(); i++) {
    const AgItem *it = schedule_list(i);
    if (!it) continue;
    if (!it->dataNext[0] || schedule_days(it->dataNext) < 0) return i;
  }
  return -1;
}

static int hasData(const AgItem *it) {
  return it && it->dataNext[0] && schedule_days(it->dataNext) >= 0;
}

// The heading of a row with no date. A film in theaters is out: what nobody has announced is its
// streaming day, so "No date announced" over it was wrong (Roro, 2026-12-30).
static const char *noDateHead(const AgItem *it) {
  return it->lanc == AG_LANC_EM_POSTER ? "In theaters" : "No date announced";
}
// 1 when that heading is drawn over row `i`: the first with no date, and where the kind changes.
static int noDateStarts(int i) {
  const AgItem *it = schedule_list(i), *ant = i > 0 ? schedule_list(i - 1) : NULL;
  if (!it || hasData(it)) return 0;
  return !ant || hasData(ant) || noDateHead(it) != noDateHead(ant);
}

static float heightExtra(const AgItem *it);

// THE ROW HAS ONE HEIGHT, focused or not.
//
// It was `AG_LINE_H + animFocus[i] * 86` — the focused row opened at the bottom
// for the synopsis. The function still exists, with the same name, because it
// is what yOf/heightDoc/the scroll call: if the height goes back to depending
// on the state, this is where it goes back, and not spread across three
// computations that may disagree.
//
// WHAT CHANGED WITH THAT, besides the size: the scroll stopped having a moving
// target. The `targetY` of schedule_ui_update was recomputed every frame because
// the focused row's height was running together with the spring, and the result
// from 3 m was the whole list sliding on every D-pad step. Now the document has
// a fixed height and only the focus moves.
//
// IT GREW AGAIN, and on purpose (Sep/2026): the quote of the latest news moved
// to a FOURTH LINE below the three (the right column that housed it collided
// with the bell — owner's photo), and the focused row opens what heightExtra
// measures for it to fit. The scroll's moving target that the note above
// describes still holds, but now it is a step of 34 to 68 px on a single row,
// not 86 on all of them; and the guard by animFocus spares the computation on
// the resting rows — without it yOf would make n*n calls per frame.
static float heightLine(int i) {
  if (i < 0 || i >= AG_MAX || animFocus[i] < 0.002f) return AG_LINE_H;
  return AG_LINE_H + animFocus[i] * heightExtra(schedule_list(i));
}

// The BANDS that open row `i`: the origin one ("HOJE"), the month one when the
// month changes, and the "sem data prevista" one. ONE function both measures and
// draws, so the scroll's math cannot disagree with the drawing — that is how
// the previous version's separator came out 24px out of place. heightTracks is
// the same call with `desenhar` = 0.
static float tracks(int i, float xChipDir, float xAxis, float xCont, float xDir,
                    float y, int draw);

static float heightTracks(int i) {
  return tracks(i, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0);
}

// y of the TOP OF ROW `i` (already after its bands) in DOCUMENT coordinates,
// before the scroll. O(n) per call and O(n2) per frame; with the cap of 120
// items that is 14 thousand float sums, which do not show up in any measurement.
static float yOf(int i) {
  float y = 0.0f;
  int j;
  for (j = 0; j < i; j++) y += heightTracks(j) + heightLine(j) + AG_LINE_GAP;
  return y + heightTracks(i);
}

static float heightDoc(void) {
  int n = schedule_n();
  if (n <= 0) return 0.0f;
  return yOf(n - 1) + heightLine(n - 1);
}

// --- HISTORY LAYOUT ---------------------------------------------------------------
// Newest first, top to bottom. A MONTH band opens the first row and every row
// whose month differs from the one above; a new DAY gets a little more air
// than a row of the same day, so the day groups read as groups.
#define AG_DAY_GAP 22.0f
static int histNewMonth(int k) {
  return k == 0 || schedule_month(hist[k].data) != schedule_month(hist[k - 1].data) ||
         schedule_year(hist[k].data) != schedule_year(hist[k - 1].data);
}
static int histNewDay(int k) {
  return k == 0 || strcmp(hist[k].data, hist[k - 1].data) != 0;
}
static float histTracks(int k) {
  return (histNewMonth(k) ? AG_TRACK_H : 0.0f) +
         (k > 0 && histNewDay(k) && !histNewMonth(k) ? AG_DAY_GAP : 0.0f);
}
// Top of row k (after its bands) in document coordinates. Computed once per
// list change (histLayout): with "Load more" the list reaches hundreds of rows
// and the drawing asks for every row's y each frame.
static float yHDoc[HIST_MAX + 1], trackHDoc[HIST_MAX + 1];
static void histLayout(void) {
  float y = 0.0f;
  int k;
  for (k = 0; k < nH; k++) {
    trackHDoc[k] = histTracks(k);
    y += trackHDoc[k];
    yHDoc[k] = y;
    y += AG_LINE_H + AG_LINE_GAP;
  }
  // The "Load more" row sits after the last one.
  trackHDoc[nH] = 0.0f;
  yHDoc[nH] = y + 8.0f;
}
static float yH(int k) { return (k >= 0 && k <= nH) ? yHDoc[k] : 0.0f; }
#define AG_MORE_H 96.0f
// Rows the history tab can focus: the watched rows plus "Load more" when
// Trakt may have older pages.
static int histHasMore(void) { return nH > 0 && history_has_more(); }
static int histFocusable(void) { return nH + (histHasMore() ? 1 : 0); }
static float heightDocH(void) {
  if (nH <= 0) return 0.0f;
  return histHasMore() ? yH(nH) + AG_MORE_H : yH(nH - 1) + AG_LINE_H;
}

// Takes the history module's latest list. Posters: the catalog's when the title
// is there (the same art as the rest of the app), else metahub by IMDb id.
static void histSync(void) {
  int v = history_version(), k, i;
  if (v == histVersionView) return;
  histVersionView = v;
  // Something watched meanwhile enters at the TOP: the focus stays on its row,
  // not on its number. (The first row keeps meaning "the newest".)
  { long long when = focusH > 0 && focusH < nH ? hist[focusH].whenMs : 0;
    char id[24] = "";
    if (when) snprintf(id, sizeof id, "%s", hist[focusH].imdb);
    nH = history_copy(hist, HIST_MAX);
    for (k = 0; when && k < nH; k++)
      if (hist[k].whenMs == when && !strcmp(hist[k].imdb, id)) {
        if (k != focusH) { animH[focusH] = 0.0f; animH[k] = 1.0f; focusH = k; }
        break;
      } }
  for (k = 0; k < nH; k++) {
    histPoster[k][0] = 0;
    i = cat_index_by_imdb(hist[k].imdb);
    const AgItem *r = schedule_log(hist[k].imdb);
    if (i >= 0 && cat_item(i) && cat_item(i)->poster[0])
      snprintf(histPoster[k], sizeof histPoster[k], "%s", cat_item(i)->poster);
    else if (r && r->poster[0])   // a followed show: the Schedule's own poster
      snprintf(histPoster[k], sizeof histPoster[k], "%s", r->poster);
    else if (!strncmp(hist[k].imdb, "tt", 2))
      snprintf(histPoster[k], sizeof histPoster[k],
               "https://images.metahub.space/poster/medium/%s/img", hist[k].imdb);
  }
  histLayout();
  if (focusH >= histFocusable()) focusH = histFocusable() > 0 ? histFocusable() - 1 : 0;
}

int schedule_ui_start(void) {
  int i;
  quit = 0;
  focus = 0;
  scrollY = 0.0f; velY = 0.0f;
  ctxIsOpen = 0; ctxFocus = 0; ctxA = 0.0f; okSince = 0; notFocus = 0;
  for (i = 0; i < AG_MAX; i++) animFocus[i] = 0.0f;
  for (i = 0; i <= HIST_MAX; i++) animH[i] = 0.0f;
  focusH = 0; scrollH = 0.0f; velH = 0.0f;
  inTabs = 0;
  coming_start();
  history_request();
  histVersionView = -1;
  histSync();
  schedule_start();
  schedule_keep(1);
  schedule_build();
  versionView = schedule_version();
  // One network pass per screen opening, and only for the followed series with a
  // missing or old record. See the long note in schedule.c: this is the only
  // request of the feature that does not come for free.
  schedule_update_consecutive();
  if (coming_on() && coming_first() >= 0) focus = coming_first();
  // The headlines of each title, on their own thread and with a 6 h cache: it is
  // what the row's quote and the context menu's panel show.
  { int i, n = schedule_n();
    for (i = 0; i < n && i < 16; i++) {
      const AgItem *it = schedule_list(i);
      if (it && it->imdb[0] && it->title_text[0]) news_request(it->imdb, it->title_text, it->net, 1);
    } }
  return 1;
}

void schedule_ui_open_tab(int t) { tab = t == 1; inTabs = 0; if (tab) history_request(); }

int schedule_ui_wants_quit(void) { int s = quit; quit = 0; return s; }

static void toggleReminder(void) {
  const AgItem *it = schedule_list(focus);
  if (it && it->imdb[0]) {
    int on = schedule_toggle_reminder(it->imdb);
    if (coming_on()) coming_said(it, on);
    swapEm = SDL_GetTicks();
    // Rebuilds so the reminder's state returns to the row in the same frame. The
    // order does not change (the key is the date), so the focus stays where it was.
    schedule_build();
  }
}

static void askOpen(const AgItem *it) {
  if (!it) return;
  snprintf(askedOpen, sizeof askedOpen, "%s", it->imdb);
  snprintf(askedKind, sizeof askedKind, "%s", it->movie ? "movie" : "tv");
}

#define CTX_N 3
static int ctxOptions(const AgItem *it) { return (it && schedule_can_remember(it->imdb)) ? CTX_N : CTX_N - 1; }

void schedule_ui_event(const SDL_Event *e) {
  SDL_Keycode k;
  int n = schedule_n();
  int back = 0;
  k = e->key.keysym.sym;
  back = (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE || k == SDLK_DELETE);
  // HOLDING OK opens the context menu; the short tap is decided on KEYUP, as on
  // the home (NV_HOLD_MS): only there is it known how long it lasted.
  if (e->type == SDL_KEYUP && (k == SDLK_RETURN || k == SDLK_KP_ENTER)) {
    Uint32 dur = okSince ? SDL_GetTicks() - okSince : 0;
    int was = okSince != 0;
    okSince = 0;
    if (!was || ctxIsOpen) return;
    if (inTabs) return;
    if (tab == 1) {
      // A WATCHED row: OK (short or held) opens the title — the show for an
      // episode. There is no reminder to set on the past. The last row is
      // "Load more" when Trakt has older pages.
      const HistItem *h = focusH < nH ? &hist[focusH] : NULL;
      if (!h && focusH == nH) { history_more(); return; }
      if (h) {
        snprintf(askedOpen, sizeof askedOpen, "%s", h->imdb);
        snprintf(askedKind, sizeof askedKind, "%s", h->movie ? "movie" : "tv");
      }
      return;
    }
    if (dur >= NV_HOLD_MS) {
      const AgItem *it = schedule_list(focus);
      if (!it) return;
      card_open_from((GfxRect){ 0, 0, 0, 0 }, NULL, 0); card_open_taken();   // none on the page: in the middle
      ctxIsOpen = 1; ctxFocus = 0; ctxItem = focus;
      news_request(it->imdb, it->title_text, it->net, 1);
    } else if (coming_on() && !coming_reminds(schedule_list(focus))) askOpen(schedule_list(focus));
    else toggleReminder();
    return;
  }
  if (e->type != SDL_KEYDOWN) return;
  if (ctxIsOpen == 2) {
    int nn = news_n(schedule_list(ctxItem) ? schedule_list(ctxItem)->imdb : "");
    if (back) { if (coming_on()) app_snap_screen(); ctxIsOpen = 1; return; }
    if (k == SDLK_DOWN && notFocus < nn - 1) notFocus++;
    else if (k == SDLK_UP && notFocus > 0) notFocus--;
    return;
  }
  if (ctxIsOpen == 1) {
    const AgItem *it = schedule_list(ctxItem);
    int no = ctxOptions(it);
    if (back) { ctxIsOpen = 0; return; }
    if (k == SDLK_LEFT && coming_on()) { ctxIsOpen = 0; return; }   // folded back, as every card
    if (k == SDLK_DOWN && ctxFocus < no - 1) ctxFocus++;
    else if (k == SDLK_UP && ctxFocus > 0) ctxFocus--;
    else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      if (e->key.repeat) return;
      if (ctxFocus == 0 && it) { askOpen(it); ctxIsOpen = 0; }
      else if (ctxFocus == 1) { if (coming_on()) app_snap_screen(); ctxIsOpen = 2; notFocus = 0; }
      else { focus = ctxItem; toggleReminder(); ctxIsOpen = 0; }
    }
    return;
  }
  if (back) { quit = 1; return; }
  if (inTabs) {
    // THE TAB PILLS. Moving the focus switches the tab at once, as the Home's
    // top bar does: there is no "focused but not chosen" tab to explain.
    int full = tab == 0 ? n > 0 : nH > 0;
    if (k == SDLK_LEFT && tab > 0) { if (coming_on()) app_snap_screen(); tab--; }
    else if (k == SDLK_RIGHT && tab < 1) { if (coming_on()) app_snap_screen(); tab++; history_request(); }
    else if (k == SDLK_UP) quit = 1;
    else if ((k == SDLK_DOWN || k == SDLK_RETURN || k == SDLK_KP_ENTER) && full) inTabs = 0;
    return;
  }
  if (tab == 1) {
    if (k == SDLK_UP && focusH == 0) inTabs = 1;
    else if (k == SDLK_UP) focusH--;
    else if (k == SDLK_DOWN && focusH < histFocusable() - 1) focusH++;
    else if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && !e->key.repeat) okSince = SDL_GetTicks();
    return;
  }
  if (coming_on() && (k == SDLK_UP || k == SDLK_DOWN || k == SDLK_LEFT || k == SDLK_RIGHT)) {
    int to = coming_move(focus, k);
    if (to < 0) inTabs = 1; else focus = to;
    return;
  }
  if (k == SDLK_UP && focus == 0) { inTabs = 1; return; }
  if (k == SDLK_DOWN && focus < n - 1) focus++;
  else if (k == SDLK_UP && focus > 0) focus--;
  else if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && !e->key.repeat) okSince = SDL_GetTicks();
  // Left at the edge stays on the Agenda; the menu is above.
}

const char *schedule_ui_asked_open(void) {
  static char s[40];
  if (!askedOpen[0]) return NULL;
  snprintf(s, sizeof s, "%s", askedOpen);
  askedOpen[0] = 0;
  return s;
}
int schedule_ui_menu_is_open(void) { return ctxIsOpen != 0; }
const char *schedule_ui_asked_kind(void) { return askedKind[0] ? askedKind : "tv"; }

// THE FOCUSED TITLE'S ART behind the timeline (the calendar of Nuvio + IPTV
// does it with a banner). It waits for the focus to rest, so running down the
// list does not download one 1920 px picture per row, and the old art leaves
// before the new one comes in: two at once would double the texture cost.
#define AG_ART_REST_MS 280
#define AG_ART_ALPHA   0.38f   // white skies still leave the grey header text readable
static char   artUrl[512];      // on screen
static float  artA;
static Uint32 artSince;
static char   artId[24];        // title the focus is on

static void artWanted(char *dst, size_t size) {
  int c;
  dst[0] = 0;
  if (!artId[0]) return;
  c = cat_index_by_imdb(artId);
  if (c >= 0 && cat_item(c) && cat_item(c)->backdrop[0])
    snprintf(dst, size, "%s", cat_item(c)->backdrop);
  else if (!strncmp(artId, "tt", 2))
    snprintf(dst, size, "https://images.metahub.space/background/medium/%s/img", artId);
}

static void artUpdate(float dt, Uint32 now) {
  const char *id = "";
  char want[512];
  int same, show;
  if (tab == 0) { const AgItem *it = schedule_list(focus); if (it) id = it->imdb; }
  else if (nH > 0) id = hist[focusH < nH ? focusH : nH - 1].imdb;
  if (strcmp(id, artId)) { snprintf(artId, sizeof artId, "%s", id); artSince = now; }
  artWanted(want, sizeof want);
  same = !strcmp(want, artUrl);
  if (!same && now - artSince >= AG_ART_REST_MS && artA < 0.02f) {
    snprintf(artUrl, sizeof artUrl, "%s", want);
    artA = 0.0f; same = 1;
  }
  // Only once decoded: the fade starts with the picture, not with the request.
  show = artUrl[0] && tex_get_larg_any(artUrl, NV_SCREEN_W) &&
         (same || now - artSince < AG_ART_REST_MS);
  artA = settings_animations_reduced() ? (show ? 1.0f : 0.0f)
       : anim_spring(artA, show ? 1.0f : 0.0f, dt, show ? 5.0f : 11.0f);
}

static void drawArt(void) {
  GLuint t = (artA > 0.005f && artUrl[0]) ? tex_get_larg_any(artUrl, NV_SCREEN_W) : 0;
  if (!t) return;
  gfx_tex_aspect_current = tex_aspect(artUrl);
  gfx_drift(settings_art_drift());
  gfx_rect((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, t, GFX_HERO_FULL,
           0, 0, 0, 0, 0, 0, 0, artA * AG_ART_ALPHA);
  gfx_drift(0);
  gfx_tex_aspect_current = 0.0f;
}

void schedule_ui_update(float dt, Uint32 now) {
  int i, n;
  float targetY, top, base, y, h;
  // THE THREAD FINISHED: rebuild, so what it brought shows up RIGHT AWAY. Until
  // now the result only came in on the next opening of the screen — the owner
  // opened the Agenda, the thread filled in name, poster and date in the cache,
  // and the screen stayed on "TV Show" and the gray rectangle until they left
  // and came back. The order may change (the series gained a date), so the focus
  // follows the TITLE, not the index.
  { int v = schedule_version();
    if (v != versionView) {
      char id[24] = "";
      const AgItem *f = schedule_list(focus);
      versionView = v;
      if (f) snprintf(id, sizeof id, "%s", f->imdb);
      schedule_build();
      for (i = 0; id[0] && i < schedule_n(); i++)
        if (!strcmp(schedule_list(i)->imdb, id)) { focus = i; break; }
    } }
  histSync();
  n = schedule_n();
  artUpdate(dt, now);
  // REDUCE ANIMATIONS: the target goes in directly, with no spring, both for
  // focus and for scroll. Same shape as settings.c — the final state is the same
  // and nothing on the screen depends on being halfway. It still holds now that
  // the row no longer grows: what the spring still moves is the SCROLL, and it
  // is what whoever turns on the setting asked not to slide.
  int reduces = settings_animations_reduced();
  ctxA = reduces ? (ctxIsOpen ? 1.0f : 0.0f) : anim_spring(ctxA, ctxIsOpen ? 1.0f : 0.0f, dt, 18.0f);
  if (focus >= n) focus = n > 0 ? n - 1 : 0;
  if (focusH >= histFocusable()) focusH = histFocusable() > 0 ? histFocusable() - 1 : 0;
  // An empty tab has nothing to focus: the focus waits on the pills.
  if ((tab == 0 && n == 0) || (tab == 1 && nH == 0)) inTabs = 1;
  for (i = 0; i < 2; i++) {
    float a = (inTabs && tab == i) ? 1.0f : 0.0f;
    animTab[i] = reduces ? a : anim_spring(animTab[i], a, dt,
                                       a > animTab[i] ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
  }
  // The pictures side by side have no list to scroll.
  if (coming_on() && tab == 0) { coming_update(dt, now, focus); return; }
  for (i = 0; i < histFocusable(); i++) {
    float a = (!inTabs && tab == 1 && focusH == i) ? 1.0f : 0.0f;
    animH[i] = reduces ? a
                     : anim_spring(animH[i], a, dt,
                                 a > animH[i] ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
  }
  for (i = 0; i < n && i < AG_MAX; i++) {
    float a = (!inTabs && tab == 0 && i == focus) ? 1.0f : 0.0f;
    animFocus[i] = reduces ? a
                        : anim_spring(animFocus[i], a, dt,
                                    a > animFocus[i] ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
  }
  // MINIMUM SCROLL for the focused row to fit, and not "align to top": aligning
  // pushes the header out on the first descent. Same rule as the Library — see
  // note 2 at the top of library.c.
  //
  // Take the row's BANDS into account too: scrolling just enough for the row to
  // appear would leave the month header off screen, and the month is what gives
  // meaning to the numeral right below it.
  top = listTop(); base = listBase();
  // The pinned month strip covers the top of the list once it scrolls, so a
  // row coming in from above must land BELOW it — except at the very top,
  // where its own band is there and nothing is pinned.
  { float pin = AG_TRACK_H - 16.0f;   // AG_PIN, defined further down
    // UP NEXT
    y = yOf(focus) - heightTracks(focus);
    h = heightTracks(focus) + heightLine(focus);
    targetY = scrollY;
    if (y - targetY < 0.0f) targetY = y;
    if (targetY > 0.0f && y + heightTracks(focus) - targetY < pin) targetY = y + heightTracks(focus) - pin;
    if (y + h - targetY > base - top) targetY = y + h - (base - top);
    { float maxY = heightDoc() - (base - top);
      if (maxY < 0.0f) maxY = 0.0f;
      if (targetY > maxY) targetY = maxY;
      if (targetY < 0.0f) targetY = 0.0f; }
    scrollY = anim_spring2_reduced(&velY, scrollY, targetY, dt, NV_SPRING2_SCROLL, reduces);
    // WATCH HISTORY
    targetY = scrollH;
    if (nH > 0) {
      y = yH(focusH) - trackHDoc[focusH];
      h = trackHDoc[focusH] + (focusH < nH ? AG_LINE_H : AG_MORE_H);
      if (y - targetY < 0.0f) targetY = y;
      if (yH(focusH) - targetY < pin) targetY = yH(focusH) - pin;   // header always pinned
      if (y + h - targetY > base - top) targetY = y + h - (base - top);
      if (focusH == 0) targetY = 0.0f;
    }
    { float maxY = heightDocH() - (base - top);
      if (maxY < 0.0f) maxY = 0.0f;
      if (targetY > maxY) targetY = maxY;
      if (targetY < 0.0f) targetY = 0.0f; }
    scrollH = anim_spring2_reduced(&velH, scrollH, targetY, dt, NV_SPRING2_SCROLL, reduces); }
}

// UPPERCASE that does not break accents. The month name comes in lowercase from
// schedule.c (the SAME as desc_data_long) and the calendar header wants
// capitals; toupper() byte by byte would turn the 0xC3 of "marco" (March) into garbage.
// The rule for the Latin-1 block is just one: 0xC3 0xAn/0xBn -> 0xC3 (0xAn - 0x20).
static void upper(char *dst, size_t size, const char *s) {
  size_t i = 0, o = 0;
  if (!size) return;
  dst[0] = 0;
  if (!s) return;
  while (s[i] && o + 3 < size) {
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
static void labelMonth(const char *iso, char *dst, size_t size) {
  char name_str[48];
  int m = schedule_month(iso), a = schedule_year(iso);
  dst[0] = 0;
  if (m < 1) return;
  // i18n here and not in the drawing: the string comes out composed with the year
  // and would never match a key in the table (see lang.h). The month name is translated on its own.
  upper(name_str, sizeof name_str, i18n(schedule_month_name(m)));
  snprintf(dst, size, "%s %d", name_str, a);
}

// A 1px ruler crossing the content column. It is this screen's only horizontal
// line: what separates the series is space, not a stroke.
static void ruler(float x0, float x1, float y, float lum, float a) {
  GfxRect r = { x0, y, x1 - x0, 1.0f };
  if (r.w <= 0.0f) return;
  gfx_color(r, 0.0f, lum, lum, lum, a);
}

// `y` is the top of the BAND (before the row). Returns the height taken.
static float tracks(int i, float xChipDir, float xAxis, float xCont, float xDir,
                    float y, int draw) {
  const AgItem *it = schedule_list(i), *ant = i > 0 ? schedule_list(i - 1) : NULL;
  float used = 0.0f;
  char rot[80];

  if (i == 0) {
    // THE ORIGIN OF THE AXIS. "Hoje" (Today) needs to be drawn even when no series
    // premieres today: without it the column's first numeral has nothing to be
    // read against, and "18" alone does not say whether a day or a year is missing.
    float ar, ag, ab, yl = y + AG_TODAY_H - 26.0f;
    settings_accent(&ar, &ag, &ab);
    if (draw) {
      const char *today_d = i18n("TODAY");
      float xToday = xChipDir - AG_CHIP_W;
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
      if (hasData(it)) labelMonth(it->dataNext, rot, sizeof rot);
      txt_tracking(TXT_COND_CAPTION2, today_d, (int)(AG_TODAY_R * 255.0f + 0.5f),
                   (int)(AG_TODAY_G * 255.0f + 0.5f), (int)(AG_TODAY_B * 255.0f + 0.5f),
                   xToday, yl - 26.0f, 1.0f, 2.4f);
      if (rot[0])
        txt_tracking(TXT_COND_CAPTION2, rot, 132, 134, 142, xCont, yl - 26.0f,
                     1.0f, 2.0f);
      ruler(xAxis, xDir, yl, ar * 0.9f, 0.30f);
      { GfxRect no = { xAxis - AG_NO_TODAY * 0.5f, yl - AG_NO_TODAY * 0.5f,
                       AG_NO_TODAY, AG_NO_TODAY };
        gfx_color(no, 0.5f, AG_TODAY_R, AG_TODAY_G, AG_TODAY_B, 1.0f); }
    }
    used += AG_TODAY_H;
  }

  if (noDateStarts(i)) {
    float yl = y + used + AG_TRACK_H - 22.0f;
    if (draw) {
      // Spaced caps, like the month headers: it is a section label, not a
      // sentence — and one voice for all the labels on the screen.
      upper(rot, sizeof rot, i18n(noDateHead(it)));
      txt_tracking(TXT_COND_CAPTION2, rot, 132, 134, 142, xCont, yl - 26.0f,
                   1.0f, 2.0f);
      // DASHED, like the axis from here down: time has just been interrupted, and a
      // continuous ruler would say that the count goes on.
      { float x = xAxis;
        while (x < xDir) {
          float w = AG_DASH;
          if (x + w > xDir) w = xDir - x;
          ruler(x, x + w, yl, 0.62f, 0.18f);
          x += AG_DASH * 2.0f;
        } }
    }
    used += AG_TRACK_H;
  }

  // THE MONTH TURN IS BETWEEN NEIGHBORING ROWS, and only that. The `i == 0` that
  // existed here compared the first row against TODAY and duplicated the header
  // that the origin band already draws — it was half of the empty-month defect;
  // the other half was up above. The first row has no turn by definition: its
  // month is the screen's opening month.
  if (hasData(it) && i > 0 && hasData(ant)) {
    int changes = schedule_month(it->dataNext) != schedule_month(ant->dataNext) ||
               schedule_year(it->dataNext) != schedule_year(ant->dataNext);
    if (changes) {
      float yl = y + used + AG_TRACK_H - 22.0f;
      if (draw) {
        labelMonth(it->dataNext, rot, sizeof rot);
        txt_tracking(TXT_COND_CAPTION2, rot, 132, 134, 142, xCont, yl - 26.0f,
                     1.0f, 2.0f);
        ruler(xAxis, xDir, yl, 0.62f, 0.10f);
      }
      used += AG_TRACK_H;
    }
  }
  return used;
}

// THE STATION: day of the week, day numeral, how long is left. All start at the
// same x as HOJE so the column follows the margin of the Agenda title.
//
// With no date, the numeral gives way to the STATUS. Never a dash, never "a definir" (TBD).
static void drawStation(const AgItem *it, float xLeft, float yCenter,
                           int today, float f) {
  char missing[64];
  int d = hasData(it) ? schedule_days(it->dataNext) : AG_NO_DATA;
  float ar, ag, ab;
  settings_accent(&ar, &ag, &ab);

  if (d == AG_NO_DATA) {
    const char *sit;
    TxtLine t, t2 = {0};
    char first[64];
    switch (it->status) {
      case AG_FINISHED: sit = i18n("Ended"); break;
      case AG_CANCELLED: sit = i18n("Cancelled"); break;
      case AG_PRODUCTION:  sit = i18n("In production"); break;
      default:           sit = i18n("No date"); break;
    }
    if (it->movie && it->lanc == AG_LANC_EM_POSTER) sit = i18n("Streaming TBA");
    t = txt_line(TXT_COND_CAPTION2, sit, 150, 152, 160, 255);
    if ((float)t.w > AG_TEXT_DATA_W) {
      const char *div = strrchr(sit, ' ');
      if (div && (size_t)(div - sit) < sizeof first) {
        memcpy(first, sit, (size_t)(div - sit));
        first[div - sit] = 0;
        t = txt_line_cut(TXT_COND_CAPTION2, first, 150, 152, 160, 255, AG_TEXT_DATA_W);
        t2 = txt_line_cut(TXT_COND_CAPTION2, div + 1, 150, 152, 160, 255, AG_TEXT_DATA_W);
      } else {
        t = txt_line_cut(TXT_COND_CAPTION2, sit, 150, 152, 160, 255, AG_TEXT_DATA_W);
      }
    }
    { float y = yCenter - ((float)t.h + (t2.h ? (float)t2.h + 2.0f : 0.0f)) * 0.5f;
      txt_draw(t, xLeft, y);
      if (t2.h) txt_draw(t2, xLeft, y + (float)t.h + 2.0f); }
    return;
  }

  { // The whole stack is measured before drawing and centered on the axis node: the
    // three bodies change height with the font, and stacking by a fixed offset has
    // already put the subtitle on top of the title's "g" elsewhere in this file.
    char num[8];
    char noM[20], first[64];
    TxtLine no, day, fal, fal2 = {0};
    // THE NUMERAL IS ALWAYS WHITE, including on today's date: owner's request. Red
    // already appears three times in the same column (the HOJE label, the axis
    // node and the "hoje" below) and tinting the size-48 body too made today's
    // station become a red block that drew more attention than the focused row.
    // The day is still marked — by the node and by the label, not by the number.
    int cN = f > 0.5f ? 246 : 232, cNg = cN, cNb = cN;
    (void)today;
    float alt, y;
    snprintf(num, sizeof num, "%d", schedule_day(it->dataNext));
    schedule_missing(it->dataNext, missing, sizeof missing);
    // The day of the week in SPACED CAPS, the voice of the month labels. The height
    // comes from a probe ("Hg", with ascender and descender): measuring the real
    // string would make the baseline wobble between rows ("TER" has no
    // descender, the box of "SAB" differs), and the stack is centered by the sum
    // of the three heights — unstable height here is a numeral off the line.
    upper(noM, sizeof noM,
           i18n(schedule_week_name(schedule_week(it->dataNext))));
    no = txt_line(TXT_COND_CAPTION2, "Hg", 118, 120, 128, 255);
    day = txt_line(TXT_COND_TITLE3, num, cN, cNg, cNb, 255);
    // "hoje" and "amanha" come out in the highlight color: they are the only two
    // answers that make someone change what they were going to watch tonight.
    { int cr = d == 0 ? (int)(AG_TODAY_R * 255.0f + 0.5f) :
                d == 1 ? (int)(ar * 255.0f + 0.5f) : 146;
      int cg = d == 0 ? (int)(AG_TODAY_G * 255.0f + 0.5f) :
                d == 1 ? (int)(ag * 255.0f + 0.5f) : 148;
      int cb = d == 0 ? (int)(AG_TODAY_B * 255.0f + 0.5f) :
                d == 1 ? (int)(ab * 255.0f + 0.5f) : 156;
      fal = txt_line(TXT_COND_CAPTION2, missing, cr, cg, cb, 255);
      // Deadlines like "em 7 semanas" (in 7 weeks) stay on two lines, without losing the unit.
      if ((float)fal.w > AG_TEXT_DATA_W) {
        const char *div = strrchr(missing, ' ');
        if (div && (size_t)(div - missing) < sizeof first) {
          memcpy(first, missing, (size_t)(div - missing));
          first[div - missing] = 0;
          fal = txt_line_cut(TXT_COND_CAPTION2, first, cr, cg, cb, 255, AG_TEXT_DATA_W);
          fal2 = txt_line_cut(TXT_COND_CAPTION2, div + 1, cr, cg, cb, 255, AG_TEXT_DATA_W);
        } else {
          fal = txt_line_cut(TXT_COND_CAPTION2, missing, cr, cg, cb, 255, AG_TEXT_DATA_W);
        }
      }
    }
    alt = (float)no.h + 2.0f + (float)day.h + 2.0f + (float)fal.h +
          (fal2.h ? (float)fal2.h + 2.0f : 0.0f);
    y = yCenter - alt * 0.5f;
    txt_tracking(TXT_COND_CAPTION2, noM, 118, 120, 128, xLeft, y, 1.0f, 1.8f);
    y += (float)no.h + 2.0f;
    txt_draw(day, xLeft, y); y += (float)day.h + 2.0f;
    txt_draw(fal, xLeft, y);
    if (fal2.h) txt_draw(fal2, xLeft, y + (float)fal.h + 2.0f);
  }
}

// Second line of the content: the episode. Empty when there is nothing true to
// say — and then the line disappears.
static void lineEpisode(const AgItem *it, char *dst, size_t size) {
  dst[0] = 0;
  // A MOVIE: which release the day is. Its theatrical day that passed is not
  // "the last episode".
  if (it->movie) {
    if (it->dataNext[0] && it->lanc == AG_LANC_CINEMA)
      snprintf(dst, size, "%s", i18n("Movie · in theaters"));
    else if (it->dataNext[0] && it->lanc == AG_LANC_DIGITAL)
      snprintf(dst, size, "%s", i18n("Movie · streaming release"));
    else if (it->lanc == AG_LANC_EM_POSTER)
      snprintf(dst, size, "%s", i18n("Movie · in theaters, no streaming date yet"));
    else
      snprintf(dst, size, "%s", i18n("Filme"));
    return;
  }
  if (it->dataNext[0] && it->season > 0 && it->episode2 > 0) {
    if (it->nameEp[0])
      snprintf(dst, size, i18n("S%dE%d · %s"), it->season, it->episode2, it->nameEp);
    else
      snprintf(dst, size, i18n("S%dE%d"), it->season, it->episode2);
    return;
  }
  if (it->dataUlt[0]) {
    char q[64];
    schedule_when(it->dataUlt, q, sizeof q);
    if (q[0]) snprintf(dst, size, i18n("Last episode on %s"), q);
    return;
  }
  // NO DATE, NOT EVEN THE LAST'S, after all the sources (owner's request,
  // 09/22/2026: "notify in the agenda too so the user knows"). The empty line
  // left the card with only the name and looked like a loading defect; this
  // phrase says what is true — no source confirmed a day. While the thread is
  // still fetching the phrase is left out: there "no date" would just mean "has
  // not arrived yet". A known status (ended, canceled) is already written in the station.
  if (it->status == AG_UNKNOWN && !schedule_updating())
    snprintf(dst, size, "%s", i18n("No confirmed date"));
}

// --- WHAT THE CATALOG ADDS TO THE ROW ---------------------------------------
//
// The /tv/<id> body (schedule.h) gives network, duration, seasons, episode name
// and synopsis. Three things the owner asked for ("more information") it does
// NOT give, but the local catalog already has for every followed series: the
// GENRE (CatItem.genero, "Programa de TV · Drama · Misterio"), the YEAR (the
// four digits of CatItem.meta, "2022 · 3 temporadas") and the RATING
// (CatItem.nota, 0..100, the same one that the home and the detail show with
// the IMDb mark). Zero network requests: cat_index_by_imdb is an in-memory lookup.
static const CatItem *scheduleCatalogItem(const AgItem *it) {
  int i;
  if (!it || !it->imdb[0]) return NULL;
  i = cat_index_by_imdb(it->imdb);
  return i >= 0 ? cat_item(i) : NULL;
}

// The YEAR is the first four consecutive digits of `meta`. "" when there is
// none — and then the badge disappears, never "----".
static void scheduleCatalogYear(const CatItem *ci, char *dst, size_t size) {
  const char *p;
  dst[0] = 0;
  if (!ci) return;
  for (p = ci->meta; p[0] && p[1] && p[2] && p[3]; p++)
    if (p[0] >= '1' && p[0] <= '2' && p[1] >= '0' && p[1] <= '9' &&
        p[2] >= '0' && p[2] <= '9' && p[3] >= '0' && p[3] <= '9') {
      snprintf(dst, size, "%.4s", p); return;
    }
}

// THE FIRST REAL GENRE. The first segment of `genero` is the type
// ("Programa de TV", "Filme") and does not count — see the note in catalog.c:1259;
// the second is the main genre. Just one, because the row already says network,
// duration and seasons and from 3 m three genres become a sentence nobody reads.
static void scheduleCatalogGenre(const CatItem *ci, char *dst, size_t size) {
  const char *p, *end_pos;
  size_t n = 0;
  dst[0] = 0;
  if (!ci || !ci->genre_name[0]) return;
  p = strstr(ci->genre_name, "\xc2\xb7");
  if (!p) return;
  p += 2;
  while (*p == ' ') p++;
  end_pos = strstr(p, "\xc2\xb7");
  if (!end_pos) end_pos = p + strlen(p);
  while (end_pos > p && end_pos[-1] == ' ') end_pos--;
  while (p < end_pos && n + 1 < size) dst[n++] = *p++;
  dst[n] = 0;
}

// Third line: the MILESTONE first, then network · duration · seasons · genre.
// The milestone goes in front because it is the only thing on this line that
// changes from one episode to the next — "Final da temporada" is the reason
// someone sets the reminder. The genre closes the line: it is what changes least.
static void lineSupport(const AgItem *it, char *dst, size_t size) {
  char milestone[64], support[240], genre_name[80];
  dst[0] = 0;
  schedule_milestone(it, milestone, sizeof milestone);
  schedule_support(it, support, sizeof support);
  scheduleCatalogGenre(scheduleCatalogItem(it), genre_name, sizeof genre_name);
  // Without a catalog (series that came from progress or from a reminder), the
  // genre that the agenda thread brought from TMDB or Cinemeta. The catalog's
  // wins when it exists: it is what the rest of the app shows for the same title.
  if (!genre_name[0] && it->genre_name[0]) snprintf(genre_name, sizeof genre_name, "%s", it->genre_name);
  if (genre_name[0]) {
    size_t n = strlen(support);
    if (n) snprintf(support + n, sizeof support - n, " \xc2\xb7 %s", genre_name);
    else   snprintf(support, sizeof support, "%s", genre_name);
  }
  if (milestone[0] && support[0]) snprintf(dst, size, "%s \xc2\xb7 %s", milestone, support);
  else if (milestone[0])        snprintf(dst, size, "%s", milestone);
  else                      snprintf(dst, size, "%s", support);
}

// THE FOURTH LINE, only on the focused row: the latest headline as a quote
// (owner, 09/21/2026: "below, in the form of a quote, the latest news and
// written hold to read more") or, with no headline, the synopsis of the next
// episode. `noticia` says which of the two came out — it is what decides
// whether the hold-OK hint appears.
static int lineExtra(const AgItem *it, char *dst, size_t size, int *news) {
  const News *nt;
  *news = 0;
  dst[0] = 0;
  if (!it) return 0;
  nt = news_item(it->imdb, 0);
  if (nt && nt->title_text[0]) {
    snprintf(dst, size, "\xe2\x80\x9c%s\xe2\x80\x9d", nt->title_text);
    *news = 1;
    return 1;
  }
  if (it->synopsis[0]) { snprintf(dst, size, "%s", it->synopsis); return 1; }
  return 0;
}

// --- THE CARD'S MEASUREMENTS, in one place ---------------------------------
//
// The card goes from xCont - AG_CARD_PAD to xDir. Inside it, from left to
// right: poster, 26 of gap, the TEXT, 20 of slack and the BELL COLUMN
// (AG_BELL_COL, fixed). Whoever measures the height (heightLine, for the
// scroll) and whoever draws (drawContent) call the SAME computation —
// separate, they have already disagreed in this file and the symptom was text
// running under the icon.
typedef struct {
  float xCard, wCard;   // o retangulo pintado
  float xText, wText;     // the text column (title, episode, support, quote)
  float xBell;              // center of the bell column
} AgMeasures;

static AgMeasures measures(float xCont, float xDir) {
  AgMeasures m;
  float end_pos = xDir;
  m.xCard = xCont - AG_CARD_PAD;
  m.wCard = end_pos - m.xCard;
  m.xText  = xCont + AG_POSTER_W + 26.0f;
  m.wText  = end_pos - AG_CARD_PAD - AG_BELL_COL - 20.0f - m.xText;
  if (m.wText < 220.0f) m.wText = 220.0f;
  m.xBell   = end_pos - AG_CARD_PAD - AG_BELL_COL * 0.5f;
  return m;
}

// The computation of schedule_ui_draw, repeated here so heightLine needs no
// parameter: xCont and xDir come only from ajustes and layout.h.
static AgMeasures measuresDaScreen(void) {
  float x = settings_content_x();
  float xCont = x + AG_CHIP_W + AG_AXIS_GAP + AG_CONT_GAP;
  return measures(xCont, NV_SCREEN_W - NV_MARGIN_X);
}

// HOW MUCH THE FOCUSED ROW GROWS to fit the fourth line: 0 without a quote or
// synopsis. Measured with the SAME width and color that the drawing uses, so
// agBreak's entry is the same (a measurement in a different color would
// rasterize a second copy of every prefix — see agBreak's note).
static float heightExtra(const AgItem *it) {
  char extra[300];
  int news, n;
  AgMeasures m;
  int qc = settings_ink_focus2();
  if (!lineExtra(it, extra, sizeof extra, &news)) return 0.0f;
  m = measuresDaScreen();
  n = schedule_ui_synopsis_lines(TXT_COND_CAPTION, extra, m.wText, AG_CIT_MAX, qc, qc, qc);
  if (n < 1) n = 1;
  // 12 of gap above, the lines at pitch AG_SIN_LD, 8 up to the hint (only with
  // news), 16 of breathing room up to the card's edge — minus the 20 that the
  // fourth line already gains by starting above the base of the 177 (see drawContent).
  return 12.0f + AG_SIN_LD * (float)(n - 1) + 26.0f
       + (news ? 8.0f + 26.0f : 0.0f) + 16.0f - AG_EXTRA_UP;
}

// --- THE BELL -----------------------------------------------------------------
//
// THE SAME DRAWING as the detail's reminder button (drawReminder in
// detail.c, 09/21/2026), at the row's size: a DISC with the bell glyph on top,
// and the state goes by the disc's color — not by waves, shaking or ears.
//
//   OFF, unfocused            no disc; only the bell outline in gray 170,
//                             the gray floor on dark (owner's rule)
//   ON, unfocused             FILLED disc in the highlight color, bell in the
//                             ink that contrasts with it (settings_accent_ink)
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
static void drawBell(float cx, float cy, int on, int emFocus, float a) {
  float ar, ag, ab, ink = settings_accent_ink(&ar, &ag, &ab);
  float g = AG_BELL * 0.54f;
  GfxRect disk = { cx - AG_BELL * 0.5f, cy - AG_BELL * 0.5f, AG_BELL, AG_BELL };
  GfxRect ic = { cx - g * 0.5f, cy - g * 0.5f, g, g };
  float cr, cg, cb;
  if (on && emFocus) {
    gfx_color(disk, 0.5f, ink, ink, ink, a);
    cr = ar; cg = ag; cb = ab;
  } else if (on) {
    gfx_color(disk, 0.5f, ar, ag, ab, a);
    cr = cg = cb = ink;
  } else if (emFocus) {
    cr = cg = cb = (float)settings_ink_focus2() / 255.0f;
  } else {
    cr = cg = cb = 170.0f / 255.0f;
  }
  schedule_ui_alarm(ic, on, cr, cg, cb, a, clock_, swapEm);
}

// THE ROW'S CONTENT: the card, the poster, three lines of text (four when
// focused) and the bell column.
//
// THE CARD EXISTS IN BOTH STATES (owner, 09/21/2026, looking at the capture
// with the rows running to the edge: "reduce the width of each list item").
// Unfocused it is the 0.10/0.11/0.13 surface of the badges (badges.h), with the
// same corner as the focus pill; focused it is the PILL IN THE HIGHLIGHT COLOR
// with the diffuse light behind (GFX_SHADOW at 0.35 — the same as the side menu
// and the detail's buttons). Text on the highlight goes in the ink from
// settings_ink_focus.
//
// The light uses 0.6 of height slack and not the menu's 0.9 because the pill
// here is wide: the menu's blotch at this width would become half the screen.
//
// THE THREE LINES stay CENTERED on the base 177, focused or not — the fourth
// line (quote) comes in BELOW them, starting AG_EXTRA_UP above the base of
// the 177, and it alone makes the card grow. Centering the whole block on the
// new height would make title and poster jump 40 px up on every focus step,
// which is the movement that is seen most from 3 m.
static void drawContent(const AgItem *it, float xCont, float xDir,
                            float y, float h, float f) {
  AgMeasures m = measures(xCont, xDir);
  char ep[220], support[300], extra[300], year[8];
  const CatItem *ci = scheduleCatalogItem(it);
  int news = 0, hasExtra;
  int inkF = settings_ink_focus(), inkF2 = settings_ink_focus2();
  int emFocus = f > 0.01f;   // what only the focused row has fades with `f`
  float x = xCont, tx = m.xText, textW = m.wText;
  float yb, blockH, supportW, badgesW = 0.0f, imdbW = 0.0f, l3h;
  TxtLine t, l2, l3;
  GfxRect card = { m.xCard, y, m.wCard, h };

  // THE SURFACE. The corner is that of the badges and the menu (20 px over the
  // base height) and stays in pixels: with the row growing, `20 / h` keeps the radius.
  gfx_color(card, 20.0f / h, 0.10f, 0.11f, 0.13f, 1.0f);
  if (f > 0.01f) {
    float ar, ag, ab;
    GfxRect light = { card.x - card.h * 0.6f, card.y - card.h * 0.6f,
                    card.w + card.h * 1.2f, card.h * 2.2f };
    settings_accent(&ar, &ag, &ab);
    gfx_rect(light, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.35f * f);
    gfx_color(card, 20.0f / h, ar, ag, ab, f);
  }

  { GfxRect cz = { x, y + (AG_LINE_H - AG_POSTER_H) * 0.5f,
                   AG_POSTER_W, AG_POSTER_H };
    GLuint tex = it->poster[0] ? tex_get_larg(it->poster, AG_POSTER_W) : 0;
    if (tex) {
      gfx_tex_aspect_current = AG_POSTER_W / AG_POSTER_H;
      gfx_rect(cz, tex, GFX_CARD, 0, 0, 0, AG_POSTER_RADIUS, 0, 0, 0, 1.0f);
      gfx_tex_aspect_current = 0.0f;
    } else {
      // Without a poster, a neutral rectangle — and not the title's initial: the row
      // already has the name written beside it, and the letter would be noise.
      gfx_color(cz, AG_POSTER_RADIUS, 0.18f, 0.19f, 0.21f, 1.0f);
    } }

  lineEpisode(it, ep, sizeof ep);
  lineSupport(it, support, sizeof support);
  scheduleCatalogYear(ci, year, sizeof year);
  // THE YEAR closes the support text as one more segment, and not as a badge: the
  // neutral badge has the SAME 0.10/0.11/0.13 background as the card and
  // vanished on the unfocused row (capture of 09/22) — a badge that only exists
  // on focus reads as a defect. THE IMDb MARK with the rating comes AFTER the
  // text, and the text is cut so it always fits — a cut-off mark does not exist.
  if (year[0]) {
    size_t n = strlen(support);
    if (n) snprintf(support + n, sizeof support - n, " \xc2\xb7 %s", year);
    else   snprintf(support, sizeof support, "%s", year);
  }
  if (ci && imdb_ep_rating_item(ci) > 0) imdbW = badge_imdb_width(imdb_ep_rating_item(ci));
  badgesW = imdbW > 0.0f ? imdbW + BADGE_GAP : 0.0f;
  supportW = textW - badgesW;
  if (supportW < 180.0f) supportW = 180.0f;
  t  = txt_line_cut(TXT_COND_HEADLINE, it->title_text[0] ? it->title_text : i18n(it->movie ? "Filme" : "TV Show"),
                       246, 246, 246, 255, textW);
  l2 = ep[0] ? txt_line_cut(TXT_COND_CAPTION, ep, 190, 190, 190, 255, textW)
             : (TxtLine){ 0, 0, 0 };
  l3 = support[0] ? txt_line_cut(TXT_COND_CAPTION2, support, 170, 170, 170, 255, supportW)
                : (TxtLine){ 0, 0, 0 };
  // The third line has the BADGE's height when there is a badge: the text centers on it.
  l3h = badgesW > 0.0f ? BADGE_H : (float)l3.h;

  blockH = (float)t.h + (l2.h ? 7.0f + (float)l2.h : 0.0f)
                      + (l3h > 0.0f ? 6.0f + l3h : 0.0f);
  yb = y + (AG_LINE_H - blockH) * 0.5f;
  txt_draw_ink(TXT_COND_HEADLINE, it->title_text[0] ? it->title_text : i18n(it->movie ? "Filme" : "TV Show"),
               textW, 246, inkF, f, tx, yb, 1.0f);
  yb += (float)t.h;
  if (l2.h) { yb += 7.0f; txt_draw_ink(TXT_COND_CAPTION, ep, textW, 190, inkF2, f, tx, yb, 1.0f); yb += (float)l2.h; }
  if (l3h > 0.0f) {
    float sx = tx;
    yb += 6.0f;
    if (l3.h) { txt_draw_ink(TXT_COND_CAPTION2, support, supportW, 170, inkF2, f, tx, yb + (l3h - (float)l3.h) * 0.5f, 1.0f); sx += (float)l3.w + BADGE_GAP; }
    if (imdbW > 0.0f) {
      if (f < 0.99f) badge_imdb(sx, yb, imdb_ep_rating_item(ci), 0, 1.0f);
      if (emFocus)   badge_imdb(sx, yb, imdb_ep_rating_item(ci), 1, f);
    }
    yb += l3h;
  }

  // --- THE FOURTH LINE, only on focus --------------------------------------
  hasExtra = emFocus && lineExtra(it, extra, sizeof extra, &news);
  if (hasExtra) {
    int qc = settings_ink_focus2();
    float yq = y + AG_LINE_H - AG_EXTRA_UP + 12.0f;
    int n = schedule_ui_synopsis(TXT_COND_CAPTION, extra, tx, yq, textW, AG_SIN_LD,
                             AG_CIT_MAX, qc, qc, qc, f);
    if (news) {
      TxtLine hint = txt_line(TXT_COND_CAPTION2, i18n("Hold OK to read more"), qc, qc, qc, 255);
      txt_draw_alpha(hint, tx, yq + AG_SIN_LD * (float)(n - 1) + 26.0f + 8.0f, f);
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
  { int can = schedule_can_remember(it->imdb);
    int shows = it->reminder || (emFocus && can);
    if (shows) {
      char lin[AG_SIN_MAX][512];
      const char *rest = "";
      int nl = 0, k, cl = settings_ink_focus2();
      float alt = AG_BELL, yl, alone = it->reminder ? 1.0f - f : 0.0f;
      if (emFocus && can)
        nl = agBreak(TXT_COND_CAPTION2, it->reminder ? i18n("Reminder on") : i18n("Remind me"),
                      AG_BELL_COL, 2, lin, &rest, cl, cl, cl) + (rest[0] ? 1 : 0);
      if (nl) alt += 8.0f + 24.0f * (float)nl;
      // A bell that is on slides from the row's middle up to make room for the
      // caption; one that only exists on focus fades in already in place.
      yl = y + (AG_LINE_H - alt) * 0.5f + (alt - AG_BELL) * 0.5f * alone;
      if (it->reminder && f < 0.99f)
        drawBell(m.xBell, yl + AG_BELL * 0.5f, 1, 0, 1.0f);
      if (emFocus) drawBell(m.xBell, yl + AG_BELL * 0.5f, it->reminder, 1, f);
      yl += AG_BELL + 8.0f;
      for (k = 0; k < nl; k++) {
        TxtLine l = (k < nl - 1 || !rest[0])
                   ? txt_line(TXT_COND_CAPTION2, lin[k], cl, cl, cl, 255)
                   : txt_line_cut(TXT_COND_CAPTION2, rest, cl, cl, cl, 255, AG_BELL_COL);
        txt_draw_alpha(l, m.xBell - (float)l.w * 0.5f, yl + 24.0f * (float)k, f);
      }
    } }
}

// AN EXACT RING IS TWO CONCENTRIC DISCS, and not GFX_RING.
//
// GFX_RING outlines the SAME rounded-rectangle SDF as the rest of the shader,
// and at a small diameter the 0.5 radius does not manage to close the curve:
// the 20px "sem data" node came out with a STRAIGHT top, bottom and sides and
// four rounded corners — a squircle, not a circle. It is photographed in the
// -semdata capture, enlarged. The comment that was here blamed the THICKNESS
// and thinned the ring; thinning does not fix the shape, it only makes the
// defect smaller. And the limit is higher than it seems — the same squircle
// has already appeared in a 124px ring on another screen of this repository.
// So the rule is: GFX_RING is not for circles, at any size.
//
// Two discs solve it exactly at any diameter, because gfx_color with radius 0.5
// on a SQUARE is a real circle (the SDF becomes a capsule that closes on both
// axes). The outer one takes the ring's color, the inner one takes the PAGE
// BACKGROUND color — and that fixes for free a second defect of the same
// capture: the dashed axis crossed the interior of the ring and made the "sem
// data" look like an "O" cut in half.
//
// The inner disc may be opaque because the node NEVER falls on the light
// surface: the focused row's slab starts at xCont - 16 and the axis is 48px
// before it (AG_CONT_GAP). Behind the node there is always the screen background.
#define AG_BG 0.051f   // #0D0D0D, the same as glClearColor and DESIGN.md

static void rings(float xAxis, float y, float d, float esp,
                  float r, float g, float b, float a) {
  float di = d - esp * 2.0f;
  GfxRect outside   = { xAxis - d * 0.5f,  y - d * 0.5f,  d,  d  };
  GfxRect inside = { xAxis - di * 0.5f, y - di * 0.5f, di, di };
  if (d <= 0.0f) return;
  gfx_color(outside, 0.5f, r, g, b, a);
  if (di > 0.0f) gfx_color(inside, 0.5f, AG_BG, AG_BG, AG_BG, 1.0f);
}

// The axis NODE. Filled disc for a confirmed date, HOLLOW RING for what has no
// date: the difference stays legible without color, which is the rule of this whole screen.
static void drawNo(float xAxis, float y, const AgItem *it, int today, float f) {
  float ar, ag, ab, d = AG_NO_D + f * 5.0f;
  float lum = 0.52f + f * 0.40f;
  GfxRect no;
  settings_accent(&ar, &ag, &ab);
  if (today) d = AG_NO_TODAY;
  no.w = no.h = d;
  no.x = xAxis - d * 0.5f;
  no.y = y - d * 0.5f;
  if (!hasData(it)) {
    // 3px thick on a 17 to 25 node: thin enough to read as an outline and not as a
    // doughnut, thick enough to survive the downscale of a TV that is not at native 1080.
    rings(xAxis, y, d + 4.0f, 3.0f, lum, lum, lum, 0.9f);
    return;
  }
  if (today) {
    // TODAY'S AURA: a wide, faded ring around the node. It is the only point on
    // the screen with two concentric elements, and so the eye lands on it before
    // reading any word — which is exactly the job of an anchor.
    //
    // DRAWN BEFORE THE NODE, unlike how it was: the aura's inner disc is opaque,
    // so it would erase the node if it came after.
    rings(xAxis, y, d * 1.9f, 3.0f,
          AG_TODAY_R, AG_TODAY_G, AG_TODAY_B, 0.38f);
  }
  if (today) gfx_color(no, 0.5f, AG_TODAY_R, AG_TODAY_G, AG_TODAY_B, 1.0f);
  else gfx_color(no, 0.5f, lum + (ar - lum) * f, lum + (ag - lum) * f,
                 lum + (ab - lum) * f, 1.0f);
}

// THE AXIS. Solid up to the separator, dashed after it — and the dashes are
// not decoration: below that point there is no time, only status.
static void drawAxis(float xAxis, float y0, float y1, int dashed) {
  // ONLY WHAT IS ON SCREEN. The axis runs from "today" to the end of the
  // document, and a 32-series document is thousands of pixels tall; dashed,
  // that was hundreds of rectangles per frame, almost all outside the clip —
  // the idle screen sat at 46 fps on the C9 (measured 21/09/2026) while home
  // does 60. The gfx_crop clip already hides the excess; here we just avoid paying for it.
  if (y0 < -AG_DASH * 2.0f) y0 = -AG_DASH * 2.0f + fmodf(y0, AG_DASH * 2.0f);
  if (y1 > NV_SCREEN_H + AG_DASH * 2.0f) y1 = NV_SCREEN_H + AG_DASH * 2.0f;
  if (y1 <= y0) return;
  if (!dashed) {
    GfxRect r = { xAxis - AG_AXIS_W * 0.5f, y0, AG_AXIS_W, y1 - y0 };
    gfx_color(r, 0.0f, 0.70f, 0.71f, 0.76f, 0.22f);
    return;
  }
  { float y = y0;
    while (y < y1) {
      float h = AG_DASH;
      GfxRect r;
      if (y + h > y1) h = y1 - y;
      r.x = xAxis - AG_AXIS_W * 0.5f; r.y = y;
      r.w = AG_AXIS_W; r.h = h;
      gfx_color(r, 0.0f, 0.70f, 0.71f, 0.76f, 0.22f);
      y += AG_DASH * 2.0f;
    } }
}

// --- context menu and news ----------------------------------------------------
//
// Central card with three rows (open the title / latest news / reminder)
// and, behind it, a panel of Google News headlines (news.h): headline,
// outlet and day only — the TV cannot open links, so it is reading, not an index.
//
// IN THE LANGUAGE OF THE FLOATING PANELS (menu.c, 21/09/2026): nearly opaque
// surface 0.055/0.058/0.068 with a 28 corner, light in the accent colour
// entering from the top (gfx_light_corner, clipped by the corner itself) and the
// focused row as an accent PILL with the diffuse smear behind it (GFX_SHADOW 0,35).
// It used to be a flat 0.075 slab with a pill that had no light — the only
// panel in the app that still did not speak the menu's language.
#define AGC_W     760.0f
#define AGC_LINE  84.0f
#define AGN_W    1180.0f
#define AGN_LINE 108.0f
static void panelFloating(GfxRect r, float ar, float ag, float ab, float a) {
  gfx_color(r, 28.0f / r.h, 0.055f, 0.058f, 0.068f, 0.96f * a);
  gfx_light_corner(r, 28.0f / r.h, r.w * 0.5f, 0.0f, r.w * 0.9f, ar, ag, ab, 0.22f * a);
}
// The focus pill of the rows in both panels: light behind, accent-colour pill
// on top. The radius is 16 px over the row height, as it was.
static void pillFocus(GfxRect lr, float ar, float ag, float ab, float a) {
  GfxRect light = { lr.x - lr.h * 0.9f, lr.y - lr.h * 0.9f, lr.w + lr.h * 1.8f, lr.h * 2.8f };
  gfx_rect(light, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.35f * a);
  gfx_color(lr, 16.0f / lr.h, ar, ag, ab, a);
}
// In the 2.0 look the same lines stand on the card that every held title opens.
static void pointLine(int i, int b) { (void)b; ctxFocus = i; }
static void pointOut(int a, int b) { (void)a; (void)b; ctxIsOpen = 0; }
static int cardLines;
static void lineTarget(int i, GfxRect r) { if (i < cardLines) pointer_target(r.x, r.y, r.w, r.h, pointLine, NULL, i, 0); }
static void drawContextCard(const AgItem *it, float a) {
  static CatItem who;
  static float f[CTX_N], mix = 1;
  static int was = -1;
  static Uint32 last;
  const CatItem *ci = scheduleCatalogItem(it);
  float dt = clock_ - last < 100u ? (float)(clock_ - last) / 1000.0f : 0;
  CardLine v[CTX_N];
  int i, n = ctxOptions(it);
  if (clock_ - last >= 100u) { was = it->reminder; mix = 1; for (i = 0; i < CTX_N; i++) f[i] = i == ctxFocus; }
  last = clock_;
  if (was != it->reminder) { was = it->reminder; mix = 0; }
  mix = anim_ramp(mix, 1, dt, 180);
  memset(&who, 0, sizeof who);
  snprintf(who.title_text, sizeof who.title_text, "%s", it->title_text);
  snprintf(who.poster, sizeof who.poster, "%s", ci && ci->poster[0] ? ci->poster : it->poster);
  memset(v, 0, sizeof v);
  v[0].name = "Title page";  v[0].value = "Open";
  v[1].name = "Latest news"; v[1].value = "Read";
  v[2].name = "Reminder";    v[2].value = it->reminder ? "On" : "Off"; v[2].was = it->reminder ? "Off" : "On";
  for (i = 0; i < n; i++) {
    f[i] = anim_spring(f[i], i == ctxFocus ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
    v[i].mix = i == 2 ? mix : 1; v[i].at = (float)i; v[i].a = 1; v[i].f = f[i];
  }
  cardLines = n;
  txt_boost(4);
  if (ctxIsOpen && pointer_active()) {
    GfxRect p = card_open_rect();
    pointer_layer();
    pointer_target(0, 0, NV_SCREEN_W, NV_SCREEN_H, NULL, pointOut, 0, 0);
    pointer_target(p.x, p.y, p.w, p.h, NULL, NULL, 0, 0);
  }
  card_open_draw(&who, v, n, (float)n, a, 0, ctxIsOpen && pointer_active() ? lineTarget : NULL);
}

static void drawContext(float a) {
  const AgItem *it = schedule_list(ctxItem);
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  float ar, ag, ab, ink = settings_accent_ink(&ar, &ag, &ab);
  int tf = settings_ink_focus(), tf2 = settings_ink_focus2();
  if (!it) return;
  if (coming_on() && ctxIsOpen != 2) { drawContextCard(it, a); return; }
  gfx_color(screen, 0.0f, 0.0f, 0.0f, 0.0f, 0.62f * a);
  if (ctxIsOpen == 2) {
    int n = news_n(it->imdb), i;
    int resp = news_answered(it->imdb);
    float h = 150.0f + (float)(n > 0 ? n : 1) * AGN_LINE + 40.0f;
    float maxH = NV_SCREEN_H - 2.0f * NV_MARGIN_Y;
    GfxRect r;
    TxtLine t;
    float y;
    if (h > maxH) h = maxH;
    r = (GfxRect){ (NV_SCREEN_W - AGN_W) * 0.5f, (NV_SCREEN_H - h) * 0.5f + (1.0f - a) * 24.0f, AGN_W, h };
    // Under the top bar, which stays.
    if (coming_on() && r.y < 112.0f) { r.y = 112.0f; if (h > NV_SCREEN_H - 152.0f) r.h = NV_SCREEN_H - 152.0f; }
    panelFloating(r, ar, ag, ab, a);
    t = txt_line_cut(TXT_COND_TITLE2, it->title_text, 246, 247, 250, 255, AGN_W - 96.0f);
    txt_draw_alpha(t, r.x + 48.0f, r.y + 40.0f, a);
    t = txt_line(TXT_COND_CAPTION, i18n("Latest news · Google News"), 150, 153, 162, 255);
    txt_draw_alpha(t, r.x + 48.0f, r.y + 40.0f + 66.0f, a);
    y = r.y + 156.0f;
    if (!resp) {
      t = txt_line(TXT_COND_BODY, i18n("Searching…"), 170, 174, 184, 255);
      txt_draw_alpha(t, r.x + 48.0f, y + 30.0f, a);
    } else if (n == 0) {
      t = txt_line(TXT_COND_BODY, i18n("Nothing published recently about this title."), 170, 174, 184, 255);
      txt_draw_alpha(t, r.x + 48.0f, y + 30.0f, a);
    }
    gfx_crop(r.x, y, r.w, r.y + r.h - 24.0f - y);
    { int vis = (int)((r.y + r.h - 24.0f - y) / AGN_LINE);
      int ini = notFocus - vis + 1; if (ini < 0) ini = 0;
      for (i = ini; i < n; i++) {
        const News *nt = news_item(it->imdb, i);
        float ly = y + (float)(i - ini) * AGN_LINE;
        int f = (i == notFocus);
        GfxRect lr = { r.x + 32.0f, ly, r.w - 64.0f, AGN_LINE - 10.0f };
        if (!nt) continue;
        if (ly > r.y + r.h) break;
        if (f) pillFocus(lr, ar, ag, ab, a);
        t = txt_line_cut(TXT_COND_CALLOUT, nt->title_text, f ? tf : 238, f ? tf : 240, f ? tf : 244, 255, lr.w - 40.0f);
        txt_draw_alpha(t, lr.x + 20.0f, ly + 14.0f, a);
        { char sub[140];
          if (nt->data[0] && nt->source2[0]) snprintf(sub, sizeof sub, "%s · %s", nt->data, nt->source2);
          else snprintf(sub, sizeof sub, "%s%s", nt->data, nt->source2);
          t = txt_line_cut(TXT_COND_CAPTION, sub, f ? tf2 : 150, f ? tf2 : 153, f ? tf2 : 162, 255, lr.w - 40.0f);
          txt_draw_alpha(t, lr.x + 20.0f, ly + 14.0f + 40.0f, a); }
      } }
    gfx_no_crop();
    (void)ink;
    return;
  }
  { int no = ctxOptions(it), i;
    const char *rot[CTX_N];
    float h = 118.0f + (float)no * AGC_LINE + 24.0f;
    GfxRect r = { (NV_SCREEN_W - AGC_W) * 0.5f, (NV_SCREEN_H - h) * 0.5f + (1.0f - a) * 24.0f, AGC_W, h };
    TxtLine t;
    rot[0] = i18n("Open the title");
    rot[1] = i18n("Latest news");
    rot[2] = it->reminder ? i18n("Turn the reminder off") : i18n("Remind me");
    panelFloating(r, ar, ag, ab, a);
    t = txt_line_cut(TXT_COND_TITLE3, it->title_text, 246, 247, 250, 255, AGC_W - 96.0f);
    txt_draw_alpha(t, r.x + 48.0f, r.y + 36.0f, a);
    for (i = 0; i < no; i++) {
      int f = (i == ctxFocus);
      GfxRect lr = { r.x + 24.0f, r.y + 118.0f + (float)i * AGC_LINE, r.w - 48.0f, AGC_LINE - 10.0f };
      if (f) pillFocus(lr, ar, ag, ab, a);
      t = txt_line(TXT_COND_CALLOUT, rot[i], f ? tf : 238, f ? tf : 240, f ? tf : 244, 255);
      txt_draw_alpha(t, lr.x + 28.0f, lr.y + (lr.h - t.h) * 0.5f, a);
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
static void monthShort(const char *iso, char *dst, size_t size) {
  char m[48];
  int year = schedule_year(iso);
  dst[0] = 0;
  if (schedule_month(iso) < 1) return;
  upper(m, sizeof m, i18n(schedule_month_name(schedule_month(iso))));
  m[3] = 0;   // the first three letters are ASCII in both languages
  if (year && year != schedule_year(schedule_today())) snprintf(dst, size, "%s %d", m, year);
  else snprintf(dst, size, "%s", m);
}

static void drawStationHist(const HistItem *h, float xLeft, float yCenter, float f) {
  char num[8], noM[20], ha[48];
  TxtLine no, day, fal, fal2 = {0};
  int cN = f > 0.5f ? 246 : 200;
  float alt, y;
  if (!h->data[0]) return;
  snprintf(num, sizeof num, "%d", schedule_day(h->data));
  upper(noM, sizeof noM, i18n(schedule_week_name(schedule_week(h->data))));
  monthShort(h->data, ha, sizeof ha);
  no = txt_line(TXT_COND_CAPTION2, "Hg", 118, 120, 128, 255);
  // The past's numeral is a step dimmer than the future's: the eye should land
  // on what is coming, the history is there when looked for.
  day = txt_line(TXT_COND_TITLE3, num, cN, cN, cN, 255);
  fal = txt_line(TXT_COND_CAPTION2, ha, 146, 148, 156, 255);
  // "4 days ago" does not fit the column: two lines, split at the last
  // space, as the upcoming station does with "in 7 weeks".
  if ((float)fal.w > AG_TEXT_DATA_W) {
    char first[48];
    const char *div = strrchr(ha, ' ');
    if (div && (size_t)(div - ha) < sizeof first) {
      memcpy(first, ha, (size_t)(div - ha));
      first[div - ha] = 0;
      fal  = txt_line_cut(TXT_COND_CAPTION2, first, 146, 148, 156, 255, AG_TEXT_DATA_W);
      fal2 = txt_line_cut(TXT_COND_CAPTION2, div + 1, 146, 148, 156, 255, AG_TEXT_DATA_W);
    } else {
      fal = txt_line_cut(TXT_COND_CAPTION2, ha, 146, 148, 156, 255, AG_TEXT_DATA_W);
    }
  }
  alt = (float)no.h + 2.0f + (float)day.h + 2.0f + (float)fal.h +
        (fal2.h ? (float)fal2.h + 2.0f : 0.0f);
  y = yCenter - alt * 0.5f;
  txt_tracking(TXT_COND_CAPTION2, noM, 118, 120, 128, xLeft, y, 1.0f, 1.8f);
  y += (float)no.h + 2.0f;
  txt_draw(day, xLeft, y); y += (float)day.h + 2.0f;
  txt_draw(fal, xLeft, y);
  if (fal2.h) txt_draw(fal2, xLeft, y + (float)fal.h + 2.0f);
}

// A smaller, dimmer filled node: a day that happened.
static void drawNoHist(float xAxis, float y, float f, int firstOfDay) {
  float ar, ag, ab, d = (firstOfDay ? AG_NO_D : AG_NO_D - 5.0f) + f * 5.0f;
  float lum = (firstOfDay ? 0.52f : 0.40f) + f * 0.40f;
  GfxRect no = { xAxis - d * 0.5f, y - d * 0.5f, d, d };
  settings_accent(&ar, &ag, &ab);
  gfx_color(no, 0.5f, lum + (ar - lum) * f, lum + (ag - lum) * f,
            lum + (ab - lum) * f, 1.0f);
}

static void drawContentHist(int k, float xCont, float xDir, float y, float f) {
  const HistItem *h = &hist[k];
  AgMeasures m = measures(xCont, xDir);
  char ep[220], support[200], tmp[64];
  int inkF = settings_ink_focus(), inkF2 = settings_ink_focus2();
  // No bell column on the past: the text takes the card's whole width.
  float textW = m.xCard + m.wCard - AG_CARD_PAD - m.xText, yb, blockH;
  TxtLine t, l2, l3;
  GfxRect card = { m.xCard, y, m.wCard, AG_LINE_H };

  gfx_color(card, 20.0f / AG_LINE_H, 0.10f, 0.11f, 0.13f, 1.0f);
  if (f > 0.01f) {
    float ar, ag, ab;
    GfxRect light = { card.x - card.h * 0.6f, card.y - card.h * 0.6f,
                    card.w + card.h * 1.2f, card.h * 2.2f };
    settings_accent(&ar, &ag, &ab);
    gfx_rect(light, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.35f * f);
    gfx_color(card, 20.0f / AG_LINE_H, ar, ag, ab, f);
  }
  { GfxRect cz = { xCont, y + (AG_LINE_H - AG_POSTER_H) * 0.5f, AG_POSTER_W, AG_POSTER_H };
    GLuint tex = histPoster[k][0] ? tex_get_larg(histPoster[k], AG_POSTER_W) : 0;
    if (tex) {
      gfx_tex_aspect_current = AG_POSTER_W / AG_POSTER_H;
      gfx_rect(cz, tex, GFX_CARD, 0, 0, 0, AG_POSTER_RADIUS, 0, 0, 0, 1.0f);
      gfx_tex_aspect_current = 0.0f;
    } else {
      gfx_color(cz, AG_POSTER_RADIUS, 0.18f, 0.19f, 0.21f, 1.0f);
    } }

  // Line 2: the episode, or "Movie".
  // A film's year goes here: beside the time it was watched it read as the year of that.
  if (h->movie && h->year > 0) snprintf(ep, sizeof ep, "%s \xc2\xb7 %d", i18n("Filme"), h->year);
  else if (h->movie) snprintf(ep, sizeof ep, "%s", i18n("Filme"));
  else if (h->nameEp[0])
    snprintf(ep, sizeof ep, i18n("S%dE%d · %s"), h->season, h->episode2, h->nameEp);
  else snprintf(ep, sizeof ep, i18n("S%dE%d"), h->season, h->episode2);
  // Line 3: watched at · runtime.
  support[0] = 0;
  if (h->hour[0]) snprintf(support, sizeof support, i18n("Watched at %s"), h->hour);
  if (h->duration > 0) {
    size_t n = strlen(support);
    snprintf(tmp, sizeof tmp, i18n("%d min"), h->duration);
    snprintf(support + n, sizeof support - n, "%s%s", n ? " \xc2\xb7 " : "", tmp);
  }
  t  = txt_line_cut(TXT_COND_HEADLINE, h->title_text, 236, 236, 236, 255, textW);
  l2 = txt_line_cut(TXT_COND_CAPTION, ep, 180, 180, 180, 255, textW);
  l3 = support[0] ? txt_line_cut(TXT_COND_CAPTION2, support, 160, 160, 160, 255, textW)
                : (TxtLine){ 0, 0, 0 };
  blockH = (float)t.h + 7.0f + (float)l2.h + (l3.h ? 6.0f + (float)l3.h : 0.0f);
  yb = y + (AG_LINE_H - blockH) * 0.5f;
  txt_draw_ink(TXT_COND_HEADLINE, h->title_text, textW, 236, inkF, f, m.xText, yb, 1.0f);
  yb += (float)t.h + 7.0f;
  txt_draw_ink(TXT_COND_CAPTION, ep, textW, 180, inkF2, f, m.xText, yb, 1.0f);
  yb += (float)l2.h;
  if (l3.h) txt_draw_ink(TXT_COND_CAPTION2, support, textW, 160, inkF2, f, m.xText, yb + 6.0f, 1.0f);
}

// A TAB PILL: dark at rest, the accent dimmed when it is the chosen tab, the
// full accent with its glow when focused (the Library's pills, library.c).
// Returns the text ink.
static int drawTab(GfxRect r, float f, int chosen) {
  float ar, ag, ab, radius = 0.5f;
  settings_accent(&ar, &ag, &ab);
  if (f > 0.01f) {
    GfxRect light = { r.x - r.h * 0.9f, r.y - r.h * 0.9f, r.w + r.h * 1.8f, r.h * 2.8f };
    gfx_rect(light, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.35f * f);
  }
  if (chosen) {
    float k = 0.55f + 0.45f * f;
    gfx_color(r, radius, ar * k, ag * k, ab * k, 1.0f);
    // The ink at REST, over the dimmed accent; the caller crossfades to the focus one.
    return settings_ink_on(ar * 0.55f, ag * 0.55f, ab * 0.55f);
  }
  if (f > 0.01f) gfx_color(r, radius, ar, ag, ab, f);
  gfx_color(r, radius, 0.133f, 0.133f, 0.133f, 1.0f - f);
  return f > 0.5f ? settings_ink_focus() : 200;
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
#define AG_PIN (AG_TRACK_H - 16.0f)
static void drawMonthFixed(const char *rot, float xAxis, float xCont,
                           float xDir, float top) {
  txt_tracking(TXT_COND_CAPTION2, rot, 132, 134, 142, xCont,
               top + AG_TRACK_H - 22.0f - 26.0f, 1.0f, 2.0f);
  ruler(xAxis, xDir, top + AG_TRACK_H - 22.0f, 0.62f, 0.10f);
}

// "LOAD MORE": a pill at the end of the history, the Library's button look.
static void drawMore(float xCont, float y, float f) {
  const char *rot = history_fetching() ? i18n("Loading…") : i18n("Load more history");
  TxtLine l = txt_line(TXT_COND_CALLOUT, rot, 255, 255, 255, 255);
  GfxRect r = { xCont - AG_CARD_PAD, y + 12.0f, (float)l.w + 96.0f, AG_MORE_H - 24.0f };
  (void)drawTab(r, f, 0);
  txt_draw_ink(TXT_COND_CALLOUT, rot, 0.0f, 200, settings_ink_focus(), f,
               r.x + (r.w - (float)l.w) * 0.5f, r.y + (r.h - (float)l.h) * 0.5f, 1.0f);
}

// THE WATCH HISTORY TAB: header lines, then the list — newest first, grouped by
// day, the day's station pinned while its rows scroll, the month pinned above.
static void drawTabHistory(float x, float xDir, float yc, Uint32 now) {
  float xChipDir = x + AG_CHIP_W, xAxis = xChipDir + AG_AXIS_GAP;
  float xCont = xAxis + AG_CONT_GAP, top, base = listBase();
  float pin = AG_PIN;
  int est = history_state(), k;
  char sub[200];
  (void)now;
  if (nH > 0)
    snprintf(sub, sizeof sub, i18n("From your Trakt history · %d items"), nH);
  else if (est == HIST_NO_ACCOUNT)
    snprintf(sub, sizeof sub, "%s", i18n("Link Trakt in Settings to see what you watched"));
  else if (est == HIST_LOADING)
    snprintf(sub, sizeof sub, "%s", i18n("Loading your Trakt history…"));
  else if (est == HIST_ERROR)
    snprintf(sub, sizeof sub, "%s", i18n("Couldn't load your Trakt history"));
  else
    snprintf(sub, sizeof sub, "%s", i18n("Nothing in your Trakt history yet"));
  { TxtLine l = txt_line_cut(TXT_COND_BODY, sub, 156, 156, 160, 255, xDir - x);
    txt_draw(l, x, yc);
    yc += (float)l.h + 12.0f; }
  { TxtLine l = txt_line(TXT_COND_CAPTION, i18n("Newest first · OK opens the title"),
                           120, 122, 130, 255);
    txt_draw(l, x, yc);
    yc += (float)l.h + 8.0f; }
  topList = yc + 8.0f;
  top = listTop();
  if (nH == 0) return;

  { AgMeasures m = measures(xCont, xDir); xDir = m.xCard + m.wCard; }
  // The list lives under the pinned month header (see drawMonthFixed).
  gfx_crop(0, top + pin, NV_SCREEN_W, base - top - pin);

  // The axis: from the first row's node to the last one's.
  { float y0 = top + yH(0) + AG_LINE_H * 0.5f - scrollH;
    float y1 = top + yH(nH - 1) + AG_LINE_H * 0.5f - scrollH;
    if (y1 > y0) drawAxis(xAxis, y0, y1, 0); }

  for (k = 0; k < nH; k++) {
    float y = top + yH(k) - scrollH, hf = trackHDoc[k];
    if (y - hf > base || y + AG_LINE_H < top) continue;
    if (histNewMonth(k)) {
      char rot[80];
      float yl = y - hf + AG_TRACK_H - 22.0f;
      labelMonth(hist[k].data, rot, sizeof rot);
      txt_tracking(TXT_COND_CAPTION2, rot, 132, 134, 142, xCont, yl - 26.0f, 1.0f, 2.0f);
      ruler(xAxis, xDir, yl, 0.62f, 0.10f);
    }
    drawNoHist(xAxis, y + AG_LINE_H * 0.5f, animH[k], histNewDay(k));
    drawContentHist(k, xCont, xDir, y, animH[k]);
  }
  if (histHasMore()) {
    float y = top + yH(nH) - scrollH;
    if (y < base && y + AG_MORE_H > top) drawMore(xCont, y, animH[nH]);
  }

  // THE DAY'S STATION, once per day group, PINNED: it rides at the top of the
  // list while the group's rows scroll under it and leaves with the group's
  // last row — so a day with five episodes still says which day it was.
  for (k = 0; k < nH; k++) {
    int b = k, g;
    float cTop, cBot, line, c, f = 0.0f;
    if (!histNewDay(k)) continue;
    while (b + 1 < nH && !histNewDay(b + 1)) b++;
    cTop = top + yH(k) + AG_LINE_H * 0.5f - scrollH;
    cBot = top + yH(b) + AG_LINE_H * 0.5f - scrollH;
    line = top + pin + AG_LINE_H * 0.5f;
    c = cTop < line ? (cBot < line ? cBot : line) : cTop;
    if (c - AG_LINE_H * 0.5f > base || c + AG_LINE_H * 0.5f < top) continue;
    for (g = k; g <= b; g++) if (animH[g] > f) f = animH[g];
    drawStationHist(&hist[k], x, c, f);
  }

  gfx_no_crop();
  // THE PINNED MONTH: the month of the topmost row still below the header.
  { int topK = nH - 1;
    char rot[80];
    for (k = 0; k < nH; k++)
      if (top + yH(k) + AG_LINE_H - scrollH > top + pin) { topK = k; break; }
    labelMonth(hist[topK].data, rot, sizeof rot);
    drawMonthFixed(rot, xAxis, xCont, xDir, top);
  }
}

// THE TWO TABS, from `px` on, centred on `cy`: on the title's line, right after the word. A
// row of their own would take 80 px from the list, which on this screen is a whole card.
static void drawTabs(float px, float cy) {
  const char *rot[2] = { i18n("Up next"), i18n("Watch history") };
  float ph = 60.0f;
  int a;
  for (a = 0; a < 2; a++) {
    TxtLine l = txt_line(TXT_COND_CALLOUT, rot[a], 255, 255, 255, 255);
    GfxRect r = { px, cy - ph * 0.5f, (float)l.w + 64.0f, ph };
    int color = drawTab(r, animTab[a], tab == a), ink = settings_ink_focus();
    TxtLine lc = txt_line(TXT_COND_CALLOUT, rot[a], color, color, color, 255);
    tabX[a] = r.x; tabW[a] = r.w;
    txt_draw_ink(TXT_COND_CALLOUT, rot[a], 0.0f, tab == a ? color : 200, ink, animTab[a],
                 r.x + (r.w - (float)lc.w) * 0.5f, r.y + (r.h - (float)lc.h) * 0.5f, 1.0f);
    px += r.w + 16.0f;
  }
}

static void pointStrip(int i, int b) { (void)b; focus = i; inTabs = 0; }

void schedule_ui_draw(Uint32 now) {
  float x = settings_content_x();
  float xDir = NV_SCREEN_W - NV_MARGIN_X;
  float xChipDir = x + AG_CHIP_W;
  float xAxis = xChipDir + AG_AXIS_GAP;
  float xCont = xAxis + AG_CONT_GAP;
  int n = schedule_n(), i, sep = indexSeparator();
  float top, base = listBase();
  float yc = AG_TOP;
  clock_ = now;
  // The 2.0 look: what is coming, side by side (coming_up.h).
  if (coming_on() && tab == 0) {
    const char *art = coming_art(focus);
    if (art[0]) live_color_set(art, LIVE_COLOR_HOME);
    coming_draw(now, focus, pointStrip);
    drawTabs(x, AG_TOP + 26.0f);
    if (ctxA > 0.01f) drawContext(ctxA);
    return;
  }
  drawArt();

  // HEADER STACKED BY MEASURED HEIGHT, not by hard-coded offsets: the
  // TXT_COND_TITLE1 is upper case and the "48 + 74" that used to be here put the subtitle
  // ON TOP OF the "g" in "Agenda". A fixed offset is only right for one font.
  { TxtLine t = txt_line(TXT_COND_TITLE1, i18n("Schedule"), 255, 255, 255, 255);
    txt_draw(t, x, yc);
    drawTabs(x + (float)t.w + 40.0f, yc + (float)t.h * 0.5f + 4.0f);
    // TODAY'S DATE in the top-right corner, with its baseline aligned to the
    // title's. That quadrant had always been empty, and the full-length date is the
    // one piece of calendar the season does not give: "in 6 days" does not say
    // which day of the week TODAY falls on. Spaced caps, the voice of the month
    // labels; composed of pieces that are already translated (txt_tracking does not
    // translate the whole string — see text.c), so no new i18n key.
    { const char *today_d = schedule_today();
      int ds = schedule_week(today_d);
      if (ds >= 0) {
        char no[24], ext[64], extM[64], rot[120];
        TxtLine m;
        float w;
        upper(no, sizeof no, i18n(schedule_week_name(ds)));
        desc_data_long(today_d, ext, sizeof ext);
        // `maiusc` clears the destination before writing; do not pass the same buffer
        // as source and destination, or the date vanishes and only "DIA ·" is left.
        upper(extM, sizeof extM, ext);
        snprintf(rot, sizeof rot, "%s \xc2\xb7 %s", no, extM);
        // "Hg" only for the box height of CAPTION2 (see drawStation).
        m = txt_line(TXT_COND_CAPTION2, "Hg", 118, 120, 128, 255);
        w = txt_tracking(TXT_COND_CAPTION2, rot, 182, 184, 190,
                         -1.0f, 0.0f, 1.0f, 2.0f);
        txt_tracking(TXT_COND_CAPTION2, rot, 182, 184, 190, xDir - w,
                     yc + (float)t.h - (float)m.h, 1.0f, 2.0f);
      } }
    yc += (float)t.h + 6.0f; }

  if (tab == 1) {
    drawTabHistory(x, xDir, yc, now);
    return;
  }

  { char sub[200];
    int withData = 0;
    for (i = 0; i < n; i++)
      if (hasData(schedule_list(i))) withData++;
    // THE LINE THAT SAYS WHAT THIS SCREEN DOES NOT DO. A TV has no notifications:
    // neither webOS nor Tizen deliver anything to a closed app, and this app has no
    // background service. Promising an alert would be a lie, so the screen tells
    // the truth once, in the place where the person will set the first reminder.
    if (n == 0)
      snprintf(sub, sizeof sub, "%s",
               i18n("Save a show or movie, or start watching one, for it to show up here"));
    else if (withData == 1)
      snprintf(sub, sizeof sub, i18n("%d title with a confirmed date · %d on the schedule"), withData, n);
    else
      snprintf(sub, sizeof sub, i18n("%d titles with a confirmed date · %d on the schedule"), withData, n);
    { TxtLine l = txt_line_cut(TXT_COND_BODY, sub, 156, 156, 160, 255, xDir - x);
      txt_draw(l, x, yc);
      yc += (float)l.h + 12.0f; } }

  // Nothing on the schedule yet: there is no row to press OK on.
  if (n > 0)
  { TxtLine l = txt_line(TXT_COND_CAPTION,
                           i18n("Reminders are on for what you follow. Press OK to turn one off or on."),
                           170, 172, 180, 255);
    txt_draw(l, x, yc);
    yc += (float)l.h + 8.0f; }

  // THE SOURCE NOTICE, only when TMDB is off AND the list is missing data. Without
  // TMDB the feed falls back to Trakt and Cinemeta (schedule.c, "AS TRES FONTES"), which
  // have no network or season milestone and sometimes not even a date — and the owner asked
  // that the screen say so instead of the person thinking the Agenda broke.
  // Two sentences because there are two causes with different ways out: setting
  // switched off can be fixed in Ajustes (the path is the one from settings.c: section
  // "Integracoes", block and key "TMDB"); a build with no key at all cannot, and
  // sending the person to a setting that does not fix anything would be lying.
  // It fits between the legend and the list, both shifted below the top menu.
  { const char *key2 = desc_key_tmdb_fallback();   /* ver threadSchedule em schedule.c */
    int missing = 0;
    if (!key2 || !key2[0]) {
      for (i = 0; i < n && !missing; i++) {
        const AgItem *it = schedule_list(i);
        if (it && (!it->poster[0] || !it->title_text[0] ||
                   (!it->dataNext[0] && !it->dataUlt[0] && it->status == AG_UNKNOWN)))
          missing = 1;
      }
    }
    if (missing) {
      const char *res = desc_key_tmdb_fallback();
      const char *msg = (res && res[0])
        ? i18n("TMDB is off: dates and posters come from Cinemeta and may be missing for some shows · Settings › Accounts")
        : i18n("No TMDB key: dates and posters come from Cinemeta and may be missing for some shows");
      // Muted amber and not the accent red: it is information, not an error, and
      // red is already the "HOJE" on the timeline right below.
      TxtLine l = txt_line_cut(TXT_COND_CAPTION, msg, 214, 178, 110, 255, xDir - x);
      txt_draw(l, x, yc);
      yc += (float)l.h;
    } }

  // The HOJE band follows the real end of the header, with or without the TMDB notice.
  // The previous fixed height left a visible gap, mostly without the notice.
  topList = yc + 8.0f;
  top = listTop();

  // EMPTY STATE: the alarm clock OFF, big and dimmed, where the list
  // will go. A screen with only two grey sentences does not say whether it is
  // empty or broken; the icon says what the screen is about before the person reads.
  if (n == 0) {
    float side = 220.0f;
    GfxRect ic = { x + (xDir - x - side) * 0.5f,
                   top + (base - top - side) * 0.5f - 40.0f, side, side };
    schedule_ui_alarm(ic, 0, 0.30f, 0.30f, 0.30f, 0.55f, now, 0);
    return;
  }

  // The rules of the bands (HOJE, month, separator) end where the card ends.
  { AgMeasures m = measures(xCont, xDir); xDir = m.xCard + m.wCard; }

  // Scrolled, the list goes under the pinned month header (drawMonthFixed);
  // at the top the HOJE band is the header.
  { int fixed = scrollY > 0.5f;
    gfx_crop(0, top + (fixed ? AG_PIN : 0.0f), NV_SCREEN_W,
                base - top - (fixed ? AG_PIN : 0.0f)); }

  // THE AXIS FIRST, behind everything. In two parts: solid from the origin to the
  // last dated node, dashed from there to the end. Drawing it per row would make the
  // axis show seams at the month bands.
  { float yIni = top + yOf(0) - heightTracks(0) + AG_TODAY_H - 26.0f - scrollY;
    float yEnd = top + yOf(n - 1) + AG_LINE_H * 0.5f - scrollY;
    float yCut = yEnd;
    if (sep >= 0) yCut = top + yOf(sep) - heightTracks(sep) - scrollY;
    if (yCut < yIni) yCut = yIni;
    if (yCut > yEnd) yCut = yEnd;
    drawAxis(xAxis, yIni, yCut, 0);
    drawAxis(xAxis, yCut, yEnd, 1); }

  for (i = 0; i < n && i < AG_MAX; i++) {
    const AgItem *it = schedule_list(i);
    float hTrack = heightTracks(i);
    float y = top + yOf(i) - scrollY;
    float h = heightLine(i);
    int today;
    if (!it) continue;
    if (y - hTrack > base || y + h < top) continue;
    tracks(i, xChipDir, xAxis, xCont, xDir, y - hTrack, 1);
    today = hasData(it) && schedule_days(it->dataNext) == 0;
    // Numeral and node sit at the centre of the BASE 177, not of the live height: the
    // fourth line opens downward and the numeral must stay at the height of the
    // poster and the title, otherwise the station drops when focus arrives.
    drawStation(it, x, y + AG_LINE_H * 0.5f, today, animFocus[i]);
    drawNo(xAxis, y + AG_LINE_H * 0.5f, it, today, animFocus[i]);
    drawContent(it, xCont, xDir, y, h, animFocus[i]);
    if (animFocus[i] > 0.5f) eyes_watch(xCont + 260.0f, y + AG_LINE_H * 0.5f);
  }
  gfx_no_crop();
  // THE PINNED MONTH: the topmost visible row's month (or "No date expected"
  // past the separator), once the list has scrolled.
  if (scrollY > 0.5f) {
    char rot[80] = "";
    int topI = n - 1;
    for (i = 0; i < n; i++)
      if (top + yOf(i) + heightLine(i) - scrollY > top + AG_PIN) { topI = i; break; }
    { const AgItem *it = schedule_list(topI);
      if (hasData(it)) labelMonth(it->dataNext, rot, sizeof rot);
      else if (it) upper(rot, sizeof rot, i18n(noDateHead(it))); }
    drawMonthFixed(rot, xAxis, xCont, xDir, top);
  }
  if (ctxA > 0.01f) drawContext(ctxA);
}
