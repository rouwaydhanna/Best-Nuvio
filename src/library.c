// Library, aligned with the web app's screen (MEASURED running, owner's profile).
//
// ------------------------------------------------------------------------
// WHAT CHANGED, AND WHY
//
// The port had three CENTERED pills ("Minha Lista" / "Comprados" /
// "Gêneros") and a grid of 6 columns of 212. With the web screen measured, the
// structure is different and has FOUR strips, all left-aligned at x=96:
//
//   .library-page-title    "Biblioteca" 56/600, letter-spacing 1, at (96,48)
//   .library-page-source   "NUVIO" badge 28/500 rgb(128,128,128) ls 4, on the RIGHT
//   .library-view-mode-row y=136: tabs, the active one highlighted and the others just text
//   .library-picker-row    y=212: compact pills in a row, 56 high, with
//                          label and value on the same line
//   .library-grid          6 columns of 268 (auto-fill with minimum 252 over the
//                          1728 usable, gutter 24), 2:3 poster = 268x402 radius 24
//                          with a 4px border INSIDE, title 32/500 at 16 from the
//                          poster; row step 487.8
//
// ------------------------------------------------------------------------
// THE 16/09/2026 REFRESH — owner's request, word for word: "send a
// subagent to the library to give it a refresh, add the option to see lists from
// traktv, simkl, nuvio, have the option to see as card or as list. and also
// search the public lists on traktv. with the option to pin it to the
// library or add it to the home".
//
// THREE THINGS CAME IN, and none of them is a new screen:
//
//   1. A THIRD MODE, "Listas". Salvos and Coleção keep showing
//      TITLES; Listas shows SETS — the Trakt lists, the five Simkl states,
//      the collection folders of the Nuvio account, the public Trakt lists
//      and what has already been pinned here. Opening one of them swaps the grid for
//      its items, on the SAME screen: pushing this to a new screen would cost an
//      entry in app.c and would gain nothing that a breadcrumb does not solve.
//
//   2. DISPLAY: poster or list. It is the third selector, and applies to the three
//      grids (titles, lists and items of a list). The choice is LOCAL and PER
//      PROFILE (bibliotecaui-p<N>.txt), for the same reason written at the top of
//      rows.h: the TV has no way to push this back to the account without
//      risking erasing the other devices' configuration.
//
//      MEMORY, which here is not a detail: the list requests art through
//      tex_get_larg(url, 64) and not tex_get. The decoding ceiling comes from
//      the drawn width (see tex_cache.h), so the 64 px thumbnail costs a
//      fraction of the 268 poster — and only the VISIBLE rows request a texture,
//      because the drawing loop already refuses what is off screen. A list
//      that kept every poster alive would be a regression in the tex_cache's
//      96 MB budget, which the owner's own report already saturates.
//
//   3. PIN and ADD TO HOME, inside an open list. Pinning saves the
//      list in the profile file (src/lists.c). Adding to home does NOT invent a
//      mechanism: the Trakt list becomes a collection folder with source
//      `prov="trakt"` + `traktList`, which is exactly what the site's editor
//      writes and what discovery.c already fetches at /lists/<id>/items. The Nuvio folder
//      already has its own row: what changes is its on/off switch in rows.c.
//
// Two decisions that came from mistakes already made on other screens of this app:
//
//   1. The CHOSEN pill stays marked when focus moves down to the grid. It was
//      the same problem as the detail's season tabs: without the choice state
//      separated from focus, the user loses sight of where they are.
//   2. Scrolling moves the MINIMUM for the focused row to fit. Aligning the focused
//      row to the top pushes the header off screen on the first descent.
#include "imdb_ep.h"
#include "library.h"
#include "app.h"
#include "eyes.h"
#include "card_label.h"
#include "available.h"
#include "ctxmenu.h"
#include "card_open.h"
#include "title_stage.h"
#include "missing_art.h"
#include "settings.h"
#include "account_lib.h"
#include "saved.h"
#include "release.h"
#include "about.h"
#include "showcase.h"
#include "schedule.h"
#include "art_metahub.h"
#include "extras.h"
#include "detail.h"
#include "badges.h"
#include "lists.h"
#include "keyboard.h"
#include "trakt.h"
#include "simkl.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "focus.h"
#include "anim.h"
#include "reveal.h"
#include "layout.h"
#include "settings.h"
#include "catalog.h"
#include "data.h"
#include "profiles.h"
#include "lang.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <strings.h>
#include <math.h>

// Focus rows: 0 = modes (or the actions, inside an open list),
// 1 = selectors, 2.. = grid. Inside an open list the grid starts at 1 —
// there are no selectors there, the actions take the top strip.
#define BIB_ROW_MODE   0
#define BIB_ROW_PICK   1
#define BIB_ROW_GRADE  2
#define BIB_MAX_LINES (FOCUS_MAX_ROWS - BIB_ROW_GRADE)
#define BIB_GRADE_BASE (NV_SCREEN_H - NV_MARGIN_Y)
// A row going up under the header is cut there and gets dimmer the less of it is
// left. It used to fade whole within its first 90 px: one step down and the first
// row was gone at once, with a hole where it had been (2.0.3).
#define BIB_CUT        14.0f

// COMPACT SELECTORS (21/09/2026, owner's photo of the Salvos tab in list view:
// "increase the size of the cards, decrease the width of the button, use the space
// to enrich with information").
//
// They were THREE BOXES of 560x110 taking the whole width, each with a label on
// top, value below and "OK: alterar" repeated three times. A selector is a
// one-line button: "Tipo · Todos" in a pill 56 high whose width
// COMES FROM THE TEXT (plus 2x24 of indent), pushed to the left one after the other. The
// OK hint is no longer repeated: it goes ONCE to the summary line, on the
// right, only while focus is in this strip. The strip drops from 110 to 56
// and the grid rises from 354 to BIB_GRADE_Y_TITLES.
#define BIB_PICK_H      56.0f
#define BIB_PICK_RADIUS   28.0f
#define BIB_PICK_PADX   24.0f
#define BIB_PICK_GAP    12.0f
// Explicit margin on both sides of the dot: the font's space alone vanishes at
// three meters, and "Display·Artwork" becomes one stuck-together word. The dot stays
// the visual separator, not a comma nor a second label.
#define BIB_PICK_SEP_GAP 7.0f
// Where the titles/lists grid starts with the compact selectors: 302 + 56 +
// 32 of breathing room. The whole header moves down 90 px to free the top menu.
#define BIB_GRADE_Y_TITLES 390.0f

// LIST (the alternative display): one row per title, 2:3 poster on the
// left, title + rich meta in the middle and the RATING COLUMN on the right.
//
// THE HEIGHT WENT UP FROM 96 TO 168 (owner's photo, 21/09/2026). The 96 row had
// a 60x90 poster that at 3 m is a smudge, and the subtitle said only "Filme"
// for whoever came from the watchlist. With 168 a 96x144 poster fits (2:3, still
// legible as a poster and not as an icon), the title in TXT_COND_HEADLINE and a line
// of meta built from everything the CatItem already carries — and, only on the focused row,
// the synopsis on one line. 12 px separation between rows: the rows became
// surfaces with their own color and need a gap so as not to become a table.
//
// MEMORY: the poster requests tex_get_larg with the REAL 96. capOfWidth is
// ceil32(larg * escala * 1.25) with a floor of 128, so 96 (-> 120, floor 128)
// costs the SAME as the 60 from before: MEASURED at 48 KB per art against 363 KB for the
// grid poster. The row grew without costing a byte more.
#define BIB_LIN_H       168.0f
#define BIB_LIN_GAP      12.0f
#define BIB_LIN_STEP   (BIB_LIN_H + BIB_LIN_GAP)
#define BIB_LIN_MINI_W   96.0f
#define BIB_LIN_MINI_H  144.0f
#define BIB_LIN_PAD      12.0f
#define BIB_LIN_TX_GAP   24.0f    // from the poster to the text
// The row of a LIST (Listas mode in list display) has no poster nor
// meta: it stays at the 96 from before. Growing along just for symmetry would leave
// a text-only row floating in 168 px.
#define BIB_LL_H         96.0f
#define BIB_LL_STEP    112.0f
// THE RATING COLUMN, anchored on the right of the row. Fixed width: it is what makes the
// eye go down the column of numbers instead of hunting for the rating in each row. The group
// is the same seal as in the detail (NV_DETW2_IMDB_*), reused measure by measure.
#define BIB_COL_DIR      30.0f    // margin between the column and the row's edge
// THE CHEVRON "›" at the right corner of the FOCUSED row, in place of the dash that
// used to be on every row without a rating. The dash held the column, but the owner read it
// as "a lost –": a sign of absence repeated on half the rows
// becomes noise. The column stays aligned because the chevron's space is
// RESERVED on every row; it is only drawn on the focused one, where it answers "OK
// opens". Without a rating the column stays empty — with a 168 px row and full meta,
// empty there reads as "no rating", no longer as a hole.
#define BIB_CHEV_W       22.0f
// Resume progress bar. Appears ONLY when there is progress — see the note
// in the drawing about why it does not reserve a column and the rating does.
#define BIB_COL_PROG_W  132.0f
#define BIB_COL_PROG_H    8.0f
#define BIB_COL_PROG_GAP 44.0f

// LIST CARD (the Listas mode in poster display): FIVE per row.
// (1728 - 4*24)/5 = 326.4, rounded to 326.
//
// THERE WERE FOUR OF 414x200 and the owner asked "could show more lists": six
// lists took two thirds of the screen and the bottom third stayed black. Density
// here was NOT shrinking everything by 20% — it was deciding what a list card needs
// in order to be CHOSEN at three meters, and letting the count come out of that:
//
//   STAYED: the name (in up to TWO lines, because "Harry Potter e o Prisioneiro de
//          Azkaban" cut to "Harry Potter…" does not distinguish anything on a
//          Harry Potter shelf) and the size of the list with the owner.
//   LEFT:  the description. It came cut to two lines ALWAYS ending in an
//          ellipsis in the middle of a sentence — a sentence that never ends is
//          decoration, not information, and cost 60 px of height per card.
//   LEFT:  the Trakt wordmark repeated on EVERY card. When every piece of the
//          grid carries the same brand, the brand stops identifying anything
//          — and the "Fonte" selector right above already says where the grid came from.
//          It comes back ONLY where the grid is MIXED (the Fixadas tab), which is the only
//          place where it answers a question.
//
// MEASURED result in the 726 px usable area: 726/156 = 4.6 rows of 5 = 20
// visible cards, against 726/224 = 3.2 rows of 4 = 12. 67% more.
#define BIB_LC_COLS       5
#define BIB_LC_W        326.0f
#define BIB_LC_H        132.0f
#define BIB_LC_STEP    350.0f
#define BIB_LC_LINE    156.0f
// 16 and not 20, and the number came from a CALCULATION, not taste: the support line is
// anchored at the BASE of the card to form a column with its neighbors, and with pad 20
// plus two title lines (2x32 of line spacing) the top block invaded that
// base — the guard pushed the support 5 px down and the capture showed
// long-title cards with the support misaligned from the rest of the row.
// 16 + 64 + 8 + 25 + 16 = 129 fits in the 132 without the guard firing.
#define BIB_LC_PAD       16.0f
#define BIB_LC_BETWEEN     32.0f    // line spacing of the two-line title

// Where the grid starts in each state. With an open list there is no selector
// strip, so the grid rises.
#define BIB_GRADE_Y_IS_OPEN 354.0f

// "Salvos" = WANT TO WATCH, and it has TWO sources that land on the same mark
// (CatItem.inList): the Trakt watchlist, put there by discovery, and the
// ACCOUNT library (sync_pull_library), put there by account_lib.c.
// "Coleção" = I HAVE, and only Trakt has it. "Listas" = sets, not titles.
enum { MODE_SAVED, MODE_CLOUD, MODE_LISTS, BIB_N_MODES };
static const char *ROT_MODE[BIB_N_MODES] = { "Saved", "Collection", "Lists" };

// "Tipo" selector: the same values as the web.
enum { KIND_ALL, KIND_MOVIE, KIND_SERIES, BIB_N_KINDS };
static const char *ROT_KIND[BIB_N_KINDS] = { "All", "Movies", "TV Shows" };
// Seletor "Ordenar".
// ORD_RELEASED: what came out last first, a movie by its release and a show by
// its latest episode (release.h).
enum { ORD_ADDED, ORD_RELEASED, ORD_TITLE, ORD_YEAR, BIB_N_ORD };
static const char *ROT_ORD[BIB_N_ORD] = { "List order", "Recently released",
                                          "Title: A to Z", "Year: newest first" };
// In Saved the first order is by date: what was saved last comes first,
// wherever it was saved (Roro, 2026-12-22).
#define ROT_ORD_SAVED "Recently saved"
// "Exibição" selector.
// VIS_STAGE (2.26, the 2.0 look only): the title in focus large on the left, four posters
// across on the right. On the file it takes the 0 the wall had, so it is what everybody gets.
enum { VIS_STAGE, VIS_LIST, VIS_POSTER, BIB_N_VIS };
static const char *ROT_VIS[BIB_N_VIS] = { "Big picture", "List", "Posters" };
static int visNow(void);        // the one on the screen: the older looks have no big picture
// "Fonte" selector, in Listas mode. "Públicas" is the search — it lives on the same
// wheel because it is one more origin of lists, not a separate place.
enum { SOURCE_TRAKT, SOURCE_SIMKL, SOURCE_NUVIO, SOURCE_PINNED, SOURCE_PUB, BIB_N_SOURCES };
static const char *ROT_SOURCE[BIB_N_SOURCES] =
  { "Trakt", "Simkl", "Nuvio", "Pinned", "Public" };

// Which grid the focus is in. It is not one more mode: it is the same Listas mode with an
// open list on top.
enum { EST_TITLES, EST_LISTS, EST_ITEMS };

static int mode = MODE_SAVED;
static int kind = KIND_ALL;
static int order = ORD_ADDED;
static int display = VIS_STAGE;
static int source2 = SOURCE_TRAKT;
static int pickSel = 0;          // which of the selectors is in focus (nPick)
// The selectors of Saved and Collection, in the order they are in: what narrows the list
// first, then its order and how it looks.
enum { P_TYPE, P_GENRE, P_LENGTH, P_SORT, P_HIDE, P_SHOW, N_PICKS };
static int genreSel = -1;        // showcase_genre(), -1 = any
static int lengthSel;            // LENGTH[], 0 = any
static const struct { const char *name; int from, to; } LENGTH[] = {   // minutes, `to` is still in
  { "Any", 0, 0 }, { "Up to 30 min", 1, 30 }, { "Up to 1 hour", 1, 60 }, { "Up to 1 h 30 min", 1, 90 },
  { "Up to 2 hours", 1, 120 }, { "Over 2 hours", 121, 9999 } };
#define N_LENGTH ((int)(sizeof LENGTH / sizeof LENGTH[0]))
// The choices of Genre and Length open under their selector: too many to go through one by one.
#define BIB_CHOICES 20
static int   menuOf = -1, menuDrawn, menuAt, nMenu;
static struct { int value, n; } menuIt[BIB_CHOICES];
static float menuA, menuF[BIB_CHOICES];

static LstList is_open_f;          // lista aberta (EST_ITEMS)
static int  hasIsOpen;
static char isOpenMedia[8] = "MOVIE";
static int  actionSel = 0;
static char message[160];         // response to an action ("Fixada", the reason for the no)
static float messageUntil;

// Visible indices. >= 0 is a CATALOG index; < 0 is a title from the LOCAL
// saved list that is not in the catalog now, encoded as -(index + 1) in
// saved_item(). See itemFilter.
static int filter[CAT_MAX + SAVED_MAX];
static int nFilter = 0;
static int totalMode = 0;
static Focus focus;
static float animMode[BIB_N_MODES];
static float animPick[N_PICKS];
static float animFocus[BIB_MAX_LINES][NV_BIB_COLUMNS];
// Art arriving, the same as the home (reveal.h): one record per grid cell.
static RevealArt revArt[BIB_MAX_LINES][NV_BIB_COLUMNS];
static float scrollY = 0.0f;
// Speed of the scroll's 2nd-order spring (anim_spring2): soft start and
// exponential tail, the SAME curve the home measures. The 1st-order one that was
// here started at maximum speed and the first frame already jumped 12%.
static float velY = 0.0f;
static int quit = 0, request = -1;
static int nCells = 0;         // cells of the grid in the current state
static Uint32 okSince;            // OK is down on a cell of the grid
static unsigned searchIsOpen;     // 1 while the search keyboard is on screen

// Account state. The true list is Trakt's, which marks
// ci->inList/inCollection ON THE ITEM — there is no longer a per-index table here: the
// catalog is rebuilt from the network and a stored index points to another title
// on the next round. `comprado` survives because there is no source for it yet.
static char bought[CAT_MAX];

// ---------------------------------------------------------------- preferencia

// THE DISPLAY CHOICE IS PER PROFILE, like fileirasui-p<N>.txt and agenda-p<N>.txt.
// Whoever switches profile on the "Quem esta assistindo?" screen does not inherit the display
// of the other, and the file without suffix keeps serving whoever never chose a profile.
static int prefProfile = -1;
// Trakt's last answer about the collection was "empty" (TRAKT_COL_EMPTY). Kept
// on disk so the tab does not show for a few seconds and vanish on every start.
static int colEmpty;
static const char *filePref(void) {
  static char name_str[64];
  int p = profiles_active();
  if (p <= 0) { snprintf(name_str, sizeof name_str, "bibliotecaui.txt"); return name_str; }
  snprintf(name_str, sizeof name_str, "bibliotecaui-p%d.txt", p);
  return name_str;
}
// HIDE WHAT IS NOT OUT YET, chosen in the Library's own bar. The account carries
// the same choice (hideUnreleasedContent) and re-applies it on every sync, which
// would undo the one made here; so only a CHANGE there is followed.
static int hideComing, hideSeen;

static void readPref(void) {
  char *b;
  int p = profiles_active();
  if (p == prefProfile) return;
  prefProfile = p;
  display = VIS_STAGE;
  colEmpty = 0;
  hideComing = hideSeen = 0;
  b = data_read(filePref());
  if (!b) return;
  { const char *s = strstr(b, "exibicao\t");
    if (s) { display = atoi(s + 9); if (display < 0 || display >= BIB_N_VIS) display = VIS_STAGE; }
    s = strstr(b, "colecaoVazia\t");
    if (s) colEmpty = atoi(s + 13) != 0;
    s = strstr(b, "ocultarNaoLancados\t");
    if (s) hideComing = atoi(s + 19) != 0;
    s = strstr(b, "naoLancadosConta\t");
    if (s) hideSeen = atoi(s + 17) != 0; }
  free(b);
}
static void writePref(void) {
  char txt[240];
  snprintf(txt, sizeof txt,
           "# Exibicao da Biblioteca neste perfil. 0 = imagem grande, 1 = lista, 2 = cartazes.\n"
           "exibicao\t%d\ncolecaoVazia\t%d\n"
           "ocultarNaoLancados\t%d\nnaoLancadosConta\t%d\n",
           display, colEmpty, hideComing, hideSeen);
  data_write(filePref(), txt);
}

// THE COLLECTION TAB HIDES WHEN TRAKT SAYS THE COLLECTION IS EMPTY (Roro,
// 2026-12-22). Only on a real empty answer: with Trakt unlinked or not
// answering the tab stays. It never vanishes from under the focus either, so
// whoever is on it leaves first.
static void collectionFollow(void) {
  int st = trakt_collection_state(), empty = st == TRAKT_COL_EMPTY;
  if (st == TRAKT_COL_UNKNOWN || empty == colEmpty) return;
  readPref();
  colEmpty = empty;
  writePref();
}
static int modeVisible(int m) {
  return m != MODE_CLOUD || mode == MODE_CLOUD || !colEmpty || !trakt_active();
}
// The next visible tab in direction `d`, or the current one at the end.
static int modeStep(int d) {
  int m = mode + d;
  while (m >= 0 && m < BIB_N_MODES && !modeVisible(m)) m += d;
  return m >= 0 && m < BIB_N_MODES ? m : mode;
}

// ---------------------------------------------------------------- geometria

// THE CORNER RADIUS IS A FRACTION OF THE HEIGHT, not of the shorter side. CHECKED in
// FS_SDF (src/gfx.c): the fragment normalizes with `p = (uv - 0.5) * vec2(asp, 1.0)`, and the
// VERTICAL half-extent is always 0.5 — so `raio * h` is the radius in pixels,
// whatever the width. The comments in this repository that say
// "shorter side" are wrong; whatsnew11.c already recorded the same finding.
//
// WHAT THIS COST HERE, and it is not theoretical: the poster asked for `24.0f/268` (the
// WIDTH), which over 402 px of height gave a 36 px corner — half as much again as
// round as the web sheet demands. The list thumbnail asked for `8/64` and
// came out with 12. Two different shapes for the same intent, on the same screen.
static float radiusPx(float px, float w, float h) {
  float r;
  if (h <= 0.0f) return 0.0f;
  r = px / h;
  if (r > 0.5f) r = 0.5f;                     // vertical capsule is the maximum
  if (w > 0.0f && r > 0.5f * w / h) r = 0.5f * w / h;   // no more than half the width
  return r;
}

static int state(void);
static float bibX(void);
// THE BIG PICTURE BESIDE THE POSTERS (2.26, VIS_STAGE): smaller posters, four across at the
// right, without their names, which the left side says for the one in focus. Two whole rows
// fit under the selectors. Lists of lists and the older looks keep the wall.
#define BIB_LG_COLS      4
#define BIB_LG_W       200.0f
#define BIB_LG_H       300.0f
#define BIB_LG_STEP_X  224.0f
#define BIB_LG_STEP_Y  322.0f
#define BIB_LG_X       (NV_BIB_DIR - (BIB_LG_COLS - 1) * BIB_LG_STEP_X - BIB_LG_W)
#define BIB_LG_PICTURE 1380.0f     // it has dissolved by here
#define BIB_LG_BASE    660.0f      // the logo stands here
static int visNow(void) { return display == VIS_STAGE && !settings_three_places() ? VIS_POSTER : display; }
static int stageOn(void) { return display == VIS_STAGE && settings_three_places(); }
static int large(void)   { return stageOn() && state() != EST_LISTS; }
static float gradeX(void) { return large() ? BIB_LG_X : bibX(); }

static int state(void) {
  if (mode != MODE_LISTS) return EST_TITLES;
  return hasIsOpen ? EST_ITEMS : EST_LISTS;
}
// First focus row of the grid. With an open list there are no selectors.
static int gradeIni(void) { return state() == EST_ITEMS ? 1 : BIB_ROW_GRADE; }
// THE USABLE AREA COMES FROM THE RAIL (26/09, owner: "when the sidebar is in
// pinned mode it cuts the interface"). NV_BIB_X/NV_BIB_W are the web's measure with the bar
// COLLAPSED — 96 indent, 1728 usable. Pinned, the rail covers the first 144 px
// and the title, the tabs and the first column were born under it. Now everything
// starts from bibX() and the right edge stays at NV_BIB_DIR: the screen shrinks from the
// left, and what does not fit is a COLUMN, not a pixel.
static float bibX(void) {
  float x;
  settings_area_content(NV_BIB_X, NV_SCREEN_W - NV_BIB_DIR, &x, NULL);
  return x;
}
static float bibW(void) {
  float w;
  settings_area_content(NV_BIB_X, NV_SCREEN_W - NV_BIB_DIR, NULL, &w);
  return w;
}
// Posters: the poster stays at the measured 268 and one column goes (6 -> 5 with the rail
// fixed: 5 x 268 + 4 x 24 = 1436 in the 1584). Shrinking the poster to keep six
// would change the radius, the border and the art requested — and the owner already approved this size.
// List cards: stay FIVE and narrow (326 -> 297). The card is text
// in two lines, not art, and the density of five was his request (see
// BIB_LC_COLS).
static int columnsPoster(void) {
  if (large()) return BIB_LG_COLS;
  int n = (int)((bibW() + NV_BIB_CARD_GAP) / (NV_BIB_CARD_W + NV_BIB_CARD_GAP));
  return n < 1 ? 1 : n > NV_BIB_COLUMNS ? NV_BIB_COLUMNS : n;
}
static float widthCardList(void) {
  float w = (bibW() - (BIB_LC_COLS - 1) * (BIB_LC_STEP - BIB_LC_W)) / BIB_LC_COLS;
  return w < BIB_LC_W ? w : BIB_LC_W;
}
static int columns(void) {
  if (display == VIS_LIST) return 1;
  return state() == EST_LISTS ? BIB_LC_COLS : columnsPoster();
}
static float stepColumn(void) {
  if (large()) return BIB_LG_STEP_X;
  return state() == EST_LISTS ? widthCardList() + (BIB_LC_STEP - BIB_LC_W)
                                : (NV_BIB_CARD_W + NV_BIB_CARD_GAP);
}
// THE ROW HEIGHT IS THE SCROLL'S: heightLine/stepLine are the SINGLE source
// for the drawing loop and for the scrollY calculation in library_update.
// A title row (168) and a list row (96) do not have the same height,
// and that is why the list display asks for the state.
// The source line under the title, in Saved with posters (see drawSource).
#define BIB_SOURCE_H 36.0f
static float sourceH(void) {
  return state() == EST_TITLES && mode == MODE_SAVED && display != VIS_LIST
           ? BIB_SOURCE_H : 0.0f;
}
static float heightLine(void) {
  if (display == VIS_LIST) return state() == EST_LISTS ? BIB_LL_H : BIB_LIN_H;
  if (state() == EST_LISTS) return BIB_LC_H;
  if (large()) return BIB_LG_H;
  // poster + gap + titulo (32/500, lh 1.18 -> 37.8)
  return NV_BIB_POSTER_H + NV_BIB_TITLE_GAP + 37.8f + sourceH();
}
static float stepLine(void) {
  if (display == VIS_LIST) return state() == EST_LISTS ? BIB_LL_STEP : BIB_LIN_STEP;
  if (state() == EST_LISTS) return BIB_LC_LINE;
  if (large()) return BIB_LG_STEP_Y;
  return NV_BIB_LINE_STEP + sourceH();
}
static float gradeY(void) {
  return state() == EST_ITEMS ? BIB_GRADE_Y_IS_OPEN : BIB_GRADE_Y_TITLES;
}
static int nLines(void) { return (nCells + columns() - 1) / columns(); }

static int ehSeries(const CatItem *ci) {
  return ci && (!strcmp(ci->kind, "series") || ci->nSeasons > 0
                || ci->season > 0);
}

// ---------------------------------------------------------------- montagem

// How many cells the grid of the current state has. The three sources are different and
// this is where they meet, so the focus map and the scroll are one.
static int countCells(void) {
  int n;
  if (state() == EST_TITLES) return nFilter;
  if (state() == EST_LISTS)  return lst_n();
  n = lst_items_n();
  return n > LST_ITEMS_MAX * 8 ? LST_ITEMS_MAX * 8 : n;
}

// Rebuilds the focus map. Called on every change of mode, source, type, order,
// display — and when the network adds items —, because the number of columns of the
// last row changes with the filter and a focus pointing to a column that does not
// exist anymore draws an empty rectangle.
// Columns with which the focus map was built. The fixed rail changes columns() from
// outside this screen (the option lives in Ajustes); library_update compares and
// rebuilds the map, otherwise the 5-wide grid would walk with the 6-wide navigation.
static TitleStage stage;
static int lastCell;              // whom the big picture speaks of while the focus is above the grid
static int ncMap = 0;
static int nPick(void);
static void remap(int preserve) {
  int lines, cols[FOCUS_MAX_ROWS], r, ini = gradeIni(), nc = columns();
  ncMap = nc;
  int fBefore = focus.row, cBefore = focus.column;
  nCells = countCells();
  lines = nLines();
  if (lines > FOCUS_MAX_ROWS - ini) lines = FOCUS_MAX_ROWS - ini;
  if (state() == EST_ITEMS) cols[0] = 3;          // as tres acoes
  else { cols[BIB_ROW_MODE] = BIB_N_MODES; cols[BIB_ROW_PICK] = nPick(); }
  for (r = 0; r < lines; r++) {
    int rest = nCells - r * nc;
    cols[ini + r] = rest > nc ? nc : rest;
  }
  focus_start(&focus, ini + lines, cols);
  if (preserve && fBefore < ini + lines) {
    focus.row = fBefore;
    focus.column = cBefore < focus.nColumns[fBefore] ? cBefore
                                                 : focus.nColumns[fBefore] - 1;
    if (focus.column < 0) focus.column = 0;
    // DOES NOT RESET THE ANIMATIONS when focus is preserved. remap(1) is called on
    // EVERY frame in which the network adds items; resetting there made the focused
    // poster's spring restart with every page that arrived, and the focus blinked
    // while the list loaded.
    return;
  }
  lastCell = 0;
  scrollY = 0.0f; velY = 0.0f;
  memset(animFocus, 0, sizeof animFocus); memset(revArt, 0, sizeof revArt);
}

// The item at a position of `filtro`. A local saved item outside the catalog becomes a
// CatItem assembled in `tmp` from what the local list stored (title, poster,
// meta), the same way as the item of an open list (lst_item).
static const CatItem *itemFilter(int v, CatItem *tmp) {
  const SavedItem *s;
  if (v >= 0) return cat_item(v);
  s = saved_item(-v - 1);
  if (!s || !tmp) return NULL;
  memset(tmp, 0, sizeof *tmp);
  snprintf(tmp->imdb, sizeof tmp->imdb, "%s", s->id);
  snprintf(tmp->kind, sizeof tmp->kind, "%s", s->kind);
  snprintf(tmp->title_text, sizeof tmp->title_text, "%s", s->title_text);
  snprintf(tmp->poster, sizeof tmp->poster, "%s", s->poster);
  snprintf(tmp->meta, sizeof tmp->meta, "%s", s->meta);
  tmp->rating = s->rating;
  tmp->inList = 1;
  art_metahub_fill(tmp);
  return tmp;
}
// Only the sort keys, WITHOUT assembling a CatItem: the sort compares O(n^2)
// times and assembling 15 KB per comparison would cost gigabytes of memset.
static const char *titleFilter(int v) {
  const CatItem *c; const SavedItem *s;
  if (v >= 0) { c = cat_item(v); return c ? c->title_text : ""; }
  s = saved_item(-v - 1); return s ? s->title_text : "";
}
static const char *metaFilter(int v) {
  const CatItem *c; const SavedItem *s;
  if (v >= 0) { c = cat_item(v); return c ? c->meta : ""; }
  s = saved_item(-v - 1); return s ? s->meta : "";
}
static int ehSeriesSaved(const SavedItem *s) {
  return s && !strcmp(s->kind, "series");
}

// 1 when an already COUNTED catalog item is the same title as `id`. Looks at the
// counted ones, and not only those in `filtro`: the type selector hides some, and the
// mode's counter must not count the same title twice either.
static int counted[CAT_MAX];
static int nCounted;
static int alreadyNoFilter(const char *id) {
  int i;
  if (!id || !id[0]) return 0;
  for (i = 0; i < nCounted; i++) {
    const CatItem *c = cat_item(counted[i]);
    if (c && saved_same_title(c->imdb, id)) return 1;
  }
  return 0;
}

static const char *idFilter(int v) {
  const CatItem *c; const SavedItem *s;
  if (v >= 0) { c = cat_item(v); return c ? c->imdb : ""; }
  s = saved_item(-v - 1); return s ? s->id : "";
}

// The account's entry for a title, unless it was unsaved here after getting in.
static const AccountLibItem *accountOf(const char *id) {
  long long gone = saved_removed_ms(id);
  int i;
  for (i = 0; i < account_lib_n(); i++) {
    const AccountLibItem *s = account_lib_item(i);
    if (saved_same_title(s->id, id)) return gone > s->addedMs ? NULL : s;
  }
  return NULL;
}
// When the title was last saved (epoch ms); 0 = nobody says. The later of Trakt's
// date and this TV's; the account's only when neither has the title. A library
// copied into the Nuvio account in one go carries the date of the copy, and it
// threw old titles in among the ones just saved.
static long long savedMs(const char *id) {
  long long ms = trakt_watchlist_ms(id);
  const AccountLibItem *acc;
  int i;
  for (i = 0; i < saved_n(); i++) {
    const SavedItem *s = saved_item(i);
    if (!saved_same_title(s->id, id)) continue;
    if (s->whenS * 1000LL > ms) ms = s->whenS * 1000LL;
    break;
  }
  if (ms > 0) return ms;
  acc = accountOf(id);
  return acc ? acc->addedMs : 0;
}
// Is the title out, and since when. `v` is an entry of filter[].
static RelState releaseFilter(int v, char day[12]) {
  return release_of(idFilter(v), metaFilter(v), day);
}
// The day of the latest release as a number that sorts: 20261220, a bare year as
// 20190000. Not known goes after the known ones, and what is coming goes last.
static long long releasedKey(int v) {
  char day[12];
  RelState st = releaseFilter(v, day);
  int y = 0, m = 0, d = 0;
  if (st == REL_COMING) return -1;
  if (st == REL_UNKNOWN || sscanf(day, "%d-%d-%d", &y, &m, &d) < 1) return 0;
  return y * 10000LL + m * 100 + d;
}
// Newest first. Titles without a date go last, in the order they came.
static void sortByDate(void) {
  static long long when[CAT_MAX + SAVED_MAX];
  int i, j;
  for (i = 0; i < nFilter; i++)
    when[i] = order == ORD_RELEASED ? releasedKey(filter[i]) : savedMs(idFilter(filter[i]));
  for (i = 1; i < nFilter; i++) {
    long long w = when[i];
    int v = filter[i];
    for (j = i - 1; j >= 0 && when[j] < w; j--) {
      when[j + 1] = when[j]; filter[j + 1] = filter[j];
    }
    when[j + 1] = w; filter[j + 1] = v;
  }
}

// WHAT A CHOICE CHANGES FADES INTO THE NEW RESULT (2.0.5, Roro: "too snappy compared
// with the rest"): a filter, the order, another tab, a list opened or closed. From `y`
// down, so what stays above does not even take part. Call it before the change.
// Not while the grid scrolls: the old picture would stand still over it.
static Uint32 drawnEm;
static void fadeFrom(float y) {
  if (!drawnEm || SDL_GetTicks() - drawnEm > 100u || fabsf(velY) > 60.0f) return;
  if (stageOn()) y = 0.0f;               // the picture is behind all of it
  app_snap_area(0.0f, y, NV_SCREEN_W, NV_SCREEN_H - y);
}
#define BIB_FADE_PICKS (NV_BIB_PICK_Y - 14.0f)

// GENRE AND LENGTH (Roro, 2026-12-24). Most saved titles come as an id and a name, so what
// the catalog does not say is asked of about.c, and the list fills in as the answers come.
static struct { int v; unsigned genres; int minutes; } base[CAT_MAX + SAVED_MAX];   // before these two
static int nBase;
static unsigned seenAbout;
static void factsOf(int i) {
  const CatItem *c = base[i].v >= 0 ? cat_item(base[i].v) : NULL;
  const SavedItem *s = c ? NULL : saved_item(-base[i].v - 1);
  const char *id = idFilter(base[i].v), *own = c ? strstr(c->genre_name, "\xc2\xb7") : NULL;
  TitleAbout a;
  int g;
  about_get(id, &a);
  base[i].genres = 0;
  for (g = 0; showcase_genre(g) && g < 32; g++)
    if (showcase_genre_of(g, a.genres) || (own && showcase_genre_of(g, own))) base[i].genres |= 1u << g;
  base[i].minutes = a.minutes ? a.minutes : about_minutes(metaFilter(base[i].v));
  if (!base[i].genres || !base[i].minutes) about_ask(id, c ? c->kind : s ? s->kind : "movie", 0, 0);
}
static int genreFits(int i, int g) { return g < 0 || (base[i].genres >> g & 1u); }
static int lengthFits(int i, int l) { return !l || (base[i].minutes >= LENGTH[l].from && base[i].minutes <= LENGTH[l].to); }
static void take(int v) {                // a title that passes every other choice
  if (nBase < (int)(sizeof base / sizeof base[0])) { base[nBase].v = v; factsOf(nBase); nBase++; }
}

// Rebuilds the visible list of TITLES (Salvos and Coleção modes).
static int nComing;   // how many the "Unreleased: Hidden" choice left out
static void rebuild(void) {
  char day[12];
  int n = cat_n();
  if (n > CAT_MAX) n = CAT_MAX;
  nFilter = 0;
  totalMode = 0;
  nCounted = 0;
  nComing = 0;
  nBase = 0;
  seenAbout = about_gen();
  for (int i = 0; i < n; i++) {
    const CatItem *ci = cat_item(i);
    if (!ci) continue;
    // "Salvos" = WANT TO WATCH (Trakt watchlist). "Coleção" = I HAVE.
    //
    // The two modes showed almost the SAME list: both included ci->inList,
    // so switching pills practically changed nothing and the two had no
    // reason to exist. The split is now Trakt's own, which separates
    // watchlist (what one intends to watch) from collection (what one owns) — they are
    // different questions and each pill answers one.
    //
    // And it reads from the ITEM, no longer from the inList[] vector indexed by position. That
    // vector was a known and documented mistake: the catalog is REBUILT from the
    // network on every discovery, so position 3 today is another title tomorrow —
    // the "saved" mark migrated by itself to a movie nobody saved.
    int enters = (mode == MODE_SAVED) ? ci->inList
                                      : (ci->inCollection || bought[i]);
    if (!enters) continue;
    // ONE POSTER PER TITLE. The same title lives in several rows, each one
    // with its own marked copy, and the series with progress has id "tt123:1:2"
    // next to the "tt123" of the watchlist — the grid showed the title twice. The
    // rule is that of saved_same_title, the same as the Saved panel's.
    if (alreadyNoFilter(ci->imdb)) continue;
    // Saved = want to watch: a series Trakt says is fully watched is done.
    if (mode == MODE_SAVED && ehSeries(ci) && trakt_series_done(ci->imdb)) continue;
    if (nCounted < CAT_MAX) counted[nCounted++] = i;
    totalMode++;
    if (kind == KIND_MOVIE && ehSeries(ci)) continue;
    if (kind == KIND_SERIES && !ehSeries(ci)) continue;
    if (hideComing && releaseFilter(i, day) == REL_COMING) { nComing++; continue; }
    take(i);
  }
  // THE LOCAL SAVED ITEMS THAT THE CATALOG DOES NOT HAVE. saved_apply_catalog only MARKS
  // whoever is in the catalog, on purpose (it does not inflate the catalog with 15 KB per
  // title); but that is why the title saved ON THIS TV vanished from the Library
  // as soon as discovery republished the catalog without it — "what I add
  // now does not show up" (issue from Owlphibia29). The Saved panel already drew
  // from the local list; the Library now does too. Newest first: the local
  // list is in insertion order, and whoever just saved looks for what they saved.
  if (mode == MODE_SAVED) {
    for (int k = saved_n() - 1; k >= 0; k--) {
      const SavedItem *s = saved_item(k);
      if (!s || !s->id[0] || cat_index_by_imdb(s->id) >= 0) continue;
      if (ehSeriesSaved(s) && trakt_series_done(s->id)) continue;
      totalMode++;
      if (kind == KIND_MOVIE && ehSeriesSaved(s)) continue;
      if (kind == KIND_SERIES && !ehSeriesSaved(s)) continue;
      if (hideComing && releaseFilter(-k - 1, day) == REL_COMING) { nComing++; continue; }
      take(-k - 1);
    }
  }
  for (int i = 0; i < nBase; i++)
    if (genreFits(i, genreSel) && lengthFits(i, lengthSel)) filter[nFilter++] = base[i].v;

  if (order == ORD_RELEASED || (order == ORD_ADDED && mode == MODE_SAVED)) sortByDate();
  // Insertion sort — it is a few dozen items, once per switch.
  if (order == ORD_TITLE || order == ORD_YEAR) {
    for (int i = 1; i < nFilter; i++) {
      int v = filter[i], j = i - 1;
      while (j >= 0) {
        int bigger;
        if (order == ORD_TITLE)
          bigger = strcmp(titleFilter(filter[j]), titleFilter(v)) > 0;
        else /* ORD_YEAR, decrescente */
          bigger = strcmp(metaFilter(filter[j]), metaFilter(v)) < 0;
        if (!bigger) break;
        filter[j + 1] = filter[j]; j--;
      }
      filter[j + 1] = v;
    }
  }
  remap(0);
}

// THE LIST CHANGES UNDER THE PERSON WITHOUT MOVING THEM. A title unsaved on its
// page, a sync that finished: the focus stays on the same title, or, when that
// one left, on the one that took its place. `anchorId` is the focused title as of
// the last frame, because after a catalog swap filter[] points elsewhere.
static char anchorId[64];
static unsigned seenCat, seenItems, seenSaved, seenDates;
static Uint32 seenWhen;
// The DATES also order the list, and they arrive after the marks: the cached
// catalog brings the titles, Trakt and the account their dates seconds later.
static unsigned datesGen(void) { 
  return trakt_watchlist_gen() + account_lib_revision() + (unsigned)schedule_version(); }
static void seenNow(void) {
  seenDates = datesGen();
  seenCat = cat_revision(); seenItems = cat_revision_items();
  seenSaved = saved_revision(); seenWhen = SDL_GetTicks();
}
static void anchorRecord(void) {
  int i = (focus.row - BIB_ROW_GRADE) * columns() + focus.column;
  if (state() != EST_TITLES) return;
  if (focus.row < BIB_ROW_GRADE || i < 0 || i >= nFilter) { anchorId[0] = 0; return; }
  snprintf(anchorId, sizeof anchorId, "%s", idFilter(filter[i]));
}
static void rebuildKeep(void) {
  int row2 = focus.row, col2 = focus.column, nc = columns(), i, at = -1, last = lastCell;
  float sy = scrollY, vy = velY;
  rebuild();
  seenNow();
  if (last < nFilter) lastCell = last;
  if (row2 < BIB_ROW_GRADE) { focus.row = row2; focus.column = col2; return; }
  if (nFilter < 1) { focus.row = BIB_ROW_PICK; focus.column = pickSel; return; }
  for (i = 0; i < nFilter && at < 0 && anchorId[0]; i++)
    if (saved_same_title(idFilter(filter[i]), anchorId)) at = i;
  if (at < 0) at = (row2 - BIB_ROW_GRADE) * nc + col2;
  if (at >= nFilter) at = nFilter - 1;
  if (at >= BIB_MAX_LINES * nc) at = BIB_MAX_LINES * nc - 1;
  focus.row = BIB_ROW_GRADE + at / nc;
  focus.column = at % nc;
  scrollY = sy; velY = vy;
  // The ring is already there: it does not grow again on a list that only shifted.
  if (at / nc < BIB_MAX_LINES && at % nc < NV_BIB_COLUMNS) animFocus[at / nc][at % nc] = 1.0f;
  anchorRecord();
}
// Follows the catalog and the saved list. A swapped catalog invalidates filter[]
// at once; marks and progress change in bursts, so those wait half a second.
static void followSources(void) {
  int facts = (genreSel >= 0 || lengthSel) && about_gen() != seenAbout && SDL_GetTicks() - seenWhen > 700u;
  if (state() != EST_TITLES || cat_n() < 1) return;
  if (!facts && cat_revision() == seenCat && saved_revision() == seenSaved &&
      datesGen() == seenDates &&
      (cat_revision_items() == seenItems || SDL_GetTicks() - seenWhen < 500u)) return;
  fadeFrom(BIB_FADE_PICKS);
  rebuildKeep();
}

// Asks the lists module for the chosen source. Each one costs at most ONE
// network request (see lists.h).
static void requestSource(void) {
  switch (source2) {
    case SOURCE_TRAKT:   lst_request(LST_TRAKT); break;
    case SOURCE_SIMKL:   lst_request(LST_SIMKL); break;
    case SOURCE_NUVIO:   lst_request(LST_NUVIO); break;
    case SOURCE_PINNED: lst_request_pinned();  break;
    default:            lst_fetch("");       break;   // tendencias
  }
  remap(0);
}

static int started, startedProfile;
int library_start(void) {
  // Zeroed ONCE per process, and not on every entry. The Type and Sort chosen
  // stay for the session too: picking "Movies" again on every visit was a chore.
  if (!started || startedProfile != profiles_active()) { kind = KIND_ALL; order = ORD_ADDED; genreSel = -1; lengthSel = 0; }
  startedProfile = profiles_active();
  if (!started) {
    memset(bought, 0, sizeof bought);
    started = 1;
  }
  prefProfile = -1;
  readPref();
  title_stage_reset(&stage);
  lst_start();
  mode = MODE_SAVED;
  pickSel = 0; hasIsOpen = 0; actionSel = 0; message[0] = 0; messageUntil = 0.0f;
  searchIsOpen = 0;
  menuOf = -1; menuA = 0.0f;
  memset(animMode, 0, sizeof animMode);
  memset(animPick, 0, sizeof animPick);
  quit = 0; request = -1; okSince = 0;
  rebuild();
  seenNow(); anchorId[0] = 0;
  // Focus is born on the modes bar: whoever enters is still choosing the cut.
  focus.row = BIB_ROW_MODE;
  focus.column = mode;
  return 1;
}

void library_open_lists(void) {
  mode = MODE_LISTS; menuOf = -1;
  if (pickSel >= nPick()) pickSel = nPick() - 1;
  requestSource();
  focus.row = BIB_ROW_MODE; focus.column = mode;
}

void library_end(void) { }

int library_in_list(int i) {
  // The truth is the ITEM's mark, which discovery fills with the Trakt
  // watchlist. The per-index vector that answered here pointed to another title
  // as soon as the catalog was rebuilt.
  const CatItem *c = cat_item(i);
  return c ? c->inList : 0;
}
int library_bought(int i) { return (i >= 0 && i < CAT_MAX) ? bought[i] : 0; }
void library_toggle_list(int i) {
  // Only rebuilds the list. Whoever flips the mark is cat_set_in_list, at the same
  // point that talks to Trakt (app.c) — having TWO owners of the same state was
  // what left the library disagreeing with the detail's "+" button.
  (void)i;
  if (mode != MODE_LISTS) rebuildKeep();
}

int library_wants_quit(void) { int v = quit; quit = 0; return v; }

int library_asked_open(int *indexCatalog) {
  if (request < 0) return 0;
  if (indexCatalog) *indexCatalog = request;
  request = -1;
  return 1;
}

// ---------------------------------------------------------------- acoes

static void say(const char *s) {
  snprintf(message, sizeof message, "%s", s ? s : "");
  messageUntil = 4.0f;
}

// OK on an item coming from a LIST. It is not in the catalog: whoever opens the
// detail needs an index in cat_item(), so either it already exists (same imdb) or
// it goes in at the end. It is the same path as the actor filmography and "Mais como este".
static int indexItemDaList(int i) {
  CatItem it;
  int idx;
  if (!lst_item(i, &it) || !it.imdb[0]) return -1;
  idx = cat_index_by_imdb(it.imdb);
  return idx >= 0 ? idx : cat_append(&it);
}

// How many selectors the bar has: "Unreleased" is about titles, not lists.
static int nPick(void) { return mode == MODE_LISTS ? 3 : N_PICKS; }

static void toggleDisplay(void) {
  fadeFrom(settings_three_places() ? 0.0f : BIB_FADE_PICKS);    // the big picture comes or goes
  display = display == VIS_LIST ? VIS_STAGE
          : display == VIS_STAGE && settings_three_places() ? VIS_POSTER : VIS_LIST;
  writePref();
  remap(0);
}

// Where the list of lists was when one was opened, and Back returns to.
static int   listsAt;
static float listsScroll;
static void closeIsOpen(void) {
  fadeFrom(0.0f);
  hasIsOpen = 0;
  // The message was for the action done INSIDE the list ("Adicionada à Home"). Leaving it
  // alive in the list of lists makes it look like a response to what the person did now —
  // it appeared like this in the capture, over the Simkl tab.
  message[0] = 0; messageUntil = 0.0f;
  remap(0);
  // Back on the list it came from, not on the first one.
  { int nc = columns(), at = listsAt < nCells ? listsAt : nCells - 1;
    if (at < 0) at = 0;
    focus.row = BIB_ROW_GRADE + at / nc;
    focus.column = at % nc;
    if (focus.row >= focus.nRows) { focus.row = BIB_ROW_GRADE; focus.column = 0; }
    else {
      scrollY = listsScroll;
      if (at / nc < BIB_MAX_LINES && at % nc < NV_BIB_COLUMNS) animFocus[at / nc][at % nc] = 1.0f;
    } }
}

static void openList(int i) {
  const LstList *l = lst_list(i);
  if (!l) return;
  fadeFrom(0.0f);
  listsAt = i; listsScroll = scrollY;
  is_open_f = *l;
  snprintf(isOpenMedia, sizeof isOpenMedia, "%s",
           l->media[0] ? l->media : "MOVIE");
  hasIsOpen = 1;
  actionSel = 0;
  message[0] = 0;
  lst_open(&is_open_f, isOpenMedia);
  remap(0);
  focus.row = 0;
  focus.column = 0;
}

static void runAction(int a) {
  const char *because = "";
  if (!hasIsOpen) return;
  if (a == 0) {
    say(lst_toggle_pinned(&is_open_f) ? "Pinned to Library"
                                       : "Removed from Library");
    return;
  }
  if (a == 1) {
    if (!lst_accepts_home(&is_open_f, &because)) { say(because); return; }
    say(lst_toggle_home(&is_open_f) ? "Added to Home"
                                     : "Removed from Home");
    return;
  }
  // TYPE. A Trakt list opens with everything and the switch narrows it. Simkl
  // separates /sync/all-items/movies from /shows, so there it is one or the other.
  fadeFrom(NV_BIB_MODE_Y - 14.0f);
  snprintf(isOpenMedia, sizeof isOpenMedia, "%s",
           !strcasecmp(isOpenMedia, "ALL") ? "MOVIE"
         : !strcasecmp(isOpenMedia, "MOVIE") ? "TV"
         : is_open_f.source2 == LST_TRAKT ? "ALL" : "MOVIE");
  lst_open(&is_open_f, isOpenMedia);
  remap(0);
}

// ---------------------------------------------------------------- choices
static const char *choiceName(int of, int value) {
  return of == P_LENGTH ? (value ? LENGTH[value].name : "Any length") : value < 0 ? "Any genre" : showcase_genre(value);
}
static void menuAdd(int value, int n, int chosen) {
  int any = value == (menuOf == P_GENRE ? -1 : 0);       // the way back is always there
  if (nMenu >= BIB_CHOICES || (!n && !chosen && !any)) return;   // nothing under it: not a choice
  if (chosen) menuAt = nMenu;
  menuIt[nMenu].value = value; menuIt[nMenu++].n = n;
}
// How many titles each choice would leave, with the other ones as they are.
static void menuOpen(int of) {
  int i, k, n;
  for (i = 0; i < nBase; i++) factsOf(i);
  nMenu = menuAt = 0;
  menuOf = menuDrawn = of;
  if (of == P_GENRE)
    for (k = -1; k < 32 && (k < 0 || showcase_genre(k)); k++) {
      for (i = n = 0; i < nBase; i++) n += genreFits(i, k) && lengthFits(i, lengthSel);
      menuAdd(k, n, k == genreSel);
    }
  else
    for (k = 0; k < N_LENGTH; k++) {
      for (i = n = 0; i < nBase; i++) n += lengthFits(i, k) && genreFits(i, genreSel);
      menuAdd(k, n, k == lengthSel);
    }
  memset(menuF, 0, sizeof menuF);
  menuF[menuAt] = 1.0f;
}
static int menuRows(void) { return nMenu > 8 ? (nMenu + 1) / 2 : nMenu; }   // more than eight: two columns
static void menuEvent(const SDL_Event *e) {
  SDL_Keycode k = e->key.keysym.sym;
  int rows = menuRows(), r = menuAt % rows, c = menuAt / rows;
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE || k == SDLK_DELETE) menuOf = -1;
  else if (k == SDLK_UP)    { if (r) menuAt--; else if (!e->key.repeat) menuOf = -1; }
  else if (k == SDLK_DOWN)  { if (r < rows - 1 && menuAt + 1 < nMenu) menuAt++; }
  else if (k == SDLK_RIGHT) { if (menuAt + rows < nMenu) menuAt += rows; else if (!c && rows < nMenu) menuAt = nMenu - 1; }
  else if (k == SDLK_LEFT)  { if (c) menuAt -= rows; }
  else if ((k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) && !e->key.repeat) {
    int v = menuIt[menuAt].value;
    if (v != (menuOf == P_GENRE ? genreSel : lengthSel)) {
      fadeFrom(BIB_FADE_PICKS);
      if (menuOf == P_GENRE) genreSel = v; else lengthSel = v;
      rebuild();
      menuA = 0.0f;                      // it goes with the photograph
    }
    menuOf = -1;
    focus.row = BIB_ROW_PICK; focus.column = pickSel;
  }
}

// ---------------------------------------------------------------- eventos

// The grid's cell in focus, or -1 on the rows above it.
static int focusedCell(void) {
  int i = (focus.row - gradeIni()) * columns() + focus.column;
  return focus.row >= gradeIni() && i >= 0 && i < nCells ? i : -1;
}
static GfxRect rectFocus;         // the poster in focus as drawn
static float gridA;               // the grid has the focus: its other posters step back
static void openCell(int i, int menu) {
  int idx;
  if (i < 0) return;
  if (state() == EST_LISTS) { openList(i); return; }
  if (state() == EST_ITEMS) idx = indexItemDaList(i);
  else if (filter[i] >= 0) idx = filter[i];
  else {
    // Local saved item outside the catalog: goes at the end of it so the detail has an
    // index, the same path as indexItemDaList.
    CatItem it;
    const CatItem *ci = itemFilter(filter[i], &it);
    idx = ci ? cat_index_by_imdb(ci->imdb) : -1;
    if (ci && idx < 0) idx = cat_append(ci);
  }
  if (idx < 0) return;
  if (menu) {
    const CatItem *ci = cat_item(idx);
    if (display != VIS_LIST && ci) card_open_from(rectFocus, ci->poster, 24.0f);
    ctx_open(idx);
  }
  else request = idx;
}

static void eventIsOpen(SDL_Keycode k) {
  if (focus.row == 0) {
    if (k == SDLK_UP) { quit = 1; return; }
    if (k == SDLK_RIGHT && actionSel < 2) { actionSel++; focus.column = actionSel; return; }
    if (k == SDLK_LEFT  && actionSel > 0) { actionSel--; focus.column = actionSel; return; }
    if (k == SDLK_DOWN) { if (nCells) focus_move_grade(&focus, 0, 1); return; }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) runAction(actionSel);
    return;
  }
  if (k == SDLK_SPACE) { openCell(focusedCell(), 0); return; }
  if (k == SDLK_RIGHT)     focus_move_grade(&focus, 1, 0);
  else if (k == SDLK_LEFT) (void)focus_move_grade(&focus, -1, 0);
  else if (k == SDLK_DOWN) {
    focus_move_grade(&focus, 0, 1);
    // Reached the end of what was downloaded: asks for the next page. The module refuses
    // by itself when the previous one came back short.
    if (focus.row >= focus.nRows - 2) lst_items_more();
  } else if (k == SDLK_UP) {
    if (focus.row == 1) { focus.row = 0; focus.column = actionSel; }
    else focus_move_grade(&focus, 0, -1);
  }
}

void library_event(const SDL_Event *e) {
  // THE SEARCH KEYBOARD IS MODAL: while it is on screen, it keeps ALL
  // the keys. Letting the grid respond underneath was the defect the friend-code
  // search already had.
  if (keyboard_is_open()) { keyboard_event(e); return; }
  if (e->type != SDL_KEYDOWN && e->type != SDL_KEYUP) return;
  if (menuOf >= 0) { okSince = 0; if (e->type == SDL_KEYDOWN) menuEvent(e); return; }
  SDL_Keycode k = e->key.keysym.sym;
  // On the grid OK acts on release: held, it opens the title's menu (library_update).
  int ok = k == SDLK_RETURN || k == SDLK_KP_ENTER;
  if (e->type == SDL_KEYUP) {
    if (ok && okSince) { okSince = 0; openCell(focusedCell(), 0); }
    return;
  }
  if (ok && focusedCell() >= 0) {
    if (!okSince) { okSince = SDL_GetTicks(); if (!okSince) okSince = 1; }
    return;
  }
  okSince = 0;
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE) {
    // Inside a list, Back returns TO THE LIST OF LISTS before closing
    // the screen — the inverse of the movement that led there.
    if (hasIsOpen) closeIsOpen(); else quit = 1;
    return;
  }

  if (state() == EST_ITEMS) { eventIsOpen(k); return; }

  // Modes bar: left/right SWITCHES the mode, and switching rebuilds the focus
  // map. That is why the mode changes HERE and not through focus_move — calling the two in the
  // wrong order returned focus to column 0 on every movement.
  if (focus.row == BIB_ROW_MODE) {
    if (k == SDLK_UP) { quit = 1; return; }
    if ((k == SDLK_RIGHT || k == SDLK_LEFT) &&
        modeStep(k == SDLK_RIGHT ? 1 : -1) != mode) {
      fadeFrom(BIB_FADE_PICKS);
      mode = modeStep(k == SDLK_RIGHT ? 1 : -1);
      if (pickSel >= nPick()) pickSel = nPick() - 1;
      message[0] = 0;
      if (mode == MODE_LISTS) requestSource(); else rebuild();
      focus.row = BIB_ROW_MODE; focus.column = mode;
      return;
    }
    if (k == SDLK_DOWN || k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      focus.row = BIB_ROW_PICK; focus.column = pickSel;
    }
    return;
  }

  // Selector row: left/right walks BETWEEN the three; OK cycles the value of
  // the one in focus. The web opens a dropdown menu; on a D-pad, cycling on the selector itself
  // saves the round trip to the list.
  if (focus.row == BIB_ROW_PICK) {
    if (k == SDLK_RIGHT && pickSel < nPick() - 1) { pickSel++; focus.column = pickSel; return; }
    if (k == SDLK_LEFT  && pickSel > 0) { pickSel--; focus.column = pickSel; return; }
    if (k == SDLK_UP)   { focus.row = BIB_ROW_MODE; focus.column = mode; return; }
    if (k == SDLK_DOWN) { if (nCells) focus_move_grade(&focus, 0, 1); return; }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      if (mode == MODE_LISTS) {
        if (pickSel == 0) {
          fadeFrom(BIB_FADE_PICKS);
          source2 = (source2 + 1) % BIB_N_SOURCES;
          requestSource();
        } else if (pickSel == 1) toggleDisplay();
        else {
          // The third selector in Listas mode IS the public search. It opens the
          // typing modal the app already has (src/keyboard.c) instead of a
          // second grid of letters — see the note at the top of that file.
          // The source only becomes Public with a search: whoever closes the
          // keyboard stays on the lists they were seeing, under their own name.
          searchIsOpen = 1;
          keyboard_open_words("Search public lists",
                        "Lists from anyone on Trakt", KEYBOARD_MAX);
        }
      } else {
        if (pickSel == P_GENRE || pickSel == P_LENGTH) { if (!e->key.repeat) menuOpen(pickSel); return; }
        if (pickSel != P_SHOW) fadeFrom(BIB_FADE_PICKS);
        if (pickSel == P_TYPE)      { kind = (kind + 1) % BIB_N_KINDS;   rebuild(); }
        else if (pickSel == P_SORT) { order = (order + 1) % BIB_N_ORD;   rebuild(); }
        else if (pickSel == P_SHOW) toggleDisplay();
        else { hideComing = !hideComing; writePref(); rebuild(); }
      }
      focus.row = BIB_ROW_PICK; focus.column = pickSel;
    }
    return;
  }

  if (k == SDLK_SPACE) { openCell(focusedCell(), 0); return; }
  // The library grid is a GRID: keep the column going up and down, and
  // do not go back to the column where the cursor last was in that row.
  if (k == SDLK_RIGHT)     focus_move_grade(&focus, 1, 0);
  else if (k == SDLK_LEFT) (void)focus_move_grade(&focus, -1, 0);
  else if (k == SDLK_DOWN) focus_move_grade(&focus, 0, 1);
  else if (k == SDLK_UP) {
    if (focus.row == BIB_ROW_GRADE) { focus.row = BIB_ROW_PICK; focus.column = pickSel; }
    else focus_move_grade(&focus, 0, -1);
  }
}

// ---------------------------------------------------------------- atualizar

static void hideFollow(void) {
  int v = settings_hide_not_released();
  if (v == hideSeen) return;
  hideSeen = hideComing = v;
  writePref();
  if (mode != MODE_LISTS) rebuildKeep();
}

// Quality badges for the posters around the focus, nearest first, as on every other wall.
static void loadBadges(Uint32 now) {
  static CatItem tmp;
  int nc = columns(), at = focusedCell(), first, i;
  if (display == VIS_LIST || state() == EST_LISTS || nCells < 1) return;
  if (at < 0) at = 0;
  if (!avail_wants_candidates(now, 700000 + (int)mode * 20000 + at)) return;
  first = at / nc * nc;
  for (i = first; i < first + nc * 2 && i < nCells; i++) {
    const CatItem *ci = state() != EST_ITEMS ? itemFilter(filter[i], &tmp) : lst_item(i, &tmp) ? &tmp : NULL;
    if (ci) avail_candidate(ci, i > at ? i - at : at - i);
  }
  avail_step();
}

// WHY THE TITLE IS HERE, over its facts: what comes next of a show, when it came out while
// that is the order, and otherwise when it was saved.
static void whyHere(const CatItem *ci, char *dst, size_t size) {
  char day[12] = "", when[64];
  time_t t;
  struct tm tm;
  dst[0] = 0;
  if (order == ORD_RELEASED && state() == EST_TITLES) {
    if (release_of(ci->imdb, ci->meta, day) == REL_COMING && !schedule_phrase(ci->imdb, dst, size))
      snprintf(dst, size, "%s", i18n("Not out yet"));
    else if (!dst[0] && strlen(day) == 10) { schedule_when(day, when, sizeof when); snprintf(dst, size, i18n("Out %s"), when); }
    if (dst[0]) return;
  }
  if (schedule_phrase(ci->imdb, dst, size)) return;
  dst[0] = 0;
  if (state() != EST_TITLES || mode != MODE_SAVED) return;
  t = (time_t)(savedMs(ci->imdb) / 1000);
  if (t <= 0 || !localtime_r(&t, &tm)) return;
  strftime(day, sizeof day, "%Y-%m-%d", &tm);
  schedule_when(day, when, sizeof when);
  snprintf(dst, size, i18n("Saved %s"), when);
}
static void stageFollow(Uint32 now) {
  static CatItem tmp;
  const CatItem *ci = NULL;
  char why[200] = "";
  int at = focusedCell();
  if (!stageOn()) { if (stage.n) title_stage_reset(&stage); return; }
  if (at >= 0) lastCell = at;
  if (lastCell >= nCells) lastCell = 0;
  if (large() && nCells > 0) {
    if (state() == EST_TITLES) ci = itemFilter(filter[lastCell], &tmp);
    else if (lst_item(lastCell, &tmp)) { art_metahub_fill(&tmp); ci = &tmp; }
  }
  if (ci) whyHere(ci, why, sizeof why);
  title_stage_step(&stage, ci, why, now);
}

void library_update(float dt, Uint32 now) {
  int lines, r, c, ini = gradeIni();
  (void)now;
  readPref();
  collectionFollow();
  hideFollow();
  if (okSince && (Sint32)(now - okSince) >= NV_HOLD_MS && state() != EST_LISTS) {
    okSince = 0;
    openCell(focusedCell(), 1);
  }
  loadBadges(now);
  if (keyboard_is_open()) keyboard_update(dt, now);
  if (searchIsOpen && !keyboard_is_open()) {
    // The result is CONSUMED ON READ (keyboard.h contract): asking
    // twice fired two searches for the same OK.
    int r2 = keyboard_result();
    searchIsOpen = 0;
    if (r2 == KEYBOARD_READY) { source2 = SOURCE_PUB; lst_fetch(keyboard_text()); remap(0); }
  }
  if (messageUntil > 0.0f) messageUntil -= dt;

  // THE GRID GROWS BY ITSELF when the network delivers more. Without remapear, the new rows
  // exist in the module and focus reaches none of them.
  if (countCells() != nCells || columns() != ncMap) {
    // The first answer of a list. More of it, further down, just gets longer.
    if (!nCells || countCells() < nCells) fadeFrom(BIB_FADE_PICKS);
    remap(1);
  }
  followSources();
  // Trakt answered whether a saved series is finished: rebuild the grid.
  {
    static unsigned gerConc;
    unsigned g = trakt_done_gen();
    if (g != gerConc) {
      gerConc = g;
      if (mode == MODE_SAVED) rebuildKeep();
    }
  }

  for (int a = 0; a < BIB_N_MODES; a++) {
    float target = (state() != EST_ITEMS && focus.row == BIB_ROW_MODE
                  && focus.column == a) ? 1.0f : 0.0f;
    animMode[a] = anim_spring(animMode[a], target, dt,
                            target > animMode[a] ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
  }
  menuA = anim_ramp(menuA, menuOf >= 0 ? 1.0f : 0.0f, dt, 160.0f);
  for (int i = 0; i < nMenu; i++) menuF[i] = anim_spring(menuF[i], i == menuAt ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
  for (int p = 0; p < N_PICKS; p++) {
    float target = (focus.row == (state() == EST_ITEMS ? 0 : BIB_ROW_PICK)
                  && focus.column == p) ? 1.0f : 0.0f;
    animPick[p] = anim_spring(animPick[p], target, dt,
                            target > animPick[p] ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
  }
  lines = nLines();
  if (lines > BIB_MAX_LINES) lines = BIB_MAX_LINES;
  for (r = 0; r < lines; r++)
    for (c = 0; c < columns() && c < NV_BIB_COLUMNS; c++) {
      float target = focus_index(&focus, ini + r, c) ? 1.0f : 0.0f;
      animFocus[r][c] = anim_spring(animFocus[r][c], target, dt,
                                 target > animFocus[r][c] ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
    }

  // Scrolls the MINIMUM for the focused row to fit entirely in the usable area. With focus on the
  // header the target is 0 — going back to the top is part of going back to the bar.
  float target = scrollY;
  if (focus.row >= ini) {
    float top = gradeY() + (focus.row - ini) * stepLine();
    float base = top + heightLine();
    if (base - target > BIB_GRADE_BASE)  target = base - BIB_GRADE_BASE;
    if (top - target < gradeY())        target = top - gradeY();
  } else {
    target = 0.0f;
  }
  if (target < 0.0f) target = 0.0f;
  scrollY = anim_spring2(&velY, scrollY, target, dt, NV_SPRING2_SCROLL);
  anchorRecord();
  gridA = anim_spring(gridA, focus.row >= ini && settings_focus_darkens() ? 1.0f : 0.0f, dt, NV_SPRING_BLUR);
  stageFollow(now);
}

// ---------------------------------------------------------------- desenho

// TRANSLATION: THERE IS NO i18n() IN THIS DRAWING BLOCK, and it is not an oversight. Whoever
// translates is text.c — every txt_line/txt_line_cut/txt_block passes the string through
// i18n before rasterizing (see the note at the top of lang.h). Calling i18n here
// would translate twice. The ONLY calls to i18n in this file are
// inside snprintf: an ASSEMBLED sentence never matches a key, so there the
// PARTS have to be translated before being glued together.
//
// THIS APP'S FOCUS SURFACE, in a single function: pill FILLED in the highlight
// color with DARK text, no ring. Owner's decision on 16/09/2026, recorded
// in menu.c ("buttons when selected turn white with black text ...
// and the outline can go"). Here it applies to modes, selectors and actions.
//
// Chosen-but-unfocused stays with a #303030 background and a discreet ring: without
// this third state, moving focus down to the grid erases the indication of which cut
// is in effect — the defect of the detail's season tabs.
// THE SECONDARY INK on both sides of the surface, on DESIGN.md's text
// ladder. #9699A2 (150,153,162) is the contrast FLOOR over the dark background
// (~5.6:1) and is the spelling the document says to use in new code — this
// file had 179,179,179 and 168 pure gray, which is drift.
//
// Over the HIGHLIGHT surface the secondary ink comes from settings_ink_focus2():
// 238 over colored highlight (at 3 m, 225 already read as gray over pink — owner,
// 21/09) and 60 over white highlight. The primary is settings_ink_focus(), 255 or
// 20 — and only it arrives here as 255 or 20: the resting surfaces write in
// 235/200, so the primary's value says which surface the text is on.
static void inkSecondary(int main_, int *r, int *g, int *b) {
  if (main_ == settings_ink_focus()) {
    *r = *g = *b = settings_ink_focus2();
    return;
  }
  *r = 150; *g = 153; *b = 162;
}

// THERE IS NO RING HERE, and this is the 16/09 fix (second pass). The owner
// looked at the capture and went straight to the point: "the selected button must be a fill
// without an outline". The house rule makes no exception for "chosen but without focus" —
// which is exactly what this file drew, a #303030 pill with a light ring
// around it, and it was the only outline left on a fillable surface.
//
// THE THREE STATES BECOME THREE FILLS of the SAME family, which is
// what allows removing the ring without losing the distinction:
//
//   chosen + focus      -> the FULL highlight color
//   chosen, no focus    -> the same color at 60%, mixed with the page background
//   not chosen          -> #222, as it always was
//
// THE TEXT INK OVER THE HIGHLIGHT IS settings_ink_focus(), and not a
// local calculation: the rule is one for the whole app and lives in settings.c.
//
// Over the 60% highlight (chosen without focus) it is settings_ink_on() of the
// dimmed color: 60% of gold is dark enough to ask for white, and 60% of white is
// gray 153, which still takes the dark. The two inks crossfade with the focus.

// How much of the highlight remains in the "chosen, but focus is elsewhere" state.
// 0.60 measured in the capture: below that it gets too close to the #222 of the not
// chosen at 3 m; above, it gets too close to the focused one.
#define BIB_CHOSEN_DIM 0.60f

// THE GLOW BEHIND THE FOCUS: the diffuse stain in the highlight color that makes the pill
// "light up" instead of just changing color — the same measure as the side menu and the
// top of the guide (0.9x the height of slack per side, 2.8x the height in total, alpha
// 0.35 x spring). GFX_SHADOW is a radial stain, so on a wide, low pill
// it comes out stronger at the tips than in the middle, and it is like that in the
// menu too. FILL-RATE: the stain of a 1728x168 row measures ~2030x470, almost
// half a screen — and only ONE row is in focus at a time, which fits the rule
// in gfx.h of at most one extra full screen per frame.
//
// `folga` is how much the stain goes beyond the pill, as a fraction of its height: 0.9
// for the 56 pills (the menu's measure) and 0.3 for the 168 rows — with
// 0.9 the stain of a row rose 150 px over the neighbor above and went down another
// 150 over the one below, and both came out with a light band across the middle,
// seen in the capture. 0.3 (50 px) stops over the 12 gap and the rim.
static void glowFocus(GfxRect r, float slack, float f, float a) {
  float ar, ag, ab;
  GfxRect light;
  if (f <= 0.01f) return;
  settings_accent(&ar, &ag, &ab);
  light.x = r.x - r.h * slack; light.y = r.y - r.h * slack;
  light.w = r.w + r.h * slack * 2.0f; light.h = r.h * (1.0f + slack * 2.0f);
  gfx_rect(light, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.35f * f * a);
}

// The ink of a chosen pill at rest, over the dimmed highlight.
static int inkChosen(void) {
  float ar, ag, ab;
  settings_accent(&ar, &ag, &ab);
  return settings_ink_on(ar * BIB_CHOSEN_DIM, ag * BIB_CHOSEN_DIM, ab * BIB_CHOSEN_DIM);
}

static int pill(GfxRect r, float radius, float f, int chosen) {
  float ar, ag, ab;
  settings_accent(&ar, &ag, &ab);
  glowFocus(r, 0.9f, f, 1.0f);
  if (chosen) {
    // A single pill, with the color interpolating between the 60% highlight and the full
    // highlight according to the focus spring. No two overlapping layers: the lower one
    // showed through the anti-aliasing edges while the upper one rose.
    float m = anim_clamp(f, 0.0f, 1.0f);
    float k = BIB_CHOSEN_DIM + (1.0f - BIB_CHOSEN_DIM) * m;
    gfx_color(r, radius, ar * k, ag * k, ab * k, 1.0f);
    return settings_ink_on(ar * k, ag * k, ab * k);
  }
  if (f > 0.01f) gfx_color(r, radius, ar, ag, ab, f);
  gfx_color(r, radius, 0.133f, 0.133f, 0.133f, 1.0f - f);
  // The light -> dark switch is in the MIDDLE of the spring: already rasterized text does not change
  // color, and switching at the end would leave light text on a light pill for half
  // the way — which is the "light-on-light" defect already seen in this app.
  return f > 0.5f ? settings_ink_focus() : 200;
}
// The label of a pill whose ink changes with the focus: both inks, crossfaded.
// Flipping the colour halfway through the spring read as a flicker of the text.
static void pillLabel(TxtStyle s, const char *t, float x, float y, float f, int chosen) {
  txt_draw_ink(s, t, 0.0f, chosen ? inkChosen() : 200, settings_ink_focus(), f, x, y, 1.0f);
}

// THE SURFACE OF A LIST ROW: at rest 0.10/0.11/0.13 (a blue-gray
// one step above the #0D0D0D background, and not the #222 of the buttons — the row is
// content, not a control, and the #222 at 168 px of height weighed like a
// shelf); in focus the full highlight color with the glow behind. Returns the
// main ink of the text, by the same rule as pill().
static int surfaceLine(GfxRect r, float radius, float f, float a) {
  float ar, ag, ab;
  settings_accent(&ar, &ag, &ab);
  glowFocus(r, 0.3f, f, a);
  if (f > 0.01f) gfx_color(r, radius, ar, ag, ab, f * a);
  if (f < 0.99f) gfx_color(r, radius, 0.10f, 0.11f, 0.13f, (1.0f - f) * a);
  return f > 0.5f ? settings_ink_focus() : 235;
}

// THE TRAKT WORDMARK, in place of the word "TRAKT" set in the interface font.
// Owner's request: "let's use the trakt logo, the one written
// trakt". The art is already versioned in art/marcas/trakt_wordmark.png.
//
// GFX_BRAND, and not ordinary image drawing, and the file justifies it: MEASURED, it
// has a SINGLE opaque color (255,255,255) over alpha — it is a monochrome cutout,
// which is how Trakt distributes the wordmark. In such a cutout the shape comes from the
// ALPHA and the color comes from whoever draws, so it can receive the INK OF THE SURFACE
// it is on. This is not recoloring a brand on a whim: without tinting, the white wordmark
// over the light focus pill VANISHES — it is the same light-on-light that this
// app has already suffered twice. With the file's RGB (GFX_CARD) it would be even worse: the
// card mode ignores alpha and paints a BOX behind the letters, which is the
// defect detail.c already recorded.
//
// THE HEIGHT RULES and the width comes from the file's REAL aspect — hardcoding both
// would distort the drawing if the art is swapped. Returns the drawn width, or 0
// when the texture has not arrived yet: then the caller writes the word, because a
// seal that blinks while decoding is worse than a text seal.
// Width the wordmark occupies at a given height, or 0 while the texture has not
// arrived. Separate from the drawing because the header seal is aligned to the RIGHT:
// it needs the width before knowing where to start drawing.
static float brandTraktWidth(float h) {
  const char *cam = extras_path_brand_name("trakt_wordmark");
  float ap;
  if (!cam || !cam[0] || !tex_get_larg(cam, 220.0f)) return 0.0f;
  ap = tex_aspect(cam);
  if (ap <= 0.0f) ap = 320.0f / 122.0f;
  return h * ap;
}

static float brandTrakt(float x, float y, float h, int ink, float alpha) {
  const char *cam = extras_path_brand_name("trakt_wordmark");
  GLuint t;
  float w, c;
  if (!cam || !cam[0]) return 0.0f;
  t = tex_get_larg(cam, 220.0f);
  if (!t) return 0.0f;
  w = brandTraktWidth(h);
  c = (float)ink / 255.0f;
  gfx_tex_aspect_current = 0.0f;
  gfx_rect((GfxRect){ x, y, w, h }, t, GFX_BRAND, 0, 0, 0, 0.0f, c, c, c, alpha);
  return w;
}

static void drawMode(int a, int slot, float f) {
  float center = bibX() + slot * NV_BIB_MODE_STEP + NV_BIB_MODE_W * 0.5f;
  int sel = (a == mode);
  TxtLine l = txt_line(TXT_COND_CALLOUT, ROT_MODE[a], 235, 235, 235, 255);
  if (sel) {
    float ar, ag, ab, k = 0.60f + 0.40f * anim_clamp(f, 0.0f, 1.0f);
    GfxRect r = { center - ((float)l.w + 40.0f) * 0.5f, NV_BIB_MODE_Y,
                  (float)l.w + 40.0f, NV_BIB_MODE_H };
    settings_accent(&ar, &ag, &ab);
    glowFocus(r, 0.9f, f, 1.0f);
    gfx_color(r, 0.5f, ar * k, ag * k, ab * k, 1.0f);
    txt_draw_ink(TXT_COND_CALLOUT, ROT_MODE[a], 0.0f, inkChosen(), settings_ink_focus(),
                 anim_clamp(f, 0.0f, 1.0f), r.x + (r.w - l.w) * 0.5f,
                 r.y + (r.h - l.h) * 0.5f, 1.0f);
  } else {
    // Inactive tab is loose text: no gray pill competes with the active one.
    txt_draw_alpha(l, center - l.w * 0.5f,
                       NV_BIB_MODE_Y + (NV_BIB_MODE_H - l.h) * 0.5f, 0.92f);
  }
}

// Genre and Length, when they leave something out.
static int pickOn(int p) {
  return mode != MODE_LISTS && ((p == P_GENRE && genreSel >= 0) || (p == P_LENGTH && lengthSel));
}
static void pickerText(int p, const char **rot, const char **val) {
  if (mode == MODE_LISTS) {
    *rot = p == 0 ? "Source" : p == 1 ? "Display" : "Public lists";
    *val = p == 0 ? ROT_SOURCE[source2] : p == 1 ? ROT_VIS[visNow()] : "Search";
  } else {
    static const char *ROT[N_PICKS] = { "Type", "Genre", "Length", "Sort", "Unreleased", "Display" };
    *rot = pickOn(p) ? "" : ROT[p];      // a genre or a length says by itself what it is
    *val = p == P_TYPE ? ROT_KIND[kind]
         : p == P_GENRE ? (genreSel < 0 ? "Any" : showcase_genre(genreSel))
         : p == P_LENGTH ? LENGTH[lengthSel].name
         : p == P_SORT ? (order == ORD_ADDED && mode == MODE_SAVED ? ROT_ORD_SAVED : ROT_ORD[order])
         : p == P_SHOW ? ROT_VIS[visNow()] : hideComing ? "Hidden" : "Shown";
  }
}

static float pickerWidth(int p) {
  const char *rot, *val;
  TxtLine tr, tv, sep;
  pickerText(p, &rot, &val);
  tv = txt_line(TXT_COND_CALLOUT, val, 0, 0, 0, 255);
  if (!rot[0]) return (float)tv.w + BIB_PICK_PADX * 2.0f;
  tr = txt_line(TXT_COND_CAPTION2, rot, 0, 0, 0, 255);
  sep = txt_line(TXT_COND_CAPTION2, "·", 0, 0, 0, 255);
  return (float)tr.w + (float)sep.w + (float)tv.w + BIB_PICK_PADX * 2.0f
       + BIB_PICK_SEP_GAP * 2.0f;
}

static float pickerX(int p) {
  float x = bibX();
  int i;
  for (i = 0; i < p; i++) x += pickerWidth(i) + BIB_PICK_GAP;
  return x;
}

// Selector: real width of the label + separator + value + 48 px of breathing room.
// The two texts share the same line; the OK hint stays only once below
// the strip, and not inside each pill.
static void drawPicker(int p, float f) {
  const char *rot, *val;
  float w = pickerWidth(p);
  GfxRect r = { pickerX(p), NV_BIB_PICK_Y, w, BIB_PICK_H };
  if (menuOf == p && mode != MODE_LISTS) f = 1.0f;   // lit while its choices are open
  (void)pill(r, radiusPx(BIB_PICK_RADIUS, r.w, r.h), f, pickOn(p));
  if (pickOn(p)) {
    pickerText(p, &rot, &val);
    { TxtLine l = txt_line(TXT_COND_CALLOUT, val, 0, 0, 0, 255);
      pillLabel(TXT_COND_CALLOUT, val, r.x + BIB_PICK_PADX, r.y + (r.h - (float)l.h) * 0.5f, f, 1); }
    return;
  }
  { int i1 = settings_ink_focus(), i2 = settings_ink_focus2();
    TxtLine tr, tv, sep;
    float x, y;
    pickerText(p, &rot, &val);
    tr = txt_line(TXT_COND_CAPTION2, rot, 150, 150, 150, 255);
    sep = txt_line(TXT_COND_CAPTION2, "·", 150, 150, 150, 255);
    tv = txt_line(TXT_COND_CALLOUT, val, 235, 235, 235, 255);
    x = r.x + BIB_PICK_PADX;
    y = r.y + (r.h - (float)tv.h) * 0.5f;
    txt_draw_ink(TXT_COND_CAPTION2, rot, 0.0f, 150, i2, f, x, r.y + (r.h - (float)tr.h) * 0.5f, 1.0f);
    x += tr.w + BIB_PICK_SEP_GAP;
    txt_draw_ink(TXT_COND_CAPTION2, "·", 0.0f, 150, i2, f, x, r.y + (r.h - (float)sep.h) * 0.5f, 1.0f);
    x += sep.w + BIB_PICK_SEP_GAP;
    txt_draw_ink(TXT_COND_CALLOUT, val, 0.0f, 235, i1, f, x, y, 1.0f); }
}

// The choices of Genre or Length, under their selector.
#define BIB_MENU_W  332.0f
#define BIB_MENU_H   54.0f
#define BIB_MENU_PAD 14.0f
static void drawMenu(void) {
  float a = anim_smooth(menuA), ar, ag, ab;
  int rows = menuRows(), cols = rows < nMenu ? 2 : 1, i, ink = settings_ink_focus(), ink2 = settings_ink_focus2();
  GfxRect q = { pickerX(menuDrawn), NV_BIB_PICK_Y + BIB_PICK_H + 12.0f - (1.0f - a) * 10.0f,
                cols * BIB_MENU_W + BIB_MENU_PAD * 2.0f, rows * BIB_MENU_H + BIB_MENU_PAD * 2.0f };
  if (a <= 0.01f || !nMenu) return;
  if (q.x + q.w > NV_BIB_DIR) q.x = NV_BIB_DIR - q.w;
  settings_accent(&ar, &ag, &ab);
  gfx_color((GfxRect){ 0, gradeY() - BIB_CUT, NV_SCREEN_W, NV_SCREEN_H - gradeY() + BIB_CUT }, 0.0f, 0.03f, 0.03f, 0.04f, 0.62f * a);
  gfx_color(q, radiusPx(26.0f, q.w, q.h), 0.115f, 0.12f, 0.14f, 0.985f * a);
  for (i = 0; i < nMenu; i++) {
    GfxRect r = { q.x + BIB_MENU_PAD + (float)(i / rows) * BIB_MENU_W, q.y + BIB_MENU_PAD + (float)(i % rows) * BIB_MENU_H,
                  BIB_MENU_W, BIB_MENU_H };
    const char *name = choiceName(menuDrawn, menuIt[i].value);
    int on = menuIt[i].value == (menuDrawn == P_GENRE ? genreSel : lengthSel);
    float f = menuF[i];
    char n[16];
    TxtLine l = txt_line(TXT_COND_CALLOUT, name, 0, 0, 0, 255), c;
    if (f > 0.01f) gfx_color(r, radiusPx(16.0f, r.w, r.h), ar, ag, ab, f * a);
    if (f > 0.5f) eyes_watch(r.x + r.w * 0.5f, r.y);
    txt_draw_ink(TXT_COND_CALLOUT, name, 0.0f, on ? 255 : 212, ink, f, r.x + 20.0f, r.y + (r.h - (float)l.h) * 0.5f, a);
    if (on) {
      float k = f > 0.5f ? ink / 255.0f : 1.0f;
      gfx_icon((GfxRect){ r.x + 20.0f + (float)l.w + 12.0f, r.y + (r.h - 22.0f) * 0.5f, 22.0f, 22.0f }, "check", k, k, k, a);
    }
    snprintf(n, sizeof n, "%d", menuIt[i].n);
    c = txt_line(TXT_COND_CAPTION2, n, 0, 0, 0, 255);
    txt_draw_ink(TXT_COND_CAPTION2, n, 0.0f, 150, ink2, f, r.x + r.w - 20.0f - (float)c.w, r.y + (r.h - (float)c.h) * 0.5f, a);
  }
}

// Action bar of an open list. Three wide pills: pin, take to the
// Home and switch the media type.
static void drawActions(void) {
  static const float W[3] = { 520.0f, 520.0f, 300.0f };
  float x = bibX();
  int a;
  for (a = 0; a < 3; a++) {
    GfxRect r = { x, NV_BIB_MODE_Y, W[a], 72.0f };
    const char *rot;
    int on;
    int color;
    if (a == 0)      { on = lst_pinned(&is_open_f);
                       rot = on ? "Pinned to Library" : "Pin to Library"; }
    else if (a == 1) { const char *because;
                       on = lst_in_home(&is_open_f);
                       rot = !lst_accepts_home(&is_open_f, &because) ? "Add to Home"
                           : on ? "On Home" : "Add to Home"; }
    else             { on = 0;
                       rot = !strcasecmp(isOpenMedia, "ALL") ? "Movies and shows"
                           : strcasecmp(isOpenMedia, "TV") ? "Movies" : "TV Shows"; }
    color = pill(r, NV_RADIUS_PILL, animPick[a], on);
    { TxtLine l = txt_line(TXT_COND_CAPTION2, rot, color, color, color, 255);
      pillLabel(TXT_COND_CAPTION2, rot, r.x + (r.w - l.w) * 0.5f, r.y + (r.h - l.h) * 0.5f, animPick[a], on); }
    x += W[a] + 24.0f;
  }
}

// The origin seal is drawn in UPPERCASE (letter-spacing 4, as on the web).
// "TRAKT" and "LOCAL" are already uppercase in any language; "Conta" is not.
//
// WHY NOT WRITE "CONTA" DIRECTLY. The key of the translation table is
// Portuguese as it is written, and "Conta" is already there (lang_tab.h -> the
// "Account"). A literal "CONTA" would be a SECOND key for the same word,
// which someone would have to remember to translate again — and tools/i18n-scan.py
// flags exactly that. Translate first, uppercase afterwards.
//
// The uppercasing is only a..z: today's two translations are ASCII, and an
// accented letter that does not go up stays lowercase instead of turning into another letter — which
// is what would happen by touching UTF-8 bytes one by one.
static const char *badgeBoxHigh(const char *key2) {
  static char buf[32];
  const char *s = i18n(key2);
  size_t k = 0;
  for (; s[k] && k + 1 < sizeof buf; k++)
    buf[k] = (s[k] >= 'a' && s[k] <= 'z') ? (char)(s[k] - 'a' + 'A') : s[k];
  buf[k] = 0;
  return buf;
}

// Empty state: 46/500 white and 28/400 rgb(179,179,179), centered in the usable
// width. A blank grid looks like a broken screen.
static void drawEmpty(Uint32 now) {
  const char *l1, *l2;
  int wait = state() == EST_ITEMS ? lst_items_loading() : state() == EST_LISTS && lst_loading();
  if (state() == EST_ITEMS) {
    // INSIDE A LIST the SOURCE's notice does not apply: it talks about the request
    // that brings the lists, not about the items of this one. Reusing it here said "connect your
    // Trakt account" inside a public list that needs no account
    // at all — seen in the capture, not deduced.
    if (lst_items_loading()) { l1 = "Loading the titles"; l2 = "Just a moment."; }
    else if (lst_items_error()) { l1 = "Could not load this list";
           l2 = "The list did not answer. Go back and open it again."; }
    else { l1 = "Nothing in this list";
           l2 = !strcasecmp(isOpenMedia, "ALL")
              ? "It has no movies or shows yet."
              : "Try switching between Movies and TV Shows."; }
  } else if (state() == EST_LISTS) {
    // THE SOURCE'S NOTICE COMES FROM THE MODULE and says what is missing (no Trakt account, no
    // Simkl link, nothing pinned). A generic sentence here would hide
    // exactly the information that solves it.
    const char *av = lst_notice();
    if (lst_loading()) { l1 = "Loading lists"; l2 = "Just a moment."; }
    else if (av[0])       { l1 = "Nothing to show here"; l2 = av; }
    else                  { l1 = "Nothing to show here";
                            l2 = "Pick another source in the selector above."; }
  } else {
    // "Salvos" with the "+" pointed at Simkl and no link (issue #110): the empty
    // tab says what is missing, and not "your next session starts here".
    const char *noSimkl = mode == MODE_SAVED && !totalMode
        ? simkl_notice_no_link(settings_saved_no_simkl()) : NULL;
    l1 = noSimkl ? noSimkl
        : totalMode ? "No titles under this filter"
        : mode == MODE_CLOUD ? "Your collection shows up here" : "Your next session starts here";
    l2 = noSimkl
        ? "+ saves to your Simkl Plan to Watch, and Simkl is not linked on this TV yet."
        : totalMode
        ? (nComing ? "Under Unreleased, choose Shown to see what is not out yet."
         : genreSel >= 0 || lengthSel ? "Choose another genre or length above."
                   : "Under Type, choose All.")
        : mode == MODE_CLOUD
          ? "The movies and shows in your Trakt collection are gathered in this tab."
          : "Open a movie or show and choose Add to library to keep it.";
  }
  { TxtLine t1 = txt_line(TXT_COND_TITLE2, l1, 255, 255, 255, 255);
    TxtLine t2 = txt_line_cut(TXT_COND_CALLOUT, l2, 150, 153, 162, 255, bibW());
    float cx = bibX() + bibW() * 0.5f;
    float y = gradeY() + 190.0f;
    if (!eyes_quiet())
      gfx_icon((GfxRect){cx - 32.0f, y - 100.0f, 64.0f, 64.0f},
                 "menu_library", 0.70f, 0.70f, 0.72f, 1.0f);
    else if (wait) eyes_waiting(cx, y - 78.0f, 48.0f, 1.0f, 0.3f, 0, now);
    else eyes_nothing(cx, y - 78.0f, 48.0f, 1.0f, 0.0f, 0.9f, now);
    txt_draw_alpha(t1, cx - t1.w * 0.5f, y, 0.96f);
    txt_draw_alpha(t2, cx - t2.w * 0.5f, y + t1.h + 18.0f, 0.85f); }
}

// WHERE A SAVED TITLE COMES FROM (Roro, 2026-12-22). The Saved tab mixes the
// Trakt watchlist, the Nuvio account's library, Simkl's Plan to Watch and this
// TV's own list. A coloured dot per service, then its name in full words, on the
// page and not over the art, where no poster can swallow it. The "+" always
// writes to this TV too, so "This TV only" shows when nobody else has the title.
// Nothing while Trakt has not answered: a label that corrects itself is worse.
// `measure` = only the width. Returns the width used.
static float drawSourceIn(const CatItem *ci, float x, float yc, float maxW,
                          int ink, float a, int measure) {
  static const float COLOR[4][3] = {
    { 0.929f, 0.110f, 0.141f }, { 0.251f, 0.561f, 1.0f },     // Trakt, Nuvio
    { 0.95f, 0.95f, 0.95f }, { 0.60f, 0.61f, 0.64f } };       // Simkl, this TV
  char text[128];
  int has[4] = { 0, 0, 0, 0 }, i, tk;
  float x0 = x;
  const float d = 12.0f;
  TxtLine l;
  if (mode != MODE_SAVED || state() != EST_TITLES || !ci || !ci->imdb[0]) return 0.0f;
  tk = trakt_in_watchlist(ci->imdb);
  if (tk < 0) return 0.0f;
  has[0] = tk;
  has[1] = accountOf(ci->imdb) != NULL;
  has[2] = simkl_active() && simkl_in_plantowatch(ci->imdb);
  has[3] = !has[0] && !has[1] && !has[2] && saved_has(ci->imdb);
  if (has[3]) snprintf(text, sizeof text, "%s", i18n("This TV only"));
  else snprintf(text, sizeof text, "%s%s%s%s%s", has[0] ? "Trakt" : "",
                has[0] && has[1] ? " + " : "", has[1] ? i18n("Nuvio account") : "",
                has[2] && (has[0] || has[1]) ? " + " : "", has[2] ? "Simkl" : "");
  if (!text[0]) return 0.0f;
  // The row has room for WHEN it was saved, the date the order goes by.
  static const char *EN[] = { "Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec" };
    static const char *PT[] = { "jan","fev","mar","abr","mai","jun","jul","ago","set","out","nov","dez" };
  if (display == VIS_LIST) {
    time_t t = (time_t)(savedMs(ci->imdb) / 1000);
    struct tm tm;
    size_t k = strlen(text);
    if (order != ORD_RELEASED && t > 0 && localtime_r(&t, &tm))
      snprintf(text + k, sizeof text - k, "   \xc2\xb7   %d %s %d", tm.tm_mday,
               settings_lang_english() ? EN[tm.tm_mon] : PT[tm.tm_mon], tm.tm_year + 1900);
  }
  // In "Recently released" the date that matters is that one, in both displays.
  // On the narrow page under a poster it takes the place of the source's name.
  if (order == ORD_RELEASED && !large()) {     // there the line over the facts says it
    char day[12], when[40];
    size_t k = strlen(text);
    if (release_of(ci->imdb, ci->meta, day) == REL_COMING)
      snprintf(when, sizeof when, "%s", i18n("Not out yet"));
    else if (strlen(day) == 10)
      snprintf(when, sizeof when, "%d %s %d", schedule_day(day),
               (settings_lang_english() ? EN : PT)[schedule_month(day) - 1], schedule_year(day));
    else snprintf(when, sizeof when, "%s", day);
    if (when[0] && display == VIS_LIST) snprintf(text + k, sizeof text - k, "   \xc2\xb7   %s", when);
    else if (when[0]) snprintf(text, sizeof text, "%s", when);
  }
  for (i = 0; i < 4; i++) {
    if (!has[i]) continue;
    if (!measure) gfx_color((GfxRect){ x, yc - d * 0.5f, d, d }, 0.5f,
                            COLOR[i][0], COLOR[i][1], COLOR[i][2], a);
    x += d + 6.0f;
  }
  x += 4.0f;
  l = txt_line_cut(TXT_COND_CAPTION, text, ink, ink, ink, 255, maxW - (x - x0));
  if (!measure) txt_draw_alpha(l, x, yc - l.h * 0.5f, a);
  return x - x0 + (float)l.w;
}
static float drawSource(const CatItem *ci, float x, float yc, float maxW, int ink, float a) {
  return drawSourceIn(ci, x, yc, maxW, ink, a, 0);
}

// A TITLE, in poster display. It is still what the screen has always
// drawn: the focus outline is INSIDE the poster and obeys Ajustes.
static GfxRect posterAt;          // the last one drawn, as big as it was
static void drawPoster(const CatItem *ci, GfxRect base, float f, float a,
                          RevealArt *rv, Uint32 now) {
  float esc = 1.0f + NV_BIB_FOCUS_SCALE * f;
  float bw = base.w * esc, bh = base.h * esc;
  GfxRect card = { base.x - (bw - base.w) * 0.5f, base.y, bw, bh };
  posterAt = card;
  // 24 px corner, as the web sheet demands — and NOT `24/NV_BIB_CARD_W`, which
  // was the old calculation. Dividing by the WIDTH over a 268x402 poster asked for
  // 0.0896 of the HEIGHT, that is 36 px: half as much again as round as measured, and
  // different from the corner of every neighboring piece. See radiusPx.
  float radius = radiusPx(24.0f, base.w, base.h);
  const char *art_img = (ci && ci->poster[0]) ? ci->poster : NULL;
  GLuint tex = art_img ? tex_get_larg(art_img, NV_BIB_CARD_W) : 0;
  // Arriving art fades in over the skeleton (reveal.h), as on the home.
  float aArt = rv ? reveal_art(rv, tex != 0, now) : 1.0f;
  if (tex) {
    if (aArt < 0.999f)
      gfx_color(card, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G,
              NV_COLOR_SKELETON_B, a);
    gfx_tex_aspect_current = tex_aspect(art_img);
    gfx_rect(card, tex, GFX_CARD, f, 0.0f, 0.0f, radius, 0, 0, 0, a * aArt);
    gfx_tex_aspect_current = 0.0f;
  } else {
    // VISIBLE skeleton, the same as the home's: #2C2C2C. A placeholder in the background's
    // tone reads as a broken card, not as loading. With the light passing while
    // the art may still arrive.
    if (art_img && !tex_failed(art_img))
      gfx_skeleton(card, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G,
                    NV_COLOR_SKELETON_B, a);
    else if (settings_style16())
      art_missing_draw(card, radius, ci ? ci->title_text : NULL, 0, a);
    else
      gfx_color(card, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G,
              NV_COLOR_SKELETON_B, a);
  }
  // The web's focus border is 4px INSIDE the poster, and not a halo
  // outside. Art is the only place where the outline survives the 16/09 rule: a
  // poster cannot be filled. It obeys Ajustes > Foco no cartaz and comes out in the
  // highlight color, as at the other thirteen points of the app.
  if (f > 0.01f && !eyes_card(card, radius, f, a) && settings_border_focus()) {
    float ar, ag, ab;
    settings_accent(&ar, &ag, &ab);
    // Thickness in PIXELS: it was NV_BIB_POSTER_BORDER / card.w, but the ring measures
    // as a fraction of the HEIGHT, and on a 2:3 poster that gave 6 px and not 4.
    gfx_ring(card, radius, NV_BIB_POSTER_BORDER, ar, ag, ab, f * a);
  }
  if (ci) {
    card_labels(ci, card.x, card.y, card.w, card.h, f, a);
    if (large()) return;
    TxtLine tl = txt_line_cut(TXT_COND_CALLOUT, ci->title_text, 255, 255, 255, 255,
                                  base.w);
    txt_draw_alpha(tl, base.x, base.y + base.h + NV_BIB_TITLE_GAP, a * 0.98f);
    drawSource(ci, base.x, base.y + base.h + NV_BIB_TITLE_GAP + 37.8f + BIB_SOURCE_H * 0.5f,
               base.w, 205, a);
  }
}

// THE META LINE, assembled from FIELDS and not by gluing `meta` with `genero`.
//
// THE DEFECT, seen in the owner's capture: two lines said "2025 · Movie ·
// Action · Crime · Thriller · Drama" and the next three said only "Movie". It is not
// a reading bug — it is ABSENCE of data, and the cause is in trakt.c: an item that
// arrives through the watchlist gets `genero` = "Filme"/"Programa de TV" and NO
// `meta`, because trakt_list does not query Cinemeta item by item (decision
// documented there: one query per item cost ~0.3 s and limited the list to
// ten). Whoever was enriched by discovery has the six fields; whoever was not
// has one.
//
// Gluing the two strings propagated that whole difference to the screen. Assembling
// from fields, the line has a STABLE SHAPE:
//   - the TYPE is derived (ehSeries), so it ALWAYS exists — the minimum is "Filme";
//   - the year comes from `meta` when there is one;
//   - genres go in at MOST TWO, and the segment that only repeats the type
//     ("Movie", "Programa de TV") is discarded.
// The maximum becomes "2025 · Filme · Ação · Crime" and the minimum "Filme": the line varies
// in length, not in nature, and none of them looks broken.
static int ehWordOfKind(const char *sec) {
  static const char *T[] = { "Filme", "Movie", "TV Show", "Serie", "Series",
                             "TV Show", "TV Show", "Show" };
  size_t i;
  for (i = 0; i < sizeof T / sizeof T[0]; i++)
    if (!strcasecmp(sec, T[i])) return 1;
  return 0;
}

// The metadata separators are the UTF-8 middle dot. Do not use strtok: it
// treats the two bytes of "·" as separate delimiters and can cut an
// accented character in the middle.
static int nextMeta(const char **cursor, char *dst, size_t n) {
  const char *p = *cursor, *sep, *end_pos;
  size_t m = 0;
  if (!p || !*p || !n) return 0;
  sep = p;
  while (*sep && !((unsigned char)sep[0] == 0xC2 &&
                   (unsigned char)sep[1] == 0xB7)) sep++;
  // The cursor advances from the SEPARATOR, not from the trimmed end: trimming the space
  // before the "·" moved `fim` back one byte, and `fim + 2` landed on the B7 — every segment
  // after the first came out with a loose continuation byte in front, which the
  // font draws as tofu. Seen in the capture ("▯ Drama").
  end_pos = sep;
  while (p < end_pos && *p == ' ') p++;
  while (end_pos > p && end_pos[-1] == ' ') end_pos--;
  while (p < end_pos && m + 1 < n) dst[m++] = *p++;
  dst[m] = 0;
  *cursor = *sep ? sep + 2 : sep;
  return dst[0] != 0;
}

static int ehYearMeta(const char *s) {
  int i;
  if (!s || strlen(s) != 4) return 0;
  for (i = 0; i < 4; i++) if (s[i] < '0' || s[i] > '9') return 0;
  return s[0] == '1' || s[0] == '2';
}

static int ehSeasonsMeta(const char *s) {
  return s && (strstr(s, "season") || strstr(s, "temporada"));
}

static int numberMeta(const char *s) {
  const char *p;
  if (!s) return 0;
  for (p = s; *p; p++)
    if (*p >= '0' && *p <= '9') return atoi(p);
  return 0;
}

static void appendMeta(char *dst, size_t n, size_t *k, const char *s) {
  int wrote;
  if (!s || !s[0] || !n || *k >= n - 1) return;
  if (*k) {
    wrote = snprintf(dst + *k, n - *k, "   ·   ");
    *k += (size_t)(wrote > 0 ? wrote : 0);
    if (*k >= n - 1) { *k = n - 1; dst[*k] = 0; return; }
  }
  wrote = snprintf(dst + *k, n - *k, "%s", s);
  *k += (size_t)(wrote > 0 ? wrote : 0);
  if (*k >= n) *k = n - 1;
  dst[*k] = 0;
}

static void lineMeta(const CatItem *ci, char *dst, size_t n) {
  char year[8] = "", complement[96] = "", item[96], seasons[64];
  int nGen = 0, nSeasons = 0;
  size_t k = 0;
  const char *p, *g;
  if (!n) return;
  dst[0] = 0;
  if (!ci) return;
  // First reads what the catalog already brought: year, seasons and a real duration
  // when it exists. The field is optional; do not invent "1 h" when we only have
  // progresso or remainingMin.
  for (p = ci->meta; nextMeta(&p, item, sizeof item); ) {
    if (ehYearMeta(item)) snprintf(year, sizeof year, "%s", item);
    else if (ehSeasonsMeta(item) && !nSeasons) nSeasons = numberMeta(item);
    else if (!ehWordOfKind(item) && !complement[0])
      snprintf(complement, sizeof complement, "%s", item);
  }
  if (!nSeasons && ci->nSeasons > 0) nSeasons = ci->nSeasons;

  appendMeta(dst, n, &k, i18n(ehSeries(ci) ? "TV Show" : "Filme"));
  if (year[0]) appendMeta(dst, n, &k, year);
  if (nSeasons > 0) {
    snprintf(seasons, sizeof seasons, i18n(nSeasons == 1
                                                  ? "%d season"
                                                  : "%d seasons"),
             nSeasons);
    appendMeta(dst, n, &k, seasons);
  } else if (complement[0]) appendMeta(dst, n, &k, complement);

  // Genres come after the technical part, at most two so the line
  // stays scannable. Trakt's first segment usually repeats the type.
  g = ci->genre_name;
  while (nextMeta(&g, item, sizeof item) && nGen < 2) {
    if (!ehWordOfKind(item)) {
      appendMeta(dst, n, &k, i18n(item));
      nGen++;
    }
  }
  // RestanteMin only goes in with the right label. Progress without remaining becomes a
  // percentage, never an invented duration.
  if (ci->remainingMin > 0 && ci->progress > 0 && ci->progress < 100) {
    snprintf(item, sizeof item, i18n("%d min left"), ci->remainingMin);
    appendMeta(dst, n, &k, item);
  } else if (ci->progress > 0 && ci->progress < 100) {
    snprintf(item, sizeof item, i18n("%d%% watched"), ci->progress);
    appendMeta(dst, n, &k, item);
  }
}

// The IMDb seal is the same helper used on the other screens. Without a rating, the column
// does not get a decorative dash: the focused row receives only a chevron, which
// answers visually to OK to open; at rest the space stays clean.
static float widthRating(const CatItem *ci) {
  return ci && imdb_ep_rating_item(ci) > 0 ? badge_imdb_width(imdb_ep_rating_item(ci)) : BIB_CHEV_W;
}

static void drawRating(const CatItem *ci, float xDir, float yCenter,
                        int ink, float f, float a) {
  if (ci && imdb_ep_rating_item(ci) > 0) {
    float w = badge_imdb_width(imdb_ep_rating_item(ci));
    badge_imdb(xDir - w, yCenter - BADGE_H * 0.5f, imdb_ep_rating_item(ci),
               f > 0.5f, a);
    return;
  }
  if (f > 0.01f) {
    int c = settings_ink_focus2();
    TxtLine t = txt_line(TXT_COND_HEADLINE, "›", c, c, c, 255);
    txt_draw_alpha(t, xDir - t.w, yCenter - t.h * 0.5f, a * f);
  } else {
    (void)ink;
  }
}

// A TITLE, in list display. Whole row filled, thumbnail on the
// left, text in the middle and the RATING COLUMN anchored on the right.
//
// WHAT WENT IN ON THE RIGHT, and what was refused. The owner asked for "more information
// in the right corner, the ratings are missing". Everything that went in was already in hand, at
// ZERO network cost — no new field, no query:
//
//   RATING (ci->nota)    went in. It is the explicit request and is the only number that
//                        answers "is it worth it?" without opening the title.
//   PROGRESS             went in, as a bar, and ONLY when there is progress. In a
//   (ci->progresso)      library the second question is "where did I stop?".
//
//   DURATION             refused: the CatItem has no total duration, only
//                        `remainingMin`, which is "how much is left" and only exists for
//                        whoever is in progress. Showing "remaining" as if it were
//                        duration would be data with the label swapped.
//   WATCHED (check)      on the posters, with the quality badges, the same labels as
//                        every other wall (card_label.h). Not on the list's lines.
//   SEASONS              refused: it already lives in `meta`, and goes into the meta line
//                        when the field exists. The same thing twice.
//   AGE RATING           REFUSED AND IT IS THE MOST IMPORTANT CASE: trakt.c writes
//                        `classificacao = "14"` FIXED on every list item. It is a
//                        constant disguised as data, the defect that
//                        PRODUCT.md forbids and that discovery.c already fixed on
//                        its side. It does not go to the screen.
//   SOURCE ADDON         refused: it does not travel with the item, and it is provenance of the
//                        CATALOG, not of the title. Repeated on every row it becomes
//                        noise, for the same reason that took the wordmark off the
//                        cards.
//
// WHY THE RATING RESERVES A COLUMN AND THE PROGRESS DOES NOT: the rating is to be READ IN
// A COLUMN, going down the list — it has a fixed position and a dash where it is missing. The
// progress is a state of few items; reserving 132 px on every row to
// show nothing on most of them would be the emptiness this fix came to remove.
//
// MEMORY: the thumbnail requests tex_get_larg(96), not tex_get — the
// decoding ceiling comes from the drawn width, and only the VISIBLE row gets here.
// A focused row changes ink. Everything written on it is drawn in the resting ink
// and in the focused one, crossfaded by the spring (txt_draw_ink's rule, for
// rows that carry several texts).
#define BIB_TWO_INKS(f, a, rest, CALL) do { \
    float inkF = anim_clamp(f, 0.0f, 1.0f); int color; float pa; \
    if (inkF < 0.99f) { color = (rest); pa = (a) * (1.0f - inkF); CALL; } \
    if (inkF > 0.01f) { color = settings_ink_focus(); pa = (a) * inkF; CALL; } \
  } while (0)

static void lineTitleText(const CatItem *ci, GfxRect r, GfxRect mini, int color, float f, float a) {
  int sr, sg, sb;
  float yc = r.y + BIB_LIN_H * 0.5f;
  float xRatingDir = r.x + bibW() - BIB_COL_DIR;
  float xRatingIni = xRatingDir - widthRating(ci);
  float xProgDir = xRatingIni - BIB_COL_PROG_GAP;
  inkSecondary(color, &sr, &sg, &sb);

  // RESUME BAR.
  //
  // THE TRACK CONTRASTS WITH THE ROW, NOT WITH THE PAGE — it is the fix the
  // capture forced. I had put the #202124 that DESIGN.md calls "trough", but
  // that value was measured against the PAGE background (#0D0D0D); over the
  // resting row (#222) it is DARKER than the surface, vanishes, and the bar
  // becomes a white stump floating. The document states the right rule ("the bed
  // must be visibly lighter than the panel"), and the rule is only met by
  // deriving the track from the surface it sits on.
  //
  // 100% DRAWS NOTHING: a finished title is not "in progress", and a full
  // bar would be read as progress stalled at the end.
  if (ci->progress > 0 && ci->progress < 100) {
    GfxRect gutter = { xProgDir - BIB_COL_PROG_W, yc - BIB_COL_PROG_H * 0.5f,
                      BIB_COL_PROG_W, BIB_COL_PROG_H };
    GfxRect active = gutter;
    float radiusB = radiusPx(BIB_COL_PROG_H * 0.5f, gutter.w, gutter.h);
    float c = (float)color / 255.0f;
    float t = (color > 128) ? 0.26f : 0.62f;   // dark line: lighter track
    active.w = gutter.w * (float)ci->progress / 100.0f;
    if (active.w < BIB_COL_PROG_H) active.w = BIB_COL_PROG_H;
    gfx_color(gutter, radiusB, t, t, t * 1.04f, a * 0.9f);
    gfx_color(active, radiusPx(BIB_COL_PROG_H * 0.5f, active.w, active.h), c, c, c, a);
  }

  drawRating(ci, xRatingDir, yc, color, f, a);

  { float tx = mini.x + mini.w + BIB_LIN_TX_GAP;
    float larg = xProgDir - BIB_COL_PROG_W - 28.0f - tx;
    char sub[220];
    TxtLine t, sl, ss = { 0, 0, 0 };
    float wSource;
    lineMeta(ci, sub, sizeof sub);
    if (larg < 80.0f) larg = 80.0f;
    // In Saved the source sits beside the title, which gives up the room for it.
    wSource = drawSourceIn(ci, 0, 0, 560.0f, color, a, 1);
    t = txt_line_cut(TXT_COND_HEADLINE, ci->title_text, color, color, color, 255,
                      wSource > 0.0f ? larg - wSource - 28.0f : larg);
    sl = txt_line_cut(TXT_COND_CAPTION2, sub, sr, sg, sb, 255, larg);
    if (f > 0.02f && ci->synopsis[0])
      ss = txt_line_cut(TXT_COND_CAPTION, ci->synopsis, sr, sg, sb, 255, larg);
    { float hBlock = (float)t.h + 7.0f + (float)sl.h;
      if (ss.h) hBlock += (6.0f + (float)ss.h) * f;
      // The block is centered on the row: the synopsis only appears when the row
      // has the focus, and the title rises to make room WITH the focus: showing it
      // at the middle of the spring made the whole block hop.
      float ty = yc - hBlock * 0.5f;
      txt_draw_alpha(t, tx, ty, a);
      if (wSource > 0.0f)
        drawSource(ci, tx + (float)t.w + 28.0f, ty + (float)t.h * 0.5f, 560.0f, color, a);
      txt_draw_alpha(sl, tx, ty + (float)t.h + 7.0f, a * 0.95f);
      if (ss.h)
        txt_draw_alpha(ss, tx, ty + (float)t.h + 7.0f + (float)sl.h + 6.0f,
                           a * 0.90f * f); } }
}

static void drawLineTitle(const CatItem *ci, float y, float f, float a) {
  GfxRect r = { bibX(), y, bibW(), BIB_LIN_H };
  (void)surfaceLine(r, radiusPx(18.0f, r.w, r.h), f, a);
  GfxRect mini = { r.x + BIB_LIN_PAD, y + (BIB_LIN_H - BIB_LIN_MINI_H) * 0.5f,
                   BIB_LIN_MINI_W, BIB_LIN_MINI_H };
  const char *art_img = (ci && ci->poster[0]) ? ci->poster : NULL;
  GLuint tex = art_img ? tex_get_larg(art_img, BIB_LIN_MINI_W) : 0;
  float radiusMini = radiusPx(8.0f, mini.w, mini.h);
  if (tex) {
    gfx_tex_aspect_current = tex_aspect(art_img);
    gfx_rect(mini, tex, GFX_CARD, 0.0f, 0.0f, 0.0f, radiusMini, 0, 0, 0, a);
    gfx_tex_aspect_current = 0.0f;
  } else gfx_color(mini, radiusMini, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G,
                 NV_COLOR_SKELETON_B, a);
  if (ci) BIB_TWO_INKS(f, a, 235, lineTitleText(ci, r, mini, color, f, pa));
}

static const char *labelSource(int f) {
  return f == LST_TRAKT ? "TRAKT" : f == LST_SIMKL ? "SIMKL" : "NUVIO";
}

// THE SOURCE MARK ONLY APPEARS WHEN IT INFORMS SOMETHING.
//
// It was on EVERY card of the grid, always the same. A mark repeated on
// each piece of a homogeneous grid identifies nothing — it is wallpaper — and
// the "Fonte" selector right above already says where that grid came from. What remains is the only
// case where it answers a question: the FIXADAS tab, which mixes lists from
// Trakt, Simkl and Nuvio in the same grid. Only there does the card need to say
// where it is from.
//
// The rule is "is the grid mixed?", and not "is the source Trakt?": if tomorrow another tab
// mixes origins, it gets the mark by itself.
static int gradeMixed(void) {
  return !hasIsOpen && mode == MODE_LISTS && source2 == SOURCE_PINNED;
}

// Support line of a list card: who made it and how many items it has. The
// count ONLY APPEARS when the source informs it (-1 = does not inform) — writing
// "0 títulos" where the data does not exist is inventing data.
static void subtitleList(const LstList *l, char *dst, size_t n) {
  char qt[48] = "";
  if (l->items >= 0)
    snprintf(qt, sizeof qt, "%d %s", l->items,
             i18n(l->items == 1 ? "title" : "titles"));
  if (l->author[0] && qt[0]) snprintf(dst, n, "%s   ·   %s", l->author, qt);
  else if (l->author[0])     snprintf(dst, n, "%s", l->author);
  else                      snprintf(dst, n, "%s", qt);
}

// The source mark, drawn in the corner of the card/row when the grid is mixed.
// Returns the width occupied (0 when there is no mark to draw).
static float badgeSource(const LstList *l, float x, float y, float h,
                       int ink, float a) {
  int sr, sg, sb;
  if (!gradeMixed()) return 0.0f;
  if (l->source2 == LST_TRAKT) {
    float w = brandTrakt(x, y, h, ink, a * 0.95f);
    if (w > 0.0f) return w;
  }
  inkSecondary(ink, &sr, &sg, &sb);
  { TxtLine t = txt_line(TXT_COND_CAPTION2, labelSource(l->source2), sr, sg, sb, 255);
    txt_draw_alpha(t, x, y + (h - (float)t.h) * 0.5f, a * 0.95f);
    return (float)t.w; }
}

// LIST CARD. See the note on the measures at the top for what left and why.
// What remains answers the only question the grid asks — "is it this one?": the NAME,
// in up to two lines, and the size of the list with the owner.
static void drawCardListText(const LstList *l, GfxRect r, int color, float a) {
  int sr, sg, sb;
  char sub[220];
  float larg = r.w - BIB_LC_PAD * 2.0f;
  float y = r.y + BIB_LC_PAD;
  inkSecondary(color, &sr, &sg, &sb);
  subtitleList(l, sub, sizeof sub);
  { float wBrand = badgeSource(l, r.x + BIB_LC_PAD, y, 22.0f, color, a);
    if (wBrand > 0.0f) y += 28.0f; }
  // TITLE IN UP TO TWO LINES. With four cards of 414 the name already came out cut
  // ("Harry Potter…"), and narrowing to five would make it worse — so the
  // density was only possible AFTER the title could wrap. `txt_block`
  // returns the height used, so a one-line name leaves no hole: the
  // support rises with it.
  y += txt_block(TXT_COND_CALLOUT, l->title_text, color, color, color,
                 r.x + BIB_LC_PAD, y, larg, BIB_LC_BETWEEN, a, 2);
  // FIXADA is a WORD to be read, so it comes out in TXT_COND_CAPTION2 and not in the
  // 15 px TXT_COND_MINI — DESIGN.md is explicit: that size is for SEALS, not
  // for text, and the reading floor of this codebase is 21/22 px.
  { TxtLine s2 = txt_line_cut(TXT_COND_CAPTION2, sub, sr, sg, sb, 255, larg);
    float yBase = r.y + r.h - BIB_LC_PAD - (float)s2.h;
    if (yBase < y + 4.0f) yBase = y + 4.0f;
    txt_draw_alpha(s2, r.x + BIB_LC_PAD, yBase, a * 0.95f);
    if (lst_pinned(l)) {
      TxtLine fx = txt_line(TXT_COND_CAPTION2, i18n("PINNED"), color, color, color, 255);
      txt_draw_alpha(fx, r.x + r.w - BIB_LC_PAD - (float)fx.w, yBase, a * 0.95f);
    } }
}
static void drawCardList(const LstList *l, GfxRect r, float f, float a) {
  (void)pill(r, radiusPx(20.0f, r.w, r.h), f, 0);
  if (l) BIB_TWO_INKS(f, a, 200, drawCardListText(l, r, color, pa));
}

static void drawLineListText(const LstList *l, GfxRect r, float y, int color, float a) {
  int sr, sg, sb;
  char sub[220];
  float tx = r.x + 24.0f;
  inkSecondary(color, &sr, &sg, &sb);
  subtitleList(l, sub, sizeof sub);
  { float w = badgeSource(l, tx, y + (BIB_LL_H - 26.0f) * 0.5f, 26.0f, color, a);
    if (w > 0.0f) tx += w + 26.0f; }
  { TxtLine s2 = txt_line_cut(TXT_COND_CAPTION2, sub, sr, sg, sb, 255, 340.0f);
    float xDir = r.x + bibW() - 24.0f;
    TxtLine t = txt_line_cut(TXT_COND_CALLOUT, l->title_text, color, color, color, 255,
                                 xDir - (float)s2.w - 60.0f - tx);
    txt_draw_alpha(t, tx, y + (BIB_LL_H - (float)t.h) * 0.5f, a);
    txt_draw_alpha(s2, xDir - (float)s2.w,
                       y + (BIB_LL_H - (float)s2.h) * 0.5f, a * 0.95f);
    if (lst_pinned(l)) {
      TxtLine fx = txt_line(TXT_COND_CAPTION2, i18n("PINNED"), color, color, color, 255);
      txt_draw_alpha(fx, xDir - (float)s2.w - (float)fx.w - 32.0f,
                         y + (BIB_LL_H - (float)fx.h) * 0.5f, a * 0.95f);
    } }
}
static void drawLineList(const LstList *l, float y, float f, float a) {
  GfxRect r = { bibX(), y, bibW(), BIB_LL_H };
  (void)surfaceLine(r, radiusPx(14.0f, r.w, r.h), f, a);
  if (l) BIB_TWO_INKS(f, a, 235, drawLineListText(l, r, y, color, pa));
}

// Screen header. With an open list it becomes a path back ("Listas ›
// name"), and no longer the screen's title: whoever is three levels deep needs to see
// where they are, not the name of the app.
// Under the words of the big picture: who has it saved.
static void stageFoot(const char *id, float x, float y, float w, float a) {
  static CatItem of;
  snprintf(of.imdb, sizeof of.imdb, "%s", id);
  drawSource(&of, x, y + 14.0f, w, 205, a);
}
static void drawStage(Uint32 now) {
  StageAt at = { { 0, 0, BIB_LG_PICTURE, NV_SCREEN_H }, STAGE_LEFT, bibX(), BIB_LG_BASE, 170.0f, 560.0f,
                 BIB_LG_X - 56.0f - bibX(), 4, stageFoot };
  if (at.w > 760.0f) at.w = 760.0f;
  title_stage_draw(&stage, &at, now);
}

static void drawHeader(void) {
  char path_str[260];
  const char *ttl = "Library";
  if (hasIsOpen) {
    snprintf(path_str, sizeof path_str, "%s  ›  %s", i18n("Lists"), is_open_f.title_text);
    ttl = path_str;
  }
  { TxtLine t = txt_line_cut(TXT_COND_TITLE2, ttl,
                                 255, 255, 255, 255, bibW() - 320.0f);
    txt_draw(t, bibX(), NV_BIB_Y); }

  // Origin seal, aligned to the right of the usable area. Spaced on purpose: on the
  // web it has letter-spacing 4 and reads as a label, not as a word.
  //
  // THE SEAL SAYS THE TRUE ORIGIN. It was hardcoded to "NUVIO", which is the name of the
  // app and not the source of the data. Without Trakt credentials the library is local,
  // and the seal says so. With an account AND Trakt at the same time, "Salvos" is a MIX
  // of the two lists and no single label is complete: the account stays in front,
  // which is the one that answers the question the seal exists to answer — "does this
  // follow my other devices?".
  { const char *f =
        hasIsOpen ? labelSource(is_open_f.source2)
      : mode == MODE_LISTS ? (source2 == SOURCE_NUVIO ? "NUVIO"
                             : source2 == SOURCE_SIMKL ? "SIMKL"
                             : source2 == SOURCE_PINNED ? "LOCAL"
                             : "TRAKT")
      : mode == MODE_CLOUD ? (trakt_active() ? "TRAKT" : "LOCAL")
      : (account_lib_has_account() ? badgeBoxHigh("Account")
                              : settings_saved_no_simkl() && simkl_active() ? "SIMKL"
                              : trakt_active() ? "TRAKT" : "LOCAL");
    // TRAKT COMES OUT AS A LOGO, not as a word. The other origins stay spaced
    // text because there is no wordmark of theirs in the package — "SIMKL" and "NUVIO"
    // written out are what exists, and inventing a drawing would be worse.
    //
    // 38 px OF BOX, and not the ~19 of the text seal. The number came from looking at the
    // enlarged capture: the file has ascender and descender slack, so the
    // 30 box I tried first left the letters with ~17 px of visible height
    // — less than the "LOCAL" it replaces. With 38 the letters
    // come out at ~22 px, with the same presence as the old text, and the ~100 px of
    // width still fit comfortably in the right margin.
    //
    // White, which is the color of the FILE itself, over the page's dark background.
    if (!strcmp(f, "TRAKT")) {
      float w = brandTraktWidth(38.0f);
      if (w > 0.0f) {
        brandTrakt(NV_BIB_DIR - w, NV_BIB_Y + 4.0f, 38.0f, 255, 0.92f);
        return;
      }
    }
    { float w = txt_tracking(TXT_COND_CALLOUT, f, 128, 128, 128, -1.0f, 0.0f, 0.0f, 4.0f);
      txt_tracking(TXT_COND_CALLOUT, f, 128, 128, 128,
                   NV_BIB_DIR - w, NV_BIB_Y + 10.0f, 0.9f, 4.0f); } }
}

// Summary on the right of the modes bar, and the message of the last action when there is one.
static void drawSummary(void) {
  char summary[220];
  const char *txt = summary;
  if (messageUntil > 0.0f && message[0]) txt = message;
  else if (hasIsOpen) {
    snprintf(summary, sizeof summary, "%d %s   ·   %s", nCells,
             i18n(nCells == 1 ? "title" : "titles"),
             i18n(lst_items_loading() ? "Loading" : "Back: list of lists"));
  } else if (mode == MODE_LISTS) {
    snprintf(summary, sizeof summary, "%d %s", nCells,
             i18n(nCells == 1 ? "lista" : "listas"));
  } else {
    // THE PARTS go through i18n, and not the finished sentence: the table key is the
    // WHOLE Portuguese of a string, and "0 títulos   ·   Sua lista para
    // assistir" will never exist as a key. This was the defect seen in the
    // library with the interface in English (issue #3).
    snprintf(summary, sizeof summary, "%d %s   ·   %s", nFilter,
             i18n(nFilter == 1 ? "title" : "titles"),
             i18n(mode == MODE_SAVED ? "Your watchlist"
                                      : "Your Trakt collection"));
  }
  // THE GRID CEILING IS NEVER SILENT. With the list display (one column) the
  // grid stops at BIB_MAX_LINES titles; the counter above still says
  // how many exist, and this part says where the rest is.
  if (txt == summary && nCells > BIB_MAX_LINES * columns()) {
    size_t k = strlen(summary);
    snprintf(summary + k, sizeof summary - k, "   ·   %s",
             i18n("the rest in grid view"));
  }
  // THE OK HINT, ONLY ONCE. It was repeated inside the three selector boxes;
  // now it goes in front of the summary, and ONLY while focus is on the selector
  // strip — which is when it answers something. A line of its own below the
  // strip (tried first) landed on top of the grid's top.
  if (!hasIsOpen && focus.row == BIB_ROW_PICK && txt == summary) {
    char withHint[260];
    snprintf(withHint, sizeof withHint, "%s   ·   %s",
             i18n(mode == MODE_LISTS && pickSel == 2 ? "OK: type"
                  : mode != MODE_LISTS && (pickSel == P_GENRE || pickSel == P_LENGTH) ? "OK: choose" : "OK: change"),
             summary);
    snprintf(summary, sizeof summary, "%s", withHint);
  }
  // The selectors of the titles take their whole line: there the summary goes next to the
  // tabs, one line up.
  { int up = !hasIsOpen && mode != MODE_LISTS;
    float lineY = hasIsOpen || up ? NV_BIB_MODE_Y : NV_BIB_PICK_Y;
    float lineH = hasIsOpen ? 72.0f : up ? NV_BIB_MODE_H : BIB_PICK_H;
    // The summary shares the strip with the selectors (or the actions): with the fixed rail
    // they moved 144 to the right and the previous 760 fell on top of the
    // last one. The ceiling is now what remains up to the edge, with a 40 gap.
    float end_pos = hasIsOpen ? bibX() + 520.0f + 520.0f + 300.0f + 2.0f * 24.0f
                          : up ? bibX() + BIB_N_MODES * NV_BIB_MODE_STEP
                          : pickerX(nPick() - 1) + pickerWidth(nPick() - 1);
    float ceiling = NV_BIB_DIR - end_pos - 40.0f;
    TxtLine info = txt_line_cut(TXT_COND_CAPTION2, txt, 150, 153, 162, 255,
                                    ceiling < 760.0f ? (ceiling > 0.0f ? ceiling : 0.0f) : 760.0f);
    txt_draw(info, NV_BIB_DIR - info.w,
                 lineY + (lineH - info.h) * 0.5f); }
}

void library_draw(Uint32 now) {
  int lines, r, c, nc = columns();
  float stepC, stepL, gy;
  // Same adjustment, same discipline as the home: the light rim of GFX_CARD is
  // turned on here and RETURNED at the end, because the variable is global and the other
  // screens draw cards too.
  gfx_border_focus_current = settings_border_focus() ? 1.0f : 0.0f;
  drawnEm = now ? now : 1u;
  // The screen was already cleared with the background color by glClearColor/glClear in main.c
  // before app_draw. Painting over it was a full-screen layer thrown
  // away per frame — and the dominant cost on this GPU is fill rate (gfx.c records
  // that TWO full-screen layers dropped the Mali-G71 to ~40fps).

  if (stageOn()) drawStage(now);
  drawHeader();
  if (hasIsOpen) drawActions();
  else {
    for (int a = 0, slot = 0; a < BIB_N_MODES; a++)
      if (modeVisible(a)) drawMode(a, slot++, animMode[a]);
    for (int p = 0; p < nPick(); p++)     drawPicker(p, animPick[p]);
  }
  drawSummary();

  if (nCells == 0) {
    drawEmpty(now);
    drawMenu();
    if (keyboard_is_open()) keyboard_draw(now);
    gfx_border_focus_current = 1.0f;
    return;
  }

  lines = nLines();
  if (lines > BIB_MAX_LINES) lines = BIB_MAX_LINES;
  stepC = stepColumn(); stepL = stepLine(); gy = gradeY();

  gfx_crop(0.0f, gy - BIB_CUT, NV_SCREEN_W, NV_SCREEN_H - gy + BIB_CUT);
  // Two passes: the focused item scales 2% and needs to be drawn LAST,
  // otherwise the neighbor on the right cuts its border.
  for (int pass = 0; pass < 2; pass++)
    for (r = 0; r < lines; r++) {
      float top = gy + r * stepL - scrollY;
      float a;
      if (top > NV_SCREEN_H || top + heightLine() < -80.0f) continue;
      a = top >= gy - BIB_CUT ? 1.0f
        : anim_clamp((top + heightLine() - (gy - BIB_CUT)) / (heightLine() * 0.7f), 0.0f, 1.0f);
      if (a <= 0.005f) continue;

      for (c = 0; c < nc; c++) {
        int i = r * nc + c;
        float f;
        if (i >= nCells) break;
        f = (c < NV_BIB_COLUMNS) ? animFocus[r][c] : 0.0f;
        if ((pass == 0) == (f > 0.01f)) continue;

        if (state() == EST_LISTS) {
          const LstList *l = lst_list(i);
          if (display == VIS_LIST) drawLineList(l, top, f, a);
          else drawCardList(l, (GfxRect){ bibX() + c * stepC, top,
                                                widthCardList(), BIB_LC_H }, f, a);
          continue;
        }
        { CatItem tmp;
          const CatItem *ci;
          if (state() == EST_ITEMS) ci = lst_item(i, &tmp) ? &tmp : NULL;
          else                       ci = itemFilter(filter[i], &tmp);
          if (display == VIS_LIST) drawLineTitle(ci, top, f, a);
          else {
            int at = focusedCell();
            float moves = at >= 0 && r == at / nc ? card_open_shift(i - at) : 0.0f;
            int lg = large();
            drawPoster(ci, (GfxRect){ gradeX() + c * stepC + moves, top, lg ? BIB_LG_W : NV_BIB_CARD_W,
                                      lg ? BIB_LG_H : NV_BIB_POSTER_H }, f,
                       lg ? a * (1.0f - 0.26f * gridA * (1.0f - f)) : a,
                       (r < BIB_MAX_LINES && c < NV_BIB_COLUMNS) ? &revArt[r][c] : NULL, now);
            if (i == at) rectFocus = posterAt;
          } }
      }
    }
  gfx_no_crop();
  drawMenu();
  if (keyboard_is_open()) keyboard_draw(now);
  gfx_border_focus_current = 1.0f;
}
