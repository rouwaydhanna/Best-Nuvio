// Native Home compatible with Nuvio 1.0.1 legacy's modern interface:
// hero at the top, top navigation and horizontal poster rows. The native
// infrastructure handles async cache, focus and transitions.
#include "skeleton.h"
#include "home.h"
#include "eyes.h"
#include "opening.h"
#include "app.h"
#include "art_stack.h"
#include "missing_art.h"
#include "live_color.h"
// NV_LIGHT (tools/tizen.sh --leve): diagnostics build without the focused
// poster animation, one of the suspects of the #72 freeze.
#ifdef NV_LIGHT
#  define NV_NO_GIF 1
#else
#  define NV_NO_GIF 0
#endif
#include "trakt.h"
#include "simkl.h"
#include "lang.h"
#include "cat_order.h"
#include "home_state.h"
#include "art_cache.h"
#include "rows.h"
#include "resume.h"
#include "see_all.h"
#include "ctxmenu.h"
#include "card_open.h"
#include "milestone.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "focus.h"
#include "anim.h"
#include "reveal.h"
#include "layout.h"
#include "settings.h"
#include "menu.h"
#include "cw_order.h"
#include "catalog.h"
#include "hero_art.h"
#include "collections.h"
#include "addons.h"   /* addons_name_by_id: o addon de um grupo de colecoes */
#include "gif.h"
#include "gif_collection.h"
#include "badges.h"
#include "available.h"
#include "new_episode.h"
#include "card_label.h"
#include "schedule.h"
#include "history.h"
#include "yours.h"
#include "coming_up.h"
#include "profiles.h"
#include "imdb_ep.h"
#include "extras.h"
#include "director.h"
#include "discovery.h"
#include "home_local.h"
#include "data.h"
#include <strings.h>
// Declared by hand instead of including detail.h: that header includes THIS one
// (because of HomeItem), and the cycle only doesn't blow up thanks to the
// guards. A one-line function isn't worth tying the two files together.
float detail_progress(void);
int detail_is_open(void);
int player_is_open(void);
#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <stdlib.h>
#include <math.h>
#include <ctype.h>
#include <time.h>
#include "trailer.h"
#include "trailer_player.h"
#include "screensaver.h"
#include "tonight.h"
#include "progress.h"
#include "dropped.h"
#include "trailer_imdb.h"
#include "trailer_apple.h"
#include "trailer_source.h"
#include "pointer.h"

#define MAX_ART   64
// 16, the web's ceiling for THIS runtime: HOME_MAX_ROWS_LEGACY_TV in
// js/ui/screens/home/homeConstants.js, the branch isLegacyTvRuntime() picks.
// HOME_MAX_ROWS_DEFAULT's 40 is for the desktop browser.
#define MAX_ROW    32
// 13 and not 12: it's 12 POSTERS plus the "See all" card's column, which takes
// the position after the last art. With 12 here, animFocus[r][12] wrote outside
// the array — the card never lit up on focus and the neighbour's memory was
// silently corrupted.
#define MAX_CARDS 33
#define CW_PAGE 12
// The editorial strip needs a third alternative so it doesn't visually end
// after only two cards. When the catalog that became the spotlight delivers
// fewer than that, we complete with titles already published in the next
// catalog — without inventing items, art or metadata.
#define HIGHLIGHT_OPTIONS 3

typedef struct {
  char title_text[96];
  KindRow kind;
  int n;
  // Resume has the full list, but releases navigation in pages. 1 = continue; 2
  // = next episodes. The indexes live outside the regular rows' short array and
  // the animations only use visible slots.
  int total, listContinues;
  // First item of THIS row in the catalog. Before, drawing did `r * 8 + c`,
  // i.e. each row was a fixed window of 8 in the flat array — which only worked
  // because there were four hardcoded rows. With rows coming from addon
  // catalogs each has its own size.
  int ini;
  // The "See all" card takes column `n` (the one after the last art). Kept per
  // row because only those from an addon catalog have it.
  int seeAll;
  char base[600], catId[96];
  // "movie" | "series" from the CATALOG. `tipo` above is the card's shape
  // (portrait/landscape), which is something else — neither can be deduced from
  // the other.
  char catKind[8];
  // This row's catalog key. Exists so focus survives a
  // republish: discovery now publishes on every row arriving from the network,
  // and finding it again by INDEX doesn't work — a new row may come in the
  // middle, because the order comes from art/fileiras.txt.
  char key2[192];
  int folders[MAX_CARDS];
  int stackN;
  // Normally a row's items are contiguous in `cat[]` and `ini` is enough. The
  // spotlight strip may get an alternative from another catalog when the
  // original source has only two items; in that case we keep the real indexes,
  // preserving the title's identity, art and navigation.
  int items[MAX_CARDS];
  int usesItems;
  // Cover format of a collection: 0 no art yet, 1 portrait, 2 square, 3 landscape 4:3, 4
  // landscape 16:9. The collection may contain photos of people or wide banners; the
  // format can't be fixed for all rows.
  int formatCollection;
  // This row's SIZE factor, chosen in Settings (rows.c). It lives in the Row
  // and not in a per-key lookup inside drawing: widthOf/heightOf are called
  // several times per row per FRAME, and each per-key lookup costs a mutex and
  // a scan of 64 strings. 0 = never filled, read as 1.0 — the case of the
  // fallback table below and of rows built with `Fileira v={0}`.
  float scale;
  // SCHEDULE ROW (ROW_SCHEDULE_KEY): 1 = draw the timeline strip above the
  // cards. Per card: the local day it airs ("2026-12-09"), the airing instant
  // (UTC seconds, 0 = only the day is known) and the episode.
  int schedule;
  char agDay[MAX_CARDS][12];
  long long agInst[MAX_CARDS];
  short agT[MAX_CARDS], agE[MAX_CARDS];
  signed char agSit[MAX_CARDS];   // AgStatus, for cards with no date
  signed char agMovie[MAX_CARDS], agLanc[MAX_CARDS];   // movie card + AgLanc
  // The first agPast cards are what was watched, the oldest first; agE2 is the last of
  // several episodes watched on one day. The row opens on the card after them.
  int   agPast;
  short agE2[MAX_CARDS];
  // The same row as tall as the screen ("What is next for you", coming_up.h): only what has
  // a day, and no "See all".
  int   tall;
  // The "Tonight" row (tonight.c): why each card is there, written under it.
  int  tonight;
  signed char tnWhy[MAX_CARDS];
  char tnText[MAX_CARDS][48];
} Row;

static int cwHome[CAT_MAX], nCwHome, nextHome[CAT_MAX], nNextHome;
static int rowItemIndex(const Row *f, int column) {
  if (!f || column < 0 || column >= (f->listContinues ? f->total : f->n)) return -1;
  if (f->listContinues) return f->listContinues == 1 ? cwHome[column] : nextHome[column];
  return f->usesItems ? f->items[column] : f->ini + column;
}

static char bd[MAX_ART][512];    int nBd = 0;    // backdrops 16:9
static char pst[MAX_ART][512];   int nPst = 0;   // posters 2:3

// FALLBACK, and only that: it's what Home shows while the network hasn't
// answered, or when none answered. The real rows come from cat_row(), built in
// discovery.c from the catalogs the addons declare. NO "Continue watching"
// HERE, and its absence is the fix.
//
// This table is the fallback shown while the network hasn't answered, and it
// points at the first positions of the PACKAGE catalog. Calling those positions
// "Continue watching" told the user those were THEIR half-watched titles — when
// they're the packager's forty demo titles. On first startup, before the
// account answered, Home opened with a stranger's "continue watching". That's
// issue #19.
//
// The other three stay: "Popular" and "Trending" are a showcase and don't claim
// to belong to anyone. The continue row only comes from real progress —
// progress.c, the account or Trakt — in montarContinuar (discovery.c).
static Row rows[MAX_ROW] = {
  { .title_text="Popular - Movies", .kind=ROW_NORMAL, .n=8, .ini=0 },
  { .title_text="Popular - S\xc3\xa9rie", .kind=ROW_NORMAL, .n=8, .ini=8 },
  { .title_text="Trending", .kind=ROW_NORMAL, .n=8, .ini=16 },
};
static int nRows = 3;
static int resumeIndex = -1;
static char resumeId[64];
static unsigned resumeRev, resumeApplied;
static int resumeGone;   // its place was removed: no "Resume now" until it is played again
static int requestSocial;
static int requestPersonSocial;
static CatItem personSocial;
int home_asked_person_social(CatItem *out2) {
  if (!requestPersonSocial) return 0;
  requestPersonSocial=0; if(out2)*out2=personSocial; return 1;
}
int home_asked_social(void) { int v=requestSocial;requestSocial=0;return v; }

// Request to open the CHANNEL GUIDE: a channel row's "See all" doesn't lead to
// the poster grid — it leads to the guide, and OK on a channel card opens the
// guide already focused on it. `guideId` keeps the id for guide_focus_id.
static int requestGuide;
static int requestSchedule;
// The episode that OK asked for by its number. 0 = the one the title is at.
static int playT, playE;
int home_asked_episode(int *t, int *e) {
  int is = playT > 0 && playE > 0;
  if (is) { *t = playT; *e = playE; }
  playT = playE = 0;
  return is;
}
int home_asked_schedule(void) { int v = requestSchedule; requestSchedule = 0; return v; }
static char guideId[80];
static int rowEhChannel(const Row *f) {
  return f && (!strcmp(f->catKind, "channel") || !strcmp(f->catKind, "tv"));
}
int home_asked_guide(char *id, int size) {
  if (!requestGuide) return 0;
  requestGuide = 0;
  if (id && size > 0) { snprintf(id, (size_t)size, "%s", guideId); guideId[0] = 0; }
  return 1;
}

// Classifies only the catalog's public names. Never inspects the URL (which may
// contain tokens) nor invents awards or availability.
static int containsName(const char *name_str, const char *term) {
  size_t n = strlen(term);
  for (; name_str && *name_str; name_str++) {
    size_t i;
    for (i = 0; i < n && name_str[i] &&
         tolower((unsigned char)name_str[i]) == (unsigned char)term[i]; i++) {}
    if (i == n) return 1;
  }
  return 0;
}
static KindRow profileCatalog(const char *name_str) {
  static const char *awards[] = {"oscar", "academy", "award", "premia", "cannes", "golden globe"};
  static const char *services[] = {"netflix", "disney", "prime video", "amazon", "apple tv", "hbo", "max -", "paramount", "globoplay", "mubi", "crunchyroll"};
  // Top 100 / Top 10 become the ranked stack. Detects by the title the catalog
  // brought (e.g. "Top 100 · Movies"), not by id — the id is the addon's and
  // can be anything.
  if (containsName(name_str, "top 100") || containsName(name_str, "top100") ||
      containsName(name_str, "top 10") || containsName(name_str, "top10"))
    return ROW_TOP10;
  for (size_t i = 0; i < sizeof awards / sizeof awards[0]; i++)
    if (containsName(name_str, awards[i])) return ROW_COLLECTION;
  for (size_t i = 0; i < sizeof services / sizeof services[0]; i++)
    if (containsName(name_str, services[i])) return ROW_SERVICE;
  return ROW_NORMAL;
}
static int editorial(KindRow t) {
  return t == ROW_HIGHLIGHT || t == ROW_HIGHLIGHT_SQUARE
      || t == ROW_COLLECTION || t == ROW_SERVICE
      || t == ROW_SOCIAL;
}


static Focus focus;
static HomeItem itemFocus;      // filled during drawing, read by the transition
static int  hasItemFocus = 0;
static float animFocus[MAX_ROW][MAX_CARDS];
// CARD MICRO-ANIMATIONS (reveal.h). One record per grid slot for arriving art;
// a single one for the focus light, because only one card has focus; and the
// instant each row started coming in (0 = already in).
static RevealArt  revArt[MAX_ROW][MAX_CARDS];
static int cardColumn[MAX_ROW][MAX_CARDS];
static int cardSlot(int r, int c) {
  int s=c%MAX_CARDS;
  if(cardColumn[r][s]!=c) {
    cardColumn[r][s]=c;animFocus[r][s]=0;
    memset(&revArt[r][s],0,sizeof revArt[r][s]);
  }
  return s;
}
static float *cardFocus(int r,int c) { return &animFocus[r][cardSlot(r,c)]; }
static RevealArt *cardReveal(int r,int c) { return &revArt[r][cardSlot(r,c)]; }

static void homeFreeUntil(int r,int column) {
  if(r<0 || r>=nRows)return;
  Row *f=&rows[r];
  if(!f->listContinues || column<f->n || f->n>=f->total)return;
  int n=(column/CW_PAGE+1)*CW_PAGE;
  f->n=n<f->total?n:f->total;
  focus.nColumns[r]=f->n;
}
static RevealSweep revSweep = { -1, 0, 0 };
static Uint32      rowEntersEm[MAX_ROW];
static int         rowNBefore[MAX_ROW];
// Last frame the rows were drawn. A long absence (Home hidden behind the
// player, Settings, the profile picker) makes the visible rows come in again,
// cascading, on return.
static Uint32      rowsViewsEm;
static float scrollX[MAX_ROW];
static float scrollY = 0.0f;
// Velocities of the slide's 2nd-order springs. They sit next to the position
// because anim_spring2() needs both. See anim.h.
static float velX[MAX_ROW];
// Rows the limit cut in the last build — collections included. See the comment
// at the cut, in rebuild().
static int   cutByLimit;
static float velY = 0.0f;
static int quit = 0, requestOpen = 0, requestPlay = 0, requestMenu = 0;
// BACK ON HOME ASKS FOR CONFIRMATION. See home_event; the notice is drawn in
// home_draw while the window is open.
#define HOME_QUIT_MS 3000
static Uint32 quitAskedEm;
static Uint32 okSince = 0;
static int okPressing = 0;
static int okLongFired = 0;
static int okConsumeRelease = 0;
static float okHold = 0.0f;

// --- hero carousel --- THE SPOTLIGHT IS HOME'S FIRST ROW, not a decorative
// header.
//
// Owner's request: "the hero should be a row we can flip sideways, with the play
// button; when going down it stays normal as it is".
//
// The alternative was making the spotlight a real row 0, inside `fileiras[]`. It
// doesn't fit: that array is the CATALOG list (each row has base, catId, cards
// and its own horizontal scroll), and the spotlight has none of that — it has
// one item at a time and fills the screen. A state bit next to focus describes
// better what the screen does: there's a step ABOVE row 0.
static int focusHero = 1;

// --- 2.0: ONE PICTURE, ONE ROW ----------------------------------------------
//
// The picture of the focused title fills the screen, its text sits on the left
// and ONE row lives at the bottom; Down slides the next one in. There is no
// spotlight page: the first card already is it. Everything that depended on the
// stacked layout asks these functions, so turning the setting off gives back
// exactly the previous Home.
static int oneRow(void) { return settings_one_row() && settings_hero_on(); }
// "Show the spotlight" off in the older looks: the rows take its place, right
// under the top bar, and focus has no step above the first row.
static int noSpotlight(void) { return oneRow() || !settings_hero_on(); }
static float shelfTop(void) {
  return oneRow() ? NV_ONE_TOP : settings_hero_on() ? NV_SHELF_TOP : NV_SHELF_TOP_BARE;
}
// Until the first key, focus stays on the first card even if rows arrive above.
static int keyPressed;
// 1.6: 0..1, how much the cards outside focus are dimmed. Eases toward 1 while
// focus is in the rows (and the setting is on), toward 0 on the spotlight.
static float darkenFocus;
// Spotlight page dots: how "current" each dot is (0 = dot, 1 = pill). Springs,
// so the pill stretches into the new dot while the old one shrinks and fades.
static float pointA[16], pointV[16];
#define NV_DARKENS_OUTSIDE 0.32f
// When the last key was seen. The spotlight carousel only moves after the
// remote stays QUIET: with the spotlight in focus there's a counter on screen ("3
// / 10") and an art the person chose — swapping it under them every seven seconds
// reads as the TV disobeying, and each swap costs a 1920 texture (~8 MB), which
// on the C9 (128 MB ceiling) evicts the visible posters.
//
// NEVER stays 0 once Home is live: a static zero made `agora - 0 >= 12 s` true as
// soon as startup (login + catalog) passed 12 s, and the carousel advanced at the
// SAME instant Home settled — killing the spotlight trailer's window (#86: detail
// plays, hero doesn't start).
static Uint32 heroUltKey;
#define HOME_HERO_IDLE_MS 12000
// How many titles the spotlight goes through with the arrow. The automatic
// carousel crossed the whole catalog (281 titles on the owner's account) —
// invisible while nobody counted, a lie as soon as a "3 / 281" shows on screen
// and the person tries to reach the end.
#define HOME_HERO_LIST 10
static int heroCurrent = 0, heroPrev = 0;
// One row at a time: the title whose picture is behind, the one in focus from the press on,
// also while the texts still wait for the focus to rest (heroCurrent).
static ArtStack heroArt;
static int heroFocused = -1;
static float heroCopyA = 1.0f;     // the texts step aside while they are of another title
// Direction of the last Left/Right on the spotlight: the neighbour on that
// side is pre-decoded first (see the 1.6 neighbour warm-up in drawHero).
static int heroLastStep = 1;
static char artHeroView[512];
// Hero candidate and since when it's the candidate. See NV_HERO_REST_MS.
static int    heroPending = 0;
static Uint32 heroPendingEm = 0;
// ART ALREADY CHOSEN BUT NOT YET ON AIR.
//
// The NV_HERO_REST_MS rest decides WHEN to swap; this decides WHETHER it can
// swap yet. Before, at the rest instant the old art started fading and the new
// one only showed when its texture was ready — in between it was EMPTY, and
// moving fast along the row the owner saw the background flash between arts.
// Now the old one stays IN PLACE until the new one is decoded; only then does
// the swap begin. Moving fast no longer touches the background.
static int    heroWanted = -1;
// When heroWanted was announced. It's the clock for the NV_HERO_WAIT_MS
// ceiling.
static Uint32 heroWantedEm = 0;
// Hero wait telemetry — see the block that prints it, in drawing.
static int heroOverflowed, heroWaitN, heroWaitOverflows;
static unsigned heroWaitSum, heroWaitWorst;
// The item whose hero blew the deadline and hasn't had its art decoded yet, and
// the instant it became wanted. -1 = nobody late.
static int      heroLateItem = -1;
static unsigned heroLateEm;

// --- FOCUSED POSTER EXPANDING AT REST
// -----------------------------------------
//
// `focusedPosterBackdropExpandEnabled` and `...DelaySeconds` already existed in
// art/ajustes.txt and settings.c, but NOTHING in drawing read them — the
// setting was on the Settings screen with no effect at all. It's the behaviour
// the owner calls "the card growing when it's still": focus lands on a poster,
// and after a few seconds it opens into the LANDSCAPE art, pushing its
// neighbours.
//
// Kept per row/column and not only the target, because moving focus must CLOSE
// what was open on the same frame it starts the new one's clock.
static int    expRow = -1, expColumn = -1;
static Uint32 expSince = 0;
static float  expOpens = 0.0f;   // 0 fechado, 1 aberto
// THE CARD THAT WAS OPEN closes gradually after the focus leaves it (Roro,
// 1.5.90: leaving an expanded poster was janky; it snapped shut in one frame
// and the row jumped by the whole difference). Its width and the push on the
// cards after it shrink on the same spring the opening uses.
static int    expClosesRow = -1, expClosesCol = -1;
static float  expCloses = 0.0f;
// Opening (or closing) amount of card c of row r this frame.
static float expOf(int r, int c) {
  if (r == expRow && c == expColumn) return expOpens;
  if (r == expClosesRow && c == expClosesCol) return expCloses;
  return 0.0f;
}

// MEASURED on the TCL (1920x1080, com.nuvio.tv), capturing 0.8 s and 7.8 s
// after the
// key: the focused card goes from 214x320 to 565x320. THE HEIGHT DOESN'T CHANGE
// and the LEFT edge stays at x=102 — it only grows to the right and pushes the
// neighbours. 565/320 = 1.77, i.e. 16:9 at the same height.
#define NV_EXP_ASPECT (16.0f / 9.0f)

// Row that can expand: only the PORTRAIT poster one. Continue watching and
// landscape posters already show the wide art — there's nothing to open into.
static int canExpand(int r) {
  if (oneRow()) return 0;      // the picture is already on the whole screen
  if (r < 0 || r >= nRows) return 0;
  if (rows[r].kind != ROW_NORMAL) return 0;
  return !settings_posters_landscape();
}
// CARDS THAT ARE ALREADY WIDE (Roro, 09/12: "some posters ... are bigger ...
// not expandable ... what about the trailers?"): the editorial rows (16:9
// panoramic, 4:3, collections, services) and landscape posters. They don't
// open; their trailer plays muted inside the card's own frame once the focus
// rests for the expand delay, and CH+ grows it to full screen exactly like an
// expanded poster. Not Continue watching / resume / friends' activity.
static int trailerNoExpand(int r) {
  if (oneRow()) return 0;      // the trailer plays behind the row (home_trailer_step)
  if (r < 0 || r >= nRows) return 0;
  switch (rows[r].kind) {
    case ROW_HIGHLIGHT: case ROW_HIGHLIGHT_SQUARE:
    case ROW_COLLECTION:  case ROW_SERVICE: return 1;
    case ROW_NORMAL:   return settings_posters_landscape();
    default:               return 0;
  }
}
// The focus has rested on the card for the expand delay (set in the
// expansion clock, home_update). Only meaningful with trailerNoExpand.
static int expWaited;
static Uint32 heroSwapEm = 0;
// FADE OUT -> EMPTY -> HARD CUT. See the measurement in NV_HERO_FADE_MS.
// `heroLeaves`   alpha of the art LEAVING: 1 at the swap instant, 0 at the end.
// `heroEnters` 0 while the new art is hidden; becomes 1 at once, on the
// frame the texture is ready AND the fade has finished.
static float heroLeaves   = 0.0f;
static float heroEnters = 1.0f;
// SPOTLIGHT TRAILER (trailer.h; owner, 20/09/2026: "make it play on the hero
// too"). With focus still on the hero and the art settled, wait
// NV_TRAILER_HERO_WAIT_MS and swap the art for the title's muted trailer, in
// the same rectangle. Moving focus, leaving Home or opening anything on top
// (app.c says so via `topo`) goes back to the art. One attempt per title
// per focus stop: a trailer that ended doesn't restart.
static Uint32 heroTrailerSince = 0;
static int    heroTrailerItem = -1, heroTrailerTried = 0;
static char   heroTrailerImdb[24];
static Uint32 heroTrailerPreparingUntil = 0;
// 0 = no source yet, 1 = Apple, 2 = YouTube, 3 = final failure. Apple and
// YouTube count as separate attempts; an Apple error frees exactly one fallback
// attempt without reopening the same URL.
static int    heroTrailerSource = 0, heroTrailerAppleFailed = 0;
// TRF_* of the open source (trailer_source.h), only so the log says which one
// gave up.
static int    heroTrailerWhich = 0;
static float  heroTrailerFade = 0.0f;
static char   heroTrailerYoutubeId[16];
static int heroTrailerHolding(Uint32 now);

static Uint32 heroTrailerDeadlinePrep(Uint32 now) {
  // The 3200 ms limit resolves the first source; after choosing Apple or
  // YouTube, each element needs its own window to produce `playing`. That
  // avoids opening an already-expired fallback when Apple arrives at the last
  // instant of the resolution window. With at most two sources, the total
  // ceiling stays finite and is declared in layout.h.
  return now + NV_TRAILER_HERO_PREPARES_MS;
}

static void loadsDir(const char *dir, char dest[][512], int *n, const char *sub) {
  char path_str[512];
  if (sub) snprintf(path_str, sizeof path_str, "%s/%s", dir, sub);
  else snprintf(path_str, sizeof path_str, "%s", dir);
  DIR *d = opendir(path_str);
  if (!d) return;
  struct dirent *e;
  while ((e = readdir(d)) && *n < MAX_ART) {
    if (!strstr(e->d_name, ".jpg") && !strstr(e->d_name, ".png")) continue;
    snprintf(dest[*n], 512, "%s/%s", path_str, e->d_name);
    (*n)++;
  }
  closedir(d);
}

// The card's shape comes from TWO preferences, not the row type:
//
// `modernLandscapePostersEnabled` swaps the 2:3 poster (212x322) for the 16:9
// landscape card (318x182.9). MEASURED in the web app with the preference on.
//
// `continueWatchingCardStyle` decides the "Continue watching" row:
// "card" and "wide" draw landscape, "poster" uses the same 2:3 as the others.
// "Item width" (posterCardWidthDp) BECOMING A REAL SIZE.
//
// The option existed in Settings, was stored and synced with the account — and
// didn't
// move ONE pixel: settings_width_poster_dp() had NO consumer in the whole app.
// Only the rounding (the neighbouring setting) was applied. @praveencudz's
// report on #42: "poster size increases in the settings was not working".
//
// RELATIVE SCALE, not the web's formula. The web computes width from dp
// (`buildModernHomeSizingStyle`: dp * 0.84 * 1.08 * 2), and applying that here
// would give 229 px at the factory default against the 212 this app uses — and
// 212 isn't a guess, it's the MEASUREMENT of the web app running at 1920x1080
// (see NV_CARD_W in layout.h). Scaling by the default keeps exactly what was
// already measured: at 126 dp the factor is 1.0 and nothing changes; 200 dp
// gives 1.59x and 72 dp 0.57x, the same range the option offers there.
//
// THE HEIGHT FOLLOWS, otherwise the poster stops being 2:3 and the art
// distorts.
static float scaleOfSetting(void) {
  int dp = settings_width_poster_dp();
  if (dp < 72 || dp > 200) return 1.0f;    // value from another version: don't touch
  return (float)dp / 126.0f;               // 126 = o padrao de fabrica
}

static float widthOf(KindRow t) {
  switch (t) {
    case ROW_CONTINUE: return NV_HIGHLIGHT_W;
    // Existing editorial option: 16:9 panoramic card.
    case ROW_HIGHLIGHT: return NV_HIGHLIGHT_EDITORIAL_W;
    // Additional option from the reference: larger and almost square, at 4:3.
    case ROW_HIGHLIGHT_SQUARE: return NV_HIGHLIGHT_SQUARE_W;
    case ROW_COLLECTION: return 480.0f;
    case ROW_SERVICE: return 360.0f;
    case ROW_SOCIAL: return 540.0f;
    case ROW_TOP10: return 212.0f;
    case ROW_RET: return 680.0f;
    // Initial ratio while the collection's first cover loads.
    case ROW_CATALOGS: return 240.0f;
    default:               return scaleOfSetting() *
                             (settings_posters_landscape() ? NV_CARD_LAND_W
                                                          : NV_CARD_W);
  }
}
// How many titles the hero goes through. Comes from the catalog when it exists.
static int nCollectionHero(void) { int n = cat_n(); if (n) return n; return nBd ? nBd : 1; }
// THE SET OF TITLES THE SPOTLIGHT GOES THROUGH.
//
// Three sources, chosen in the rows sheet (row_hero_source):
// ""   the first ones in the catalog, which is what Home always did "*"  a
// random draw from the catalog ...  a row's key: the spotlight shows its titles
//
// KEEPS THE INDEXES, not a range: the chosen row may shrink, the catalog may be
// republished and the draw isn't contiguous by definition. A range would
// survive none of the three.
static int heroSet[HOME_HERO_LIST];
static int heroSetN;
// Signature of what the list depends on. Redoing the list every frame would
// cost the preference strcmp and a row scan; redoing only when something
// changed costs three integer comparisons.
static unsigned heroSetRev, heroSetRowRev;
static int heroSetCat, heroSetNRow;

// STABLE draw within the session: the shuffle uses its own seed that only
// changes when the list is redone. Drawing every frame would give a different
// spotlight per frame; drawing once per startup is what "random list" means to
// someone on the couch.
static unsigned heroSeed;

// The Continue watching row on the home (its titles, most recent first), or
// NULL when the home has none or it is empty.
static const Row *heroRowCw(void) {
  int i;
  for (i = 0; i < nRows; i++)
    if (rows[i].listContinues == 1 && rows[i].total > 0) return &rows[i];
  return NULL;
}
// Is catalog index `idx` one of the titles in Continue watching? Then the
// highlight offers Resume instead of only opening the page.
static int heroEhResumed(int idx) {
  const Row *cw = heroRowCw();
  int k;
  if (!cw || idx < 0) return 0;
  for (k = 0; k < cw->total; k++) if (cwHome[k] == idx) return 1;
  return 0;
}

static void heroBuildSet(void) {
  const char *source2 = row_hero_source();
  int total = nCollectionHero();
  int i;
  heroSetN = 0;
  // AUTOMATIC = WHAT YOU WERE WATCHING (Roro, 2026-12-05): the big highlight
  // shows the most recent titles of Continue watching, with Resume, instead of
  // the top of some catalog. Same source and order as the row itself, so it
  // follows whatever Settings > Continue watching > Source says. An empty row
  // (new profile, nothing watched) falls back to the catalog below.
  if (!source2[0]) {
    const Row *cw = heroRowCw();
    if (cw) {
      int k;
      for (k = 0; k < cw->total && heroSetN < HOME_HERO_LIST; k++)
        if (cwHome[k] >= 0 && cwHome[k] < cat_n()) heroSet[heroSetN++] = cwHome[k];
      if (heroSetN) return;
    }
  }
  if (source2[0] == '*' && !source2[1]) {
    // Draw without repetition: shuffles the `total` indexes with a partial
    // Fisher-Yates, using only the first HOME_HERO_LIST steps.
    int n = total < HOME_HERO_LIST ? total : HOME_HERO_LIST;
    static int deck[512];
    int m = total < (int)(sizeof deck / sizeof *deck)
          ? total : (int)(sizeof deck / sizeof *deck);
    unsigned x = heroSeed ? heroSeed : (heroSeed = (unsigned)SDL_GetTicks() | 1u);
    for (i = 0; i < m; i++) deck[i] = i;
    for (i = 0; i < n && i < m; i++) {
      int j;
      x = x * 1103515245u + 12345u;
      j = i + (int)((x >> 16) % (unsigned)(m - i));
      { int t = deck[i]; deck[i] = deck[j]; deck[j] = t; }
      heroSet[heroSetN++] = deck[i];
    }
    return;
  }
  if (source2[0]) {
    // CHOSEN ROW. Its absence doesn't erase the choice: the addon may come
    // back, and until then the spotlight falls back to automatic — which is the
    // behaviour of someone who never chose anything, not an error state.
    for (i = 0; i < nRows; i++) {
      if (strcmp(rows[i].key2, source2)) continue;
      { int k;
        for (k = 0; k < rows[i].n && heroSetN < HOME_HERO_LIST; k++) {
          int idx = rowItemIndex(&rows[i], k);
          if (idx >= 0 && idx < cat_n()) heroSet[heroSetN++] = idx;
        } }
      break;
    }
    if (heroSetN) return;
  }
  for (i = 0; i < total && heroSetN < HOME_HERO_LIST; i++) heroSet[heroSetN++] = i;
}

static void heroSetEnsure(void) {
  unsigned fr = row_revision();
  int cn = cat_n(), nf = nRows;
  // Continue watching can change order (something new was watched) without the
  // catalog size or the rows changing: its first titles enter the signature.
  const Row *cw = heroRowCw();
  unsigned cs = 0;
  if (cw) { int k; cs = (unsigned)cw->total;
    for (k = 0; k < cw->total && k < HOME_HERO_LIST; k++) cs = cs * 31u + (unsigned)cwHome[k]; }
  static unsigned heroSetCw;
  if (heroSetRev && fr == heroSetRowRev && cn == heroSetCat && nf == heroSetNRow &&
      cs == heroSetCw)
    return;
  heroSetRowRev = fr; heroSetCat = cn; heroSetNRow = nf; heroSetCw = cs; heroSetRev = 1;
  heroBuildSet();
}

// Quantos titulos o destaque oferece.
static int heroNList(void) {
  heroSetEnsure();
  return heroSetN;
}

// Posicao do titulo `idx` (indice de catalogo) dentro do conjunto, ou -1.
static int heroPosOf(int idx) {
  int i;
  heroSetEnsure();
  for (i = 0; i < heroSetN; i++) if (heroSet[i] == idx) return i;
  return -1;
}
// The catalog index at position `pos`, or -1.
static int heroIdxEm(int pos) {
  heroSetEnsure();
  return (pos >= 0 && pos < heroSetN) ? heroSet[pos] : -1;
}
// The index the arrow moves. `heroCurrent` only changes when the new art is
// ready (see the swap in drawHero), so it does NOT work as the starting point
// for the
// next step: two quick presses right would land on the same title. The intent
// lives in `heroWanted`, which changes on the press.
static int heroIntent(void) {
  return heroWanted >= 0 ? heroWanted : heroCurrent;
}

// A title's art can never be filled by an equivalent position of another array.
// The catalog arrives in batches, and the package backdrops' order has no
// stable relation to the network items' order. Returning only art that belongs
// to the item itself leaves the no-art state explicit, instead of silently
// swapping identity.
static const char *artOfItem(const CatItem *item, int *ehPoster) {
  if (ehPoster) *ehPoster = 0;
  if (!item) return NULL;
  if (item->backdrop[0]) return item->backdrop;
  if (item->poster[0]) {
    if (ehPoster) *ehPoster = 1;
    return item->poster;
  }
  return NULL;
}

// A poster is a good editorial fallback, but must not be cover-stretched in a
// 16:9 hero, since that crops exactly the face and the title. It stays
// contained on the right side, with the same hero vignette, and the rest of the
// composition stays available for the title copy.
// 1 = GFX_HERO_FULL with the 2.0 ramps (gfx.h).
static float heroShade;
static int drawArtHero(GfxRect r, GfxMode mode, const CatItem *item,
                           const char *path, float alpha, GLuint have) {
  int ehPoster = 0;
  // The `path` WINS (22/09). Here it was `item ? artOfItem(item) : path`, and
  // artOfItem returns the raw item->backdrop: what art_hero_of_item chose
  // (Settings source, episode still, the High one's `original`) was requested
  // from the cache and decoded, but what went on screen was always the catalog
  // backdrop. MEASURED in tests/heroarte_shot.sh with a temporary printf:
  // artA = nuvio.invalid/arte/tmdb/w1280/tt0468569, tAtu = 41 (texture ready)
  // and in the capture the metahub background. This line was the spotlight's
  // "the setting to select the art source isn't working". Identity is still
  // guaranteed: `path` comes from art_by_identity with the SAME index as
  // `item`; artOfItem is for when there's no path.
  const char *art_img = (path && path[0]) ? path
                   : item ? artOfItem(item, &ehPoster) : NULL;
  GLuint tex;
  if (item && path && path[0] && item->poster[0] && !strcmp(path, item->poster))
    ehPoster = 1;
  if (!art_img || !art_img[0]) return 0;
  tex = have ? have : tex_get_hero(art_img);
  if (!tex) return 0;
  if (!ehPoster) snprintf(artHeroView, sizeof artHeroView, "%s", art_img);
  gfx_tex_aspect_current = tex_aspect(art_img);
  if (!ehPoster) {
    gfx_drift(settings_art_drift());
    gfx_rect(r, tex, mode, 0, 0, heroShade, 0, 0, 0, 0, alpha);
    gfx_drift(0);
  } else {
    float ap = gfx_tex_aspect_current > 0.05f ? gfx_tex_aspect_current : (2.0f / 3.0f);
    float h = r.h, w = h * ap, limit = r.w * 0.42f;
    if (w > limit) { w = limit; h = w / ap; }
    GfxRect poster = { r.x + r.w - w, r.y + (r.h - h) * 0.5f, w, h };
    gfx_rect(poster, tex, GFX_HERO, 0, 0, 0, 0, 0, 0, 0, alpha);
  }
  gfx_tex_aspect_current = 0.0f;
  return 1;
}

// 1.6: a stable, muted hue per title (hash of the name), for cards and the
// hero when there is no art. Saturation and value are kept low on purpose:
// it has to read as "designed", never as a bright error colour.
// Set by the card loop for Continue watching cards, which print their own name.
static int missingNoName;
static void hueTitle(const CatItem *item, float *r, float *g, float *b) {
  art_hue(item ? item->title_text : NULL, r, g, b);
}

// `esperando` separates TWO THINGS THAT ARE NOT THE SAME, and the difference
// was born with the NV_HERO_WAIT_MS ceiling: past the deadline the hero swaps
// without the art, and the art is ON ITS WAY — saying "Art unavailable" there
// would trade one lie (the previous title's art) for another (the art doesn't
// exist). Without the ceiling there was only the case of art that really
// doesn't exist, which is why there was a single sentence.
static void drawPlaceholderHero(GfxRect r, const CatItem *item, float alpha,
                                   int waiting) {
  if (settings_style16()) {
    // 1.6: no grey slab with a status line. While the art is coming (or if it
    // never comes) the right side stays the background with a faint glow in
    // the title's own tint, and the logo/name on the left carries the hero.
    float cr, cg, cb; hueTitle(item, &cr, &cg, &cb);
    GfxRect light = { r.x + r.w * 0.30f, r.y - r.h * 0.20f, r.w * 0.90f, r.h * 1.30f };
    gfx_rect(light, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, cr, cg, cb, 0.55f * alpha);
    (void)waiting;
    return;
  }
  GfxRect block = { r.x + r.w * 0.58f, r.y + 32.0f,
                    r.w * 0.34f, r.h - 64.0f };
  gfx_color(block, 0.035f, 0.075f, 0.082f, 0.098f, alpha * 0.92f);
  { TxtLine t = txt_line(TXT_COND_HERO_META,
                            waiting ? "Loading artwork…" : "Artwork unavailable",
                            185, 191, 204, 255);
    txt_draw_alpha(t, block.x + 28.0f,
                       block.y + block.h * 0.5f - t.h * 0.5f,
                       alpha); }
  if (item && item->title_text[0]) {
    TxtLine t = txt_line_cut(TXT_COND_CAPTION, item->title_text,
                                 211, 216, 226, 255, block.w - 56.0f);
    txt_draw_alpha(t, block.x + 28.0f,
                       block.y + block.h * 0.5f + 20.0f, alpha * 0.76f);
  }
}

static void drawArtMissing(GfxRect r, float radius, const CatItem *item,
                               float alpha) {
  if (settings_style16()) {
    // 1.6: a DESIGNED card instead of "Artwork unavailable": a deep tint taken
    // from the title (stable per title), a soft light in the corner and the
    // name set large at the bottom left, like a title card.
    art_missing_draw(r, radius, item ? item->title_text : NULL, !missingNoName, alpha);
    return;
  }
  gfx_color(r, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G,
          NV_COLOR_SKELETON_B, alpha);
  TxtLine state = txt_line_cut(TXT_COND_CAPTION, "Artwork unavailable",
                                    184, 188, 198, 255, r.w - 32.0f);
  float center = r.y + r.h * 0.5f;
  txt_draw_alpha(state, r.x + (r.w - state.w) * 0.5f,
                     center - state.h * 0.5f - (item && item->title_text[0] ? 8.0f : 0.0f),
                     alpha * 0.9f);
  if (item && item->title_text[0]) {
    TxtLine name_str = txt_line_cut(TXT_MINI, item->title_text,
                                    160, 165, 178, 255, r.w - 32.0f);
    txt_draw_alpha(name_str, r.x + (r.w - name_str.w) * 0.5f,
                       center + 12.0f, alpha * 0.78f);
  }
}

// CARD LOADING: the same skeleton surface, with the light passing
// (gfx_skeleton) and only the title name — without the unavailable notice,
// which would read as broken something still on its way.
static void drawLoading(GfxRect r, float radius, const CatItem *item) {
  gfx_skeleton(r, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G,
                NV_COLOR_SKELETON_B, 1.0f);
  if (item && item->title_text[0]) {
    TxtLine name_str = txt_line_cut(TXT_MINI, item->title_text,
                                    160, 165, 178, 255, r.w - 32.0f);
    txt_draw_alpha(name_str, r.x + (r.w - name_str.w) * 0.5f,
                       r.y + (r.h - name_str.h) * 0.5f, 0.78f);
  }
}

// Format choice for cards. The artOfItem helper above reports whether it had to
// use the poster as fallback; here the card's visual order stays explicit. CARD
// ART. The url the catalog stores was already sized for it — upgrading to the
// large version here would download 3840 px to draw 419.
static const char *art_by_format(const CatItem *item, int landscape) {
  if (!item) return NULL;
  // Landscape is the stored url (w1280 on TMDB, 1920 on metahub) — the SAME
  // file the hero and detail page will promote (hero_art_url): one download per
  // title. The scaled decode (fast_jpeg.c) keeps the card cheap. THE SOURCE
  // CHOSEN IN SETTINGS APPLIES HERE TOO (22/09): before, the card read the raw
  // item->backdrop and "Hero background" never reached it. Read every frame, so
  // changing the setting changes the card on returning to Home, without
  // restarting.
  if (landscape) {
    const char *b = hero_art_url_card_source(item, settings_hero_source(),
                                            settings_hero_art_different());
    if (b && !tex_failed(b)) return b;
    if (item->poster[0] && !tex_failed(item->poster)) return item->poster;
    return b ? b : (item->poster[0] ? item->poster : NULL);
  }
  if (item->poster[0] && !tex_failed(item->poster)) return item->poster;
  if (item->backdrop[0] && !tex_failed(item->backdrop)) return item->backdrop;
  return item->poster[0] ? item->poster
                         : (item->backdrop[0] ? item->backdrop : NULL);
}

// FULL-SCREEN ART, which is another question: the spotlight draws 1920 and so
// asks for the large version of the same art (hero_art.h).
//
// EPISODE FIRST. A series "Continue watching" item is an episode, and its still
// is the only image that says where the person stopped — the series art is the
// same for all ten seasons. Not every episode has a still (the TV log has shown
// 404s), so the choice uses tex_failed: while unknown, ask for the still; when
// the cache says it won't come, fall back to the title art, once and without
// flashing.
static const char *art_hero_of_item(const CatItem *item) {
  int source2 = settings_hero_source();
  int different = settings_hero_art_different();
  // HAND-PICKED ART (#142) BEATS EVEN THE EPISODE STILL: whoever chose the
  // photo on the "Change art" screen wants to see it in the spotlight, and the
  // still is an automatic rule. Empty table = a NULL return, nothing more per
  // frame.
  { const char *esc = hero_art_url_chosen(item); if (esc) return esc; }
  // When choosing an origin, the user is asking for the title art — not the
  // episode's automatic still. Automatic keeps the previous behaviour,
  // including Continue watching's still. The choice between source, card and
  // "other art" lives in hero_art_url_highlight, which the detail page also
  // uses: both must agree, otherwise opening the title swaps the photo.
  if (source2 > 0) return hero_art_url_highlight(item, source2, different);
  const char *ep = hero_art_url_episode(item);
  // A SMALL STILL DOESN'T GO TO THE SPOTLIGHT (#85, pokazideia: "pixelated
  // backdrop on some Continue watching titles"). Metahub serves the still at
  // whatever size the source has, and for many episodes that's 400 px — at 1920
  // it becomes a mosaic. Below 900 px at source, the title background.
  if (ep && !tex_failed(ep)) {
    int w = tex_width_source(ep);
    if (w == 0 || w >= 900) return ep;
  }
  return hero_art_url_highlight(item, 0, different);
}

// `cat_item()` wraps around for screens that walk circular lists. Home can't
// use that contract to resolve art: a stale index becomes absence, never
// another title.
static const CatItem *cat_item_exact(int i) {
  int n = cat_n();
  if (i < 0 || i >= n) return NULL;
  return cat_item(i);
}

// The art/ folder is a fallback library only in no-catalog mode. When the
// network has published items, no generic file may take another title's place.
// `deitado` 2 means FULL SCREEN (the spotlight). 1 is the landscape card.
static const char *art_by_identity(int idx_, int landscape) {
  const CatItem *item = cat_item_exact(idx_);
  const char *art_img = (landscape == 2) ? art_hero_of_item(item)
                                    : art_by_format(item, landscape);
  if (art_img) return art_img;
  if (cat_n() == 0 && idx_ >= 0) {
    if (!landscape && idx_ < nPst) return pst[idx_];
    if (idx_ < nBd) return bd[idx_];
  }
  return NULL;
}

// A series resume card represents an episode, not the whole series. The
// thumbnail is only requested when there's a season/episode; a missing or
// failed still falls back to the title's landscape art. Movies and the other
// cards keep the normal art choice.
static const char *art_resume_of_item(const CatItem *item) {
  if (item && !strcmp(item->kind, "series") &&
      settings_cw_thumb_episode()) {
    // The arc may have its own ID in the account (Lizzie: tmdb:299939 S1E1).
    // The thumbnail from that title's info beats any still built from the
    // parent series ID; anthology seasons have different images.
    int idx_ = cat_index_by_imdb(item->imdb);
    if (idx_ >= 0)
      for (int i = 0; i < cat_n_episodes(idx_); i++) {
        const CatEp *e = cat_episode(idx_, i);
        if (e && e->season == item->season &&
            e->episode2 == item->episode2 && e->thumb[0] &&
            !tex_failed(e->thumb)) return e->thumb;
      }
    const char *ep = hero_art_url_episode(item);
    if (ep && !tex_failed(ep)) return ep;
  }
  return art_by_format(item, 1);
}

// ONE SPOTLIGHT STEP, by arrow. Announces the wish the same way as the
// automatic carousel: drawing still performs the swap, when the art is ready
// (or when the wait blows). That way the gesture gets the same visual response
// the swap on its own already had, without a second path.
static void heroStep(int d) {
  int n = heroNList();
  // THE STEP IS IN THE POSITION WITHIN THE SET, and the art comes from the
  // catalog index living there: with the "chosen row" or "random" source the
  // indexes aren't contiguous, and adding 1 to the index would walk to a title
  // not in the list — and the on-screen counter would stop matching the art.
  int pos = heroPosOf(heroIntent());
  int target;
  if (pos < 0) pos = 0;
  if (n <= 0) return;
  // LOOPED (Roro, 06/12): right on the last title goes back to 1, left on
  // the first goes to the last.
  target = heroIdxEm(((pos + d) % n + n) % n);
  if (target < 0) return;
  heroLastStep = d < 0 ? -1 : 1;
  heroPending = target;
  // No rest: here the person SAID which title they want. The NV_HERO_REST_MS
  // rest exists for focus crossing a row, where each step is the path and not
  // the destination.
  heroPendingEm = SDL_GetTicks() - NV_HERO_REST_MS;
  if (heroWanted != target) heroWantedEm = SDL_GetTicks();
  heroWanted = target;
  // The automatic carousel only starts counting again after the whole interval:
  // a swap on its own right after the press would read as "the TV ignored what
  // I did".
  heroSwapEm = SDL_GetTicks() + NV_HERO_INTERVAL_MS;
  { const char *hot = art_by_identity(target, 2);
    if (hot) tex_file(hot); }
}

// The card of the title the person has just left: its hold menu can dismiss it.
static int cardResumed(int r, int c) {
  if (r < 0 || r >= nRows) return 0;
  if (rows[r].kind == ROW_RET) return 1;
  return rows[r].tonight && c == 0 && resumeIndex >= 0 && rows[r].n > 0 &&
         rows[r].tnWhy[0] == TN_LEFT &&
         tonight_same(cat_item(rowItemIndex(&rows[r], 0))->imdb, resumeId);
}

static int focus_can_pressure_long(void) {
  // On the spotlight there's always a catalog title behind, so the poster menu
  // applies there as on a card.
  if (focusHero) return cat_item_exact(heroCurrent) != NULL;
  if (focus.row < 0 || focus.row >= nRows) return 0;
  const Row *s = &rows[focus.row];
  if (s->kind == ROW_CATALOGS || s->kind == ROW_SOCIAL ||
      s->kind == ROW_TOP10) return 0;
  if (s->seeAll && focus.column == s->n) return 0;
  return focus.column >= 0 && focus.column < s->n &&
         cat_item_exact(rowItemIndex(s, focus.column)) != NULL;
}

int home_can_options_title(void) { return focus_can_pressure_long(); }


static float heightOf(KindRow t) {
  switch (t) {
    case ROW_CONTINUE: return NV_HIGHLIGHT_H;
    case ROW_HIGHLIGHT: return NV_HIGHLIGHT_EDITORIAL_H;
    case ROW_HIGHLIGHT_SQUARE: return NV_HIGHLIGHT_SQUARE_H;
    case ROW_COLLECTION: return 270.0f;
    case ROW_SERVICE: return 203.0f;
    case ROW_SOCIAL: return 240.0f;
    case ROW_RET: return 178.0f;
    case ROW_TOP10: return 320.0f;
    case ROW_CATALOGS: return 360.0f;
    default:               return scaleOfSetting() *
                             (settings_posters_landscape() ? NV_CARD_LAND_H
                                                          : NV_CARD_H);
  }
}
static int hasLabel(KindRow t) {
  // The label below the poster only exists on the PORTRAIT poster. On the landscape
  // card the web puts the caption INSIDE the frame (.home-poster-landscape-copy)
  // and hides the outer block (.home-poster-card.is-landscape
  // .home-poster-copy{display:none}).
  return t == ROW_NORMAL && settings_labels_poster()
      && !settings_posters_landscape();
}
// The usual gap is 24px. Large editorial cards need 40px because they grow 6%
// when focused and, with the smaller gap, almost touch the neighbour.
static float gapOf(KindRow t) {
  return (t == ROW_HIGHLIGHT || t == ROW_HIGHLIGHT_SQUARE)
       ? NV_CARD_GAP_BIG : NV_CARD_GAP;
}
// Vertical step between rows. `.home-modern-landscape-posters` tightens
// `--home-row-gap` from 32 to 24 (components.css:6473) — the landscape row is
// shorter and the portrait poster's breathing room would be too much there.
static float rowGap(void) {
  return settings_posters_landscape() ? NV_ROW_GAP_LAND : NV_ROW_GAP;
}
// Card radius, as a fraction of the shorter side (the shader's SDF is
// normalized). This is the ONLY modern card number that really comes from
// `posterCardCornerRadiusDp`:
// 12dp x 2 = 24px, checked on the running app. The width does NOT come from
// there (see the note in settings.h).
// THE DIVISOR IS THE HEIGHT, and this was checked in the shader, not deduced:
// in FS_SDF (gfx.c) the fragment does `p = (uv - 0.5) * vec2(asp, 1.0)` and `b
// = vec2(0.5*asp, 0.5) - r`, i.e. the vertical half-extent is always 0.5 and
// `r` is measured against it. Dividing by the SHORTER SIDE, as it was here, is
// only right for a rectangle wider than tall; on a poster (portrait) the
// shorter side is the WIDTH, and asking 24/width over a larger height asked for
// a much tighter corner than the 24 px the comment claimed. The ceiling is half
// the WIDTH measured on the same scale, otherwise a rectangle wider than tall
// ends with a square corner horizontally and a round one vertically.
static float radiusOf(float w, float h) {
  if (h <= 0.0f) return NV_RADIUS_CARD;
  { float r = settings_radius_poster_px() / h;
    float ceiling = 0.5f * w / h;
    if (r > 0.5f)  r = 0.5f;
    if (r > ceiling)  r = ceiling;
    return r; }
}

// --- Card depth (`cardDepth*`)
// ------------------------------------------------ The web does this with two
// pseudo-elements over the art: a glow on the TOP edge with opacity
// `--card-depth-edge` and a light, discreet strip — `--card-depth-sheen` —
// across the upper part of the card. Info strip of the OPEN CARD —
// see the call. `esc` is the card's focus scale (measurements follow the card,
// not the screen).
static void drawTrackIsOpen(const CatItem *ci, float px, float py,
                               float w, float h, float esc, float opens) {
  float pad = 34.0f * esc, ch = 34.0f * esc, gap = 10.0f * esc;
  float cx = px + w - pad, cy = py + h - pad - ch;
  float a = opens;
  { GfxRect veil = { px, py, w, h };
    gfx_rect(veil, 0, GFX_VEIL, 0, 0, 0, NV_RADIUS_CARD, 0, 0, 0, 0.72f * opens); }
  // Right to left, each chip returns the width it took.
  // 1. Classificacao etaria.
  if (ci->age_rating[0]) {
    TxtLine l = txt_line(TXT_COND_CAPTION, ci->age_rating, 235, 235, 240, 255);
    float bw = l.w + 22.0f;
    cx -= bw;
    gfx_color((GfxRect){ cx, cy, bw, ch }, 0.22f, 0.13f, 0.14f, 0.16f, 0.94f * a);
    gfx_rect((GfxRect){ cx, cy, bw, ch }, 0, GFX_RING, 0, 0.006f, 0, 0.22f, 1, 1, 1, 0.35f * a);
    txt_draw_alpha(l, cx + 11.0f, cy + (ch - l.h) * 0.5f, a);
    cx -= gap;
  }
  // 2. Year · seasons (the catalog's `meta`, already formatted).
  if (ci->meta[0]) {
    TxtLine l = txt_line(TXT_COND_CAPTION, ci->meta, 226, 228, 233, 255);
    cx -= l.w;
    txt_draw_alpha(l, cx, cy + (ch - l.h) * 0.5f, 0.95f * a);
    cx -= gap + 4.0f;
  }
  // 3b. IMDb rating of THIS episode (Continue watching / up next), right of the
  // show's: "[IMDb] 9.0  [S6 E6] 8.7". Fetched lazily from IMDb (imdb_ep.h).
  int hasRatingEp = 0;
  if (ci->season > 0 && ci->episode2 > 0 && badge_imdb_visible()) {
    int ne = imdb_ep_rating(ci->imdb, ci->season, ci->episode2);
    if (ne > 0) {
      char et[24];
      float bw, xMin = px + pad + (ci->logo[0] ? w * 0.34f : 0.0f);
      badge_imdb_ep_tag(et, sizeof et, ci->season, ci->episode2);
      bw = badge_imdb_ep_width(et, ne);
      if (cx - bw >= xMin) {
        cx -= bw;
        badge_imdb_ep(cx, cy + (ch - BADGE_H) * 0.5f, et, ne, 0, a);
        cx -= gap;
        hasRatingEp = 1;
      }
    }
  }
  // 4. IMDb + rating (the hero's badge, at the same scale).
  // Without an ID the rating can't be attributed to IMDb; on `tmdb:` items the
  // rating may be TMDB's and the yellow label would be misleading. The rest of
  // the strip is independent and keeps showing when present.
  // Episode card: the episode's rating alone (Roro, 2026-12-06).
  int ratingShow = (!badge_imdb_visible() || hasRatingEp) ? 0
               : imdb_ep_rating_item(ci);
  if (ratingShow > 0 && ci->imdb[0] && strncmp(ci->imdb, "tmdb:", 5) != 0) {
    float bw = badge_imdb_width(ratingShow);
    float xMin = px + pad + (ci->logo[0] ? w * 0.34f : 0.0f);
    float badgeX = cx - bw;
    // The logo takes the left of the same strip. If the other chips use up all
    // the space, omitting the pair is better than crossing the logo or the
    // card's rounded corner.
    if (badgeX >= xMin) {
      cx = badgeX;
      badge_imdb(cx, cy + (ch - BADGE_H) * 0.5f, ratingShow, 0, a);
    }
  }
  // 5. Progress in course: a line at the bottom, inside the card radius.
  if (ci->progress > 0 && ci->progress < 90) {
    float fx = px + pad, fw = w - pad * 2, fy = py + h - 12.0f * esc, fh = 4.0f;
    float ar, ag, ab; settings_accent(&ar, &ag, &ab);
    gfx_color((GfxRect){ fx, fy, fw, fh }, 0.5f, 1, 1, 1, 0.22f * a);
    gfx_color((GfxRect){ fx, fy, fw * (float)ci->progress / 100.0f, fh }, 0.5f, ar, ag, ab, a);
  }
}

static void drawDepth(GfxRect card, float radius) {
  if (!settings_depth()) return;
  // BOTH ARE GRADIENTS, not flat rectangles — that was the owner's complaint:
  // "if you turn on the card glow it just puts a thick bar on top, it looks
  // weird". It was literally that: a solid white 12 to 30 px on top and another
  // covering 28% of the height, both with a hard edge below. The note above
  // already said the reference uses a gradient.
  //
  // The rectangle is drawn at the CARD's HEIGHT and the ramp cuts inside it
  // (uPar.x), instead of a short rectangle with its own radius: that way the
  // highlight follows the card's rounded corners, which was the other visible
  // defect — the strip went straight over the corner.
  // The strengths are the web app's defaults (edge 28 %, sheen 10 %, coverage 0).
  // They were three settings nobody could tell apart from the sofa.
  gfx_rect(card, 0, GFX_GLOW_TOP, 0, 12.0f / (card.h > 1.0f ? card.h : 1.0f), 0, radius,
           1.0f, 1.0f, 1.0f, 0.28f * 0.55f);
  // The reflection goes deeper and fainter: it's `--card-depth-sheen`, a
  // brightness down the upper part, not a second edge.
  gfx_rect(card, 0, GFX_GLOW_TOP, 0, 0.34f, 0, radius,
           1.0f, 1.0f, 1.0f, 0.10f * 0.18f);
}
// ZERO. MEASURED in the web app (logged-in session, owner's profile): the
// focused card has `transform: none`, `scale: none` and the same
// getBoundingClientRect as the card next to it — 212x322 on both, same row,
// same top. The 9% scale and the 8px lift came from tvOS Top Shelf tables, not
// this interface. They were what made the focused card rise 22px and touch the
// row title, which sits 15px above the cards (title 518..549, cards at 564).
//
// Focus on the web is marked by a 2px `#f5f5f5` RING drawn inside and outside
// the art (box-shadow inset + outset), with the card keeping its box.
//
// AND THAT'S WHY THE GROWTH CAME BACK TIED TO THE RING, not loose: with the
// border on the card keeps its box, as in the reference; with the border OFF
// focus would lose its only mark, so size becomes the mark. Owner's request:
// "let it grow on focus when the outline is off". The two never happen
// together.
//
// 6%, and the ceiling comes from the measurement already written here: the row
// title sits 15 px above the cards, growth is symmetric around the center, and
// a 322 px poster rises half of 322*0.06 = 9.7 px. tvOS's 9% rose 14.5 px and
// that's what touched the title.
static float scaleOf(KindRow t) {
  (void)t;
  return settings_border_focus() ? 0.0f : 0.06f;
}
// --- SIZE PER ROW, not per type ----------------------------------------------
//
// The type still gives the SHAPE (ratio and base size, all measured in the web
// app); the row adds the size factor the person chose in Settings -> Home rows.
// They're two things: changing the shape swaps 2:3 for 16:9, changing the size
// keeps the ratio.
//
// The gap does NOT go into the scale on purpose. It was sized to fit the focus
// growth (the note in gapOf), and a gap that shrinks with the card makes two
// large cards touch exactly when one of them grows.
static float scaleRow(int r) {
  float e = (r >= 0 && r < MAX_ROW) ? rows[r].scale : 0.0f;
  return e > 0.05f ? e : 1.0f;
}
// Height before the ceiling of the one-row layout, which needs every row to fit
// between its title and the next one's name.
static float heightNatural(int r) {
  float h = heightOf(rows[r].kind);
  if (rows[r].kind == ROW_CATALOGS) {
    if (rows[r].formatCollection == 2) h = 300.0f;
    if (rows[r].formatCollection == 3) h = 270.0f;
    if (rows[r].formatCollection == 4) h = 203.0f;
  }
  return h * scaleRow(r);
}
static float fitRow(int r) {
  float h, lim = NV_ONE_CARD_H;
  if (!oneRow()) return 1.0f;
  if (r >= 0 && r < MAX_ROW && rows[r].schedule) lim -= 26.0f;   // the timeline strip
  h = heightNatural(r);
  // Every card grows with the size, wide ones too, and none past the ceiling.
  { float k = NV_ONE_CARD_H / 276.0f;
    return h * k > lim ? lim / h : k; }
}
static float widthRow(int r) {
  // 680 is the width of the Top 10 STACK, which doesn't come from widthOf: it's
  // a one-card row, with the ranking inside. It was repeated in the two places
  // that measured the row and is now in one.
  float w = (r >= 0 && r < MAX_ROW && rows[r].stackN)
          ? 680.0f : widthOf(rows[r].kind);
  if (rows[r].kind == ROW_CATALOGS) {
    if (rows[r].formatCollection == 2) w = 300.0f;
    if (rows[r].formatCollection >= 3) w = 360.0f;
  }
  return w * scaleRow(r) * fitRow(r);
}
static float heightRow(int r) { return heightNatural(r) * fitRow(r); }
// How far card c of row r is pushed right by an open (or closing) card
// before it. Measured with that card's focus scale: see the card loop.
static int tallFocus(void);
static int tallFocusCard(void) {
  GfxRect r;
  const char *art;
  if (!tallFocus()) return 0;
  if (coming_card(focus.column, &r, &art)) card_open_from(r, art, 16.0f);
  return 1;
}
static void cardOpens(void) {      // the card in focus grows into its menu (card_open.h)
  // A tall picture has no card to open: the menu comes in the middle, over it.
  if (tallFocusCard()) return;
  if (hasItemFocus && !focusHero)
    card_open_from(itemFocus.rect, itemFocus.art_img,
                   radiusOf(itemFocus.rect.w, itemFocus.rect.h) * (itemFocus.rect.w < itemFocus.rect.h ? itemFocus.rect.w : itemFocus.rect.h));
}
static float pushesExp(int r, int c, float lw, float artH) {
  float x = r == focus.row ? card_open_shift(c - focus.column) : 0.0f;
  if (r == expRow && expOpens > 0.0f && c > expColumn) {
    float escF = 1.0f + scaleOf(rows[r].kind) * (*cardFocus(r, expColumn));
    x += (artH * escF * NV_EXP_ASPECT - lw * escF) * expOpens;
  }
  if (r == expClosesRow && expCloses > 0.0f && c > expClosesCol) {
    float escF = 1.0f + scaleOf(rows[r].kind) * (*cardFocus(r, expClosesCol));
    x += (artH * escF * NV_EXP_ASPECT - lw * escF) * expCloses;
  }
  return x;
}
// TOTAL height the row takes: the art plus the label block, when there is one.
// Without adding the label here, the next row rises over the text — the same
// defect the row title once had over the cards.
static float heightTotalRow(int r) {
  // An empty Schedule row is its strip only (the message lives there).
  if (rows[r].schedule && rows[r].n < 1) return 0.0f;
  if (rows[r].tonight) return heightRow(r) + 40.0f;
  return heightRow(r) + (hasLabel(rows[r].kind) ? NV_POSTER_COPY_H : 0.0f);
}
// THE SCHEDULE ROW'S TIMELINE STRIP sits between the row title and the cards:
// day labels on top, then the axis with one node per card and its time.
#define AG_TRACK_H   74.0f
#define AG_TRACK_AXIS 44.0f   // axis y inside the strip
// 12 like a catalog row (syncRows caps those at 12), then the
// "See all" card that opens the Schedule tab with everything (Roro, 1.5.84:
// 30+ cards was too many).
#define AG_CARDS     12
// Head of row r: title plus, on the Schedule row, the timeline strip.
static float headRow(int r) {
  return (oneRow() ? NV_ONE_HEAD : NV_LEGACY_ROW_HEAD_H) + ((r >= 0 && r < MAX_ROW && rows[r].schedule) ? AG_TRACK_H : 0.0f);
}
// From the top of row r to the top of the next. One row at a time: always the
// same distance, so the focused one lands in the same place; an empty row, which
// focus jumps over, takes none.
static float pitchRow(int r) {
  if (oneRow()) return focus.nColumns[r] > 0 ? NV_ONE_PITCH : 0.0f;
  return headRow(r) + heightTotalRow(r) + rowGap();
}
static float stepRow(int r)       { return widthRow(r) + gapOf(rows[r].kind); }
static void cardWindow(int r,int n,int *first,int *end_pos) {
  *first=0;*end_pos=n;
  if(rows[r].listContinues) {
    float step=stepRow(r);
    *first=(int)floorf(scrollX[r]/step)-2;
    if(*first<0)*first=0;
    int limit=(int)ceilf((scrollX[r]+NV_SCREEN_W)/step)+2;
    if(*end_pos>limit)*end_pos=limit;
  }
  if(*end_pos>*first+MAX_CARDS)*end_pos=*first+MAX_CARDS;
}

// The catalog the rows point into (syncRows). When it is no longer the published one,
// the indexes in the rows belong to other titles.
static unsigned rowsRev;

// A ROW THAT CHANGES WHILE IT IS ON THE SCREEN (2.0): a finished film leaves it, a
// new episode comes in, the answer of a slow add-on puts the cards in another order.
// Each card slides from where it was on the frame before to its new place, and the
// ones that were not there fade in, whoever changed the row.
#define GL_CARDS 20
#define GL_ROW_MS 260.0f
#define GL_FAR 4.0f             // from farther than this a card fades in instead
static struct {
  char key2[96];
  Uint32 seen, since;           // since: when the movement that is on began
  int first, n, total;
  unsigned long id[GL_CARDS], name[GL_CARDS];
  float off[GL_CARDS];          // how many places away the card was then
  float a[GL_CARDS];            // and how much of it showed
} rowWas[MAX_ROW];
static float rowGlideK(int r, Uint32 now) {
  return rowWas[r].since ? anim_smooth(anim_clamp((float)(now - rowWas[r].since) / GL_ROW_MS, 0.0f, 1.0f)) : 1.0f;
}
// The same title in both copies: "tt1" becomes "tt1:2:5" with the episode, and
// "tmdb:9" becomes "tt1" when the answer with the real number arrives.
static unsigned long glHash(const char *s, int id) {
  unsigned long h = 1469598103934665603UL;
  if (!s || !s[0]) return 0;
  if (id && !strncmp(s, "tmdb:", 5)) s += 5;
  for (; *s && !(id && *s == ':'); s++) { h ^= (unsigned char)*s; h *= 1099511628211UL; }
  return h;
}
static void rowGlideLook(int r, Uint32 now) {
  unsigned long id[GL_CARDS], name[GL_CARDS];
  float off[GL_CARDS], a[GL_CARDS], k0;
  int first, end, n, c, k, o0, oN, changed = 0, w = -1;
  for (k = 0; k < MAX_ROW; k++) if (!strcmp(rowWas[k].key2, rows[r].key2)) { w = k; break; }
  if (w != r) {               // the rows changed order: keep each one's memory in its place
    if (w < 0) { memset(&rowWas[r], 0, sizeof rowWas[r]); snprintf(rowWas[r].key2, sizeof rowWas[r].key2, "%s", rows[r].key2); }
    else { typeof(rowWas[0]) t = rowWas[r]; rowWas[r] = rowWas[w]; rowWas[w] = t; }
  }
  if (rowsRev != cat_revision()) { if (rowWas[r].seen) rowWas[r].seen = now ? now : 1u; return; }
  cardWindow(r, rows[r].n, &first, &end);
  n = end - first;
  if (n > GL_CARDS) n = GL_CARDS;
  if (n < 0) n = 0;
  for (c = 0; c < n; c++) {
    const CatItem *it = cat_item_exact(rowItemIndex(&rows[r], first + c));
    id[c] = it ? glHash(it->imdb, 1) : 0;
    name[c] = it ? glHash(it->title_text, 0) : 0;
    off[c] = 0.0f; a[c] = 1.0f;
  }
  o0 = rowWas[r].first; oN = rowWas[r].n;
  #define SAME(c, o) ((id[c] && id[c] == rowWas[r].id[o]) || (name[c] && name[c] == rowWas[r].name[o]) || \
                      (!id[c] && !name[c] && !rowWas[r].id[o] && !rowWas[r].name[o]))
  if (rowWas[r].seen && now - rowWas[r].seen < 100u && !app_snap_held() && !settings_animations_reduced()) {
    for (c = 0; c < n && !changed; c++) {
      int o = first + c - o0;
      if (o >= 0 && o < oN && !SAME(c, o)) changed = 1;
    }
    if (o0 == first && n > oN && oN > 0 && rows[r].n > rowWas[r].total) changed = 1;
    k0 = rowGlideK(r, now);
    for (c = 0; c < n; c++) {
      int o = first + c - o0, best = -1;
      if (!changed) {         // the row may have scrolled: same card, another place in here
        if (o >= 0 && o < oN) { off[c] = rowWas[r].off[o]; a[c] = rowWas[r].a[o]; }
        continue;
      }
      for (k = 0; k < oN; k++)
        if (SAME(c, k) && (best < 0 || abs(k - o) < abs(best - o))) best = k;
      // A card that comes in from outside the window did not have to appear.
      if (best < 0 && (o < 0 || (o >= oN && rows[r].n <= rowWas[r].total && oN >= GL_CARDS))) continue;
      a[c] = best < 0 ? 0.0f : rowWas[r].a[best] + (1.0f - rowWas[r].a[best]) * k0;
      off[c] = best < 0 ? 0.0f : (float)(best - o) + rowWas[r].off[best] * (1.0f - k0);
      if (fabsf(off[c]) > GL_FAR) { off[c] = 0.0f; a[c] = 0.0f; }
      // The card that moved in under the highlight grows into it.
      if (r == focus.row && first + c == focus.column && off[c] > 0.5f && best != o)
        *cardFocus(r, focus.column) = 0.0f;
    }
    if (changed) rowWas[r].since = now ? now : 1u;
  } else rowWas[r].since = 0;
  #undef SAME
  rowWas[r].seen = now ? now : 1u;
  rowWas[r].first = first; rowWas[r].n = n; rowWas[r].total = rows[r].n;
  memcpy(rowWas[r].id, id, sizeof id);
  memcpy(rowWas[r].name, name, sizeof name);
  memcpy(rowWas[r].off, off, sizeof off);
  memcpy(rowWas[r].a, a, sizeof a);
  if (rowWas[r].since && (float)(now - rowWas[r].since) >= GL_ROW_MS) rowWas[r].since = 0;
}
// How far card `c` still is from its place, in cards, and how visible.
static float rowGlide(int r, int c, Uint32 now, float *alpha) {
  int i = c - rowWas[r].first;
  float k;
  *alpha = 1.0f;
  if (!rowWas[r].since || i < 0 || i >= rowWas[r].n) return 0.0f;
  k = rowGlideK(r, now);
  *alpha = rowWas[r].a[i] + (1.0f - rowWas[r].a[i]) * k;
  return rowWas[r].off[i] * (1.0f - k);
}


static int formatCoverCollection(float aspect) {
  if (aspect < 0.85f) return 1;  // foto ou cartaz em pe
  if (aspect < 1.25f) return 2;  // arte quase quadrada
  if (aspect < 1.5f) return 3;  // capa 4:3
  return 4;                       // banner 16:9
}

// The account provides the cover URL, but not its dimensions. The cache
// discovers the ratio when the first decode finishes; only then does the row
// choose its frame. All folders in a group use the same cover style, while
// groups like Directors and New may use different styles. The decision stays
// stable while navigating so scrolling doesn't change with each poster.
static void updateFormatCollections(void) {
  for (int r = 0; r < nRows; r++) {
    Row *s = &rows[r];
    if (s->kind != ROW_CATALOGS || s->formatCollection) continue;
    // Only the covers in the horizontal window are usually in the cache. A
    // profile restored at column 20 won't have cover 0 loaded this session.
    int first = (int)(scrollX[r] / stepRow(r));
    if (first < 0) first = 0;
    if (first >= s->n) first = s->n - 1;
    int limit = first + 8 < s->n ? first + 8 : s->n;
    for (int c = first; c < limit; c++) {
      const ColFolder *folder = col_folder(s->folders[c]);
      float aspect = folder && folder->cover[0] ? tex_aspect(folder->cover) : 0.0f;
      if (aspect < 0.05f) continue;
      float stepOld = stepRow(r);
      s->formatCollection = formatCoverCollection(aspect);
      // Keeps the column visible if the person was already scrolling when the
      // cover arrived; the spring takes the new width next frame.
      scrollX[r] *= stepRow(r) / stepOld;
      velX[r] = 0.0f;
      break;
    }
  }
}

// HOW FAR THE FOCUSED CARD GOES PAST ITS RESTING BOX, to the RIGHT (#103).
//
// The horizontal scroll target measured the card at rest and added only half
// the focus scale. The other two parts were missing, and the symptom was the
// one in the
// issue's photo: with focus at the end of the row the card grows, touches the
// edge and is clipped — the row doesn't move enough for it to fit WHOLE.
//
// The three parts, with the same math the drawing does below:
//
// SCALE   lw*(esc-1)/2. It's scaleOf's 6%: on a 322 px poster, 9.7 px
// each side. IT'S ZERO with the focus border on — there focus is
// marked by the ring and the card doesn't grow (see scaleOf).
//
// OPENING (w - lw*esc). With `expandir_poster` the resting poster becomes 16:9
// from the center and, since the neighbour is PUSHED, the growth is
// all to the right. On a 322x483 poster the open one measures
// 483*1.06*16/9 = 910 px against 341 px closed: 569 px extra, FIVE TIMES
// NV_HOME_SAFE_RIGHT's 104 px. This was the part
// missing in the photo — the clipped card there is open, not just
// grown.
//
// RING     NV_RING_FOCUS, 4 px OUTSIDE the art, and it only exists exactly
// when the scale is zero. With the old math the row with the border
// on reserved NOTHING.
//
// `abre` is the frame's expOpens (0 closed, 1 open) — it comes in as a
// parameter instead of being read from the static so this function stays pure
// and the layout test can check the open card without touching the expansion
// clock.
static float leftoverRightFocus(int r, float opens) {
  float lw  = widthRow(r);
  float esc = 1.0f + scaleOf(rows[r].kind);
  float w   = lw * esc;
  if (opens > 0.0f)
    w += (heightRow(r) * esc * NV_EXP_ASPECT - lw * esc) * opens;
  return (w - lw * esc) * 0.5f + w * 0.5f - lw * 0.5f
       + (settings_border_focus() ? NV_RING_FOCUS : 0.0f);
}

// WHAT IS NEXT FOR YOU: the row in focus is the one as tall as the screen.
static int tallRow(int r) { return r >= 0 && r < nRows && rows[r].tall && rows[r].n > 0; }
static int tallFocus(void) { return !focusHero && tallRow(focus.row); }
// The card a row opens on: the first one, and on the Schedule row the first that is still to
// come, with what was watched on its left.
static int rowStart(int r) {
  int n;
  if (r < 0 || r >= MAX_ROW || !rows[r].schedule) return 0;
  n = rows[r].n + (rows[r].seeAll ? 1 : 0);
  return rows[r].agPast < n ? rows[r].agPast : n > 0 ? n - 1 : 0;
}
static int scheduleRowOn(void) { return !row_hidden(ROW_SCHEDULE_KEY) && row_on_local(ROW_SCHEDULE_KEY); }
// Trakt's history for that left side: at first, on coming back from a title or the player
// (something may have been watched), and now and then. history.c refuses more than one read
// in two minutes, and without an account there is nothing to read.
static void scheduleAskHistory(int hidden, Uint32 now) {
  static Uint32 at;
  static int away;
  if (hidden) { away = 1; return; }
  if (!scheduleRowOn()) return;
  if (at && !away && now - at < (history_state() == HIST_NO_ACCOUNT ? 2000u : 15u * 60u * 1000u)) return;
  at = now ? now : 1u; away = 0;
  history_request();
}

// Horizontal scroll target for row `r` with column `col` in focus, from scroll
// `atual`. Separate from home_update because THIS is what #103 got wrong, and a
// windowless test can't call the whole update loop (it drags trailer, sync and
// SDL behind it).
static float targetScrollRow(int r, int col, float current, float opens) {
  float step = stepRow(r);
  float left   = (float)col * step;
  float dir   = left + widthRow(r);
  float util  = NV_SCREEN_W - settings_content_x() - NV_HOME_SAFE_RIGHT;
  float slack = leftoverRightFocus(r, opens);
  (void)current;
  // NETFLIX-STYLE ANCHOR (Roro, 1.5.35: moving between cards "isn't as good of
  // an animation as other things"). The row used to scroll only when the focus
  // reached the right edge, so most presses just moved the ring from one still
  // card to the next. Now the focused card always sits in the first slot and
  // the ROW slides one step on every press, with the same 2nd-order spring as
  // before. Near the end of the row it stops sliding once the last card is
  // fully on screen, so the row never scrolls into empty space.
  float target = left - slack;
  // The Schedule row keeps the last two cards before the focus in view: on today's, that is
  // what was just watched.
  if (rows[r].schedule && rows[r].agPast > 0) {
    target = (float)(col > 2 ? col - 2 : 0) * step - slack;
    if (dir + slack - target > util) target = dir + slack - util;
  }
  { int n = rows[r].n + (rows[r].seeAll ? 1 : 0);
    float end_pos = (float)(n > 0 ? n - 1 : 0) * step + widthRow(r) + slack - util;
    if (end_pos < 0.0f) end_pos = 0.0f;
    if (target > end_pos) target = end_pos; }
  // The focused card (and whatever grows out of it) must still fit.
  if (dir + slack - target > util) target = dir + slack - util;
  if (target < 0) target = 0;
  return target;
}

// RowKind (choice in Settings) -> KindRow (shape drawing knows). The
// translation lives here because this is the only file that knows what each
// shape measures; rows.h can't include home.h without closing a header cycle.
static KindRow kindDaChoice(int t) {
  switch (t) {
    case ROW_KIND_POSTER:   return ROW_NORMAL;
    case ROW_KIND_HIGHLIGHT: return ROW_HIGHLIGHT;
    case ROW_KIND_HIGHLIGHT_SQUARE: return ROW_HIGHLIGHT_SQUARE;
    case ROW_KIND_COLLECTION:  return ROW_COLLECTION;
    case ROW_KIND_SERVICE:  return ROW_SERVICE;
    default:                return ROW_TOP10;
  }
}

// --- WHERE THE PERSON WAS ON HOME --------------------------------------------
//
// WITHIN THE SESSION, and only within it. Going to the detail page and back,
// switching profile, touching Settings or getting one more catalog from the
// network returns the person to the column and scroll they were at; CLOSING THE
// APP returns nothing, and the rows reopen on the first poster.
//
// The bug this fixes is number 2, and it's the only one left:
// `columnRemembered[]` DIED ON EVERY REPUBLISH. focus_start does `memset(f, 0,
// sizeof *f)`, and the rebuild only gave back `fileira` and `coluna`. After any
// republish — network catalog arriving (~16 in the first seconds), a Settings
// change, end of playback — going down and up a row landed on column 0 instead
// of the remembered one. Exactly the bug the comment at the top of focus.h says
// the structure exists to avoid.
//
// WHAT LEFT HERE, and why it doesn't come back (#95): there was a
// `home-pos.txt` that stored the column and scroll of EACH row and restored
// them on the next startup. The report was direct — "I would expect the row to
// start from the first tile again after restarting the app" — and there's no
// useful middle ground: the only thing that file carried was exactly the column
// startup must forget. With it went the "pending read" guard spread over the
// keyboard and the 1.2 s rest clock that only existed to avoid writing a file
// per D-pad move — there's nothing left to write.
//
// DON'T ADD A SETTING to choose between the two. The issue asks for the
// behaviour, not the option, and a switch here would cost the whole file back
// (reading, set matching, writing at rest) to serve the side nobody asked for.
//
// THE KEY, NEVER THE INDEX. `columnRemembered[]` and `scrollX[]` are indexed by
// row INDEX, and the index survives nothing: the order comes from
// art/fileiras.txt and Settings, a new row comes in the middle, the limit cuts
// the end. Storing by index would put "Continue watching"'s column 11 inside
// "Oscars 2026". Every line here is matched by key.

// A row, as the position knows it. `scrollX` as an INTEGER on
// purpose: sub-pixel scroll isn't information — it's what survived from the
// text format the file had.
// `start` is where the row opened (rowStart), `day` and `ep` tell apart the cards of one show on
// the Schedule row: the episode that was watched and the one to come.
typedef struct { char key2[192]; char itemId[64]; char itemKind[8]; int column; int scrollX;
                 int start; char day[12]; short ep; } HomePos;

// LIVE SNAPSHOT: taken at the start of syncRows, given back at the end. That's
// what fixes the bug above. static and not stack for the same reason as
// `arranjo` further down: it's ~6.5 KB and the function already carries two
// arrays that size. Only the drawing thread touches this.
static HomePos posLive[MAX_ROW];
static int     nPosLive;
static char    posLiveFocus[192];
static int     posLiveCol;

static const HomePos *posFind(const HomePos *t, int n, const char *key2) {
  int i;
  if (!key2 || !key2[0]) return NULL;
  for (i = 0; i < n; i++) if (!strcmp(t[i].key2, key2)) return &t[i];
  return NULL;
}

// "Resume now" STAYS OUT of all this. It doesn't come from the catalog: it's
// born from a session interrupted in this run (resumeIndex is static, not
// stored) and goes away by itself. Including it in the stored set would make
// matching fail whenever the person closed the app right after watching
// something — exactly when reopening in the same place matters most.
static int posIgnores(const char *key2) {
  return !key2[0] || !strcmp(key2, "last_session");
}

static void posCapture(void) {
  int r, oldN = nPosLive;
  HomePos old[MAX_ROW];
  memcpy(old, posLive, sizeof old);
  nPosLive = 0;
  posLiveFocus[0] = 0;
  posLiveCol = 0;
  for (r = 0; r < nRows && nPosLive < MAX_ROW; r++) {
    HomePos *p;
    if (posIgnores(rows[r].key2)) continue;
    p = &posLive[nPosLive++];
    snprintf(p->key2, sizeof p->key2, "%s", rows[r].key2);
    // The focus column is the NEWER of the two: columnRemembered[r] is only
    // written when focus LEAVES row r, so for the focused row it's a whole
    // crossing behind.
    p->column  = (r == focus.row) ? focus.column : focus.columnRemembered[r];
    // While the column stays put, the last known ID is more reliable than the
    // index: the incremental publish may already have swapped the catalog block
    // when this snapshot is taken. Once the column MOVES the old ID is another
    // card's. This used to compare only the row, so walking along a row kept the
    // card it was entered on, and the next publish threw the focus back to it.
    { int a, idx = rowItemIndex(&rows[r], p->column);
      const CatItem *it = cat_item(idx);
      p->itemId[0] = p->itemKind[0] = 0;
      for (a = 0; a < oldN; a++)
        if (!strcmp(old[a].key2, p->key2)) {
          if (old[a].itemId[0] && old[a].column == p->column) {
            snprintf(p->itemId, sizeof p->itemId, "%s", old[a].itemId);
            snprintf(p->itemKind, sizeof p->itemKind, "%s", old[a].itemKind);
          }
          break;
        }
      if (!p->itemId[0] && it) {
        snprintf(p->itemId, sizeof p->itemId, "%s", it->imdb);
        snprintf(p->itemKind, sizeof p->itemKind, "%s", it->kind);
      }
    }
    p->scrollX = (int)(scrollX[r] + 0.5f);
    p->start = rowStart(r); p->day[0] = 0; p->ep = 0;
    if (rows[r].schedule && p->column >= 0 && p->column < rows[r].n) {
      snprintf(p->day, sizeof p->day, "%s", rows[r].agDay[p->column]);
      p->ep = rows[r].agE[p->column];
    }
  }
  if (focus.row >= 0 && focus.row < nRows
      && !posIgnores(rows[focus.row].key2)) {
    snprintf(posLiveFocus, sizeof posLiveFocus, "%s", rows[focus.row].key2);
    posLiveCol = focus.column;
  }
}

// Returns the index that kept the focus, or -1 if the stored key isn't on
// screen — and in that case NOTHING is moved: focus stays where focus_start
// left it, at (0,0). Placing it on an approximate neighbour would be worse than
// not
// restoring: the person would think they got back to the right place.
// On the Schedule row: a row nobody walked stays on its start, wherever that is now; one that
// was walked stays on the same card, and the row under it does not move.
static void posApplySchedule(int r, const HomePos *p) {
  int c, q, last = rows[r].n + (rows[r].seeAll ? 1 : 0) - 1;
  if (p->column == p->start) c = rowStart(r);
  else {
    c = p->column + rowStart(r) - p->start;
    for (q = 0; q < rows[r].n && p->itemId[0]; q++) {
      const CatItem *it = cat_item(rowItemIndex(&rows[r], q));
      if (it && !strcmp(it->imdb, p->itemId) && !strcmp(rows[r].agDay[q], p->day) &&
          rows[r].agE[q] == p->ep) { c = q; break; }
    }
  }
  if (c > last) c = last;
  if (c < 0) c = 0;
  focus.columnRemembered[r] = c;
  if (r == focus.row) focus.column = c;
  scrollX[r] = c == rowStart(r) && p->column == p->start && p->start != c
             ? targetScrollRow(r, c, 0.0f, 0.0f)
             : (float)p->scrollX + (float)(c - p->column) * stepRow(r);
  if (scrollX[r] < 0.0f) scrollX[r] = 0.0f;
  // Cards that came in on the left are not cards that moved.
  if (p->start != rowStart(r))
    for (q = 0; q < MAX_ROW; q++) if (!strcmp(rowWas[q].key2, rows[r].key2)) rowWas[q].seen = 0;
}
static int posApplyTable(const HomePos *t, int n,
                            const char *chFocus, int colFocus) {
  int r, found = -1;
  for (r = 0; r < nRows; r++) {
    const HomePos *p = posFind(t, n, rows[r].key2);
    int c;
    if (!p) continue;
    if (rows[r].schedule) { posApplySchedule(r, p); continue; }
    c = p->column;
    // During the session the item is the primary identity: an incremental
    // answer may insert/remove cards within the same key without shifting focus
    // to another title. The column stays as the fallback for when the item
    // legitimately left the catalog.
    //
    // COLUMN 0 FOLLOWS NO ITEM (#95, "It's back" in 1.4.3). A row at column 0
    // is a row nobody walked: its place is the START, whatever item is there.
    // Following the ID was the bug: startup builds first from the cache
    // (yesterday's list) and then from the network, and yesterday's first item
    // in a list that reorders daily (Top 100, trending) is at column 3 or 4
    // today — the remembered column went with it, and going down to the row
    // landed on the 3rd/4th poster after reopening the app.
    if (p->itemId[0] && p->column > 0) {
      int q;
      for (q = 0; q < (rows[r].listContinues ? rows[r].total : rows[r].n); q++) {
        int idx = rowItemIndex(&rows[r], q);
        const CatItem *it = cat_item(idx);
        if (it && !strcmp(it->imdb, p->itemId) &&
            !strcmp(it->kind, p->itemKind)) { c = q; break; }
      }
    }
    // The row may have shrunk between one publish and the next, or between
    // yesterday and today.
    homeFreeUntil(r,c);
    if (c >= focus.nColumns[r]) c = focus.nColumns[r] - 1;
    if (c < 0) c = 0;
    focus.columnRemembered[r] = c;
    scrollX[r] = (float)p->scrollX;
  }
  if (chFocus && chFocus[0])
    for (r = 0; r < nRows; r++)
      if (!strcmp(rows[r].key2, chFocus)) { found = r; break; }
  if (found >= 0) {
    int c = colFocus;
    const HomePos *pf = posFind(t, n, chFocus);
    // Same rule as above: focus on the first poster stays on the first poster.
    if (rows[found].schedule) c = focus.columnRemembered[found];
    else if (pf && pf->itemId[0] && colFocus > 0) {
      int q;
      for (q = 0; q < (rows[found].listContinues ? rows[found].total : rows[found].n); q++) {
        int idx = rowItemIndex(&rows[found], q);
        const CatItem *it = cat_item(idx);
        if (it && !strcmp(it->imdb, pf->itemId) &&
            !strcmp(it->kind, pf->itemKind)) { c = q; break; }
      }
    }
    homeFreeUntil(found,c);
    if (c >= focus.nColumns[found]) c = focus.nColumns[found] - 1;
    if (c < 0) c = 0;
    focus.row = found;
    focus.column  = c;
    focus.columnRemembered[found] = c;
    // `focusHero` IS NOT TURNED OFF HERE. This table is the SESSION's, and it's
    // reapplied on each of the ~16 startup republishes: clearing the spotlight
    // here would make Home leave it by itself as soon as the second catalog
    // arrived from the network. Nothing is lost — `foco` stays where the table
    // put it, and the first press down lands there, with the row already
    // scrolled.
  }
  return found;
}

static void homeMarkURL(const char *url, float width) {
  if (!url || (strncmp(url, "http://", 7) && strncmp(url, "https://", 8))) return;
  tex_cache_mark_larg(NV_CACHE_ART_GROUP_HOME, url, width, 1, 0);
}

static void homeUpdateRefsArt(void) {
  int r, i;
  art_cache_clear_refs_group(NV_CACHE_ART_GROUP_HOME);
  for (r = 0; r < nRows; r++) {
    int limit = rows[r].n < 8 ? rows[r].n : 8;
    float width = widthRow(r);
    for (i = 0; i < limit; i++) {
      int idx = rowItemIndex(&rows[r], i);
      const CatItem *it = cat_item(idx);
      if (!it) continue;
      homeMarkURL(it->poster, width);
      homeMarkURL(it->logo, width * 0.65f);
      homeMarkURL(it->backdrop, width);
    }
  }
  // Pin the actual source selected for the large hero request, which can use a
  // different backdrop URL and resolution from the row card.
  heroSetEnsure();
  for (i = 0; i < heroSetN; i++)
    homeMarkURL(art_by_identity(heroSet[i], 2), NV_SCREEN_W);
  art_cache_stats_request();
}

int home_start(const char *dirArt) {
  extras_load(dirArt);
  col_load(dirArt);
  badges_load(dirArt);
  cat_load(dirArt);
  // The LAST session's cache goes over the package catalog, before any network.
  // If it doesn't exist (first run) or is from another build, carry on with the
  // package's, as always.
  if (cat_read_cache(dirArt)) {
    // The cache may have stored the old row with Cinemeta text. The other
    // catalogs open at once, but Continue watching only comes back when this
    // account's addon metadata is ready.
    for (int r = 0; r < cat_n_rows(); r++) {
      const CatRow *f = cat_row(r);
      if (f && !strcmp(f->key2, "continue_watching")) {
        cat_swap_resume(NULL, 0);
        break;
      }
    }
    milestone("catalogo do cache na tela");
  }
  loadsDir(dirArt, bd, &nBd, NULL);
  loadsDir(dirArt, pst, &nPst, "poster");
  if (!nBd) { printf("home: no backdrop in %s\n", dirArt); return 0; }
  if (!nPst) { printf("home: no portrait posters, Top 10 will use backdrop\n"); }

  // HOME OPENS ON THE SPOTLIGHT. This is where the note lived saying the hero
  // is informative and navigation starts at the first row — it's no longer
  // true: it gets focus, moves sideways and has a button. Row 0 is still the
  // first step BELOW it, and posApplyTable turns this state off when there's a
  // position from yesterday to restore.
  focusHero = 1;
  int cols[MAX_ROW];
  for (int i = 0; i < nRows; i++)
    cols[i] = rows[i].n + (rows[i].seeAll ? 1 : 0);
  focus_start(&focus, nRows, cols);
  // NOTHING IS READ FROM DISK HERE (#95). Home opens on the spotlight and each
  // row opens on the first poster; what the session remembers is born in
  // posCapture, on the first rebuild.
  heroSwapEm = SDL_GetTicks() + NV_HERO_INTERVAL_MS;
  printf("home: %d backdrops, %d posters, %d rows\n", nBd, nPst, nRows);
  return 1;
}

static int posterFullEvent(const SDL_Event *e);
// STARTUP HOLD (Roro, 1.5.84): Continue watching and the Schedule row fill in
// a few seconds after launch (Trakt sync, the agenda lookups), and a quick
// Down landed on whatever had loaded so far. So on the FIRST Home of the run
// the rows wait, hero visible and a quiet "Loading" where they go, until
// both are ready — at most NV_HOLDS_MAX_MS. Once released it never holds
// again in this run.
#define NV_HOLDS_MAX_MS 8000u
#define NV_HOLDS_QUIET_MS 8000u
#define NV_HOLDS_LATE_MS 20000u
static int homeFreed;
static int homeHolding(Uint32 now) {
  static Uint32 since;
  int cwOk, agOk;
  if (homeFreed) return 0;
  if (!since) since = now ? now : 1u;
  cwOk = row_hidden("continue_watching") ||
         desc_resume_ready(profiles_active(), addons_version());
  agOk = row_hidden(ROW_SCHEDULE_KEY) || !row_on_local(ROW_SCHEDULE_KEY) ||
         (cwOk && !schedule_updating() && schedule_pending() == 0 && history_state() != HIST_LOADING);
  // NOT ON THE WRONG ROW (Roro, 2027-01-01). On a slow start the rows came without Tonight and
  // Continue watching: "What is next for you", as tall as the screen, was the first one for a
  // moment and went away when Trakt had answered. So they wait for what there is to go on with.
  // An answer with nothing in it may be a network that was not awake yet: it counts when
  // nothing else has come for a while.
  { static unsigned had; static Uint32 quiet;
    unsigned has = cat_revision() * 31u + prog_revision() * 7u + watched_ep_revision();
    int top = 0, there = 0;
    while (top < nRows && rows[top].n + rows[top].seeAll < 1) top++;
    for (int r = 0; r < nRows; r++)
      there |= rows[r].n > 0 && (rows[r].tonight || rows[r].listContinues || !strcmp(rows[r].key2, "continue_watching"));
    if (has != had || !quiet) { had = has; quiet = now ? now : 1u; }
    if ((settings_tonight() || !row_hidden("continue_watching")) && now - since < NV_HOLDS_LATE_MS &&
        (!cwOk || (!there && (trakt_active() || (top < nRows && rows[top].schedule)) && now - quiet < NV_HOLDS_QUIET_MS))) return 1; }
  if ((cwOk && agOk) || now - since >= NV_HOLDS_MAX_MS) {
    homeFreed = 1;
    printf("[home] rows released after %u ms (cw %s, schedule %s)\n",
           now - since, cwOk ? "ready" : "late", agOk ? "ready" : "late");
    fflush(stdout);
    return 0;
  }
  return 1;
}

static Uint32 messagePosterEm;   // YELLOW toggle pill (home_draw_message)
static void posterDisable(void);
void home_event(const SDL_Event *e) {
  if (e->type == SDL_QUIT) { quit = 1; return; }
  // Held rows: Down from the spotlight waits with them.
  if (!homeFreed && e->type == SDL_KEYDOWN && (focusHero || noSpotlight()) &&
      e->key.keysym.sym == SDLK_DOWN && homeHolding(SDL_GetTicks())) return;
  // TRAILER KEYS (Roro, 07/12). On a playing poster: CH+ full screen, CH- sound.
  // Behind Home, one row at a time: the same. On the older looks' spotlight: CH+ /
  // CH- / GREEN sound. None of those keys means anything else on the Home, so taking
  // them here costs nothing.
  if (posterFullEvent(e)) return;
  if (trailer_is_open() && !trailer_full() && trailer_key_sound(e)) return;
  // YELLOW (or T on a keyboard): poster trailers on/off right here (Roro,
  // 09/12). Not RED: RED opens the log panel app-wide (log.c), which is
  // what Roro's 1.6.4 log shows the key doing. Only when posters expand at
  // all; the setting itself stays in Settings.
  if (e->type == SDL_KEYDOWN) keyPressed = 1;
  if (e->type == SDL_KEYDOWN && !e->key.repeat && settings_expand_poster() && !oneRow() &&
      (e->key.keysym.scancode == NV_SCANCODE_YELLOW || e->key.keysym.sym == SDLK_t)) {
    int on = !settings_trailer_poster();
    settings_set_trailer_poster(on);
    if (!on) posterDisable();
    messagePosterEm = SDL_GetTicks(); if (!messagePosterEm) messagePosterEm = 1;
    return;
  }

  // HOLDING OK OPENS THE POSTER MENU.
  //
  // The duration is only known when the key goes UP, so the KEYUP must be seen
  // — and it was discarded just below, along with every event that wasn't
  // KEYDOWN. The title screen already uses this same measure (NV_HOLD_MS) to
  // separate "Play" from "choose source".
  { SDL_Keycode kk = e->key.keysym.sym;
    int ehOk = (kk == SDLK_RETURN || kk == SDLK_KP_ENTER || kk == SDLK_SPACE);
    if (e->type == SDL_KEYDOWN && ehOk) {
      if (!okPressing) {
        okPressing = 1;
        okLongFired = 0;
        okConsumeRelease = 0;
        okSince = SDL_GetTicks();
      }
      return;
    } else if (e->type == SDL_KEYUP && ehOk) {
      // RELEASING WITHOUT HAVING PRESSED HERE IS NOT A CLICK — the same guard
      // detail.c already has, and that this screen lacked.
      //
      // The sidebar decides on KEYDOWN (menu.c: choose()) and closes right
      // there. The KEYUP of the SAME press arrives when menu_is_open() is
      // already 0, and app.c's router then hands it to Home — which opened the
      // focused card. Choosing "Switch user" in the footer the effect was issue
      // #8's: the app went to the profiles screen and, when returning to Home,
      // the pending open request fired and "opened a random movie from Continue
      // watching". It applies to every bar item, and the same goes for the OK
      // that closes any sheet drawn above Home.
      if (!okPressing) { okSince = 0; okHold = 0.0f; return; }
      if (okConsumeRelease) {
        okConsumeRelease = 0;
        okSince = 0;
        okPressing = 0;
        okHold = 0.0f;
        return;
      }
      Uint32 dur = okSince ? SDL_GetTicks() - okSince : 0;
      // THE SPOTLIGHT ANSWERS OK BEFORE THE ROWS. A short press opens the title
      // page; holding opens the poster menu, as on any card.
      if (focusHero) {
        okSince = 0; okPressing = 0; okLongFired = 0; okHold = 0.0f;
        if (dur >= NV_HOLD_MS) ctx_open(heroCurrent);
        else if (heroEhResumed(heroCurrent)) requestPlay = 1;   // the button says Resume
        else requestOpen = 1;
        return;
      }
      int noSeeAll = (focus.row >= 0 && focus.row < nRows &&
                       rows[focus.row].seeAll &&
                       focus.column == rows[focus.row].n);
      okSince = 0;
      okPressing = 0;
      okLongFired = 0;
      okHold = 0.0f;
      if (focus.row < 0 || focus.row >= nRows) return;
      if(rows[focus.row].kind==ROW_TOP10 && rows[focus.row].stackN) {
        Row *s=&rows[focus.row];
        s->n=s->stackN<10?s->stackN:10;
        s->stackN=0;s->seeAll=1;
        focus.column=0;focus.columnRemembered[focus.row]=0;
        focus.nColumns[focus.row]=s->n+1;
        return;
      }
      if(rows[focus.row].kind==ROW_SOCIAL && rows[focus.row].ini<0) {
        requestSocial=1;return;
      }
      if(rows[focus.row].kind==ROW_SOCIAL) {
        const CatItem *ci=cat_item_exact(rowItemIndex(&rows[focus.row], focus.column));
        if(ci){personSocial=*ci;requestPersonSocial=1;}return;
      }
      if (rows[focus.row].kind == ROW_CATALOGS) {
        if (focus.column >= 0 && focus.column < rows[focus.row].n) {
          see_all_collection(col_folder(rows[focus.row].folders[focus.column]));
        }
      } else if (noSeeAll) {
        if (rows[focus.row].schedule) {
          requestSchedule = 1;
        } else if (rowEhChannel(&rows[focus.row])) {
          requestGuide = 1; guideId[0] = 0;
        } else {
          see_all_open(rows[focus.row].base, rows[focus.row].catKind,
                        rows[focus.row].catId, rows[focus.row].title_text);
        }
      } else if (dur >= NV_HOLD_MS) {
        if (cardResumed(focus.row, focus.column)) ctx_mark_resumed();
        cardOpens();
        ctx_open(rowItemIndex(&rows[focus.row], focus.column));
      } else if (rowEhChannel(&rows[focus.row])) {
        // OK on a channel card opens the guide focused on it — a channel has no
        // helpful detail page: there are no episodes, cast or "about".
        const CatItem *ci = cat_item_exact(rowItemIndex(&rows[focus.row], focus.column));
        requestGuide = 1;
        snprintf(guideId, sizeof guideId, "%s", ci ? ci->imdb : "");
      } else {
        // OK on a resume card PLAYS from where it stopped when the setting asks
        // (issue #93): openTitle followed by detail_request_play lands on the
        // same path as the Play button. With the "poster" style the CW row
        // becomes ROW_NORMAL, so the KEY is what identifies it; "Resume now"
        // (ROW_RET) always answers this way, because its card is already an
        // invitation to play. Holding OK still opens the menu — the NV_HOLD_MS
        // branch above doesn't even get here.
        const Row *fl = &rows[focus.row];
        const Coming *next = fl->tall ? coming_at(focus.column) : NULL;
        // An episode that came out today, and it is the next one to watch.
        if (next && next->plays) {
          playT = next->it.season; playE = next->it.episode2;
          requestPlay = 1;
          return;
        }
        // "Upcoming episodes" (issue #127) does NOT play: the episode hasn't
        // aired, and no addon has a source for it. OK opens the page.
        if (settings_cw_ok_plays() && strcmp(fl->key2, "upcoming_section") &&
            (fl->kind == ROW_CONTINUE || fl->kind == ROW_RET ||
             !strcmp(fl->key2, "continue_watching") ||
             (fl->tonight && focus.column < fl->n &&
              (fl->tnWhy[focus.column] == TN_LEFT || fl->tnWhy[focus.column] == TN_NEXT))))
          requestPlay = 1;
        else
          requestOpen = 1;
      }
      return;
    } }

  if (e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;
#ifdef __APPLE__
  // Running on the Mac, Back on Home does NOT close: closing the window
  // mid-test costs a rebuild and reopen. On the device it exits the app, as it
  // should.
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE) return;
  if (k == SDLK_q) { quit = 1; return; }
#else
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK) {
    // ONE PRESS DOESN'T CLOSE THE APP.
    //
    // The report: "on Home, if you press back, on LG it closes the app and on
    // Tizen it freezes". It really closed — it was `sair = 1` directly, on the
    // first press, with no warning at all. On a TV Back is the most used key
    // for undoing, and losing the whole session for one extra press is the
    // worst possible outcome of a correcting gesture.
    //
    // TWO STEPS, which is what the device's other screens do:
    // 1. Away from the top-left corner, Back GOES UP to it. It's the
    // "back one level" gesture the owner already expects, and covers the most
    // common case
    // (was in the middle of Home and wanted to go back to the top).
    // 2. Already in the corner, the first Back only ASKS, for 3 s. Only the
    //   second
    // within the window exits.
    if (noSpotlight() && !focusHero) {
      // No spotlight page: the first card of the first row IS the top.
      if (focus.row > 0 || focus.column != rowStart(0)) {
        focus.columnRemembered[focus.row] = focus.column;
        focus.row = 0;
        focus.column = focus.columnRemembered[0] = rowStart(0);
        quitAskedEm = 0;
        return;
      }
    } else if (!focusHero) {
      // The top-left corner became the SPOTLIGHT: going up to row 0 and
      // stopping there would leave an invisible step between "the top" and "the
      // real top", and the second Back would close the app with the person
      // thinking there was still somewhere to go up.
      focusHero = 1;
      focus.row = 0;
      focus.column = focus.columnRemembered[0] = rowStart(0);
      quitAskedEm = 0;
      return;
    }
    if (!quitAskedEm || SDL_GetTicks() - quitAskedEm > HOME_QUIT_MS) {
      quitAskedEm = SDL_GetTicks();
      return;
    }
    quit = 1;
    return;
  }
#endif
  // OK NO LONGER ACTS ON KEYDOWN. Opening the title there made "holding"
  // impossible: when the key went up, the detail page had been open for half a
  // second. The whole decision — open, "See all" or poster menu — lives in the
  // KEYUP above, the only point that knows the DURATION.
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) return;
  heroUltKey = SDL_GetTicks();
  // THE SPOTLIGHT IS A STEP ABOVE ROW 0, not a row of the array: its arrows are
  // handled here and don't reach focus_move.
  if (focusHero) {
    if (k == SDLK_RIGHT) { heroStep(1); return; }
    if (k == SDLK_LEFT) {
      heroStep(-1); return;
    }
    // DOWN FROM THE HIGHLIGHT IS ALWAYS ROW 0. The session table above can
    // leave `foco` on a later row while the highlight has the focus (at launch
    // Continue watching arrives after the first catalogs and pushes them down),
    // and Down then skipped Continue watching (Roro, 2026-12-06).
    if (k == SDLK_DOWN) {
      focusHero = 0;
      if (nRows > 0) {
        int c = focus.columnRemembered[0];
        // THE CARD THE SPOTLIGHT WAS SHOWING, when row 0 has it (Roro,
        // 2026-12-07: spotlight on 4/6, Down lands on that same title in
        // Continue watching, not on the card last focused there).
        const CatItem *h = cat_item_exact(heroCurrent);
        if (h && h->imdb[0] && !rows[0].schedule) {
          int n = rows[0].listContinues ? rows[0].total : rows[0].n;
          for (int q = 0; q < n && q < focus.nColumns[0]; q++) {
            int ix = rowItemIndex(&rows[0], q);
            const CatItem *ci = ix == heroCurrent ? h : cat_item_exact(ix);
            if (ci && !strcmp(ci->imdb, h->imdb)) { c = q; homeFreeUntil(0, q + 1); break; }
          }
        }
        if (c >= focus.nColumns[0]) c = focus.nColumns[0] - 1;
        if (c < 0) c = 0;
        focus.row = 0; focus.column = c; focus.columnRemembered[0] = c;
      }
      return;
    }
    if (k == SDLK_UP) { requestMenu = 1; return; }
  } else if (k == SDLK_UP && focus.row == 0) {
    if (noSpotlight()) requestMenu = 1;
    else focusHero = 1;
    return;
  }
  if (k == SDLK_RIGHT) {
    // The `&&` here was a short circuit with a side effect: written as `if
    // (fileira == 0 && !focus_move(...))`, focus_move was only called ON THE
    // HERO — on any other row the right arrow moved nothing. Move first, decide
    // after.
    homeFreeUntil(focus.row,focus.column+1);
    (void)focus_move(&focus, 1, 0);
  } else if (k == SDLK_LEFT) {
    // On a row's first title, left opens the top navigation.
    if (focus.column == 0) { requestMenu = 1; return; }
    focus_move(&focus, -1, 0);
  }
  else if (k == SDLK_DOWN)  focus_move(&focus, 0, 1);
  else if (k == SDLK_UP)    focus_move(&focus, 0, -1);
  // The tall row opens on what is coming, also when what was watched was open last.
  if ((k == SDLK_DOWN || k == SDLK_UP) && tallFocus() && focus.column < rowStart(focus.row))
    focus.column = focus.columnRemembered[focus.row] = rowStart(focus.row);
}

// Rebuilds the list from the catalog. Called every frame because discovery runs
// on another thread and can swap the catalog at any moment; leaves early when
// nothing changed, so it costs one integer comparison.
static int rowsApplied = -1;
// Signature of the preferences that CHANGE the row list. Without this, turning
// one of them in Settings only took effect after the network swapped the catalog:
// the `nCat` comparison left early and the row stayed as it was.
static int prefsApplied = -1;
static int signaturePrefs(void) {
  return (settings_cw_style() << 1)
       | (settings_posters_landscape() ? 8 : 0)
       | (settings_labels_poster() ? 16 : 0)
       // Sorting (issue #127): "Separate upcoming" splits the row in two
       // without discovery publishing anything new when the list is the same.
       | (settings_cw_order() << 5)
       | (settings_tonight() ? 128 : 0)
       | (oneRow() ? 256 : 0);
}

// THE UPCOMING "CONTINUE WATCHING" CARDS with Sorting on "Separate upcoming"
// (issue #127, see cw_order.h): catalog indexes, in row order (the build
// already put them by premiere). Separated in the rows loop and reinserted as
// "upcoming_section" just below resume AFTER the
// row_merge arrangement: the row belongs neither to the catalog nor the
// account, it's half of resume — registering it in rows.c would put it at the
// end of Home (a new key goes to the end) and let the person separate it from
// the other half.
// --- SCHEDULE ROW ------------------------------------------------------------
// The Agenda's followed series (schedule.c), flipped into a Home row: the next
// episode of each, in airing order, as poster cards under a timeline strip.
// Reads only what schedule_build already built (app.c refreshes it every 30 min
// on the Home): no request of its own.
//
// THE DAY: with Trakt's instant, the TV's local day and time of that instant;
// without it, the Agenda's calendar date and no time. An instant more than a
// day away from the date belongs to another episode and is ignored.
static int scheduleDayLocal(long long inst, char *day, size_t size, int *minutes) {
  time_t t = (time_t)inst;
  struct tm lt;
  if (inst <= 0 || !localtime_r(&t, &lt)) return 0;
  snprintf(day, size, "%04d-%02d-%02d", lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday);
  if (minutes) *minutes = lt.tm_hour * 60 + lt.tm_min;
  return 1;
}

// A followed title the catalog does not have enters it at the end, so that its card opens
// its title page like any other.
static int tallIndex(const AgItem *it) {
  static CatItem c;
  int at = cat_index_by_imdb(it->imdb), got;
  if (at >= 0) return at;
  memset(&c, 0, sizeof c);
  snprintf(c.imdb, sizeof c.imdb, "%s", it->imdb);
  snprintf(c.kind, sizeof c.kind, "%s", it->movie ? "movie" : "series");
  snprintf(c.title_text, sizeof c.title_text, "%s", it->title_text);
  snprintf(c.poster, sizeof c.poster, "%s", it->poster);
  snprintf(c.genre_name, sizeof c.genre_name, "%s", it->genre_name);
  snprintf(c.synopsis, sizeof c.synopsis, "%s", it->synopsis);
  return cat_append_batch(&c, 1, &got) == 1 ? got : -1;
}
// What was watched, then everything that has a day. Nothing coming: no row, the history is
// in Yours.
static int tallBuild(Row *v) {
  static Coming next[MAX_CARDS], all[MAX_CARDS];
  static YoursPast past[YOURS_PAST_MAX];
  int nNext = coming_list(next, MAX_CARDS - YOURS_PAST_MAX), nPast = nNext ? yours_past(past, YOURS_PAST_MAX) : 0, i, q = 0;
  for (i = 0; i < nPast; i++, q++) {
    const CatItem *c = cat_item(past[i].idx);
    Coming *x = &all[q];
    memset(x, 0, sizeof *x);
    x->past = 1;
    snprintf(x->it.imdb, sizeof x->it.imdb, "%s", past[i].imdb);
    if (c) { snprintf(x->it.title_text, sizeof x->it.title_text, "%s", c->title_text); snprintf(x->it.poster, sizeof x->it.poster, "%s", c->poster); }
    x->it.movie = past[i].movie; x->it.season = past[i].season; x->it.episode2 = past[i].epA;
    x->epB = past[i].epB;
    snprintf(x->day, sizeof x->day, "%s", past[i].day);
    v->items[q] = past[i].idx;
  }
  v->agPast = q;
  for (i = 0; i < nNext; i++) {
    int at = tallIndex(&next[i].it);
    if (at < 0) continue;
    v->items[q] = at;
    all[q++] = next[i];
  }
  if (q == v->agPast) q = v->agPast = 0;
  for (i = 0; i < q; i++) {
    snprintf(v->agDay[i], sizeof v->agDay[i], "%s", all[i].day);
    v->agT[i] = (short)all[i].it.season; v->agE[i] = (short)all[i].it.episode2; v->agE2[i] = (short)all[i].epB;
    v->agMovie[i] = (signed char)all[i].it.movie;
  }
  coming_set(all, q, v->agPast);
  v->usesItems = 1;
  v->n = q;
  return q;
}

static int scheduleBuildRow(Row *v) {
  typedef struct { const AgItem *it; long long order, inst; char day[12]; int idx; } AgEnt;
  static AgEnt e[AG_MAX];
  static CatItem new_ones[AG_CARDS];
  int i, j, n = 0, nNew = 0, q;
  int idxNew[AG_CARDS], whichNew[AG_CARDS];
  const int tall = oneRow() && coming_on();
  memset(v, 0, sizeof *v);
  snprintf(v->key2, sizeof v->key2, "%s", ROW_SCHEDULE_KEY);
  snprintf(v->title_text, sizeof v->title_text, "%s", tall ? "What is next for you" : "Schedule");
  snprintf(v->catKind, sizeof v->catKind, "series");
  v->kind = ROW_NORMAL;
  v->schedule = 1;
  v->tall = tall;
  // Switched off: nothing to build, and no catalog appends for a hidden row.
  if (row_hidden(ROW_SCHEDULE_KEY) || !row_on_local(ROW_SCHEDULE_KEY)) return 0;
  if (tall) return tallBuild(v);
  for (i = 0; i < schedule_n() && n < AG_MAX; i++) {
    const AgItem *it = schedule_list(i);
    AgEnt *x = &e[n];
    int d, min = -1;
    // THE SAME LIST AS THE SCHEDULE TAB (Roro, 1.5.79: the row showed one
    // show, the tab many). Every followed series goes in: dated ones on the
    // timeline in airing order, then the ones with no date announced, in the
    // tab's own order (status, then title) under one "No date" marker.
    if (!it || !it->imdb[0]) continue;
    x->inst = 0; x->day[0] = 0;
    d = AG_NO_DATA;
    if (it->dataNext[0]) {
      if (scheduleDayLocal(it->premiere, x->day, sizeof x->day, &min)) {
        int dd = schedule_days(x->day) - schedule_days(it->dataNext);
        if (dd < -1 || dd > 1) { x->day[0] = 0; min = -1; }
        else x->inst = it->premiere;
      }
      if (!x->day[0]) snprintf(x->day, sizeof x->day, "%s", it->dataNext);
      d = schedule_days(x->day);
    }
    if (d == AG_NO_DATA || d < 0) {
      // A date that already passed is not "next": like the tab, the
      // series falls into the no-date group.
      x->day[0] = 0; x->inst = 0;
      x->order = 1000000000LL + i;
    } else {
      // Within a day: timed episodes in time order, the untimed after them.
      x->order = (long long)d * 2000 + (min >= 0 ? min : 1500);
    }
    x->it = it;
    n++;
  }
  // Insertion sort by airing order, then title (a few dozen at most).
  for (i = 1; i < n; i++) {
    AgEnt k = e[i];
    for (j = i - 1; j >= 0 && (e[j].order > k.order ||
         (e[j].order == k.order && strcmp(e[j].it->title_text, k.it->title_text) > 0)); j--)
      e[j + 1] = e[j];
    e[j + 1] = k;
  }
  if (n > AG_CARDS) n = AG_CARDS;
  // A followed series the catalog does not have (it came from progress or a
  // reminder) enters it at the end, as "More like this" titles do, so the card
  // opens its title page like any other.
  for (i = 0; i < n; i++) {
    e[i].idx = cat_index_by_imdb(e[i].it->imdb);
    if (e[i].idx < 0 && nNew < AG_CARDS) {
      CatItem *c = &new_ones[nNew];
      memset(c, 0, sizeof *c);
      snprintf(c->imdb, sizeof c->imdb, "%s", e[i].it->imdb);
      snprintf(c->kind, sizeof c->kind, "%s", e[i].it->movie ? "movie" : "series");
      snprintf(c->title_text, sizeof c->title_text, "%s", e[i].it->title_text);
      snprintf(c->poster, sizeof c->poster, "%s", e[i].it->poster);
      snprintf(c->genre_name, sizeof c->genre_name, "%s", e[i].it->genre_name);
      snprintf(c->synopsis, sizeof c->synopsis, "%s", e[i].it->synopsis);
      whichNew[nNew++] = i;
    }
  }
  if (nNew) {
    q = cat_append_batch(new_ones, nNew, idxNew);
    for (j = 0; j < q; j++) e[whichNew[j]].idx = idxNew[j];
  }
  // What was watched, on the left of what is coming, as in Yours.
  q = 0;
  { static YoursPast past[YOURS_PAST_MAX];
    int nPast = yours_past(past, YOURS_PAST_MAX);
    for (i = 0; i < nPast && q < MAX_CARDS - 1 - AG_CARDS; i++, q++) {
      v->items[q] = past[i].idx;
      snprintf(v->agDay[q], sizeof v->agDay[q], "%s", past[i].day);
      v->agT[q] = (short)past[i].season;
      v->agE[q] = (short)past[i].epA;
      v->agE2[q] = (short)past[i].epB;
      v->agMovie[q] = (signed char)past[i].movie;
    }
    v->agPast = q; }
  for (i = 0; i < n && q < MAX_CARDS - 1; i++) {
    if (e[i].idx < 0) continue;
    v->items[q] = e[i].idx;
    snprintf(v->agDay[q], sizeof v->agDay[q], "%s", e[i].day);
    v->agInst[q] = e[i].inst;
    v->agT[q] = (short)e[i].it->season;
    v->agE[q] = (short)e[i].it->episode2;
    v->agSit[q] = (signed char)e[i].it->status;
    v->agMovie[q] = (signed char)e[i].it->movie;
    v->agLanc[q] = (signed char)e[i].it->lanc;
    if (!e[i].day[0]) v->agT[q] = v->agE[q] = 0;
    q++;
  }
  v->usesItems = 1;
  v->n = q;
  // More followed series than fit: the See all card goes to the Schedule tab.
  v->seeAll = q > 0 && schedule_n() > q - v->agPast && !coming_on();   // no such page in the new look
  return q;
}

// Puts the "Tonight" row on top of the `n` rows already arranged and returns how
// many there are now. It takes the place of "Resume now" (its first card is that
// title) and of Continue Watching when every card of that row is already in it.
static int tonightPlace(int n) {
  TonightPick v[TONIGHT_MAX];
  static Row t;
  int i, j, q = tonight_build(cwHome, nCwHome, resumeIndex, v, TONIGHT_MAX);
  if (q < 1) return n;
  memset(&t, 0, sizeof t);
  snprintf(t.title_text, sizeof t.title_text, "Tonight");
  snprintf(t.key2, sizeof t.key2, "tonight");
  t.kind = ROW_NORMAL;
  t.usesItems = 1;
  t.tonight = 1;
  t.scale = 1.0f;
  for (i = 0; i < q; i++) {
    t.items[i] = v[i].idx;
    t.tnWhy[i] = (signed char)v[i].why;
    snprintf(t.tnText[i], sizeof t.tnText[i], "%s", v[i].text);
  }
  t.n = q;
  for (i = 0, j = 0; i < n; i++) {
    int drop = !strcmp(rows[i].key2, "last_session");
    if (!strcmp(rows[i].key2, "continue_watching") && rows[i].listContinues == 1) {
      int c, k, all = 1;
      for (c = 0; c < nCwHome && all; c++) {
        const CatItem *a = cat_item(cwHome[c]);
        for (k = 0; k < q && a; k++) {
          const CatItem *b = cat_item(v[k].idx);
          if (b && tonight_same(a->imdb, b->imdb)) break;
        }
        if (k >= q) all = 0;
      }
      drop = all;
    }
    if (drop) continue;
    if (j != i) rows[j] = rows[i];
    j++;
  }
  n = j < MAX_ROW ? j : MAX_ROW - 1;
  memmove(rows + 1, rows, sizeof(Row) * (size_t)n);
  rows[0] = t;
  return n + 1;
}

// "REMOVE FROM CONTINUE WATCHING" TAKES "RESUME NOW" ALONG (Roro, 2026-12-25). The title the
// person has just left leads Tonight on its own account, so it stayed there after being taken
// out. Asked of the progress records, not told by the menu: that way marking it as watched
// counts too, and Undo, which gives the records back, brings it back.
static void resumeCheck(void) {
  static unsigned seen, seenDropped;
  static char seenId[sizeof resumeId];
  unsigned rev = prog_revision(), given = dropped_revision();
  int gone;
  if (rev == seen && given == seenDropped && !strcmp(seenId, resumeId)) return;
  seen = rev; seenDropped = given;
  snprintf(seenId, sizeof seenId, "%s", resumeId);
  gone = resumeId[0] && (prog_removed_ms(resumeId) > 0 || dropped_has(resumeId));
  if (gone != resumeGone) { resumeGone = gone; resumeRev++; }
}

static void syncRows(void) {
  int nCat = cat_n_rows(), r, dest = 0;
  int sign = signaturePrefs();
  static unsigned lastRevision;
  // SHORT GUARD BY COUNTERS, before the row hash. The FNV hash over all
  // keys/titles/ini/n of each CatRow is the safety guard (just below) and still
  // exists — this only avoids computing it when none of the relevant counters
  // changed since the last build. Each counter is an integer read under a cheap
  // mutex (row_revision, row_limit, col_revision) or directly (cat_revision);
  // cat_revision is bumped in cat_set_all, cat_swap_resume AND
  // cat_republish_rows, covering every path that swaps fils[].
  static unsigned ultCatRev, ultRowRev, ultColRev, ultRowLim, ultCwoRev;
  unsigned catRev = cat_revision(), rowRev = row_revision();
  int rowLim = row_limit();
  unsigned colRev = col_revision();
  // cwo_revision too: the upcoming set can change without the catalog changing
  // (the same published list, only a different split), and the hash below
  // already weighs it.
  unsigned cwoRev = cwo_revision();
  // The Schedule row is built from the Agenda list, which moves on its own.
  static unsigned ultAgRev, ultTnRev, ultPastRev;
  unsigned pastRev = scheduleRowOn() ? yours_past_signature() : 0;
  unsigned agRev = schedule_list_revision();
  // Tonight also changes when an episode is watched or a saved movie arrives.
  unsigned tnRev = settings_tonight() ? tonight_signature() : 0;
  resumeCheck();
  rowsRev = catRev;
  if (nCat == rowsApplied && sign == prefsApplied &&
      catRev == ultCatRev && rowRev == ultRowRev &&
      colRev == ultColRev && rowLim == ultRowLim && cwoRev == ultCwoRev &&
      agRev == ultAgRev && tnRev == ultTnRev && pastRev == ultPastRev &&
      resumeApplied == resumeRev &&
      ultCatRev) {   // ultCatRev=0: primeira chamada, cai no hash
    ultRowRev = rowRev; ultColRev = colRev; ultRowLim = (unsigned)rowLim;
    return;
  }
  ultCatRev = catRev; ultRowRev = rowRev; ultColRev = colRev; ultRowLim = (unsigned)rowLim;
  ultCwoRev = cwoRev;
  ultAgRev = agRev;
  ultTnRev = tnRev;
  ultPastRev = pastRev;
  unsigned revision = 2166136261u;
  revision = (revision ^ agRev) * 16777619u;
  revision = (revision ^ tnRev) * 16777619u;
  revision = (revision ^ pastRev) * 16777619u;
  // The LOCAL row choice goes into the same signature as the catalog: order,
  // on/off, shape, size and limit change the list as much as a new network row.
  // Without this, leaving Settings would leave Home unchanged until discovery's
  // next publish — the bug the preference signature just above exists to not
  // repeat. Two calls per frame,
  // not a scan: row_revision and row_limit read an integer under a mutex.
  revision = (revision ^ rowRev) * 16777619u;
  revision = (revision ^ (unsigned)rowLim) * 16777619u;
  // COLLECTIONS GO INTO THE SIGNATURE. Without this term Home only rebuilt when
  // a CATALOG row changed — and account collections arrive after the catalog has
  // settled (sync.c calls col_set_json and only then asks for the rebuild).
  // Result: the folders existed in memory and didn't reach the screen until
  // something else touched the catalog.
  //
  // That's what the #30 reporter worked around by turning a row off and on
  // in Settings: that bumps row_revision(), the signature changes, Home rebuilds
  // and the collection shows. Closing and reopening went back to the same place.
  revision = (revision ^ colRev) * 16777619u;
  // Who the build published as upcoming (issue #127): only matters in "Separate
  // upcoming", but it's an integer — cheaper to always ask than to branch.
  revision = (revision ^ cwo_revision()) * 16777619u;
  for (r = 0; r < nCat; r++) {
    const CatRow *cf = cat_row(r);
    if (!cf) break;
    for (const unsigned char *s = (const unsigned char *)cf->key2; *s; s++)
      revision = (revision ^ *s) * 16777619u;
    for (const unsigned char *s = (const unsigned char *)cf->title_text; *s; s++)
      revision = (revision ^ *s) * 16777619u;
    revision = (revision ^ (unsigned)cf->ini) * 16777619u;
    revision = (revision ^ (unsigned)cf->n) * 16777619u;
    // The row may keep the same key/window while the incremental feed inserts
    // or replaces items. The displayed identity also takes part in the revision
    // so focus is remapped by ID, not by the old column.
    for (int ci = 0; ci < cf->n; ci++) {
      const CatItem *it = cat_item(cf->ini + ci);
      if (it) for (const unsigned char *s = (const unsigned char *)it->imdb; *s; s++)
        revision = (revision ^ *s) * 16777619u;
    }
  }
  if (nCat < 1 || (nCat == rowsApplied && sign == prefsApplied
      && revision == lastRevision && resumeApplied == resumeRev)) return;
  // Keep state by key: inserting the hub must not transfer a row's horizontal
  // scroll to another.
  //
  // TAKEN BEFORE the loop below, which overwrites fileiras[]: after it there's
  // no way to know which row had focus. posCapture takes the focus key, the
  // column, the WHOLE `columnRemembered[]` and the scrollX — before, only the
  // focus key, the column and the scrollX went out, and the missing
  // columnRemembered was what made the column memory die on every republish.
  posCapture();
  Row old[MAX_ROW];
  int nOld = nRows;
  memcpy(old, rows, sizeof old);
  int hasHighlight = 0;
  int highlightIndex = -1;
  nNextHome = 0;
  nCwHome = 0;
  for (r = 0; r < nCat && dest < MAX_ROW - 1; r++) {
    const CatRow *cf = cat_row(r);
    if (!cf) break;
    // The friends row was removed from Home. An old snapshot may still contain
    // the key until the next catalog build.
    if (!strcmp(cf->key2, "social_activity")) continue;
    // FROM NOTHING, never field by field: this place held another row in the build before.
    // `tall` was forgotten in the list that was here (2.24.0), and every build made one
    // more row of the catalog a copy of "What is next for you".
    memset(&rows[dest], 0, sizeof rows[dest]);
    snprintf(rows[dest].title_text, sizeof rows[dest].title_text, "%s", cf->title_text);
    // "Continue watching" is the only landscape one: it's the profile's
    // `continueWatchingCardStyle: "card"`. Everything else is a 2:3 poster.
    // `continueWatchingCardStyle`: "card" and "wide" draw landscape, "poster"
    // uses the same 2:3 as the other rows. It's the preference, not the row
    // type, that decides the shape.
    rows[dest].kind = (!strcmp(cf->key2, "continue_watching")
                              && settings_cw_style() != 2)
                           ? ROW_CONTINUE : profileCatalog(cf->title_text);
    if (!strcmp(cf->key2, "continue_watching")) {
      if (settings_cw_style() == 2) rows[dest].kind = ROW_NORMAL;
    } else if (!hasHighlight && cf->n > 0 && cf->base[0] && cf->catId[0]) {
      rows[dest].kind = ROW_HIGHLIGHT;
      hasHighlight = 1;
      highlightIndex = dest;
    }
    // MAX_CARDS - 1: the last column is the "See all" card's. Without reserving
    // it, a full row would push the card out of the animation array.
    rows[dest].n   = cf->n > 12 ? 12 : cf->n;
    // ONE MORE COLUMN: the "See all" card at the end. Only on a row from an
    // addon CATALOG — "Continue watching" and the Trakt lists have no
    // continuation to ask for (their base is empty).
    // A catalog may validly answer empty. We keep the row title as visible
    // state, but don't invent a "See all" card with no item to represent the
    // query.
    rows[dest].seeAll = (cf->n > 0 && cf->base[0] && cf->catId[0]) ? 1 : 0;
    snprintf(rows[dest].base,  sizeof rows[dest].base,  "%s", cf->base);
    snprintf(rows[dest].catId, sizeof rows[dest].catId, "%s", cf->catId);
    snprintf(rows[dest].catKind, sizeof rows[dest].catKind, "%s", cf->kind);
    rows[dest].ini = cf->ini;
    if (!strcmp(cf->key2, "continue_watching")) {
      Row *cw = &rows[dest];
      int c, nm = 0;
      for (c = 0; c < cf->n && c < CAT_MAX; c++) {
        int idx = cf->ini + c;
        const CatItem *it = cat_item(idx);
        if (settings_cw_order() == CWO_SPLIT && it && cwo_e_future(it->imdb))
          nextHome[nNextHome++] = idx;
        else cwHome[nm++] = idx;
      }
      nCwHome=nm;
      cw->listContinues=1;cw->total=nm;cw->n=nm<CW_PAGE?nm:CW_PAGE;
      cw->seeAll=0;
    }
    snprintf(rows[dest].key2, sizeof rows[dest].key2,
             "%s", cf->key2);
    dest++;
  }
  // A THIRD OPTION IN THE SPOTLIGHT. The main source stays the first row chosen
  // by the account; when it has only two titles, the third position comes from
  // the next catalog already loaded. That way the card is real and comparable
  // to the others (its own art, logo and metadata), without fabricating a
  // placeholder or changing the original rows' order.
  if (highlightIndex >= 0 && highlightIndex < dest &&
      rows[highlightIndex].n < HIGHLIGHT_OPTIONS) {
    Row *d = &rows[highlightIndex];
    int baseN = d->n;
    int c, r;
    for (c = 0; c < baseN && c < MAX_CARDS; c++) d->items[c] = d->ini + c;
    d->usesItems = 1;
    for (r = highlightIndex + 1;
         r < dest && d->n < HIGHLIGHT_OPTIONS; r++) {
      Row *source2 = &rows[r];
      if (!source2->base[0] || !source2->catId[0]) continue;
      for (c = 0; c < source2->n && d->n < HIGHLIGHT_OPTIONS; c++) {
        int idx = source2->ini + c;
        int repeated2 = 0, k;
        if (idx < 0 || idx >= cat_n()) continue;
        for (k = 0; k < d->n; k++)
          if (d->items[k] == idx) { repeated2 = 1; break; }
        if (repeated2) continue;
        d->items[d->n++] = idx;
      }
    }
  }
  if (col_n()) {
    // COLLECTION GROUPS go at the end, in the order the account declared them.
    // Home's order is the order the person chose in the account (catordem) or
    // on the TV (row_merge); this list only ADDS what the account has and Home
    // doesn't show yet. No fixed table reorders on top.
    for(int i=0;i<col_n() && dest<MAX_ROW;i++) {
      const ColFolder *folder=col_folder(i);
      int groupWatched=0;
      if(!folder||!folder->group[0])continue;
      for(int j=0;j<dest;j++) {
        char key2[192];col_key_group(folder->group,key2,sizeof key2);
        if(!strcmp(rows[j].key2,key2)){groupWatched=1;break;}
      }
      if(groupWatched)continue;
      { Row v={0};
        v.n=col_group(folder->group,v.folders,MAX_CARDS);
        if(!v.n)continue;
        v.kind=ROW_CATALOGS;
        col_key_group(folder->group,v.key2,sizeof v.key2);
        snprintf(v.title_text,sizeof v.title_text,"%s",folder->group);
        rows[dest++]=v;
      }
    }
  }
  // SCHEDULE ROW: opt-in (it registers switched off, see row_optional). Built
  // only when it has something to show; empty, it is still registered so the
  // rows sheet keeps offering it.
  if (dest < MAX_ROW) {
    static Row ag;
    // ON but EMPTY still goes on the Home, title plus a one-line reason, and
    // focus skips it (no columns). Hiding it made "I switched it on and
    // nothing happened" (Roro, 1.5.76).
    if (scheduleBuildRow(&ag) > 0 ||
        (!ag.tall && !row_hidden(ROW_SCHEDULE_KEY) && row_on_local(ROW_SCHEDULE_KEY)))
      rows[dest++] = ag;
    else row_register(ROW_SCHEDULE_KEY, ag.title_text, "", "series", 0);
  }
  // SHAPE AND SIZE CHOSEN PER ROW (legacy local preferences). Applied HERE,
  // before the Top 10 normalization just below: whoever chooses "Top 10"
  // expects the ranked stack, and it comes out of that loop. After it, the same
  // choice would become a row of 212 px posters — the setting would seem to do
  // nothing.
  for(int i=0;i<dest;i++) {
    int t = row_kind(rows[i].key2);
    rows[i].scale = row_scale(rows[i].key2);
    if (t != ROW_KIND_AUTO) rows[i].kind = kindDaChoice(t);
  }
  for(int i=0;i<dest;i++) {
    Row *s=&rows[i];s->stackN=0;
    if(s->kind==ROW_TOP10 && s->base[0] && s->catId[0]) {
      s->stackN=s->n;s->n=1;s->seeAll=0;
    }
  }
  // A return from the player is context, not catalog: it goes above the rows
  // and disappears when there's no incomplete session. It doesn't duplicate
  // data or do network; it points to the item the player just updated in
  // memory.
  if (resumeId[0]) resumeIndex = resumeGone ? -1 : cat_index_by_imdb(resumeId);
  if (resumeIndex >= 0 && dest < MAX_ROW) {
    memmove(rows + 1, rows, sizeof(Row) * (size_t)dest);
    memset(&rows[0], 0, sizeof rows[0]);
    snprintf(rows[0].title_text, sizeof rows[0].title_text, "Resume now");
    snprintf(rows[0].key2, sizeof rows[0].key2, "last_session");
    rows[0].kind = ROW_RET;
    rows[0].ini = resumeIndex; rows[0].n = 1;
    dest++;
  }
  // --- LOCAL CHOICE: registry, order, hiding and LIMIT
  // ------------------------
  //
  // WHY HERE AND NOT IN DISCOVERY. Discovery already cuts what it will REQUEST
  // from the network (fewer rows = fewer GETs, and that's where the limit
  // really saves work), but it doesn't know the final list: the friends feed,
  // the collection groups and "Resume now" are born here. The limit the person
  // sees must apply to what the screen draws, so the final cut is at this point
  // — and it's a cut on the LIST, not on drawing: an invisible row drawn would
  // still cost frame time.
  //
  // Cutting the list is safe for focus and scroll because both are found again
  // by KEY further down, never by index.
  {
    // static, not stack: it's ~35 KB and this function already carries two
    // arrays that size (antigas, orig). Runs only on the drawing thread.
    static Row arrangement[MAX_ROW];
    const char *ch[MAX_ROW], *ti[MAX_ROW];
    int ord[MAX_ROW], q, k, w = 0, lim = row_limit();
    for (q = 0; q < dest; q++) {
      // ALSO REGISTERS WHAT WILL LEAVE below. It's the registry that lets the
      // Settings screen TURN BACK ON a disabled row: disabled, it no longer
      // exists here or in cat_row(), and without the list of known ones
      // disabling would be irreversible from the TV.
      // Empty addon: discovery knows its name, and registers the same key with
      // it (the first to know fills it). From here come the catalog TYPE and
      // the COUNT, which only exist after the row is built.
      if (strcmp(rows[q].key2, "last_session")) {
        // A COLLECTION GROUP carries the dominant addon's name, so the rows
        // screen groups it with that addon's catalogs ("keep rows and
        // collections grouped by addon"). Mixed or with no addon it stays ""
        // and the screen labels it "Collection".
        const char *addonName = "";
        if (!strncmp(rows[q].key2, "collection_", 11)) {
          char id[96];
          if (col_group_addon(rows[q].title_text, id, sizeof id))
            addonName = addons_name_by_id(id);
        }
        row_register(rows[q].key2, rows[q].title_text,
                      addonName, rows[q].catKind, rows[q].n);
        if (!strcmp(rows[q].key2, "continue_watching") && settings_cw_was_off())
          row_hide(rows[q].key2);
      }
      ch[q] = rows[q].key2;
      ti[q] = rows[q].title_text;
    }
    row_write_log();
    // The Settings list mirrors THIS order while nobody has reordered. Without
    // this the first move in Settings reshuffled the whole Home instead of
    // moving one row — see row_mirror_order. The title goes along so a key
    // rescued from a full table doesn't show itself.
    row_mirror_order(ch, ti, dest);
    // "Resume now" is player context, not a catalog row: it stays pinned to the
    // top, outside the order and outside on/off. It appears because of an
    // interrupted session and disappears by itself; letting the person move or
    // disable a row they don't control would be a phantom setting.
    if (dest > 0 && !strcmp(rows[0].key2, "last_session"))
      arrangement[w++] = rows[0];
    q = row_merge(ch, dest, ord, MAX_ROW);
    for (k = 0; k < q && w < MAX_ROW; k++) {
      Row *f = &rows[ord[k]];
      int j, repeated = 0;
      if (!strcmp(f->key2, "last_session")) continue;
      if (row_hidden(f->key2)) continue;
      // ONE ROW PER KEY (issue #127, "Upcoming episodes" duplicated on the
      // owner's C9). The key is the row's identity everywhere else — focus,
      // scroll, registry, order —, and two with the same key would draw the
      // same content twice. No measured path produces this, but Home must be
      // idempotent over what arrives; and the log says where it came from if it
      // happens again.
      for (j = 0; j < w && !repeated; j++) repeated = !strcmp(arrangement[j].key2, f->key2);
      if (repeated) {
        printf("[home] repeated row discarded: %s\n", f->key2);
        continue;
      }
      arrangement[w++] = *f;
    }
    // HOW MANY ROWS THIS CUT SWALLOWED. The end-of-Home notice only counted
    // `desc_catalogs_outside()` — catalogs DISCOVERY didn't get to request.
    // This cut is another: it happens later, on the already built list, and also
    // catches COLLECTION rows, which don't go through discovery.
    //
    // It's rawldon's report (#30): turning Trakt on made collections vanish from
    // Home. They didn't vanish — they were pushed past the limit by the rows
    // Trakt brought, and since they aren't catalogs, the notice that exists
    // since #11 said nothing. Silence, exactly the bug that notice was created
    // to prevent.
    //
    // A row the person TURNED OFF doesn't count: it already left in the loop
    // above, and announcing as "one more fits" what they sent away would be
    // noise. THE LIMIT COUNTS WHAT COSTS A REQUEST, AND ONLY THAT.
    //
    // The definition is written in discovery.c, where the same number is
    // applied:
    // "cuts what will be REQUESTED from the network, not the drawing: seven rows
    // must cost seven GETs, otherwise the setting saves pixels and not work".
    //
    // Here it was being applied a SECOND time, over the already built list, and
    // that list includes things that ask nothing of the network: COLLECTION rows
    // (folders already in memory) and the fixed ones — "Continue watching",
    // "Friends watching", "Resume now". They used slots of a budget that exists
    // to save NETWORK, and what was left of the ceiling was cut from the end —
    // which is where collections go (see the col_n() block above). With Trakt
    // on, its rows pushed the cut up and collections were the first to fall.
    // That's the half of #30 the signature fix didn't solve.
    //
    // Now only those with `base` and `catId` count, exactly the pair that
    // defines an addon catalog — the same condition that decides the "See all"
    // card further up. MAX_ROW stays the structure's hard ceiling. COMPACTS,
    // DOESN'T TRUNCATE. Truncating at the first excess catalog would throw away
    // everything AFTER it — and collection rows come exactly at the end of the
    // list. The cut must skip the catalog past the budget and carry on, letting
    // through whoever doesn't ask the network.
    { int q2, net = 0, kept = 0;
      for (q2 = 0; q2 < w; q2++) {
        int asksNet = arrangement[q2].base[0] && arrangement[q2].catId[0];
        if (asksNet && ++net > lim) continue;
        if (kept != q2) arrangement[kept] = arrangement[q2];
        kept++;
      }
      cutByLimit = w - kept;
      w = kept; }
    memcpy(rows, arrangement, sizeof(Row) * (size_t)w);
    dest = w;
  }
  // "UPCOMING EPISODES" RIGHT BELOW RESUME (issue #127) — where the web puts
  // `upcoming_section`. Same shape, size and type as resume (the copy takes what
  // row_kind/row_scale decided for it). Resume hidden by the person takes this
  // one along; resume left with ONLY upcoming ones gives its place to this one,
  // instead of a leftover header with no card.
  if (nNextHome) {
    int c = -1, q, already = 0;
    for (q = 0; q < dest; q++) {
      if (c < 0 && !strcmp(rows[q].key2, "continue_watching")) c = q;
      if (!strcmp(rows[q].key2, "upcoming_section")) already = 1;
    }
    if (c >= 0 && !already) {
      Row u = rows[c];
      u.listContinues=2;u.total=nNextHome;
      u.n=nNextHome<CW_PAGE?nNextHome:CW_PAGE;
      u.seeAll = 0;
      snprintf(u.title_text, sizeof u.title_text, "%s", "Pr\xc3\xb3ximos epis\xc3\xb3""dios");
      snprintf(u.key2, sizeof u.key2, "upcoming_section");
      if (rows[c].n < 1) rows[c] = u;
      else if (dest < MAX_ROW) {
        memmove(rows + c + 2, rows + c + 1, sizeof(Row) * (size_t)(dest - c - 1));
        rows[c + 1] = u;
        dest++;
      }
    }
  }
  if (settings_tonight()) dest = tonightPlace(dest);
  nRows = dest;
  resumeApplied = resumeRev;
  lastRevision = revision;
  rowsApplied = nCat;
  prefsApplied = sign;
  const float focusWas = !focusHero && focus.row >= 0 && focus.row < MAX_ROW
                       ? animFocus[focus.row][cardSlot(focus.row, focus.column)] : 0.0f;
  memset(animFocus, 0, sizeof animFocus);
  memset(revArt, 0, sizeof revArt);
  memset(cardColumn, -1, sizeof cardColumn);
  memset(velX, 0, sizeof velX);
  memset(scrollX, 0, sizeof scrollX);
  for (r = 0; r < nRows; r++)
    for (int a = 0; a < nOld; a++)
      if (!strcmp(rows[r].key2, old[a].key2)) {
        // Keeps the pages already opened, but never fewer than the first page: a
        // short list that gained a card would hide it (e.g. undoing a removal).
        if(rows[r].listContinues && old[a].listContinues && old[a].n>rows[r].n)
          rows[r].n=old[a].n<rows[r].total?old[a].n:rows[r].total;
        if(rows[r].kind==ROW_TOP10 && old[a].kind==ROW_TOP10 &&
           !old[a].stackN && old[a].seeAll && rows[r].stackN) {
          rows[r].n=rows[r].stackN<10?rows[r].stackN:10;
          rows[r].stackN=0;rows[r].seeAll=1;
        }
        break;
      }
  expRow = expColumn = -1; expOpens = 0.0f;
  expClosesRow = expClosesCol = -1; expCloses = 0.0f;
  homeUpdateRefsArt();
  if (nRows < 1) return;
  {
    int cols[MAX_ROW], k;
    // KEEP THE FOCUS. focus_start does a memset and zeroes row and column, and
    // discovery now publishes the catalog ON EVERY ROW arriving from the
    // network — ~16 publishes in the first seconds. With the reset, the owner's
    // focus would jump to the first card some sixteen times while they try to
    // navigate. Before this didn't show because publishing was single.
    //
    // The row is found again by the catalog KEY, not by index: a new row may
    // come in the middle (the order comes from art/fileiras.txt), and the old
    // index would point at something else.
    for (k = 0; k < nRows; k++)
      cols[k] = rows[k].n + (rows[k].seeAll ? 1 : 0);
    focus_start(&focus, nRows, cols);
    for (k = 0; k < nRows; k++)
      if (rows[k].schedule) {
        focus.columnRemembered[k] = rowStart(k);
        scrollX[k] = targetScrollRow(k, rowStart(k), 0.0f, 0.0f);
      }
    focus.column = focus.columnRemembered[0];
    posApplyTable(posLive, nPosLive, posLiveFocus, posLiveCol);
    if (noSpotlight() && !keyPressed) {
      for (k = 0; k < nRows - 1 && cols[k] < 1; k++) { }
      focus.row = k; focus.column = focus.columnRemembered[k] = rowStart(k);
    }
    // The highlight is still on its card, and the big picture on its title: the
    // index of both may now be another title's.
    if (!focusHero && focus.row >= 0 && focus.row < nRows) {
      int item = rowItemIndex(&rows[focus.row], focus.column);
      *cardFocus(focus.row, focus.column) = focusWas;
      if (oneRow() && item >= 0 && rows[focus.row].kind != ROW_CATALOGS &&
          rows[focus.row].kind != ROW_SOCIAL && cat_item_exact(item)) {
        heroCurrent = heroPrev = heroPending = item;
        heroWanted = -1;
      }
    }
  }
  // ALSO says the limit and how many came from the catalog. With one number, a
  // 5-row Home couldn't tell "the limit is 5" from "only 5 catalogs answered" —
  // the two questions the owner asks when Home comes up short.
  { int tall = 0;
    for (r = 0; r < nRows; r++) tall += rows[r].tall;
    printf("[home] %d rows on screen (limit %d, %d row(s) in the catalog, %d tall), the first: %s\n",
           nRows, row_limit(), nCat, tall, rows[0].key2); }
}

int home_has_rows(void) { return nRows > 0; }

// THE TALL ROW COMES FROM BELOW AND GOES OUT OVER THE TOP, or the other way with Up, like
// every row, and covers the rest of Home while it passes. No photograph of the page: a
// trailer may be playing in it.
static float tallY = 1.0f, tallV;            // screens below its place
static int   tallAt(void) { int r; for (r = 0; r < nRows; r++) if (tallRow(r)) return r; return -1; }
static int   tallSeen(void) { return tallY > -0.999f && tallY < 0.999f; }
static int   tallAlone(void) { return tallFocus() && tallY > -0.0005f && tallY < 0.0005f; }
static int   tallCol(int r) { return focus.row == r && !focusHero ? focus.column : focus.columnRemembered[r]; }
static void tallStep(float dt, Uint32 now) {
  static int was, had;
  int r = tallAt(), on = tallFocus() && !homeHolding(now);
  float to = on ? 0.0f : r >= 0 && !focusHero && focus.row > r ? -1.0f : 1.0f;
  if (r < 0) { tallY = 1.0f; tallV = 0.0f; was = had = 0; coming_update(dt, now, 0, 0); return; }
  // The first drawing of it, and one that changed while another page covers it: in its place.
  if (!had || detail_progress() >= 0.996f || settings_animations_reduced()) { tallY = to; tallV = 0.0f; }
  tallY = anim_spring2(&tallV, tallY, to, dt, NV_SPRING2_SCROLL);
  if (fabsf(tallY - to) < 0.0005f && fabsf(tallV) < 0.01f) { tallY = to; tallV = 0.0f; }
  // The picture under it is already the one of the card that gets the focus.
  if (was && !on && !focusHero && focus.row >= 0 && focus.row < nRows && rows[focus.row].kind != ROW_CATALOGS) {
    int item = rowItemIndex(&rows[focus.row], focus.column);
    if (item >= 0 && cat_item_exact(item)) { heroCurrent = heroPrev = heroPending = item; heroWanted = -1; }
  }
  was = on; had = 1;
  coming_update(dt, now, tallCol(r), on || tallSeen());
}

void home_update(float dt, Uint32 now) {
  static int layoutBefore = -1, bareBefore = 0;
  scheduleAskHistory(detail_is_open() || player_is_open(), now);
  syncRows();
  tallStep(dt, now);
  { float target = (!focusHero && settings_focus_darkens()) ? 1.0f : 0.0f;
    if (settings_animations_reduced()) darkenFocus = target;
    else { float k = dt * 8.0f; if (k > 1.0f) k = 1.0f;
           darkenFocus += (target - darkenFocus) * k; } }
  { int p = heroPosOf(heroIntent());
    for (int i = 0; i < 16; i++) {
      float target = i == p ? 1.0f : 0.0f;
      if (settings_animations_reduced()) { pointA[i] = target; pointV[i] = 0; }
      else pointA[i] = anim_spring2(&pointV[i], pointA[i], target, dt, NV_SPRING2_SCROLL);
    } }
  // One row at a time has no spotlight page, and neither has Home with the
  // spotlight off: as soon as there is a row, focus is on it. Changing either
  // setting mid-session goes back to the top.
  if (oneRow() + 2 * noSpotlight() != layoutBefore) {
    layoutBefore = oneRow() + 2 * noSpotlight();
    bareBefore = noSpotlight();
    focusHero = !(bareBefore && nRows > 0);
    if (nRows > 0) { focus.row = 0; focus.column = focus.columnRemembered[0] = rowStart(0); }
    velY = 0.0f; scrollY = 0.0f;
  }
  if (bareBefore) focusHero = nRows < 1 || focus.nColumns[focus.row] < 1;
  if(!focusHero)homeFreeUntil(focus.row,focus.column+1);
  updateFormatCollections();
  // First beat of the live Home: anchors the carousel idle to "now", not the
  // BSS zero (see the note at heroUltKey).
  if (!heroUltKey) heroUltKey = now;

  // Home keeps updating catalog and progress while a detail/player screen is in
  // front, but the hero must not change hidden. If the swap came due in that
  // interval, the return would show an art never seen and the logo selection
  // could diverge from the detail page just left. The clock is re-armed on
  // return, keeping the visible choice.
  const int heroHidden = detail_is_open() || player_is_open();
  static int heroHiddenBefore;
  if (heroHidden) {
    if (!heroHiddenBefore) {
      // A wish armed before the opening must not be carried out by the drawing
      // still showing underneath during the transition.
      heroWanted = -1;
      heroPendingEm = now;
    }
    heroUltKey = now;
    heroHiddenBefore = 1;
  } else if (heroHiddenBefore) {
    heroUltKey = now;
    heroPendingEm = now;
    heroSwapEm = now + NV_HERO_INTERVAL_MS;
    heroWanted = -1;
    heroHiddenBefore = 0;
  }

  const int motionReduced = settings_animations_reduced();
  if (okPressing && focus_can_pressure_long())
    // The SAME NV_HOLD_MS as the circular indicator IS the trigger; both must
    // advance at the same time. The old 110 ms feedback opened too early.
    okHold = anim_clamp((now - okSince) / (float)NV_HOLD_MS, 0.0f, 1.0f);
  else if (!okPressing)
    okHold = 0.0f;
  if (okPressing && okHold >= 1.0f && !okLongFired) {
    okLongFired = 1;
    okConsumeRelease = 1;
    okPressing = 0;
    okSince = 0;
    // The context menu still owns the actions and UI. Home only fires once at
    // the threshold and consumes the following KEYUP.
    if (!focusHero && cardResumed(focus.row, focus.column)) ctx_mark_resumed();
    if (!focusHero) cardOpens();
    ctx_open(focusHero ? heroCurrent : rowItemIndex(&rows[focus.row], focus.column));
  }

  // The catalog can shrink between two answers. Normalizing the carousel
  // indexes stops a stale state from falling into cat_item()'s wrap.
  { int total = nCollectionHero();
    if (heroCurrent < 0 || heroCurrent >= total) heroCurrent = 0;
    // START INSIDE THE SET — AND ONLY WHEN THE SPOTLIGHT IS IN CHARGE.
    //
    // `focusHero` is the missing condition, and its absence was a
    // whole-screen bug: on the rows the hero follows the focused CARD, and the
    // card is almost never among the set's ten. Without this guard, the frame
    // after each move saw `heroCurrent` "out of the list" and sent it back to
    // the first item — the art went back to the same title on every step, the
    // "stuck on Tenet and flashing even while moving" the owner reported.
    //
    // With the spotlight in focus the rule still applies and is still needed:
    // there the "3 / 10" counter must match the art, and a `heroCurrent`
    // outside the set has no position to show.
    if (!heroHidden && focusHero && heroNList() > 0 && heroPosOf(heroCurrent) < 0) {
      int first = heroIdxEm(0);
      if (first >= 0) heroCurrent = heroPrev = heroPending = first;
    }
    if (heroPrev < 0 || heroPrev >= total) heroPrev = heroCurrent;
    if (heroPending < 0 || heroPending >= total) heroPending = heroCurrent;
  }

  // THE HERO FOLLOWS FOCUS. The owner's request, and it's a DELIBERATE
  // DIVERGENCE from the
  // web app: I measured twice with focus really moving (the card changed from
  // "54 minutes left" to "1h 12m left") and the `.home-hero-backdrop` art
  // stayed the same — on the web it doesn't follow the selection. Recorded so
  // nobody "fixes" this back thinking it's
  // a deviation: it's a chosen improvement, not an error.
  //
  // While a card has focus, the automatic carousel doesn't run: two sources
  // touching the same art would swap over the user's choice.
  if (!heroHidden) {
  {
    int target = -1;
    // WITH THE SPOTLIGHT IN FOCUS, the art is chosen by it — by arrow or
    // carousel — and not by the card left behind on the rows.
    if (!focusHero && focus.row >= 0 && focus.row < nRows) {
      int i = rowItemIndex(&rows[focus.row], focus.column);
      if (tallFocus()) i = heroCurrent;      // covered by its pictures: it stays as it was
      else if (rows[focus.row].kind == ROW_CATALOGS)
        i = -1;
      // The "See all" card has no art of its own: it keeps the last title's. The
      // carousel used to take over there and swap in titles from outside the row.
      else if (focus.column >= rows[focus.row].n)
        i = rows[focus.row].n > 0 ? rowItemIndex(&rows[focus.row], rows[focus.row].n - 1) : -1;
      if (i >= 0 && i < cat_n()) target = i;
    }
    heroFocused = target;
    // ONLY SWAPS WITH FOCUS AT REST. `heroPending` is the candidate; while the
    // owner walks the row it changes on every step and the clock restarts, so
    // no swap gets to happen. When focus stops for NV_HERO_REST_MS, the
    // candidate becomes the hero.
    //
    // This isn't just aesthetics: each swap asks for a 1920 texture (~8 MB),
    // and crossing a row asked for a dozen of them in two seconds — the cache
    // overflowed and evicted the visible posters. See the note in layout.h.
    if (target >= 0 && target != heroPending) {
      // A SINGLE PRESS SKIPS THE REST (Roro, 1.5.97: up to half a second
      // before the spotlight followed the card). The rest exists for the focus
      // that crosses a row; a step that comes long after the previous one is
      // someone stopping on this card, so its art starts decoding now.
      static Uint32 heroStepEm;
      int isolated = now - heroStepEm >= NV_HERO_STEP_ISOLATED_MS;
      heroStepEm = now;
      heroPending = target;
      heroPendingEm = isolated ? now - NV_HERO_REST_MS : now;
      // A switch announced but not on screen yet belongs to a card the focus
      // already left: drop it, so walking on keeps the art that is there
      // instead of flashing the card the walk started from.
      if (heroWanted >= 0 && heroWanted != heroCurrent) heroWanted = -1;
      // WARMS THE FILE NOW, on the focus step and not the swap. The 1920
      // request only happened when the candidate became the wanted hero — after
      // the rest — and downloading+decoding a full-screen art doesn't fit in
      // NV_HERO_WAIT_MS: the #39 log measured art arriving between ~700 ms and
      // ~8.6 s AFTER the deadline. tex_file downloads to the disk cache via a
      // 128 px request — pennies of texture, not the hero's ~8 MB — and someone
      // crossing the row quickly has the decode discarded by requestStale
      // before it becomes a texture. When the swap finally happens, ensureLocal
      // finds the file on disk and only the decode is left.
      // (One row at a time asks for the picture itself: drawHeroArt.)
      { const char *hot = oneRow() ? NULL : art_by_identity(target, 2);
        if (hot) tex_file(hot); }
      // Came back to the art already on air: cancels the swap that hasn't
      // happened yet, otherwise it would fire later with nobody asking.
      if (heroPending == heroCurrent) heroWanted = -1;
    }
    if (target >= 0 && heroPending != heroCurrent &&
        now - heroPendingEm >= NV_HERO_REST_MS) {
      // Only ANNOUNCES the wish. Drawing performs the swap, when the new art's
      // texture is ready — see heroWanted.
      if (heroWanted != heroPending) heroWantedEm = now;
      heroWanted = heroPending;
    } else if (target < 0 && menu_is_open()) {
      // IN THE TOP BAR the person is choosing where to go: the picture behind it
      // stays still, and the wait starts over when they come back.
      heroSwapEm = now + NV_HERO_INTERVAL_MS;
    } else if (target < 0 && now >= heroSwapEm && settings_hero_rotation() &&
               (!focusHero || now - heroUltKey >= HOME_HERO_IDLE_MS) &&
               // With the trailer playing, preparing or still within the finite
               // source window, the carousel waits. If the setting is turned
               // off or the deadline passes, heroTrailerHolding frees rotation
               // on the same frame and home_trailer_step closes the old
               // element.
               !heroTrailerHolding(now)) {
      // With no card in focus, schedules the next item and lets drawing carry
      // out the swap only when the texture or placeholder is already ready. THE
      // SAME LIST THE ARROW WALKS. The carousel walked the whole catalog; with
      // the counter on screen that would become a "3 / 281" nobody crosses and
      // that contradicts what the arrow does.
      int total = heroNList();
      int pos = heroPosOf(heroCurrent);
      int next = total > 0 ? heroIdxEm(((pos < 0 ? 0 : pos) + 1) % total) : 0;
      if (next < 0) next = 0;
      heroPending = next;
      heroPendingEm = now - NV_HERO_REST_MS;
      // The carousel also gets the warm file: the next item is already known
      // here, long before the wait deadline starts counting.
      { const char *hot = art_by_identity(next, 2);
        if (hot) tex_file(hot); }
      if (heroWanted != next) heroWantedEm = now;
      heroWanted = next;
      heroSwapEm = now + NV_HERO_INTERVAL_MS;
    }
  }
  }
  // Expansion clock. Resets on every move; only counts with focus still.
  if (settings_expand_poster()) {
    if (focus.row != expRow || focus.column != expColumn) {
      // The open card closes on the spring below, not in one frame.
      if (expOpens > 0.01f && !motionReduced) {
        expClosesRow = expRow; expClosesCol = expColumn; expCloses = expOpens;
      }
      expRow = focus.row; expColumn = focus.column;
      expSince = now;
      expOpens = 0.0f;
    }
    { float lag = settings_expand_poster_delay();
      int ready = expSince && (now - expSince) >= (Uint32)(lag * 1000.0f);
      expWaited = ready;
      // A LANDSCAPE row (and the continue watching one) already shows the wide
      // art:
      // there's nothing to expand into.
      if (ready && canExpand(focus.row))
        expOpens = motionReduced ? 1.0f
                   : anim_spring(expOpens, 1.0f, dt, NV_SPRING_SCREEN); }
  } else {
    expOpens = 0.0f; expRow = expColumn = -1; expWaited = 0;
  }
  if (expClosesRow >= 0) {
    expCloses = motionReduced ? 0.0f : anim_spring(expCloses, 0.0f, dt, NV_SPRING_SCREEN);
    if (expCloses < 0.002f) { expCloses = 0.0f; expClosesRow = expClosesCol = -1; }
  }

  if (heroLeaves > 0.0f) {
    heroLeaves -= dt * (1000.0f / NV_HERO_FADE_MS);
    if (heroLeaves < 0.0f) heroLeaves = 0.0f;
    heroEnters = motionReduced ? 1.0f : 1.0f - heroLeaves;
  } else {
    heroEnters = 1.0f;
  }

  // The automatic focus walk was only to see the prototype move with nobody at
  // the remote. With the app navigable it gets in the way: it steals focus in
  // the middle of any test.

  for (int r = 0; r < nRows; r++) {
    int nAnim = rows[r].n + (rows[r].seeAll ? 1 : 0);
    int first;
    cardWindow(r,nAnim,&first,&nAnim);
    for (int c = first; c < nAnim; c++) {
      // ONE FOCUS AT A TIME. With the spotlight in focus, the card left behind
      // kept its ring lit: the screen showed two selected places and the D-pad
      // obeyed only one. `foco` isn't cleared — it keeps where the person was,
      // and that's where down returns.
      float target = (!focusHero && focus_index(&focus, r, c)) ? 1.0f : 0.0f;
      (*cardFocus(r,c)) = motionReduced
                     ? target
                     : anim_spring((*cardFocus(r,c)), target, dt,
                                 target > (*cardFocus(r,c)) ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
    }
    if (r == focus.row) {
      // Scrolls only as much as needed for the focused item to fit in the
      // usable area. Shifting proportionally to the column, as it was, threw
      // the first card off screen as soon as focus went to the second — content
      // disappears on the left without the user having walked there.
      // The slack covers EVERYTHING the focused card has outside its resting
      // box — scale, 16:9 opening and ring. See leftoverRightFocus (#103).
      // `expOpens` only applies to the open column: the target follows the
      // opening while it happens, and the row slides along instead of letting
      // the card grow off screen.
      float opens = (r == expRow && focus.column == expColumn) ? expOpens : 0.0f;
      float target = targetScrollRow(r, focus.column, scrollX[r], opens);
      scrollX[r] = anim_spring2_reduced(&velX[r], scrollX[r], target, dt,
                                       NV_SPRING2_SCROLL, motionReduced);
    }
  }

  // THE FOCUSED ROW ALWAYS STAYS AT THE SAME Y, and the ones above DISAPPEAR.
  //
  // Seen in the owner's two reference captures: with focus on "Continue
  // watching" that title appears at the same height where, going down a row,
  // "For You - Movie" appears. The previous row doesn't rise — it stops being
  // drawn. Their words: "when going down a line things disappear and don't go
  // up".
  //
  // What was here was a CAMERA: it kept the focused row within a viewport and
  // scrolled the minimum needed. That slides everything up, and it's what made
  // the hero text pass over the row title.
  //
  // The offset is the sum of the rows BEFORE the focused one, so the focused
  // one's top lands exactly at NV_SHELF_TOP. It still has a spring: a hard jump
  // between rows of different heights reads as a cut, not navigation.
  float targetY = 0.0f;
  if (focusHero) {
    // NEGATIVE SCROLL: rows are drawn at NV_SHELF_TOP - scrollY, so pushing
    // them down is the usual movement with the sign flipped — the existing
    // spring does both ways, and there's no second clock to get out of sync
    // with the first.
    targetY = bareBefore ? 0.0f : -NV_HOME_HERO_PUSHES;
  } else {
    int r = focus.row;
    for (int i = 0; i < r && i < nRows; i++)
      targetY += pitchRow(i);
  }
  scrollY = anim_spring2_reduced(&velY, scrollY, targetY, dt,
                                NV_SPRING2_SCROLL, motionReduced);

  // The big picture goes with the cards: same springs, same dt (art_stack.h).
  art_stack_place(&heroArt, !focusHero, focusHero ? -1 : focus.row, focus.column, dt);
  { static Uint32 apart;
    if (!oneRow() || heroFocused < 0 || heroFocused == heroCurrent) apart = 0;
    else if (!apart) apart = now ? now : 1u;
    heroCopyA = anim_ramp(heroCopyA, apart && now - apart > 60u ? 0.0f : 1.0f, dt, 160.0f); }

  // Keeps a live snapshot for the next incremental publish. The synchronizer
  // still uses posCapture as a fallback in tests/paths that don't go through
  // this loop, but on a normal startup this snapshot is taken before a worker
  // swaps the catalog block.
  posCapture();

}

// ---------- Legacy modern-layout hero ---------------------------------------
//
// The media takes the right of the top 650px; the text sits in the left block
// and the rows scroll in an independent viewport below. The hero doesn't
// capture
// focus: spatial navigation starts at the first card, as in the legacy DOM.
// Rect of the hero ART on the last frame. The detail page reads this to start
// its backdrop EXACTLY where the art already was, instead of appearing
// out of nowhere: the background is the title's own, so it must neither flash
// nor grow.
static GfxRect heroArtRect = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
void home_hero_rect(float *x, float *y, float *w, float *h) {
  *x = heroArtRect.x; *y = heroArtRect.y;
  *w = heroArtRect.w; *h = heroArtRect.h;
}

// THE TEXT OF THE ONE-ROW LAYOUT. Anchored at the top (the logo stands on
// NV_ONE_LOGO_BASE and the lines go down from there), so that what changes from
// card to card is the content and not the place: logo, why the title is here (in
// the accent color), the facts line and the synopsis.
//
// IT CHANGES WITH A CROSSFADE, PART BY PART. The old text used to vanish on the
// frame of the change and the new one came in line by line, as the rasterizer
// got to it. Now what was on the screen stays until the new text is whole, and
// then one fades into the other. A part that says the same in both (the logo of
// a show from one of its episodes to the next) does not move at all.
enum { CP_LOGO, CP_WHY, CP_FACTS, CP_SIN, CP_N };
#define NV_COPY_MS   200.0f
#define NV_COPY_WAIT 12         // frames the old text waits for the new one
typedef struct {
  char logo[512], name[256], why[260], prov[64], meta[288], badge[48], et[24], sin[900];
  int  ratingShow, ratingEp;
  float y[CP_N];
  unsigned long says[CP_N];     // content and place: equal = nothing to change
  float a, logoA;
  int  waited;
} HeroCopy;
static HeroCopy copyL[3];       // 0 = the newest
static int nCopyL;

static unsigned long copyHash(unsigned long h, const char *s) {
  for (; *s; s++) { h ^= (unsigned char)*s; h *= 1099511628211UL; }
  return (h ^ 0xff) * 1099511628211UL;
}

static void copyPart(HeroCopy *c, int part, float a, float dy) {
  const float x = settings_content_x();
  float y = c->y[part] + dy;
  if (part == CP_LOGO) {
    GLuint t = c->logo[0] ? tex_get_larg_any(c->logo, NV_ONE_LOGO_W) : 0;
    if (t) {
      float ap = tex_aspect(c->logo), h, w;
      if (ap <= 0.0f) ap = 4.0f;
      h = NV_ONE_LOGO_H; w = h * ap;
      if (w > NV_ONE_LOGO_W) { w = NV_ONE_LOGO_W; h = w / ap; }
      gfx_tex_aspect_current = 0.0f;
      gfx_rect((GfxRect){ x, y - h, w, h }, t, tex_brand_dark(c->logo) ? GFX_BRAND : GFX_TEXT,
               0, 0, 0, 0.0f, 1, 1, 1, a * anim_smooth(c->logoA));
    } else if (!c->logo[0] || tex_failed(c->logo)) {
      txt_name(c->name[0] ? c->name : " ", x, y, 1000.0f, a);
    }
  } else if (part == CP_WHY && c->why[0]) {
    // One white raster, colored when drawn: the accent glides from one title's
    // color to the next, and a raster per shade emptied the line meanwhile.
    int ir, ig, ib;
    TxtLine l = txt_line_cut(TXT_COND_CALLOUT, c->why, 255, 255, 255, 255, NV_ONE_SIN_W);
    settings_accent_text(&ir, &ig, &ib);
    if (l.tex)
      gfx_rect((GfxRect){ (float)(int)(x + 0.5f), (float)(int)(y + 0.5f), (float)l.w, (float)l.h },
               l.tex, GFX_BRAND, 0, 0, 0, 0.0f, ir / 255.0f, ig / 255.0f, ib / 255.0f, a);
  } else if (part == CP_FACTS) {
    float wb = 0.0f, cx = x, lim, h = 28.0f, by;
    if (c->badge[0]) wb += badge_width(c->badge) + 14.0f;
    if (c->ratingShow > 0) wb += badge_imdb_width(c->ratingShow) + 14.0f;
    if (c->ratingEp > 0) wb += badge_imdb_ep_width(c->et, c->ratingEp) + 14.0f;
    lim = NV_ONE_SIN_W + 60.0f - wb;
    cx += badges_draw(badges_provider(c->prov), x, y, 150, 24, a);
    if (c->meta[0]) {
      TxtLine l = txt_line_cut(TXT_COND_HERO_META, c->meta, 205, 207, 212, 255, lim - (cx - x));
      txt_draw_alpha(l, cx, y, a);
      cx += l.w + 22.0f;
      if (l.h > 0) h = l.h;
    }
    by = y + (h - BADGE_H) * 0.5f;
    if (c->badge[0]) cx += badge_draw(cx, by, c->badge, BADGE_NEUTRAL, a) + 14.0f;
    if (c->ratingShow > 0) cx += badge_imdb(cx, by, c->ratingShow, 0, a) + 14.0f;
    if (c->ratingEp > 0) badge_imdb_ep(cx, by, c->et, c->ratingEp, 0, a);
  } else if (part == CP_SIN && c->sin[0])
    txt_block(TXT_COND_HERO_SIN, c->sin, 236, 237, 241, x, y, NV_ONE_SIN_W, NV_ONE_LD_SIN, a, 3);
}

static void drawCopyOne(const CatItem *ci, const char *titleLocal, const char *metaLine,
                        const char *synopsis, const char *badge, int ratingShow, int ratingEp,
                        int cont, int follows, float a, float dy) {
  static HeroCopy c;
  static Uint32 last;
  Uint32 now = SDL_GetTicks();
  float dt = last ? (float)(now - last) : 0.0f, y = NV_ONE_TEXT_Y;
  int p, i, k;
  last = now;
  if (dt > 33.0f) dt = 33.0f;
  if (!ci) return;
  memset(&c, 0, sizeof c);

  { const char *url = (detail_is_open() || player_is_open())
                    ? hero_art_logo_session(ci) : hero_art_logo_session_observe(ci);
    int translated = titleLocal && strcmp(titleLocal, ci->title_text);
    if (url) live_color_set_logo(url, LIVE_COLOR_HOME);
    if (url && !translated) snprintf(c.logo, sizeof c.logo, "%s", url);
    snprintf(c.name, sizeof c.name, "%s", titleLocal ? titleLocal : ci->title_text); }

  // WHY IT IS HERE. The Tonight card already knows; elsewhere, what is left of
  // the episode or when the next one airs.
  if (focus.row >= 0 && focus.row < nRows && rows[focus.row].tonight) {
    const Row *f = &rows[focus.row];
    for (k = 0; k < f->n; k++) if (f->items[k] == heroCurrent) break;
    if (k < f->n && f->tnWhy[k] == TN_LEFT && ci->nameEpisode[0])
      snprintf(c.why, sizeof c.why, i18n("%s in %s"), f->tnText[k], ci->nameEpisode);
    else if (k < f->n) snprintf(c.why, sizeof c.why, "%s", f->tnText[k]);
  } else if (cont) {
    char left[48];
    if (ci->remainingMin > 0) tonight_text_left(ci->remainingMin, left, sizeof left);
    else snprintf(left, sizeof left, "%s", i18n("Resume"));
    if (ci->nameEpisode[0] && ci->remainingMin > 0)
      snprintf(c.why, sizeof c.why, i18n("%s in %s"), left, ci->nameEpisode);
    else snprintf(c.why, sizeof c.why, "%s", left);
  } else if (follows) {
    char when[32];
    if (cwo_e_future(ci->imdb) &&
        cwo_data_short(cwo_premiere(ci->imdb), (long long)time(NULL) * 1000LL,
                       settings_lang_english(), 0, when, sizeof when))
      snprintf(c.why, sizeof c.why, i18n("Airs %s"), when);
    else snprintf(c.why, sizeof c.why, "%s", i18n("Up next"));
  }

  // The facts, with the ratings at the end of the same line.
  snprintf(c.prov, sizeof c.prov, "%s", ci->provName);
  snprintf(c.meta, sizeof c.meta, "%s", metaLine);
  if (badge) snprintf(c.badge, sizeof c.badge, "%s", badge);
  c.ratingShow = ratingShow; c.ratingEp = ratingEp;
  if (ratingEp > 0) badge_imdb_ep_tag(c.et, sizeof c.et, ci->season, ci->episode2);
  snprintf(c.sin, sizeof c.sin, "%s", synopsis);

  c.y[CP_LOGO] = NV_ONE_LOGO_BASE;
  c.y[CP_WHY] = y;   if (c.why[0]) y += 42.0f;
  c.y[CP_FACTS] = y; if (c.meta[0] || c.badge[0] || ratingShow > 0 || ratingEp > 0) y += 48.0f;
  c.y[CP_SIN] = y;
  { const unsigned long s0 = 1469598103934665603UL;
    char num[64];
    snprintf(num, sizeof num, "%d %d %d", (int)c.y[CP_FACTS], ratingShow, ratingEp);
    c.says[CP_LOGO] = copyHash(copyHash(s0, c.logo), c.logo[0] ? "" : c.name);
    c.says[CP_WHY] = copyHash(s0, c.why);
    c.says[CP_FACTS] = copyHash(copyHash(copyHash(copyHash(copyHash(s0, c.prov), c.meta), c.badge), c.et), num);
    snprintf(num, sizeof num, "%d", (int)c.y[CP_SIN]);
    c.says[CP_SIN] = copyHash(copyHash(s0, c.sin), num); }

  if (nCopyL < 1 || memcmp(copyL[0].says, c.says, sizeof c.says)) {
    for (i = 0; i < nCopyL; i++) copyL[i].a = art_words_left(copyL[i].a, heroCopyA);
    heroCopyA = 1.0f;
    // One that nobody saw yet (a quick step) is replaced: pushed down, it took the
    // place of the words that are on the screen, and the block went empty.
    if (nCopyL > 1 && copyL[0].a <= 0.0f) c.waited = copyL[0].waited;
    else {
      for (i = 2; i > 0; i--) copyL[i] = copyL[i - 1];
      if (nCopyL < 3) nCopyL++;
    }
    // A logo that is already on the screen goes on from where it is.
    c.logoA = nCopyL > 1 && copyL[1].says[CP_LOGO] == c.says[CP_LOGO] ? copyL[1].logoA : 0.0f;
    copyL[0] = c;
  }
  { HeroCopy *n = &copyL[0];
    unsigned long before = txt_refused;
    int ready;
    if (n->a < 1.0f) txt_boost(6);
    // The new one is asked for with no opacity: that is what rasterizes it.
    if (n->a <= 0.0f) for (p = 0; p < CP_N; p++) copyPart(n, p, 0.0f, dy);
    ready = txt_refused == before || ++n->waited > NV_COPY_WAIT;
    if (settings_animations_reduced()) { n->a = n->logoA = 1.0f; nCopyL = 1; }
    else if (n->a > 0.0f || ready) {
      n->a = anim_clamp(n->a + dt / NV_COPY_MS, 0.0f, 1.0f);
      for (i = 1; i < nCopyL; i++) copyL[i].a -= dt / NV_COPY_MS;
      while (nCopyL > 1 && copyL[nCopyL - 1].a <= 0.0f) nCopyL--;
    }
    // The picture of the logo may take longer than the words.
    for (i = 0; i < nCopyL; i++)
      if (copyL[i].logoA < 1.0f && copyL[i].logo[0] && tex_get_larg_any(copyL[i].logo, NV_ONE_LOGO_W))
        copyL[i].logoA = anim_clamp(copyL[i].logoA + dt / NV_COPY_MS, 0.0f, 1.0f);
  }
  // Oldest first. A part said by a newer copy too is drawn there, with the
  // opacity of both.
  for (i = nCopyL - 1; i >= 0; i--)
    for (p = 0; p < CP_N; p++) {
      float al = anim_smooth(copyL[i].a);
      for (k = 0; k < i; k++) if (copyL[k].says[p] == copyL[i].says[p]) break;
      if (k < i) continue;
      for (k = i + 1; k < nCopyL; k++)
        if (copyL[k].says[p] == copyL[i].says[p]) al += anim_smooth(copyL[k].a);
      al = (al > 1.0f ? 1.0f : al) * anim_smooth(heroCopyA);
      if (al > 0.003f) copyPart(&copyL[i], p, a * al, dy);
    }
}

// THE BIG PICTURE of the one-row Home: see art_stack.h.
typedef struct { GfxRect r; GfxMode mode; } HeroArtAt;
static void drawHeroLayer(const ArtLayer *l, float alpha, void *ctx) {
  const HeroArtAt *at = ctx;
  GfxRect r = at->r;
  if (l->glow) {
    GfxRect light = { r.x + r.w * 0.30f, r.y - r.h * 0.20f, r.w * 0.90f, r.h * 1.30f };
    gfx_rect(light, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, l->r, l->g, l->b, 0.55f * alpha);
    return;
  }
  { static CatItem of;          // drawArtHero only asks it whether this is the poster
    snprintf(of.poster, sizeof of.poster, "%s", l->poster ? l->path : "");
    (void)drawArtHero(r, at->mode, &of, l->path, alpha, art_layer_tex(l)); }
}
static void drawHeroArt(GfxRect r, GfxMode mode, float aArt) {
  const int idx_ = heroFocused >= 0 && !focusHero ? heroFocused : heroCurrent;
  const CatItem *ci = cat_item_exact(idx_);
  const char *art = art_by_identity(idx_, 2);
  HeroArtAt at = { r, mode };
  ArtLayer want;
  memset(&want, 0, sizeof want);
  if (art) snprintf(want.path, sizeof want.path, "%s", art);
  want.poster = ci && art && ci->poster[0] && !strcmp(ci->poster, art);
  hueTitle(ci, &want.r, &want.g, &want.b);
  art_stack_draw(&heroArt, &want, aArt, settings_animations_reduced(), drawHeroLayer, &at);
}

// The pictures a press away, and the next ones in the row for a press held down.
static void heroArtAhead(Uint32 now) {
  static int row = -1, col = -1;
  static Uint32 since;
  const char *path[8];
  static char kept[8][512];
  int n = 0, i, d = heroArt.dx < 0 ? -1 : 1;
  if (focus.row != row || focus.column != col) { row = focus.row; col = focus.column; since = now; }
  if (focusHero || row < 0 || row >= nRows) return;
  for (i = 0; i < 7; i++) {
    //                  next, below, other side, above, then on along the row
    static const int STEP[7] = { 1, 0, -1, 0, 2, 3, 4 }, DOWN[7] = { 0, 1, 0, -1, 0, 0, 0 };
    int r = row + DOWN[i], c = DOWN[i] ? 0 : col + STEP[i] * d, item;
    const char *art;
    if (r < 0 || r >= nRows || rows[r].kind == ROW_CATALOGS) continue;
    if (DOWN[i]) c = focus.columnRemembered[r];
    if (c < 0 || c >= rows[r].n) continue;
    item = rowItemIndex(&rows[r], c);
    art = item >= 0 && item < cat_n() ? art_by_identity(item, 2) : NULL;
    if (!art) continue;
    snprintf(kept[n], sizeof kept[n], "%s", art);
    path[n] = kept[n]; n++;
  }
  art_ahead(&heroArt, path, n, 3, now - since > 450u);
}

// `saida` = 0..1 of how much the detail page has taken the screen. Only the
// hero's TEXT leaves (goes down and fades); the art stays still, because it's
// the same art the detail page will use. That's what was missing for the
// opening to read as a layout rearrangement and not a screen swap.
static void drawHero(Uint32 now, float out2) {
  const int motionReduced = settings_animations_reduced();
  float aArt = 1.0f;
  // MEASURED in the web app: .home-modern-hero-media sits at x=555, y=0,
  // 1421x670. The math that was here (0.28*W - 56 = 481.6, width 1438) came
  // from an estimated ratio and put the art 73px left of its place.
  // Strip or full screen, per `modernHeroFullScreenBackdropEnabled`. They're
  // two states of the SAME screen, not two layouts — and each has its own
  // gradient ramp, measured separately (see GFX_HERO and GFX_HERO_FULL in
  // gfx.c).
  int full = settings_hero_full() || oneRow();
  heroShade = oneRow() ? 1.0f : 0.0f;
  // In full screen the block rises 70px (see layout.h).
  GfxMode modeHero = full ? GFX_HERO_FULL : GFX_HERO;
  GfxRect r = full ? (GfxRect){ 0, 0, NV_SCREEN_W, NV_HERO_FULL_H }
                    : (GfxRect){ NV_HERO_ART_X, 0, NV_HERO_ART_W, NV_HERO_ART2_H };

  if(focus.row>=0 && focus.row<nRows && rows[focus.row].kind==ROW_SOCIAL) {
    float x=settings_content_x(),a=1-out2;
    gfx_rect((GfxRect){0,0,NV_SCREEN_W,NV_SCREEN_H},0,GFX_SOCIAL,0,0,0,0,1,1,1,1);
    const Row *s=&rows[focus.row];
    const CatItem *p=(rowItemIndex(s, focus.column) >= 0)
                    ?cat_item_exact(rowItemIndex(s, focus.column)):NULL;
    if(p) {
      const char *art_img=art_hero_of_item(p);   // full screen: large art
      GLuint ta=art_img?tex_get_hero(art_img):0;
      if(art_img)live_color_set(art_img,LIVE_COLOR_HOME);
      // The activity keeps a discreet ambience, but when Trakt brought real art
      // it becomes the hero's subject. The person stays only on the social
      // info, where the avatar has context and doesn't compete with the title.
      if(ta){gfx_tex_aspect_current=tex_aspect(art_img);
        gfx_rect(r,ta,modeHero,0,0,0,0,0,0,0,aArt);gfx_tex_aspect_current=0;}
      else if (!art_img) drawArtMissing(r, 0.0f, p, aArt);

      const char *name_str=p->socialName[0]&&strcmp(p->socialName,"Amigo")&&strcmp(p->socialName,"Friend")?p->socialName:NULL;
      char authorship[240];
      // THE ACTION COMES IN PORTUGUESE FROM trakt.c ("assistiu", "assistindo
      // agora") and is built here into a single sentence: without i18n() on the
      // piece, txt_line translated the whole sentence — which isn't a key — and
      // "Pedro · assistiu" came out in Portuguese on an English Home (C9,
      // 22/09). The same bug social.c had already fixed on the card.
      const char *actionTr=p->socialAction[0]?i18n(p->socialAction):"";
      if(name_str&&actionTr[0])snprintf(authorship,sizeof authorship,"%s  ·  %s",name_str,actionTr);
      else if(name_str)snprintf(authorship,sizeof authorship,"%s",name_str);
      else snprintf(authorship,sizeof authorship,"%s",actionTr);
      txt_draw_alpha(txt_line_cut(TXT_COND_HERO_META,authorship,210,210,221,255,680),x,146,a);

      const char *urlPl=p->logo[0]?hero_art_url_logo_larg(p->logo,520):NULL;
      GLuint tl=urlPl?tex_get_larg(urlPl,520):0;
      if(tl&&tex_aspect(urlPl)>0){
        float ap=tex_aspect(urlPl),w=520,h=w/ap;
        if(h>104){h=104;w=h*ap;}
        gfx_rect((GfxRect){x,208,w,h},tl,tex_brand_dark(urlPl)?GFX_BRAND:GFX_TEXT,
                 0,0,0,0,1,1,1,a);
      } else if(p->title_text[0]) {
        txt_draw_alpha(txt_line_cut(TXT_COND_TITLE1,p->title_text,244,243,247,255,680),x,208,a);
      }
      if(p->direction[0])
        txt_draw_alpha(txt_line_cut(TXT_COND_CALLOUT,p->direction,230,231,238,255,680),x,326,a);
      if(p->meta[0])
        txt_draw_alpha(txt_line_cut(TXT_COND_HERO_META,p->meta,190,194,205,255,680),x,364,a);
      if(p->synopsis[0])
        txt_block(TXT_COND_HERO_SIN,p->synopsis,229,231,237,x,402,700,31,a,2);
    } else {
      const char *brand=extras_path_brand_name("trakt_wordmark");
      GLuint logo=tex_get(brand);
      float brandAsp=logo?tex_aspect(brand):2.66f;
      if(brandAsp<=0)brandAsp=2.66f;
      if(logo)gfx_rect((GfxRect){x,144,44*brandAsp,44},logo,GFX_BRAND,0,0,0,0,.96f,.94f,.95f,a);
      txt_draw_alpha(txt_line(TXT_COND_HERO_META,"YOUR COMMUNITY",210,191,199,255),x+44*brandAsp+24,154,a);
      txt_draw_alpha(txt_line(TXT_COND_TITLE1,"Good stories connect people.",244,243,247,255),x,226,a);
      txt_block(TXT_COND_HERO_SIN,"See what your friends are watching.\nYour next pick could start here.",187,190,202,x,330,740,36,a,2);
    }
    heroArtRect=r;
    return;
  }

  if(focus.row>=0&&focus.row<nRows&&rows[focus.row].kind==ROW_CATALOGS) {
    const ColFolder *folder=col_folder(rows[focus.row].folders[focus.column]);
    if(folder) {
      if(folder->editorial) {
        /* Art is authored for this rectangle, not cropped as a movie backdrop.
           The neutral canvas continues below it; no art behind the shelves. */
        float x=settings_content_x(),a=1-out2;
        GLuint art=tex_get_hero(folder->hero);
        GfxRect header={0,0,1920,500};
        if(folder->editorial==2&&tex_aspect(folder->hero)>0) {
          float aspect=tex_aspect(folder->hero);
          header.w=fminf(1920,header.h*aspect);header.h=header.w/aspect;
          header.x=1920-header.w;
        }
        if(art)gfx_rect(header,art,folder->editorial==2?GFX_EDITORIAL:GFX_TEXT,0,0,0,0,1,1,1,a);
        heroArtRect=header;
        int director=!strcasecmp(folder->group,"Directors");
        const char *section=director?"DIRECTORS":!strcmp(folder->group,"Streaming")?"STREAMING":!strcmp(folder->group,"Themes")?"THEMES":!strcmp(folder->group,"Genres")?"GÊNEROS":"COLLECTIONS";
        txt_draw_alpha(txt_line(TXT_COND_HERO_META,section,190,193,200,255),x,122,a);
        txt_block(TXT_COND_TITLE1,folder->title,244,243,247,x,183,860,72,a,2);
        char caption[160];
        snprintf(caption,sizeof caption,"%s  ·  %d %s",i18n(director?"Filmography":"A selection of film and TV"),folder->nSources,i18n(folder->nSources==1?"lista":"listas"));
        txt_draw_alpha(txt_line_cut(TXT_COND_HERO_META,caption,190,193,200,255,860),x,358,a);
        txt_draw_alpha(txt_line(TXT_COND_HERO_META,"OK to explore",224,225,230,255),x,406,a);
        return;
      }
      int ehDirector=!strcasecmp(folder->group,"Directors");
      // The collection already brings the right banner: it's a neutral
      // background, without lettering, made to receive content on top. The
      // director's portrait goes in as a second layer dissolved on the right
      // side — never as a card and never as a known movie's backdrop.
      const char *art=folder->hero[0]?folder->hero:folder->cover;
      GLuint t=0;
      if (ehDirector) director_request(folder->title);
      if (!t && art[0]) t=tex_get_hero(art);
      if (art[0]) live_color_set(art, LIVE_COLOR_HOME);
      if(t){gfx_tex_aspect_current=tex_aspect(art);gfx_rect(r,t,modeHero,0,0,0,0,0,0,0,aArt);gfx_tex_aspect_current=0;}
      heroArtRect=r;
      float x=settings_content_x(),a=1-out2;
      TxtLine group=txt_line(TXT_COND_HERO_META,folder->group,201,206,218,255);
      txt_draw_alpha(group,x,NV_COLLECTION_HERO_GROUP_Y,a);
      if (ehDirector) {
        const char *photo=director_photo(folder->title);
        GLuint portrait=photo[0]
          ?tex_get_larg(photo,full?1280.0f:1100.0f):0;
        if (portrait) {
          // The shader keeps the vertical ratio and dissolves the four edges.
          // The width is deliberately generous so the head has the same visual
          // presence as the approved example, without looking like a squeezed
          // photo.
          GfxRect pr=full ? (GfxRect){840.0f,-20.0f,1080.0f,1120.0f}
                           : (GfxRect){980.0f,-15.0f,940.0f,700.0f};
          gfx_tex_aspect_current=tex_aspect(photo);
          gfx_rect(pr,portrait,GFX_PORTRAIT,0,0,0,0,0,0,0,aArt);
          gfx_tex_aspect_current=0.0f;
        }
        TxtLine name=txt_line_cut(TXT_COND_TITLE1,folder->title,244,243,247,255,780);
        txt_draw_alpha(name,x,NV_COLLECTION_HERO_LOGO_Y,a);
        const char *meta=director_meta(folder->title);
        if (meta[0])
          txt_draw_alpha(txt_line_cut(TXT_COND_HERO_META,meta,201,206,218,255,780),
                             x,NV_COLLECTION_HERO_LOGO_Y+92.0f,a);
        const char *con=director_known(folder->title);
        if (con[0]) {
          char line[300];
          snprintf(line,sizeof line,i18n("Known for  %s"),con);
          txt_draw_alpha(txt_line_cut(TXT_COND_HERO_META,line,220,224,233,255,780),
                             x,NV_COLLECTION_HERO_LOGO_Y+136.0f,a);
        }
        char caption[96];
        snprintf(caption, sizeof caption, i18n("%d %s · OK to explore"),
                 folder->nSources, i18n(folder->nSources == 1 ? "lista" : "listas"));
        txt_draw_alpha(txt_line_cut(TXT_COND_HERO_SIN, caption,
                                           205, 210, 221, 255, 780),
                           x, NV_COLLECTION_HERO_CAPTION_Y, a);
        return;
      }
      // Collection logos are art, not rasterized text. The decode limit sits
      // above the drawn size to keep sharpness when the logo's ratio asks for
      // the max height.
      const char *urlFl=(!ehDirector && folder->logo[0])
        ?hero_art_url_logo_larg(folder->logo,NV_COLLECTION_HERO_LOGO_MAX_W+40.0f):NULL;
      GLuint logo=urlFl?tex_get_larg(urlFl,NV_COLLECTION_HERO_LOGO_MAX_W+40.0f):0;
      float ap=logo?tex_aspect(urlFl):0;
      float endTitle=NV_COLLECTION_HERO_LOGO_Y+NV_COLLECTION_HERO_LOGO_MAX_H;
      if(logo&&ap>0){
        float w=NV_COLLECTION_HERO_LOGO_MAX_W,h=w/ap;
        if(h>NV_COLLECTION_HERO_LOGO_MAX_H){h=NV_COLLECTION_HERO_LOGO_MAX_H;w=h*ap;}
        gfx_rect((GfxRect){x,NV_COLLECTION_HERO_LOGO_Y,w,h},logo,
                 tex_brand_dark(urlFl)?GFX_BRAND:GFX_TEXT,
                 0,0,0,0,.96f,.97f,.98f,a);
        endTitle=NV_COLLECTION_HERO_LOGO_Y+h;
      } else {
        TxtLine name=txt_line_cut(TXT_COND_TITLE1,folder->title,241,243,247,255,700);
        txt_draw_alpha(name,x,NV_COLLECTION_HERO_LOGO_Y,a);
        endTitle=NV_COLLECTION_HERO_LOGO_Y+name.h;
      }
      char caption[96];snprintf(caption,sizeof caption,i18n("%d %s · OK to explore"),folder->nSources,i18n(folder->nSources==1?"lista":"listas"));
      float yCap=NV_COLLECTION_HERO_CAPTION_Y;
      if(ehDirector) {
        // TMDB info below the name: who they are, when and where they were
        // born, three lines of bio and the titles they're known for. Arrives in
        // the background; until then the caption stays where it always was.
        director_request(folder->title);
        if(director_ready(folder->title)) {
          // The block starts right below the name and ENDS before the row
          // header (NV_SHELF_TOP): the number of bio lines is what gives.
          // Width 780: stays short of the cover card (which starts at 1096).
          float yy=endTitle+30,ceiling=shelfTop()-30,larg=780;
          const char *meta=director_meta(folder->title),*bio=director_bio(folder->title),*con=director_known(folder->title);
          float fixed=(meta[0]?38:0)+(con[0]?38:0)+34;   // meta + conhecido + legenda
          int lines=(int)((ceiling-yy-fixed-12)/31);if(lines>3)lines=3;
          if(meta[0]){txt_draw_alpha(txt_line_cut(TXT_COND_HERO_META,meta,201,206,218,255,larg),x,yy,a);yy+=38;}
          if(bio[0]&&lines>0){yy+=txt_block(TXT_COND_HERO_SIN,bio,222,225,232,x,yy,larg,31,a,lines)+12;}
          if(con[0]){char l[300];snprintf(l,sizeof l,i18n("Known for  %s"),con);
            txt_draw_alpha(txt_line_cut(TXT_COND_HERO_META,l,236,232,244,255,larg),x,yy,a);yy+=38;}
          yCap=yy;
        }
      }
      TxtLine sub=txt_line(TXT_COND_HERO_SIN,caption,205,210,221,255);txt_draw_alpha(sub,x,yCap,a);
      return;
    }
  }

  // TROCA SO COM A ARTE NOVA JA DECODIFICADA.
  //
  // O pedido e feito aqui, no desenho, porque e aqui que se sabe qual arquivo a
  // arte e (o caminho sai do catalogo, com a pasta como reserva). Enquanto o
  // cache nao devolve textura, heroCurrent nao muda e a tela segue com a arte que
  // ja estava — que e exatamente o que o dono pediu ao andar depressa.
  // NEIGHBOUR ART PRE-DECODED (1.6). Once the spotlight has rested on a title
  // for a moment, the previous and next titles' art (and logos) are asked of
  // the decoder, the side you last moved toward first. The next Left/Right then
  // finds its texture ready and switches on the same frame, instead of waiting
  // for a 1920 px decode. Only while the spotlight has focus and nothing is
  // pending, so it never competes with the switch itself; two extra hero
  // textures stay resident at most (they are refreshed every frame here, so the
  // cache keeps them, and dropped as soon as focus leaves).
  if (focusHero && heroWanted < 0 && heroCurrent >= 0) {
    static Uint32 restSince; static int restIdx = -2;
    Uint32 nowV = SDL_GetTicks();
    if (restIdx != heroCurrent) { restIdx = heroCurrent; restSince = nowV; }
    heroSetEnsure();
    int nv = heroSetN, pv = heroPosOf(heroCurrent);
    if (nv > 1 && pv >= 0 && nowV - restSince >= 350u) {
      for (int k = 0; k < 2; k++) {
        int d = k == 0 ? heroLastStep : -heroLastStep;
        int iv = heroIdxEm(((pv + d) % nv + nv) % nv);
        if (iv < 0 || iv == heroCurrent) continue;
        const char *av = art_by_identity(iv, 2);
        if (av && !tex_failed(av)) (void)tex_get_hero(av);
        const CatItem *cv = cat_item_exact(iv);
        const char *lv = cv ? hero_art_logo_session(cv) : NULL;
        if (lv) (void)tex_get_larg_any(lv, full ? NV_LOGO_HERO_FULL_MAX_W
                                                        : NV_LOGO_HERO_MAX_W);
        if (nv == 2) break;
      }
    }
  }

  if (heroWanted >= 0 && heroWanted != heroCurrent) {
    const char *artD = art_by_identity(heroWanted, 2);
    // Absence of art is also a ready state: the placeholder belongs to the item
    // and can come in without erasing the previous hero first.
    // One row at a time: the picture is already on its way in (drawHeroArt), and its full
    // size waits for the end of the movement.
    int artReady = !artD || (oneRow() ? tex_get_hero_half(artD, 1) : tex_get_hero(artD));
    // THE LOGO DECODES ALONGSIDE THE ART (1.5.97). It was only requested once
    // the title was on screen, so it popped in a moment after the art. Asking
    // for it while the art decodes puts it on the other decode thread at the
    // same time; the switch itself does not wait for it.
    { const CatItem *cD = cat_item_exact(heroWanted);
      const char *logoD = cD ? hero_art_logo_session(cD) : NULL;
      if (logoD) (void)tex_get_larg_any(logoD, full ? NV_LOGO_HERO_FULL_MAX_W
                                                            : NV_LOGO_HERO_MAX_W); }
    // ...OR THE WAIT BLEW. See NV_HERO_WAIT_MS in layout.h: past the deadline
    // it swaps even without a texture, and the hero shows the new title's
    // marker instead of the previous one's art. The request above already
    // queued the decode, so the art comes in by itself as soon as it arrives.
    if (!artReady && SDL_GetTicks() - heroWantedEm >= NV_HERO_WAIT_MS) {
      artReady = 1;
      heroOverflowed = 1;
    }
    if (artReady) {
      // THE REAL WAIT, measured not assumed. It's the interval between focus
      // stopping (heroWantedEm) and the hero matching — exactly what the #21
      // reporter describes as "don't match for a moment". Without this number,
      // prefetching neighbours would be guesswork, and prefetching costs a 1920
      // texture (~8 MB) that may evict the screen's posters.
      unsigned waited = (unsigned)(SDL_GetTicks() - heroWantedEm);
      // AN ABSURD SAMPLE DOESN'T COUNT, and the first is almost always one.
      //
      // `heroWantedEm` is marked when the hero BECOMES wanted, and at startup
      // that happens before anyone is pressing keys. Measuring on the LG gave
      // "wait 122713 ms" on sample 1 — two minutes of the app STILL — and the
      // average went from 125 ms real to 40989. A number like that isn't an art
      // wait, and it drowns exactly the data the measurement exists to produce.
      // The discard ceiling is generous on purpose: a real 10 s wait would
      // already be a glaring bug and is still counted.
      if (waited > 10000u) {
        printf("[hero] %u ms sample discarded (app stopped, not a wait)\n",
               waited);
        fflush(stdout);
      } else {
        heroWaitN++;
        heroWaitSum += waited;
        if (waited > heroWaitWorst) heroWaitWorst = waited;
        if (heroOverflowed) heroWaitOverflows++;
        printf("[hero] wait %u ms%s hash=%08lx | n=%d mean=%u worst=%u overflows=%d\n",
               waited, heroOverflowed ? " (OVERFLOWED, no art)" : "",
               tex_hash_public(artD),
               heroWaitN, (unsigned)(heroWaitSum / (unsigned)heroWaitN),
               heroWaitWorst, heroWaitOverflows);
      }
      fflush(stdout);
      // THE NUMBER ABOVE DOESN'T MEASURE THE DELAY, IT MEASURES OUR DEADLINE.
      //
      // The wait is cut at NV_HERO_WAIT_MS (400), so it NEVER goes much past 400
      // — the #21 reporter sent "avg=412 worst=426 overruns=5" at n=6, which
      // read from outside looks like "410 ms of delay" and really means "it
      // overran every time, and I don't know by how much". With that number you
      // can't tell whether the art arrives at 450 ms or 4 s, and the two call
      // for different fixes.
      //
      // That's why the item that overran keeps being timed AFTER the swap, until
      // the texture really exists (see heroLateItem below).
      if (heroOverflowed) { heroLateItem = heroWanted; heroLateEm = heroWantedEm; }
      heroOverflowed = 0;
      heroPrev = heroCurrent;
      heroCurrent = heroWanted;
      heroWanted = -1;
      heroLeaves = (motionReduced || !artD) ? 0.0f : 1.0f;
      heroEnters = (motionReduced || !artD) ? 1.0f : 0.0f;
      heroSwapEm = SDL_GetTicks() + NV_HERO_INTERVAL_MS;
    }
  }

  const CatItem *ci = cat_item_exact(heroCurrent);
  const char *titleLocal = NULL, *synopsisLocal = NULL;
  home_local_get(ci, &titleLocal, &synopsisLocal);
  const char *artA = art_by_identity(heroCurrent, 2);
  // LIVE COLOR: the spotlight title owns Home's color. heroCurrent only swaps
  // when the new art has decoded (above), so the color arrives with the art,
  // and corviva still waits 150 ms still before changing.
  if (artA) live_color_set(artA, LIVE_COLOR_HOME);
  const CatItem *cAnt = cat_item_exact(heroPrev);
  const char *artB = art_by_identity(heroPrev, 2);
  // 1920 ceiling: the hero fills the screen and at 960 it came out stretched
  // twice. The PREVIOUS one is only requested WHILE the blend happens. It was
  // being requested EVERY frame, even with the swap done, when it isn't drawn: if
  // the cache had evicted it, the request brought it back — a 1920 texture (~8
  // MB) re-decoded NOT to be drawn, pushing the visible posters out of budget.
  GLuint tAnt = (heroLeaves > 0.0f && artB) ? tex_get_hero(artB) : 0;
  // Ask for the new one NOW, during the fade: this request queues the decode,
  // and that's why the gap lasts the load time and no more.
  GLuint tAtu = !artA ? 0 : oneRow() ? tex_get_hero_half(artA, 1) : tex_get_hero(artA);
  // THE LATE ART ARRIVED — and only now can we say how long it took.
  if (heroLateItem >= 0) {
    if (heroLateItem != heroCurrent) {
      // Focus moved again before the art arrived. Timing up to here would
      // measure the patience of whoever holds the remote, not the decode.
      heroLateItem = -1;
    } else if (tAtu) {
      printf("[hero] late art arrived in %u ms (deadline is %d) hash=%08lx\n",
             (unsigned)(SDL_GetTicks() - heroLateEm), NV_HERO_WAIT_MS,
             tex_hash_public(artA));
      fflush(stdout);
      heroLateItem = -1;
    }
  }
  // TRAILER PLAYING BEHIND THE CANVAS instead of the art: a hole in the hero
  // rectangle, the art fades over it (heroTrailerFade) and the hero ramps stay
  // as an alpha veil, so the text stays on the same dark. Only on the title
  // hero (collection and social don't get here with a
  // trailer: see home_trailer_step).
  float aTrailer = (heroTrailerFade > 0.005f && heroTrailerItem == heroCurrent) ? heroTrailerFade : 0.0f;
  if (aTrailer > 0.0f) {
    GfxRect hole = r;
    if (hole.y + hole.h > NV_SCREEN_H) hole.h = NV_SCREEN_H - hole.y;
    gfx_hole(hole);
    // The text and the row are over the video: it gets the picture's shade.
    if (oneRow()) gfx_rect(hole, 0, GFX_HERO_FULL, 0, 1.0f, 1.0f, 0, 0, 0, 0, aTrailer);
    aArt *= (1.0f - aTrailer);
  }
  if (oneRow()) { drawHeroArt(r, modeHero, aArt); heroArtAhead(now); }
  else if (tAnt) {
    // Fade with ease-in and ease-out: the measured one spends ~25% of the way
    // almost still at the start, so a linear ramp reads as a cut on exit.
    (void)drawArtHero(r, modeHero, cAnt, artB,
                          anim_smooth(heroLeaves) * aArt, 0);
  } else if (heroLeaves > 0.0f) {
    drawPlaceholderHero(r, cAnt, anim_smooth(heroLeaves) * aArt, 0);
  }
  if (oneRow()) { }
  else if (tAtu && heroEnters > 0.0f) {
    // Ease OUT: the new art is visible from the first frames of the fade.
    float e = 1.0f - (1.0f - heroEnters) * (1.0f - heroEnters);
    (void)drawArtHero(r, modeHero, ci, artA, e * aArt, 0);
  } else if (!tAtu && aTrailer <= 0.0f) {
    // WAITING when there's an art path and it hasn't decoded yet; absent when
    // the title has no art to ask for.
    drawPlaceholderHero(r, ci,
                           aArt * (heroEnters > 0.0f ? 1.0f : heroEnters),
                           artA != NULL && artA[0] != 0);
  }
  // NO VEIL OVER THE TRAILER (owner, 20/09/2026: "when the hero trailer plays
  // remove the overlay, only bring it back when there's just the art"): the
  // ramps go away with the art and come back with it.
  gfx_tex_aspect_current = 0.0f;
  heroArtRect = r;

  float aText = 1.0f - out2;
  float descentCopy = out2 * NV_SCREEN_H * 0.06f;
  if (aText <= 0.004f) return;

  // HERO TEXT BLOCK — transcribed from the web app's CSS, not deduced from a
  // capture. `.home-modern-hero-copy` is a flex column with justify-content
  // flex-end and gap 16, anchored on a fixed base; the children, in order:
  // .home-hero-brand         logo box, 440x200, art at top-left
  // .home-modern-hero-meta-line   21/500 #b3b3b3, tokens separated by •
  // .home-modern-hero-secondary   18/600 white 88%, with badges and IMDb
  // .home-hero-description        22/400 white, width 560, leading 30 Each
  // empty block disappears (`.is-empty { display: none }`), and that's why the
  // set's height changes from title to title — not by absolute position.
  //
  // Each line's content comes from buildModernHeroPresentation
  // (homeScreen.js:2497), which separates the "continue watching" case from the
  // rest.
  // >= 90% is finished, not "resume" (same line as cat_item_watched).
  int contHero = (ci && ci->progress < 90 && ((ci->progress > 0 && ci->remainingMin > 0) ||
                         (ci->posSec > 0 && ci->remainingMin <= 0)));
  int followHero = (ci && ci->progress == 0 && (trakt_e_a_follow(ci->imdb) || simkl_e_a_follow(ci->imdb)));

  // Meta line. On the web they're tokens joined by "•"; ci->genero already
  // arrives as "Movie · Horror", which is the web's (type, first genre) pair.
  char metaLine[288];
  metaLine[0] = 0;
  // TWO CASES, TWO SENTENCES (owner, 20/09/2026): "UP NEXT" is the NEXT
  // episode, which only makes sense when the previous one finished; whoever
  // stopped midway "continues where they left off". Both say WHICH episode —
  // the "up next" item already carries the next one's season/episode (trakt.c)
  // — and its name when the catalog has it.
  if ((contHero || followHero) && ci->season > 0) {
    char cab[192];
    snprintf(cab, sizeof cab, "S%d E%d%s%s", ci->season, ci->episode2,
             ci->nameEpisode[0] ? "  \xc2\xb7  " : "", ci->nameEpisode);
    snprintf(metaLine, sizeof metaLine, "%s%s%s", cab,
             (ci->genre_name[0] ? "  \xc2\xb7  " : ""), ci->genre_name);
  } else if (ci && ci->genre_name[0]) {
    snprintf(metaLine, sizeof metaLine, "%s", ci->genre_name);
  }
  if (ci && ci->meta[0]) {
    size_t n = strlen(metaLine);
    snprintf(metaLine + n, sizeof metaLine - n, "%s%s",
             n ? "   \xe2\x80\xa2   " : "", ci->meta);
  }

  // Secondary line: progress highlight, badges and the IMDb rating. The web
  // only shows IMDb here when there's already a highlight or badge
  // (showImdbSecondary); otherwise it goes to the end of the meta line.
  char highlight[64];
  highlight[0] = 0;
  if (contHero && ci->remainingMin > 0)
    snprintf(highlight, sizeof highlight, i18n("CONTINUAR DE ONDE PAROU  \xc2\xb7  %d MIN"),
             ci->remainingMin);
  else if (contHero)
    snprintf(highlight, sizeof highlight, "%s  \xc2\xb7  %d:%02d",
             !settings_lang_english() ? "CONTINUE WHERE YOU LEFT OFF" : "RESUME PLAYBACK",
             (int)ci->posSec / 60, (int)ci->posSec % 60);
  else if (followHero) {
    // THE UPCOMING ONE SAYS WHEN (issue #127): "PREMIERES OCT 21", not the "UP
    // NEXT" of an episode that can already play. Same decision and same date as
    // the card (resume.c), so the two don't disagree.
    char when[32];
    if (cwo_e_future(ci->imdb) &&
        cwo_data_short(cwo_premiere(ci->imdb), (long long)time(NULL) * 1000LL,
                       settings_lang_english(), 1, when, sizeof when))
      snprintf(highlight, sizeof highlight, i18n("AIRS %s"), when);
    else snprintf(highlight, sizeof highlight, "%s", i18n("UP NEXT"));
  }
  const char *badge = (ci && ci->age_rating[0] && !contHero && !followHero) ? ci->age_rating : NULL;
  char rating[8];
  rating[0] = 0;
  // No catalog rating (e.g. a Continue watching card built from progress alone):
  // IMDb's own, same source as the episode rating below.
  int ratingShow = (!ci || !badge_imdb_visible()) ? 0 : imdb_ep_rating_item(ci);
  if (ratingShow > 0) snprintf(rating, sizeof rating, "%.1f", ratingShow / 10.0f);
  // The episode the hero talks about ("S6 E6 · ...") gets its own IMDb rating.
  // Any item that IS an episode (Continue watching, up next) — not only the
  // two "resume"/"up next" phrasings: Roro saw the show's rating alone there.
  int ratingEp = (ci && ci->season > 0 && ci->episode2 > 0 && badge_imdb_visible())
               ? imdb_ep_rating(ci->imdb, ci->season, ci->episode2) : 0;
  int hasSec = (highlight[0] || badge || rating[0] || ratingEp > 0);

  const char *synopsis = synopsisLocal ? synopsisLocal :
                        (ci && ci->synopsis[0]) ? ci->synopsis : "";
  if (oneRow()) {
    drawCopyOne(ci, titleLocal, metaLine, synopsis, badge, ratingShow, ratingEp, contHero,
                followHero, aText, descentCopy);
    return;
  }

  // --- stacking bottom to top, like CSS flex-end ---
  //
  // THE BLOCK GOES DOWN WITH THE ROWS. Owner's request: "keep the info lower
  // and only rise when going down to the row". It doesn't get its own
  // animation: it moves exactly what `scrollY` pushed, so the distance between
  // the text's last line and the first row's title is the same in both states —
  // and there are no two springs to get out of sync.
  //
  // The RESERVE is what stops the button from landing on the row title. The
  // block is anchored by its BASE (flex-end), so hanging the button below it
  // without subtracting its height would draw 94px into the row's space — and
  // the collision would only show in the pushed state, which is exactly what
  // the couch photo shows first.
  float pushes = scrollY < 0.0f ? -scrollY : 0.0f;
  float aButton = anim_clamp(pushes / NV_HOME_HERO_PUSHES, 0.0f, 1.0f);
  float fallbackButton = aButton * (NV_HOME_HERO_BUTTON_GAP + NV_HERO_BUTTON_H + 24.0f);
  float base = shelfTop() - NV_HERO_COPY_GAP + descentCopy
             + pushes - fallbackButton;
  float hSin = synopsis[0] ? txt_block(TXT_COND_HERO_SIN, synopsis, 255, 255, 255, -1, 0,
                                      NV_HERO_SIN_W, NV_LD_HERO_SIN, 0.0f, 3)
                          : 0.0f;
  float ySin  = base - hSin;
  float ySec  = hasSec ? (ySin - (synopsis[0] ? NV_HERO_COPY_LINE : 0.0f)
                          - NV_LD_HERO_SEC) : ySin;
  float yMeta = ySec - ((hasSec || synopsis[0]) ? NV_HERO_COPY_LINE : 0.0f)
                - (metaLine[0] ? NV_LD_HERO_META : 0.0f);
  float logoY = yMeta - NV_HERO_COPY_LINE - NV_LOGO_HERO_H;
  float x = settings_content_x();

  // Title logo, or the name as text when there's no logo
  // (.home-hero-title-text, 56/600 in modern — not TXT_TITLE1's 76). The
  // catalog stores TMDB's logo at `original` (4127 px wide measured on the C9,
  // 1.3 to 1.6 s to decode) and here it never exceeds NV_LOGO_HERO_FULL_MAX_W.
  // The size policy is the same as the background's and lives in hero_art.c; a
  // non-TMDB url passes intact.
  // Only the hero logo pins the session's selection. Neighbouring cards query
  // the selection, but can't replace the identity on the big screen. During the
  // detail page's open/close Home may still be drawn under the backdrop. In
  // that window the hero item may be A while the active session is already B;
  // observing A there would overwrite B's snapshot before the detail page's
  // first frame. The plain read keeps A in the background, and observing is
  // allowed again when Home regains the foreground.
  const char *urlLogo = ci ? ((detail_is_open() || player_is_open())
                              ? hero_art_logo_session(ci)
                              : hero_art_logo_session_observe(ci)) : NULL;
  float maxWLogo = full ? NV_LOGO_HERO_FULL_MAX_W : NV_LOGO_HERO_MAX_W;
  // During promotion to the hero, handing over the smaller texture already
  // ready avoids an empty frame; the cache keeps reprocessing to the final
  // ceiling. If TMDB translated the name, the old logo (usually in English)
  // can't keep covering the translation. The name becomes text until there's a
  // localized art for this same item.
  int nameTranslated = titleLocal && ci && strcmp(titleLocal, ci->title_text);
  GLuint tlogo = (urlLogo && !nameTranslated)
                   ? tex_get_larg_any(urlLogo, maxWLogo) : 0;
  // LIVE COLOR: the logo of the same spotlight title ("Logo color").
  if (urlLogo) live_color_set_logo(urlLogo, LIVE_COLOR_HOME);
  // Same as the detail page: the name is written only when there's no logo or
  // the cache already failed. Before, any pending decode fell into the text
  // branch — coming back from the detail page (catalog with a new TMDB url) it
  // looked like "the title art vanished".
  int showsNameLogo = nameTranslated ||
                       (!tlogo && (!urlLogo || tex_failed(urlLogo)));
  if (tlogo) {
    float ap = tex_aspect(urlLogo);
    if (ap <= 0.0f) ap = 4.0f;
    float hTitle = NV_LOGO_HERO_H, wTitle = hTitle * ap;
    if (wTitle > maxWLogo) { wTitle = maxWLogo; hTitle = wTitle / ap; }
    // object-position: left top — the art sticks to the TOP of the box.
    // BOTTOM OF THE BOX, not its top: a wide logo is short, and stuck to the top
    // it left a hole of ~100 px between the title and its own details.
    GfxRect rl = { x, logoY + NV_LOGO_HERO_H - hTitle, wTitle, hTitle };
    gfx_tex_aspect_current = 0.0f;
    // A dark logo becomes white. Same rule as the detail screen: TMDB doesn't
    // mark light/dark, so the decision comes from the MEASURED luminance
    // (tex_luminance). A light or colored logo passes intact; -1 (still
    // loading) doesn't tint.
    { GfxMode m = tex_brand_dark(urlLogo) ? GFX_BRAND : GFX_TEXT;
      // THE TITLE LOGO follows the ART, not the text. MEASURED: 205 ms after
      // the key the old art was still at 85% and the logo had ALREADY vanished
      // completely; it only reappears on the same frame the new art comes in.
      gfx_rect(rl, tlogo, m, 0, 0, 0, 0.0f, 1, 1, 1, aText * heroEnters); }
  } else if (showsNameLogo) {
    // .legacy-webos .home-hero-title-text: 76px (components.css:19164), not the
    // default theme's 56.
    // Without a title we DON'T invent one. There was a demo list here
    // ("Severance", "Silo", "Shrinking"...) that filled the hero with another
    // series' name when the item had no name yet — indistinguishable from real
    // data to whoever looks at the screen. Same family as the cast and rating
    // that already left the detail page. Without a name, the hero has only the
    // art, which is enough, and the text appears when the data arrives.
    const char *name_str = titleLocal ? titleLocal : (ci ? ci->title_text : "");
    if (name_str[0]) {
      TxtLine ttl = txt_line_cut(TXT_COND_TITLE1, name_str, 255, 255, 255, 255,
                                    maxWLogo);
      txt_draw_alpha(ttl, x, logoY + NV_LOGO_HERO_H - (float)ttl.h,
                         aText);
    }
  }

  if (metaLine[0]) {
    float badgeW=ci?badges_draw(badges_provider(ci->provName),x,yMeta,150,24,aText):0;
    TxtLine lm = txt_line_cut(TXT_COND_HERO_META, metaLine, 179, 179, 179, 255,
                                  NV_HERO_SIN_W-badgeW);
    // META AND SYNOPSIS SWAP AT ONCE, without fading with the art. MEASURED: on
    // the 205 ms frame, with the old art still at 85%, the meta line and
    // synopsis were already the NEW title's, with opaque text. Multiplying by a
    // swap alpha here was our invention — and, with the rasterizer doing 2
    // lines per frame (text.c:40), fading text that's still settling is the
    // worst possible case.
    txt_draw_alpha(lm, x+badgeW, yMeta, aText);
  }

  if (hasSec) {
    float cx = x;
    float a = aText;
    if (highlight[0]) {
      // .home-modern-hero-highlight: branco cheio, peso 600, tracking 0.04em.
      cx += txt_tracking(TXT_COND_HERO_SEC, highlight, 255, 255, 255, cx, ySec, a,
                         NV_FT_HERO_SEC * 0.04f);
      cx += 14.0f;
    }
    if (badge) {
      // The same 28 px badge as the Saved tab and the detail page; the rating
      // doesn't get its own red box on each surface.
      float bw = badge_width(badge);
      if (cx + bw <= x + NV_HERO_SIN_W)
        cx += badge_draw(cx, ySec + (NV_LD_HERO_SEC - BADGE_H) * 0.5f,
                             badge, BADGE_NEUTRAL, a) + 14.0f;
    }
    if (rating[0] && ratingShow > 0) {
      float bw = badge_imdb_width(ratingShow);
      if (cx + bw <= x + NV_HERO_SIN_W)
        cx += badge_imdb(cx, ySec + (NV_LD_HERO_SEC - BADGE_H) * 0.5f,
                         ratingShow, 0, a) + 14.0f;
    }
    if (ratingEp > 0) {
      char et[24];
      float bw;
      badge_imdb_ep_tag(et, sizeof et, ci->season, ci->episode2);
      bw = badge_imdb_ep_width(et, ratingEp);
      // Wider than the synopsis: "CONTINUE WHERE YOU LEFT OFF · 27 MIN" plus
      // the show's badge already fill most of its 640 px.
      if (cx + bw <= x + NV_HERO_SIN_W + 360.0f)
        badge_imdb_ep(cx, ySec + (NV_LD_HERO_SEC - BADGE_H) * 0.5f, et, ratingEp, 0, a);
    }
  }

  if (synopsis[0])
    txt_block(TXT_COND_HERO_SIN, synopsis, 255, 255, 255, x, ySin, NV_HERO_SIN_W,
              NV_LD_HERO_SIN, aText, 3);

  // THE BUTTON AND THE POSITION, which only exist while the spotlight has
  // focus.
  //
  // The opacity comes from the SCROLL, not a spring of its own: `scrollY` is
  // already negative by exactly the rows' push, so the button appears and
  // disappears EXACTLY with the movement that brought it. Two springs for the
  // same gesture would get out of sync, and the eye reads that as a defect.
  { int n = heroNList();
    if (aButton > 0.004f && n > 0) {
      float ar, ag, ab; settings_accent(&ar, &ag, &ab);
      // OK OPENS THE TITLE PAGE — and the label says so. "Play" would promise
      // to start the movie, and whoever presses ends up on a page: the label
      // must describe what the key DOES, not what would be nice to write. A
      // Continue watching title gets RESUME, with the play mark: here the
      // button does start playback (same path as OK on the row's card).
      int resumes = heroEhResumed(heroIntent());
      char rotRet[64];
      const CatItem *cr = resumes ? cat_item(heroIntent()) : NULL;
      if (cr && !strcmp(cr->kind, "series") && cr->season > 0 && cr->episode2 > 0)
        snprintf(rotRet, sizeof rotRet, i18n("Resume S%dE%d"), cr->season, cr->episode2);
      else
        snprintf(rotRet, sizeof rotRet, "%s", i18n("Resume"));
      const char *rot = resumes ? rotRet : i18n("View title");
      int tb = settings_ink_focus();
      TxtLine lb = txt_line(TXT_COND_CALLOUT, rot, tb, tb, tb, 255);
      float bh = NV_HERO_BUTTON_H;
      float ic = resumes ? 30.0f : 0.0f;
      float bw = lb.w + 96.0f + (resumes ? ic + 12.0f : 0.0f);
      float by = base + NV_HOME_HERO_BUTTON_GAP;
      GfxRect bt = { x, by, bw, bh };
      // Diffuse glow behind the button (0.9x the slack height, alpha 0.35):
      // the light of the side menu's focused pill (21/09/2026). A ~450x160 px
      // patch over the hero art — 0.035 of the screen, Home's only added fill
      // in this new look.
      { GfxRect light = { bt.x - bh * 0.9f, bt.y - bh * 0.9f, bw + bh * 1.8f, bh * 2.8f };
        gfx_rect(light, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.35f * aButton); }
      // Radius = half the HEIGHT: gfx_color's radius is a fraction of the
      // rectangle's height, so 0.5 is the exact pill at any width.
      gfx_color(bt, 0.5f, ar, ag, ab, aButton);
      // THE PLAY TRIANGLE DOESN'T GO HERE. It's the universal mark of "starts
      // now" and this button starts nothing; drawing it would be the same lie
      // as the label, only in shape.
      if (resumes) {
        float c = tb / 255.0f;
        float gx = x + (bw - lb.w - ic - 12.0f) * 0.5f;
        gfx_icon((GfxRect){ gx, by + (bh - ic) * 0.5f, ic, ic }, "plr_play_fill", c, c, c, aButton);
        txt_draw_alpha(lb, gx + ic + 12.0f, by + (bh - lb.h) * 0.5f, aButton);
      } else
      txt_draw_alpha(lb, x + (bw - lb.w) * 0.5f, by + (bh - lb.h) * 0.5f,
                         aButton);

      if (settings_style16() && n > 1 && n <= 16) {
        // 1.6: PAGE DOTS instead of "2 / 10" — the current title is a short
        // pill, the others small dots. Left/Right still move through them.
        // Each dot's width and brightness come from its spring (pointA), in
        // sub-pixel steps: the pill stretches toward the new title while the
        // old one shrinks back to a dot, so the strip glides instead of jumping.
        float dx = x + bw + 32.0f, dy = by + bh * 0.5f - 5.0f;
        for (int i = 0; i < n; i++) {
          float e = pointA[i] < 0.0f ? 0.0f : pointA[i] > 1.0f ? 1.0f : pointA[i];
          float dw = 10.0f + 20.0f * e;
          // The pill FILLS as the time runs out (Notflix), so the next title
          // is expected instead of a surprise. No rotation, no countdown.
          float fill = 1.0f;
          if (e > 0.5f && focusHero && settings_hero_rotation() && heroTrailerFade <= 0.005f) {
            Uint32 nowP = SDL_GetTicks();
            fill = nowP >= heroSwapEm ? 1.0f
                 : 1.0f - (float)(heroSwapEm - nowP) / (float)NV_HERO_INTERVAL_MS;
            fill = anim_clamp(fill, 0.0f, 1.0f);
          }
          gfx_color((GfxRect){ dx, dy, dw, 10.0f }, 0.5f, 1, 1, 1,
                  aButton * (fill < 1.0f ? 0.32f : 0.32f + 0.63f * e));
          if (fill < 1.0f)
            gfx_color((GfxRect){ dx, dy, 10.0f + (dw - 10.0f) * fill, 10.0f }, 0.5f, 1, 1, 1,
                    aButton * 0.95f * e);
          dx += dw + 10.0f;
        }
      } else { char pos[24];
        int p = heroPosOf(heroIntent());
        snprintf(pos, sizeof pos, "%d / %d", (p < 0 ? 0 : p) + 1, n);
        TxtLine lp = txt_line(TXT_COND_HERO_META, pos, 196, 199, 208, 255);
        txt_draw_alpha(lp, x + bw + 28.0f, by + (bh - lp.h) * 0.5f,
                           aButton * 0.92f); }

      // OPENING CONTINUITY: the title page grows from the rectangle the item
      // took. With focus on the spotlight that rectangle is the spotlight's own
      // art, and without this OK would open the LAST card that got focus — the
      // wrong title, with the animation coming from off screen.
      if (focusHero && ci) {
        itemFocus.idx_ = heroCurrent;
        itemFocus.rect   = heroArtRect;
        itemFocus.art_img   = artOfItem(ci, NULL);
        itemFocus.title_text = ci->title_text;
        itemFocus.genre_name = ci->genre_name;
        itemFocus.meta   = ci->meta;
        hasItemFocus = 1;
      }
    } }
}

// GREY background, and that's it. I had put here the spotlight title's art
// blurred, thinking that was "Apple TV's grey" — but the effect was the
// opposite of what was asked: the hero art rose and left normally, and its
// blurred copy stayed in the background, giving the impression the image never
// rose. A neutral background competes with nothing.
static void drawBg(void) {
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  // The screen was already cleared with THIS SAME COLOR by glClearColor/glClear
  // in main.c before app_draw. Painting over it was a full-screen layer thrown
  // away per frame — and the dominant cost on this GPU is fill rate (gfx.c
  // records that TWO full-screen layers dropped the Mali-G71 to ~40fps). Don't
  // put it back without first changing the clear color.
  (void)screen;
}

// POINTER (#99). Sets focus through the SAME variables the arrows touch in
// home_event — row, column and the row's column memory —, with the same side
// effects as a key (spotlight clock, exit question disarmed). The click's OK
// comes afterwards, by the usual path.
static void pointerCard(int r, int c) {
  if (r < 0 || r >= nRows || c < 0 || c >= focus.nColumns[r]) return;
  focusHero = 0;
  focus.row = r; focus.column = c; focus.columnRemembered[r] = c;
  heroUltKey = SDL_GetTicks();
  quitAskedEm = 0;
}
static void pointerHero(int a, int b) {
  (void)a; (void)b;
  focusHero = 1;
  heroUltKey = SDL_GetTicks();
  quitAskedEm = 0;
}
// Only the VISIBLE part of the card: above the rows viewport (home_draw's
// gfx_crop) the card is clipped and underneath lives the spotlight.
static void targetCard(float x, float y, float w, float h, int r, int c) {
  float top = shelfTop() - 96;
  if (!pointer_active()) return;
  if (y < top) { h -= top - y; y = top; }
  pointer_target(x, y, w, h, pointerCard, NULL, r, c);
}

// AVAILABILITY BADGES, PER ROW. A row shows them only when every one of its
// first NV_AVAIL_COLUMNS cards has an answer (avail_answered), and then all at
// once with a 320 ms fade. Checked at most every 300 ms per row while it is
// not ready; once ready it stays ready until the row itself changes (key).
#define NV_AVAIL_COLUMNS 25
static float lineAvailAlpha(int r, Uint32 now) {
  static Uint32 ready[MAX_ROW], checked[MAX_ROW];
  static char view[MAX_ROW][192];
  if (r < 0 || r >= MAX_ROW) return 0.0f;
  // The rows may have changed places (one arrived above): each keeps its answer.
  if (strcmp(view[r], rows[r].key2)) {
    int w = 0;
    while (w < MAX_ROW && strcmp(view[w], rows[r].key2)) w++;
    if (w < MAX_ROW) {
      char v[192];
      Uint32 t = ready[r]; ready[r] = ready[w]; ready[w] = t;
      t = checked[r]; checked[r] = checked[w]; checked[w] = t;
      memcpy(v, view[r], sizeof v); memcpy(view[r], view[w], sizeof v); memcpy(view[w], v, sizeof v);
    } else {
      snprintf(view[r], sizeof view[r], "%s", rows[r].key2);
      ready[r] = 0; checked[r] = 0;
    }
  }
  if (!ready[r] && (!checked[r] || now - checked[r] >= 300u)) {
    int n = rows[r].n < NV_AVAIL_COLUMNS ? rows[r].n : NV_AVAIL_COLUMNS, all = n > 0;
    checked[r] = now | 1u;
    for (int c = 0; c < n && all; c++)
      all = avail_answered(cat_item_exact(rowItemIndex(&rows[r], c)));
    if (all) ready[r] = now ? now : 1u;
  }
  if (!ready[r]) return 0.0f;
  { float t = (float)(now - ready[r]) / 320.0f;
    return t >= 1.0f ? 1.0f : t < 0.0f ? 0.0f : t * t * (3.0f - 2.0f * t); }
}

// UPPERCASE that keeps accents (the Agenda screen's rule, schedule_ui.c maiusc).
static void agUpper(char *dst, size_t size, const char *s) {
  size_t i = 0, o = 0;
  if (!size) return;
  dst[0] = 0;
  if (!s) return;
  while (s[i] && o + 3 < size) {
    unsigned char c = (unsigned char)s[i];
    if (c == 0xC3 && (unsigned char)s[i + 1] >= 0xA0 && (unsigned char)s[i + 1] <= 0xBE) {
      dst[o++] = (char)0xC3; dst[o++] = (char)((unsigned char)s[i + 1] - 0x20);
      i += 2; continue;
    }
    dst[o++] = (c >= 'a' && c <= 'z') ? (char)(c - 32) : (char)c;
    i++;
  }
  dst[o] = 0;
}

// "TODAY", "TOMORROW", "WED 9": the day marker of the timeline, spaced caps
// like the Agenda screen's labels. Returns 1 for today (drawn in calendar red).
// A film in theaters with no streaming day has its own group: it is out, so "No
// date announced" over it was wrong (Roro, 2026-12-30).
static int agInTheaters(const Row *f, int c) {
  return !f->agDay[c][0] && f->agMovie[c] && f->agLanc[c] == AG_LANC_EM_POSTER;
}
static int agSameGroup(const Row *f, int a, int b) {
  return !strcmp(f->agDay[a], f->agDay[b]) && agInTheaters(f, a) == agInTheaters(f, b);
}
static int agLabelDay(const Row *f, int c, char *dst, size_t size) {
  const char *iso = f->agDay[c];
  char no[24];
  int d = schedule_days(iso);
  dst[0] = 0;
  if (!iso[0]) {
    agUpper(dst, size, i18n(agInTheaters(f, c) ? "In theaters" : "No date announced"));
    return 0;
  }
  if (d == 0) { agUpper(dst, size, i18n("TODAY")); return 1; }
  if (d == 1) { agUpper(dst, size, i18n("amanh\xc3\xa3")); return 0; }
  if (d == -1) { agUpper(dst, size, i18n("Yesterday")); return 0; }
  agUpper(no, sizeof no, i18n(schedule_week_name(schedule_week(iso))));
  if (d >= 7 || d <= -7) {
    // A week or more away the weekday alone is ambiguous: add the month,
    // abbreviated to its first three letters ("SAT 20 FEB").
    char month[48];
    agUpper(month, sizeof month, i18n(schedule_month_name(schedule_month(iso))));
    if (strlen(month) > 3) month[3] = 0;
    snprintf(dst, size, "%s %d %s", no, schedule_day(iso), month);
  } else snprintf(dst, size, "%s %d", no, schedule_day(iso));
  return 0;
}

// Left edge of card c of row r this frame, the same arithmetic as the card
// loop (scroll plus the push of an open card before it).
static float agCardX(int r, int c, float lw, float step) {
  float x = settings_content_x() + c * step - scrollX[r];
  return x + pushesExp(r, c, lw, heightRow(r));
}

// THE TIMELINE STRIP of the Schedule row, `topo` = top of the strip:
//
//   TODAY                       TOMORROW
//   o 21:00 · S2E4 ---------    o 03:00 · S1E8 ---------   o S3E1 ----
//   [poster]                    [poster]                   [poster]
//
// One node per card at its left edge, the time (when Trakt gave it) and the
// episode beside it, and a hairline axis joining the nodes. The day label sits
// over the first card of each day; the current day's label sticks to the left
// edge while its first card has scrolled away. Today is calendar red, the
// same red as the Agenda screen's HOJE. Focus never flips: the focused card's
// node and text ease in with its spring (ui-smoothness rule).
#define AG_RED_R 0.898f
#define AG_RED_G 0.224f
#define AG_RED_B 0.208f
// Day label with its dark pill; today in calendar red.
static void agDayLabel(const Row *f, int c, float x, float top, float a) {
  char rot[64];
  int red = agLabelDay(f, c, rot, sizeof rot);
  TxtLine med = txt_line(TXT_COND_CAPTION2, rot, 255, 255, 255, 255);
  float w = med.w + 2.2f * (float)strlen(rot);
  gfx_color((GfxRect){ x - 8.0f, top - 4.0f, w + 16.0f, med.h + 8.0f }, 0.5f,
          0.04f, 0.045f, 0.055f, 0.55f * a);
  if (red) txt_tracking(TXT_COND_CAPTION2, rot, 239, 83, 80, x, top, a, 2.2f);
  else txt_tracking(TXT_COND_CAPTION2, rot, 222, 225, 231, x, top, a, 2.2f);
}

static void drawTrackSchedule(int r, float top, float lw, float step) {
  const Row *f = &rows[r];
  float x0 = settings_content_x();
  float xDir = (float)NV_SCREEN_W;
  float yAxis = top + AG_TRACK_AXIS;
  int c, firstVis = -1;
  if (f->n < 1) {
    const char *msg = schedule_n() < 1
      ? "Follow shows or movies (My list or Continue watching) to see what's coming up here."
      : schedule_updating() ? "Looking up the next episode dates…"
      : "No episodes scheduled.";
    TxtLine t = txt_line(TXT_COND_HERO_META, i18n(msg), 200, 203, 210, 255);
    gfx_color((GfxRect){ x0 - 14.0f, top + 4.0f, t.w + 28.0f, t.h + 16.0f }, 0.5f,
            0.04f, 0.045f, 0.055f, 0.55f);
    txt_draw(t, x0, top + 12.0f);
    return;
  }
  for (c = 0; c < f->n; c++) {
    float x = agCardX(r, c, lw, step);
    float xNext = c + 1 < f->n ? agCardX(r, c + 1, lw, step) : xDir + 40.0f;
    float fo = *cardFocus(r, c);
    int today = schedule_days(f->agDay[c]) == 0;
    int newDay = c == 0 || !agSameGroup(f, c, c - 1);
    float endTxt;
    char rot[64], ep[32];
    if (xNext < x0 - 60.0f || x > xDir) continue;
    if (firstVis < 0 && x + lw > x0 - 8.0f) firstVis = c;
    // Time and episode, right of the node.
    rot[0] = 0;
    if (f->agInst[c] > 0) {
      time_t t = (time_t)f->agInst[c];
      struct tm lt;
      if (localtime_r(&t, &lt)) strftime(rot, sizeof rot, "%H:%M", &lt);
    }
    ep[0] = 0;
    if (c < f->agPast) {
      // Watched: the movie or the episode, or the several of that day ("S1E4-6").
      if (f->agMovie[c]) snprintf(ep, sizeof ep, "%s", i18n("Movie"));
      else if (f->agE[c] > 0) {
        snprintf(ep, sizeof ep, i18n("S%dE%d"), f->agT[c], f->agE[c]);
        if (f->agE2[c] > f->agE[c])
          snprintf(ep + strlen(ep), sizeof ep - strlen(ep), "\xe2\x80\x93%d", f->agE2[c]);
      }
    } else if (f->agMovie[c]) {
      // A movie: which release the day is ("Theaters", "Streaming"), or that nobody has
      // said when it streams, which is what it waits for here.
      const char *l = f->agLanc[c] == AG_LANC_CINEMA ? "Theaters"
                    : f->agLanc[c] == AG_LANC_DIGITAL ? "Streaming"
                    : f->agLanc[c] == AG_LANC_EM_POSTER ? "Streaming TBA"
                    : f->agSit[c] == AG_PRODUCTION ? "In production" : "Filme";
      snprintf(ep, sizeof ep, "%s", i18n(l));
    } else if (f->agT[c] > 0 && f->agE[c] > 0)
      snprintf(ep, sizeof ep, i18n("S%dE%d"), f->agT[c], f->agE[c]);
    else if (!f->agDay[c][0]) {
      // No date: the series' status, as the Schedule tab's station says it.
      const char *sit = f->agSit[c] == AG_FINISHED ? "Ended"
                      : f->agSit[c] == AG_CANCELLED ? "Cancelled"
                      : f->agSit[c] == AG_PRODUCTION ? "In production" : "No date";
      snprintf(ep, sizeof ep, "%s", i18n(sit));
    }
    // A dark pill behind node and text, the same veil as the row counter: the
    // strip runs over the hero art, and grey text on a bright frame vanishes.
    { TxtLine lh = rot[0] ? txt_line(TXT_COND_HERO_META, rot, 245, 246, 249, 255) : (TxtLine){0};
      TxtLine le = ep[0] ? txt_line(TXT_COND_HERO_META, ep, 176, 180, 190, 255) : (TxtLine){0};
      float wTxt = (rot[0] ? lh.w : 0.0f) + (rot[0] && ep[0] ? 10.0f : 0.0f) + (ep[0] ? le.w : 0.0f);
      float tx = x + 22.0f;
      gfx_color((GfxRect){ x - 8.0f, yAxis - 17.0f, 30.0f + wTxt + 14.0f, 34.0f }, 0.5f,
              0.04f, 0.045f, 0.055f, 0.55f);
      // Node: a dot, larger at the start of a day, eased up with focus.
      { float size = (newDay ? 13.0f : 9.0f) + 4.0f * fo;
        GfxRect no = { x + 7.0f - size * 0.5f, yAxis - size * 0.5f, size, size };
        if (today) gfx_color(no, 0.5f, AG_RED_R, AG_RED_G, AG_RED_B, 1.0f);
        else gfx_color(no, 0.5f, 1.0f, 1.0f, 1.0f, (c < f->agPast ? 0.35f : 0.6f) + 0.4f * fo); }
      if (rot[0]) { txt_draw_alpha(lh, tx, yAxis - lh.h * 0.5f, 0.8f + 0.2f * fo); tx += lh.w + 10.0f; }
      if (ep[0])  { txt_draw_alpha(le, tx, yAxis - le.h * 0.5f, 0.85f + 0.15f * fo); tx += le.w; }
      endTxt = tx + 14.0f; }
    // Axis to the next node.
    { float a = endTxt + 4.0f, b = xNext - 6.0f;
      if (b > xDir) b = xDir;
      if (b > a) gfx_color((GfxRect){ a, yAxis - 0.5f, b - a, 1.0f }, 0.0f,
                         1.0f, 1.0f, 1.0f, 0.16f); }
    // Now: a line between what was watched and what is to come, down to the end of the cards.
    if (c == f->agPast && c > 0) {
      float ar, ag, ab, lx = x - (step - lw) * 0.5f - 1.5f;
      settings_accent(&ar, &ag, &ab);
      gfx_color((GfxRect){ lx, top - 4.0f, 3.0f, AG_TRACK_H + 4.0f + heightRow(r) }, 0.0f, ar, ag, ab, 0.9f);
    }
    // Day marker over the first card of the day.
    if (newDay && x >= x0 - 8.0f) agDayLabel(f, c, x, top, 1.0f);
  }
  // STICKY day label: the first visible card's day started off-screen to the
  // left. Pinned at the content edge, and it gives way before the next day's.
  if (firstVis >= 0) {
    int c0 = firstVis, d0 = c0;
    while (d0 > 0 && agSameGroup(f, d0 - 1, c0)) d0--;
    if (agCardX(r, d0, lw, step) < x0 - 8.0f) {
      char rot[64];
      int red = agLabelDay(f, c0, rot, sizeof rot);
      float lim = xDir, px = x0, a = 1.0f;
      int k;
      for (k = c0 + 1; k < f->n; k++)
        if (!agSameGroup(f, k, c0)) { lim = agCardX(r, k, lw, step); break; }
      (void)red;
      { TxtLine med = txt_line(TXT_COND_CAPTION2, rot, 255, 255, 255, 255);
        float w = med.w + 2.2f * (float)strlen(rot) + 24.0f;
        if (px + w > lim) { a = anim_clamp((lim - x0) / w, 0.0f, 1.0f); px = lim - w; } }
      agDayLabel(f, c0, px, top, a);
    }
  }
}

static void drawShortcuts(int r, float y) {
  float w = widthRow(r), h = heightRow(r);
  static int last=-1;static Uint32 since;
  // State of the GIF branch (#29), SEPARATE from the JPEG sequence's since
  // #141:
  // the GIF can now come from the COVER, and switching source on the same
  // poster also resets the file question. See gif_collection.h.
  static GcFocus gcFocus; static int gcStarted;
  if (!gcStarted) { gif_coll_focus_start(&gcFocus); gcStarted = 1; }
  // JPEG sequence frame already resolved, so the cache isn't queried again on
  // the ~4 screen frames that fit between two 67 ms steps.
  static int seqIndex=-1;static GLuint seqTex;
  for (int c = 0; c < rows[r].n; c++) {
    float x = settings_content_x() + c * stepRow(r) - scrollX[r];
    if (x + w < 0 || x > NV_SCREEN_W) continue;
    float f = (*cardFocus(r,c)), radius = radiusOf(w, h);
    GfxRect card = {x, y, w, h};
    targetCard(x, y, w, h, r, c);
    // THE RING IS OPTIONAL (Settings > Poster focus). Without it focus is still
    // shown by the poster's size and animation — only the border goes.
    if (f > .01f && !eyes_card(card, radius, f, 1.0f) && settings_border_focus()) {
      float smaller = w < h ? w : h;
      float ar, ag, ab; settings_accent(&ar, &ag, &ab);
      gfx_color((GfxRect){x - NV_RING_FOCUS, y - NV_RING_FOCUS,
        w + 2*NV_RING_FOCUS, h + 2*NV_RING_FOCUS},
        (radius * smaller + NV_RING_FOCUS) / (smaller + 2*NV_RING_FOCUS), ar, ag, ab, f);
    }
    gfx_color(card, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G, NV_COLOR_SKELETON_B, 1);
    const ColFolder *folder=col_folder(rows[r].folders[c]);if(!folder)continue;
    const char *art_img = folder->cover;
    // PER POSTER, not static: says whether THIS frame is drawing the GIF, and
    // the answer changes from poster to poster within the same loop.
    int gifDrawing = 0;
    GLuint tex = art_img && art_img[0] ? tex_get_larg(art_img, w) : 0;
    // ACCOUNT GIF, when there's no JPEG sequence (#29).
    //
    // The importer converts `focusGifUrl` into 001.jpg…090.jpg with ffmpeg, and
    // the branch below plays that. But 117 of the package's 169 folders come
    // out with frames==0 — the importer only generates the sequence when the
    // profile carried the URL AT import time —, and a folder from the account
    // never has a sequence. For all of those, the only possible animation is
    // the GIF itself.
    //
    // THE SOURCE (#141): focusGifUrl, or the COVER itself when the bytes that
    // arrived from it are a GIF and the account sent no focusGifUrl. And, when
    // it doesn't animate, ONE line per poster saying why (gif_coll_register).
    //
    // Only Tizen animates: there gif.c decodes the GIF on its own thread and
    // keeps time. On webOS gif_can_animate is 0 and the poster stays on the
    // still cover, as today — and the file isn't even requested; only the
    // reason goes to the log. See gif.h.
    if(focus.row==r&&focus.column==c&&folder->frames<1) {
      int id=rows[r].folders[c];Uint32 now=SDL_GetTicks();
      unsigned char magCover[4], mag[4];
      int hasMagCover=0, daCover=0, hasMag=0;
      GcReason reason=GC_ANIMATE;
      const char *source2;
      char key2[200];
      // The cover's magic only matters without focusGif: it's a cache lookup.
      if(!folder->focusGif[0]&&art_img&&art_img[0]) hasMagCover=tex_magic(art_img,magCover);
      source2=gif_coll_source(folder->focusGif,art_img,hasMagCover?magCover:NULL,&daCover);
      if(gif_coll_focus(&gcFocus,id,source2,now)) {
        // gif_stop RELEASES the previous poster's DECODE THREAD; and
        // gif_texture returns 0 until THIS one's first frame arrives (there's a
        // single texture, and it still has the other's last frame).
        gif_stop();
      }
      if(!source2) reason=gif_coll_no_source(art_img,hasMagCover?magCover:NULL);
      else if(NV_NO_GIF||settings_animations_reduced()) reason=GC_REDUCED;
      else if(!gif_can_animate()) reason=GC_DEVICE;
      else {
        // THE FILE IS REQUESTED OUTSIDE THE 350 ms DELAY. Inside it, the download
        // would only start after the delay and the first frame would arrive late;
        // asking early costs one cache lookup, which returns NULL until it
        // arrives.
        const char *fpath = tex_file(source2);
        if(!fpath) {
          // No file: either it hasn't arrived, or it arrived and isn't a GIF
          // (on Tizen only GIFs become files), or it was a GIF and pruning took
          // it (tex_file already asked again, once).
          hasMag=tex_magic(source2,mag);
          reason=!hasMag?GC_FILE_STILL:(gif_coll_eh_gif(mag)?GC_VANISHED:GC_FORMAT);
        } else {
          // gif_animated READS THE WHOLE FILE. Once per poster, not per frame.
          if(gcFocus.animate<0) {
            gcFocus.animate=gif_animated(fpath);
            gcFocus.reasonFile=gif_coll_reason_file(fpath,gcFocus.animate,gcFocus.magicFile);
          }
          if(gcFocus.animate<=0) { reason=gcFocus.reasonFile; memcpy(mag,gcFocus.magicFile,4); hasMag=1; }
          else if(now-gcFocus.since>350) {
            // ON EVERY DRAW, without a 67 ms step (1.4.7): the clock is gif.c's,
            // which only uploads the rows that changed when the GIF frame comes
            // due. The 67 ms step held the GIF at 15 fps, below the file's pace.
            GLuint motion=gif_texture(fpath,480);
            if(motion){
              tex=motion;
              // THE COVER'S RATIO DOESN'T APPLY HERE. Below, drawing uses
              // tex_aspect(arte), which is the cover's; the CDN GIF may come at
              // any ratio. Zero lets drawing use the frame.
              gifDrawing=1;
            } else if(gif_refused(fpath)) reason=GC_BUDGET;
          }
        }
      }
      // THE PROVISIONAL ONES WAIT FOR THE DEADLINE: "not arrived yet" at 200 ms
      // is just a download in progress. The definitive ones go out at once.
      if(reason!=GC_ANIMATE&&
         ((reason!=GC_FILE_STILL&&reason!=GC_COVER_STILL)||now-gcFocus.since>GIF_COLL_DEADLINE_MS)) {
        snprintf(key2,sizeof key2,"%s|%s",folder->groupId,folder->id);
        gif_coll_register(key2,folder->title,reason,source2?source2:art_img,source2?daCover:1,
                         hasMag?mag:NULL);
      }
    }
    if(focus.row==r&&focus.column==c&&folder->frames>0 && !NV_NO_GIF &&
       !settings_animations_reduced()) {
      int id=rows[r].folders[c];Uint32 now=SDL_GetTicks();
      if(last!=id){last=id;since=now;seqIndex=-1;seqTex=0;}
      if(now-since>350) {
        char frame[700];int index=(int)((now-since-350)/67)%folder->frames+1;
        // ONLY WHEN THE SEQUENCE FRAME CHANGES, not 60 times a second.
        //
        // This block asked the cache for THREE textures EVERY frame — the
        // current one and two prefetches — while the index only advances every
        // 67 ms. On a TV at 60 fps that's 180 lookups per second for the same
        // three files, each taking the mutex the two decode threads also fight
        // over, and each re-marking `lastFrame` on the three entries — which
        // skews the LRU in favour of the sequence and against the visible
        // posters. The GIF branch just above already moved at the right step
        // (`>=67`); this one was left out.
        //
        // The resolved texture is kept between steps, otherwise the poster
        // would go back to the still cover on frames where nothing is looked
        // up.
        if(index!=seqIndex){
          seqIndex=index;
          snprintf(frame,sizeof frame,"%s/%03d.jpg",folder->frameDir,index);
          // TRANSIENT, not tex_get_larg: the frame lasts 67 ms, and requested
          // as a poster it evicted from the cache, one per frame, the posters
          // of the rows above (measured: 15 evictions/s with the screen still).
          seqTex=tex_get_transient(frame,480);
          // ONE prefetch, not two: the second only existed to cover the case
          // where the first hadn't arrived, and at a 67 ms step it arrives.
          // Each sequence frame is 480x270 RGBA = 518 KB in the cache; a
          // 90-frame folder is 46 MB of a 96 budget.
          snprintf(frame,sizeof frame,"%s/%03d.jpg",folder->frameDir,index%folder->frames+1);
          tex_get_transient(frame,480);
        }
        if(seqTex)tex=seqTex;
      }
    }
    if (tex) {
      gfx_tex_aspect_current = gifDrawing ? 0.0f : tex_aspect(art_img);
      // PASSES THE FOCUS, as the poster row does. Before it passed a fixed 0:
      // the COLLECTION card was the only format that didn't brighten, didn't
      // get the specular and didn't respond to focus at all — the owner's
      // complaint that "some cards don't have the focus animations". The shape
      // stays different; the focus response, no.
      gfx_rect(card, tex, GFX_CARD, f, 0, 0, radius, 0, 0, 0, 1);
      gfx_tex_aspect_current = 0;
      // And depth applies here too, via the same switch as the posters.
      drawDepth(card, radius);
    }
    // The cover itself is the catalog's identity. The name/logo was being drawn
    // again on top of it and created exactly the duplication the user pointed
    // out on Netflix, Prime Video, Disney+ and the IMDb lists. The row title
    // stays in the header; inside the card there's only the art, with no veil,
    // badge or auxiliary logo.
  }
}

static const char *heroTrailerYoutube(const char *imdb) {
#ifdef __EMSCRIPTEN__
  size_t j, size;
  if (!extras_hero_trailer_get(imdb, heroTrailerYoutubeId,
                                 sizeof heroTrailerYoutubeId)) return NULL;
  size = strlen(heroTrailerYoutubeId);
  if (size < 6 || size > 15) return NULL;
  for (j = 0; j < size; j++)
    if (!((heroTrailerYoutubeId[j] >= 'A' && heroTrailerYoutubeId[j] <= 'Z') ||
          (heroTrailerYoutubeId[j] >= 'a' && heroTrailerYoutubeId[j] <= 'z') ||
          (heroTrailerYoutubeId[j] >= '0' && heroTrailerYoutubeId[j] <= '9') ||
          heroTrailerYoutubeId[j] == '_' || heroTrailerYoutubeId[j] == '-')) return NULL;
  return heroTrailerYoutubeId;
#else
  (void)imdb;
#endif
  return NULL;
}

// The carousel shares the same contract as the trailer request: waits while the
// source can still arrive, holds while the element prepares and never holds
// when the preference was turned off. `home_update` calls this function before
// home_trailer_step, so the deadline is also what frees rotation on the frame
// the trailer failed.
static int heroTrailerHolding(Uint32 now) {
  const CatItem *ci;
  if (!settings_trailer_hero() || heroTrailerItem != heroCurrent) return 0;
  ci = cat_item_exact(heroCurrent);
  if (!ci || strcmp(heroTrailerImdb, ci->imdb) != 0) return 0;
  if (trailer_is_open()) {
    if (trailer_playing()) return 1;
    if (heroTrailerPreparingUntil &&
        (Sint32)(heroTrailerPreparingUntil - now) >= 0) return 1;
  }
  return !heroTrailerTried && heroTrailerSince &&
         now - heroTrailerSince <= NV_TRAILER_HERO_MAX_WAIT_MS;
}

// TRAILER IN THE EXPANDED POSTER (1.6, "Trailer no cartaz expandido"). Once
// the focused poster has opened to 16:9, its trailer plays muted inside it, on
// the same video plane as the hero: a rounded hole in the card and the art
// fading over it. Same sources and order as the hero (trailer_source.h). The
// card's rectangle comes from the last frame's drawing (posterRect); moving
// the focus, the poster closing or anything over the Home closes the video.
static int     posterItem = -1, posterRow = -1, posterCol = -1;
static char    posterImdb[64];
static Uint32  posterSince, posterPreparingUntil, posterRectEm;
static int     posterTried, posterAppleFailed, posterOpened;
static GfxRect posterRect, posterRectIsOpen;
// Since when the card's rectangle has stayed put (within 2 px). The trailer
// only opens on a card that has settled AND sits fully on screen: chasing a
// sliding card sent the video plane a new window every frame, and after many
// posters the app crashed (Roro, 06/12/2026). A plane rectangle past the
// screen edge is also something this TV does not accept (video.c).
static Uint32  posterStoppedSince;
static GfxRect posterRectWatched;
static float   posterFade;

static int posterOwner(void) { return posterOpened && trailer_is_open() && !trailer_full(); }
// LEAVING A PLAYING POSTER (Roro, 1.5.90: "it should go back to original size
// and move on to the next/previous card smoothly"). The video is not cut in
// the frame the focus moves: the closing card keeps its hole for a moment and
// the art fades in over the video while the card shrinks, then the trailer
// unloads. The plane itself never moves (one window per frame crashed the TV).
static int     posterLeaving, posterLeavesRow = -1, posterLeavesCol = -1;
static Uint32  posterLeavesEm;
#define POSTER_LEAVES_MAX_MS 320u
static void posterClose(int because, Uint32 now) {
  if (posterOwner()) {
    printf("[trailer] poster: reason %d, closes the trailer %s (+%u ms)\n", because,
           trailer_playing() ? "playing" : "not playing",
           posterSince ? (unsigned)(now - posterSince) : 0u);
    fflush(stdout);
    trailer_close();
  }
  posterOpened = 0; posterPreparingUntil = 0;
}
static void posterDisable(void) { if (posterItem >= 0) posterClose(5, SDL_GetTicks()); }   /* 5: YELLOW turned them off */

// POSTER TRAILER -> FULL SCREEN, without the title page (Roro, 07/12): CH+
// on a poster that plays its trailer. The video plane cannot be animated (a
// window per frame is what crashed the TV, see posterStoppedSince), so the
// motion is the card's ART: it grows from the card to the whole screen in GL,
// the plane is moved once underneath it, and the video fades in when it plays
// (with sound: the twin playlist reload happens while the art covers it).
// Back reverses it: the art covers the video, the plane goes back to the card
// muted, the art shrinks into the card and the poster trailer carries on.
enum { FULL_NOTHING = 0, FULL_GROWS, FULL_SCREEN, FULL_COVERS, FULL_SHRINKS };
#define FULL_GROWS_MS  440u
#define FULL_REVEAL_MS  300u
#define FULL_COVERS_MS   200u
#define FULL_WAIT_MS 8000u   // the twin never played: back to the card
static int     fullPhase;
// THE TRAILER BEHIND HOME -> FULL SCREEN (2.0.3, Roro: CH+ "does not go
// fullscreen but only unmutes"). With one row at a time the trailer already covers
// the screen behind the title and the row, so nothing moves: Home fades off it, the
// sound comes on, and Back brings Home back over the video that never stopped.
// Same phases as the poster's (FULL_SCREEN and FULL_COVERS), told apart by fullHero.
#define FULL_HERO_MS   320u
static int     fullHero, fullHeroSound;
static Uint32  fullT0;
static GfxRect fullOf;
static float   fullRadius;
static GLuint  posterTex;
static float   posterTexAsp, posterRadius;

static void fullArt(GfxRect r, float radius, float a) {
  if (!posterTex || a <= 0.001f) { gfx_color(r, radius, 0.05f, 0.05f, 0.055f, a); return; }
  gfx_card_force_cover_current = 1.0f;
  gfx_tex_aspect_current = posterTexAsp;
  gfx_rect(r, posterTex, GFX_CARD, 0.0f, 0.0f, 0.0f, radius, 0, 0, 0, a);
  gfx_tex_aspect_current = 0.0f;
  gfx_card_force_cover_current = 0.0f;
}
static GfxRect fullLerp(GfxRect a, GfxRect b, float e) {
  GfxRect r = { a.x + (b.x - a.x) * e, a.y + (b.y - a.y) * e,
                a.w + (b.w - a.w) * e, a.h + (b.h - a.h) * e };
  return r;
}
static int heroOwner(void) {
  return oneRow() && !posterOpened && !fullPhase && trailer_is_open() && !trailer_full() &&
         heroTrailerItem >= 0 && heroTrailerItem == heroCurrent &&
         heroArtRect.x <= 0.0f && heroArtRect.y <= 0.0f &&
         heroArtRect.x + heroArtRect.w >= NV_SCREEN_W && heroArtRect.y + heroArtRect.h >= NV_SCREEN_H;
}
static void heroFullOpen(Uint32 now) {
  char u[1024];
  if (!heroOwner() || !trailer_image()) return;
  snprintf(u, sizeof u, "%s", trailer_source());
  if (!u[0]) return;
  fullHeroSound = trailer_sound();
  trailer_player_open(cat_item(heroTrailerItem));
  trailer_open(u, trailer_rect_box(), 1, 1);   // the same place: the video plane does not move
  fullPhase = FULL_SCREEN; fullHero = 1; fullT0 = now;
  printf("[trailer] hero: fullscreen\n"); fflush(stdout);
}
// How much of Home is off the video: 0 = all of it is there, 1 = only the video.
static float heroFullK(Uint32 now) {
  float p = settings_animations_reduced() ? 1.0f : anim_clamp((float)(now - fullT0) / FULL_HERO_MS, 0.0f, 1.0f);
  return anim_smooth(fullPhase == FULL_COVERS ? 1.0f - p : p);
}
static void heroFullBack(Uint32 now) {
  Uint32 d = now - fullT0;
  if (fullPhase != FULL_SCREEN) return;
  if (d > FULL_HERO_MS) d = FULL_HERO_MS;
  if (!trailer_is_open()) heroTrailerFade = 0.0f;   // it ended: Home comes back with its picture
  fullPhase = FULL_COVERS; fullT0 = now - (FULL_HERO_MS - d);
}
static int posterFullOpen(Uint32 now) {
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  char u[1024];
  if (fullPhase || !posterOwner() || !trailer_image()) return 0;
  snprintf(u, sizeof u, "%s", trailer_source());
  if (!u[0]) return 0;
  fullOf = posterRectIsOpen; fullRadius = posterRadius;
  posterFade = 0.0f;           // no hole in the card from here: the art covers it
  trailer_player_open(cat_item(posterItem));
  trailer_open(u, screen, 1, 1);
  if (!trailer_is_open()) return 1;
  fullPhase = FULL_GROWS; fullT0 = now;
  printf("[trailer] poster: fullscreen\n"); fflush(stdout);
  return 1;
}
static void posterFullBack(Uint32 now) {
  if (fullHero) { heroFullBack(now); return; }
  if (fullPhase != FULL_SCREEN && fullPhase != FULL_GROWS) return;
  // Still growing: nothing was revealed, so no cover step. The plane goes back
  // to the card now and the art shrinks from where it is (the same curve run
  // backwards from the same point).
  if (fullPhase == FULL_GROWS) {
    Uint32 d = now - fullT0;
    if (d > FULL_GROWS_MS) d = FULL_GROWS_MS;
    if (trailer_is_open()) {
      char u[1024];
      snprintf(u, sizeof u, "%s", trailer_source());
      trailer_open(u, fullOf, 0, 0);
    }
    fullPhase = FULL_SHRINKS; fullT0 = now - (FULL_GROWS_MS - d);
    return;
  }
  fullPhase = FULL_COVERS; fullT0 = now;
}
// One step per frame, before the hero and the poster logic (which wait).
static int posterFullStep(int top, Uint32 now) {
  Uint32 d;
  if (!fullPhase) return 0;
  d = now - fullT0;
  if (!top) {                 // something took the screen: no animation owed
    if (trailer_is_open()) trailer_close();
    fullPhase = FULL_NOTHING; posterOpened = 0; posterFade = 0.0f;
    if (fullHero) { fullHero = 0; heroTrailerFade = 0.0f; }
    return 0;
  }
  if (fullHero && fullPhase == FULL_COVERS) {
    if (d < FULL_HERO_MS && !settings_animations_reduced()) return 1;
    if (trailer_is_open()) {
      char u[1024];
      snprintf(u, sizeof u, "%s", trailer_source());
      trailer_open(u, trailer_rect_box(), fullHeroSound, 0);
    }
    fullPhase = FULL_NOTHING; fullHero = 0;
    return 1;
  }
  switch (fullPhase) {
    case FULL_GROWS:
      if (d >= FULL_GROWS_MS && trailer_image()) { fullPhase = FULL_SCREEN; fullT0 = now; }
      else if (!trailer_is_open() || (d >= FULL_WAIT_MS && !trailer_swapping() && !trailer_image()))
        posterFullBack(now);
      break;
    case FULL_SCREEN:
      // It ended or failed: back into the card.
      if (!trailer_is_open() || !trailer_playing()) posterFullBack(now);
      break;
    case FULL_COVERS:
      if (d >= FULL_COVERS_MS) {
        // Covered: the plane goes back to the card, muted (twin reload), and
        // the art shrinks over it.
        if (trailer_is_open()) {
          char u[1024];
          snprintf(u, sizeof u, "%s", trailer_source());
          trailer_open(u, fullOf, 0, 0);
        }
        fullPhase = FULL_SHRINKS; fullT0 = now;
      }
      break;
    case FULL_SHRINKS:
      if (d >= FULL_GROWS_MS) {
        fullPhase = FULL_NOTHING; posterFade = 0.0f;
        // The card's own logic takes over: the video fades in when it plays.
        posterRectIsOpen = fullOf;
        posterPreparingUntil = now + NV_TRAILER_HERO_PREPARES_MS;
      }
      break;
  }
  return fullPhase != FULL_NOTHING;
}
static int posterFullEvent(const SDL_Event *e) {
  // POSTER TRAILER IN FULL SCREEN eats the keyboard: Back shrinks it into the
  // card, the rest is the trailer player's (trailer_event); while it animates, nothing.
  if (fullPhase) {
    if (e->type == SDL_KEYDOWN && fullPhase == FULL_SCREEN) {
      SDL_Keycode kv = e->key.keysym.sym;
      if (kv == SDLK_AC_BACK || kv == SDLK_ESCAPE || kv == SDLK_BACKSPACE ||
          kv == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK)
        posterFullBack(SDL_GetTicks());
      else trailer_event(e);
    } else if (e->type == SDL_KEYDOWN && fullPhase == FULL_GROWS &&
               (e->key.keysym.sym == SDLK_AC_BACK || e->key.keysym.scancode == NV_SCANCODE_BACK))
      posterFullBack(SDL_GetTicks());
    return 1;
  }
  // On the playing poster, and on the trailer behind Home, CH+ takes it to full
  // screen with sound and CH- (or GREEN) turns the sound on and off where it is.
  if ((posterOwner() || heroOwner()) && e->type == SDL_KEYDOWN) {
    int sc = e->key.keysym.scancode;
    SDL_Keycode kc = e->key.keysym.sym;
    if (sc == NV_SCANCODE_CH_UP || kc == SDLK_PAGEUP) {
      if (e->key.repeat) return 1;
      if (posterOwner()) posterFullOpen(SDL_GetTicks());
      else heroFullOpen(SDL_GetTicks());
      return 1;
    }
    if (sc == NV_SCANCODE_CH_DOWN || kc == SDLK_PAGEDOWN) {
      if (!e->key.repeat && trailer_sound_available()) trailer_set_sound(!trailer_sound());
      return 1;
    }
  }
  return 0;
}
int home_trailer_full(void) { return fullPhase != FULL_NOTHING; }
// Drawn over everything the Home shows, the top bar included (app.c).
// The RED key's answer: a small pill, top right, that fades in and out.
void home_draw_message(Uint32 now) {
  Uint32 d;
  float a;
  TxtLine l;
  GfxRect r;
  if (!messagePosterEm) return;
  d = now - messagePosterEm;
  if (d >= 1700u) { messagePosterEm = 0; return; }
  a = d < 160u ? anim_smooth(d / 160.0f) : d > 1300u ? 1.0f - anim_smooth((d - 1300u) / 400.0f) : 1.0f;
  l = txt_line(TXT_CAPTION2, settings_trailer_poster()
                ? i18n("Poster trailers: on")
                : i18n("Poster trailers: off"), 245, 245, 245, 255);
  r = (GfxRect){ NV_SCREEN_W - 96 - l.w - 56, 120, l.w + 56, l.h + 24 };
  gfx_color(r, NV_RADIUS_PILL, 0.06f, 0.06f, 0.07f, 0.78f * a);
  txt_draw_alpha(l, r.x + 28, r.y + 12, a);
}

void home_draw_about(Uint32 now) {
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  float p, e;
  Uint32 d;
  if (!fullPhase) return;
  if (fullHero) {
    p = trailer_swapping() ? 0.0f : heroFullK(now);
    gfx_hole_fade(screen, 0.0f, p);
    trailer_player_draw(p);
    return;
  }
  d = now - fullT0;
  switch (fullPhase) {
    case FULL_GROWS:
      p = (float)d / (float)FULL_GROWS_MS; if (p > 1.0f) p = 1.0f;
      e = settings_animations_reduced() ? 1.0f : anim_smooth(p);
      gfx_color(screen, 0.0f, 0.0f, 0.0f, 0.0f, e);
      fullArt(fullLerp(fullOf, screen, e), fullRadius * (1.0f - e), 1.0f);
      break;
    case FULL_SCREEN:
      p = (float)d / (float)FULL_REVEAL_MS; if (p > 1.0f) p = 1.0f;
      gfx_hole(screen);
      // The sound swap after a full-screen UP/DOWN: art, not black.
      if (trailer_swapping()) p = 0.0f;
      if (p < 1.0f) fullArt(screen, 0.0f, 1.0f - anim_smooth(p));
      trailer_player_draw(p);
      break;
    case FULL_COVERS:
      p = (float)d / (float)FULL_COVERS_MS; if (p > 1.0f) p = 1.0f;
      gfx_hole(screen);
      fullArt(screen, 0.0f, anim_smooth(p));
      break;
    case FULL_SHRINKS:
      p = (float)d / (float)FULL_GROWS_MS; if (p > 1.0f) p = 1.0f;
      e = settings_animations_reduced() ? 1.0f : anim_smooth(p);
      gfx_color(screen, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f - e);
      fullArt(fullLerp(screen, fullOf, e), fullRadius * e, 1.0f);
      break;
  }
}

static void posterTrailerStep(int top, float dt, Uint32 now) {
  const CatItem *ci = NULL;
  int ready = top && !focusHero && settings_trailer_poster() &&
               expRow == focus.row && expColumn == focus.column &&
               (canExpand(focus.row) ? expOpens >= 0.98f
                                           : trailerNoExpand(focus.row) && expWaited) &&
               posterRectEm && now - posterRectEm < 250u &&
               posterRect.x >= 0.0f && posterRect.y >= 0.0f &&
               posterRect.x + posterRect.w <= NV_SCREEN_W && posterRect.y + posterRect.h <= NV_SCREEN_H;
  if (fabsf(posterRect.x - posterRectWatched.x) > 2.0f || fabsf(posterRect.y - posterRectWatched.y) > 2.0f ||
      fabsf(posterRect.w - posterRectWatched.w) > 2.0f || fabsf(posterRect.h - posterRectWatched.h) > 2.0f) {
    posterRectWatched = posterRect;
    posterStoppedSince = now;
  }
  if (ready) {
    ci = cat_item_exact(rowItemIndex(&rows[expRow], expColumn));
    if (!ci || (strncmp(ci->imdb, "tt", 2) && strncmp(ci->imdb, "tmdb:", 5))) ready = 0;
  }
  // The fade-out of a poster we left: close once the art covers the video.
  if (posterLeaving) {
    posterFade = anim_spring(posterFade, 0.0f, dt, NV_SPRING_FOCUS);
    if (!top || !trailer_is_open() || posterFade < 0.03f || now - posterLeavesEm > POSTER_LEAVES_MAX_MS) {
      if (trailer_is_open() && !trailer_full()) {
        printf("[trailer] poster: left, closes the trailer after the fade (+%u ms)\n",
               (unsigned)(now - posterLeavesEm));
        fflush(stdout);
        trailer_close();
      }
      posterLeaving = 0; posterLeavesRow = posterLeavesCol = -1; posterFade = 0.0f;
    }
  }
  // Focus left a poster whose video shows: fade instead of cutting.
  if (top && !posterLeaving && posterOwner() && trailer_image() && posterFade > 0.05f &&
      !settings_animations_reduced() &&
      (!ready || posterRow != expRow || posterCol != expColumn)) {
    posterLeaving = 1; posterLeavesEm = now;
    posterLeavesRow = posterRow; posterLeavesCol = posterCol;
    posterOpened = 0; posterPreparingUntil = 0;
    posterItem = posterRow = posterCol = -1; posterImdb[0] = 0;
    posterSince = 0; posterTried = posterAppleFailed = 0;
    if (!ready) return;
  }
  if (!ready) {
    if (posterItem >= 0) posterClose(1, now);   /* 1: left the scene */
    posterItem = posterRow = posterCol = -1; posterImdb[0] = 0;
    posterSince = 0; posterTried = posterAppleFailed = 0;
    if (!posterLeaving) posterFade = 0.0f;
    return;
  }
  if (posterRow != expRow || posterCol != expColumn || strcmp(posterImdb, ci->imdb)) {
    if (posterItem >= 0) posterClose(2, now);   /* 2: another poster */
    posterItem = rowItemIndex(&rows[expRow], expColumn);
    posterRow = expRow; posterCol = expColumn;
    snprintf(posterImdb, sizeof posterImdb, "%s", ci->imdb);
    posterSince = now; posterTried = posterAppleFailed = 0;
    if (!posterLeaving) posterFade = 0.0f;
    trailer_apple_request(ci->imdb, ci->title_text, ci->meta, ci->kind[0] ? !strcmp(ci->kind, "series") : 0);
    if ((!trailer_source_tizen() || trailer_source_imdb_tizen()) && trailer_source_imdb_mute()) trailer_imdb_request_kind(ci->imdb, ci->kind[0] ? !strcmp(ci->kind, "series") : -1);
  }
  // Someone else (the hero, the title page) took the video plane.
  if (posterOpened && !trailer_is_open()) {
    // An Apple error gets one more try with the next source, like the hero.
    if (trailer_failed() && !posterAppleFailed && posterTried == 1) {
      posterAppleFailed = 1; posterTried = 0;
    }
    posterOpened = 0; posterPreparingUntil = 0;
  }
  if (posterOwner()) {
    if (trailer_playing()) posterPreparingUntil = 0;
    else if (posterPreparingUntil && (Sint32)(now - posterPreparingUntil) >= 0) {
      posterClose(3, now);   /* 3: no playing in time */
      if (posterTried == 1 && !posterAppleFailed) { posterAppleFailed = 1; posterTried = 0; }
    }
    // The card moved after the video opened (row scrolled): close rather
    // than chase it frame by frame; it reopens once the card settles again.
    if (posterOwner() &&
        (fabsf(posterRect.x - posterRectIsOpen.x) > 6.0f || fabsf(posterRect.y - posterRectIsOpen.y) > 6.0f ||
         fabsf(posterRect.w - posterRectIsOpen.w) > 6.0f || fabsf(posterRect.h - posterRectIsOpen.h) > 6.0f)) {
      posterClose(4, now);   /* 4: the card moved */
      posterTried = 0;
    }
  }
  if (!trailer_is_open() && !posterTried && !screensaver_active() && !opening_busy() &&
      now - posterSince >= NV_TRAILER_POSTER_WAIT_MS &&
      posterStoppedSince && now - posterStoppedSince >= 300u) {
    TrailerCandidates c;
    TrailerDecision d;
    const char *u = NULL;
    int which = 0, won = now - posterSince >= NV_TRAILER_HERO_MAX_WAIT_MS;
    memset(&c, 0, sizeof c);
    c.apple = trailer_apple_url(ci->imdb);
    c.appleAnswered = trailer_apple_answered(ci->imdb) || won;
    c.appleFailed = posterAppleFailed;
    if ((!trailer_source_tizen() || trailer_source_imdb_tizen()) && trailer_source_imdb_mute()) {
      c.imdb = trailer_imdb_url(ci->imdb, NULL);
      c.imdbAnswered = trailer_imdb_answered(ci->imdb) || won;
    } else c.imdbAnswered = 1;
    c.youtube = NULL;          // never an embed inside a poster
    c.youtubeAnswered = 1;
    d = trailer_source_choose(trailer_source_setting(), trailer_source_tizen(), &c, &u, &which);
    if (d == TRF_OPENS && u) {
      posterTried = which == TRF_APPLE ? 1 : 2;
      posterPreparingUntil = now + NV_TRAILER_HERO_PREPARES_MS;
      posterRectIsOpen = posterRect;
      trailer_open(u, posterRect, 0, 0);
      posterOpened = trailer_is_open();
      if (!posterOpened) { posterPreparingUntil = 0; if (posterTried == 1) { posterAppleFailed = 1; posterTried = 0; } }
    } else if (d != TRF_WAIT || won) {
      printf("[trailer] poster: no source for %s, art stays\n", ci->imdb);
      fflush(stdout);
      posterTried = 3;
    }
  }
  if (posterLeaving) return;   // the fade above owns posterFade
  { // A card that isn't 16:9 (4:3 editorial) waits for the cropped window:
    // before it the plane shows the whole frame squeezed into the card.
    float asp = posterRectIsOpen.h > 1.0f ? posterRectIsOpen.w / posterRectIsOpen.h : 0.0f;
    int shape = asp > 1.74f && asp < 1.82f;
    float target = (posterOwner() && trailer_image() && (shape || trailer_cropped())) ? 1.0f : 0.0f;
    // Sound swap: the video plane is empty for a moment. The art comes back at
    // once, not through a fade that would show the black under it.
    if (posterOwner() && trailer_swapping()) posterFade = 0.0f;
    posterFade = settings_animations_reduced() ? target : anim_spring(posterFade, target, dt, NV_SPRING_SCROLL); }
}

void home_trailer_step(int top, float dt, Uint32 now) {
  const CatItem *ci = NULL;
  int ready;
  Uint32 elapsed;
  if (posterFullStep(top, now)) return;   // poster trailer in full screen
  if (!trailer_supported()) return;
  ready = top && (focusHero || oneRow()) && settings_hero_on() && settings_trailer_hero() &&
           !screensaver_active() &&
           heroWanted < 0 && heroCurrent >= 0 && heroEnters >= 0.999f && heroLeaves <= 0.001f &&
           !tallFocus() &&
           !(focus.row >= 0 && focus.row < nRows &&
             (rows[focus.row].kind == ROW_CATALOGS ||
              rows[focus.row].kind == ROW_SOCIAL));
  if (ready) ci = cat_item_exact(heroCurrent);
  if (!ready || !ci || !ci->imdb[0]) {
    // The hero stopped being ready (focus left, art transition, detail on top):
    // close. It's the other closing path the deadline doesn't see — the
    // emulator showed "state -1 -> -2 +8613ms" and nothing more.
    if (heroTrailerItem >= 0 && trailer_is_open() && !trailer_full()) {
      printf("[trailer] hero: left the scene, closes the trailer %s (state %d, +%u ms)\n",
             trailer_playing() ? "playing" : "not playing", trailer_state(),
             heroTrailerSince ? (unsigned)(now - heroTrailerSince) : 0u);
      fflush(stdout);
      trailer_close();
    }
    heroTrailerItem = -1; heroTrailerSince = 0; heroTrailerTried = 0;
    heroTrailerImdb[0] = 0;
    heroTrailerPreparingUntil = 0; heroTrailerSource = 0; heroTrailerAppleFailed = 0;
    heroTrailerFade = 0.0f;
  } else if (heroTrailerItem != heroCurrent || strcmp(heroTrailerImdb, ci->imdb) != 0) {
    // Carousel rotation runs BEFORE this step (home_update): when the prepare
    // deadline passes, heroTrailerHolding lets go and the hero swaps title on
    // the same frame — the close happens HERE, not in the deadline branch
    // below. Without this line the log only showed the element vanish
    // (emulator, 22/09/2026: "state -1 -> -2 +5157ms" and nothing more).
    if (trailer_is_open() && !trailer_full()) {
      printf("[trailer] hero: title change closes the trailer %s (state %d, +%u ms)\n",
             trailer_playing() ? "playing" : "not playing", trailer_state(),
             heroTrailerSince ? (unsigned)(now - heroTrailerSince) : 0u);
      fflush(stdout);
      trailer_close();
    }
    heroTrailerItem = heroCurrent; heroTrailerSince = now; heroTrailerTried = 0;
    snprintf(heroTrailerImdb, sizeof heroTrailerImdb, "%s", ci->imdb);
    heroTrailerPreparingUntil = 0; heroTrailerSource = 0; heroTrailerAppleFailed = 0;
    heroTrailerFade = 0.0f;
    trailer_apple_request(ci->imdb, ci->title_text, ci->meta, ci->kind[0] ? !strcmp(ci->kind, "series") : 0);
#ifdef __EMSCRIPTEN__
    // The hero's query is only /videos; extras_request (info, credits, related
    // and images) stays reserved for the detail page.
    extras_hero_trailer_request(ci->imdb,
                              ci->kind[0] ? !strcmp(ci->kind, "series") : 0,
                              ci->tmdb);
#endif
    // IMDb requires a Referer, which no browser lets you set (and its CORS only
    // accepts imdb.com): on Samsung only via the recommendations service
    // (#136).
    if ((!trailer_source_tizen() || trailer_source_imdb_tizen()) && trailer_source_imdb_mute()) trailer_imdb_request_kind(ci->imdb, ci->kind[0] ? !strcmp(ci->kind, "series") : -1);
  } else {
    elapsed = now - heroTrailerSince;
#ifdef __EMSCRIPTEN__
    // The worker has its own retry window. Calling here is cheap and idempotent
    // while the same source can still arrive; after a transient failure, the
    // cooldown lets the same work try again without depending on a spotlight
    // change.
    if (!heroTrailerTried)
      extras_hero_trailer_request(ci->imdb,
                                ci->kind[0] ? !strcmp(ci->kind, "series") : 0,
                                ci->tmdb);
#endif
    // An element stuck buffering must not freeze Home. Closing here also
    // invalidates the old source before the next art comes in.
    if (trailer_is_open() && !trailer_playing() && heroTrailerPreparingUntil &&
        (Sint32)(now - heroTrailerPreparingUntil) >= 0) {
      printf("[trailer] hero: not playing after %d ms (%s, state %d), %s\n",
             NV_TRAILER_HERO_PREPARES_MS, trailer_source_name(heroTrailerWhich),
             trailer_state(),
             heroTrailerSource == 1 && trailer_source_after(trailer_source_setting(), trailer_source_tizen(), TRF_APPLE)
               ? "tries the next source" : "gives up");
      fflush(stdout);
      trailer_close();
      heroTrailerPreparingUntil = 0;
      heroTrailerFade = 0.0f;
      if (heroTrailerSource == 1) {
        heroTrailerAppleFailed = 1;
        heroTrailerTried = 0; // the next attempt may be YouTube
      } else {
        heroTrailerTried = 1;
        heroTrailerSource = 3;
      }
    }
  }
  // trailer_update closes the element that got an error after this step;
  // consuming the mark on the next frame turns only an Apple error into the
  // fallback. A normal close (ended/Back) never falls to YouTube.
  if (heroTrailerSource == 1 && !trailer_is_open() && trailer_failed() && !heroTrailerAppleFailed) {
    printf("[trailer] hero: apple gave an error, %s\n",
           trailer_source_after(trailer_source_setting(), trailer_source_tizen(), TRF_APPLE)
             ? "tries the next source" : "fixed source, art stays");
    fflush(stdout);
    heroTrailerAppleFailed = 1;
    heroTrailerTried = 0;
    heroTrailerPreparingUntil = 0;
    heroTrailerFade = 0.0f;
  }
  elapsed = now - heroTrailerSince;
  if (ready && ci && ci->imdb[0] && heroTrailerItem == heroCurrent &&
      !trailer_is_open() && !heroTrailerTried && !opening_busy() &&
      now - heroTrailerSince >= NV_TRAILER_HERO_WAIT_MS) {
    // THE ORDER is the "Trailer source" setting's (trailer_source.h).
    // Automatic:
    // Apple (matted HLS) before IMDb (MP4 with bars, LG) or YouTube (id from
    // TMDB's lean search, Samsung); a fixed source is the only one tried.
    //
    // APPLE GETS THE WHOLE WINDOW (up to NV_TRAILER_HERO_MAX_WAIT_MS) before
    // the next one, on Samsung too. Before, with a YouTube id in hand, the hero
    // opened it at 1.2 s if Apple hadn't answered yet — and Apple's answer now
    // includes downloading the master to choose the variant (trailer_apple.c,
    // variantMedia), ~0.3 s more. On the emulator that gave YouTube at 90.1 s
    // and Apple ready at 90.4 s; the YouTube embed didn't produce `playing` in
    // 3.5 s (on the TV it falls into "Video player configuration error",
    // #82/#86), and the good trailer was left out. Once the window passes,
    // whoever didn't answer counts as "no trailer" and the queue moves on
    // (trailer_source_choose gives way to whoever answered empty).
    TrailerCandidates c;
    TrailerDecision d;
    const char *u = NULL;
    int which = 0, won = elapsed >= NV_TRAILER_HERO_MAX_WAIT_MS;
    memset(&c, 0, sizeof c);
    c.apple = trailer_apple_url(ci->imdb);
    c.appleAnswered = trailer_apple_answered(ci->imdb) || won;
    c.appleFailed = heroTrailerAppleFailed;
    if ((!trailer_source_tizen() || trailer_source_imdb_tizen()) && trailer_source_imdb_mute()) {
      c.imdb = trailer_imdb_url(ci->imdb, NULL);
      c.imdbAnswered = trailer_imdb_answered(ci->imdb) || won;
    } else c.imdbAnswered = 1;
#ifdef __EMSCRIPTEN__
    // NO YOUTUBE IN THE SAMSUNG SPOTLIGHT (#136). The embed iframe costs
    // seconds of main thread on this TV — AU7000 log: raf-max=1034 ms,
    // longtask-max=934 ms attributed to the iframe, FPS=6.7 — and then falls
    // into error 153 ("Video player configuration error") and the hero closes
    // without `playing` at 6.5 s. The spotlight changes on every arrow: the
    // worst place for it. Here only <video> (Apple, IMDb); YouTube stays on the
    // title page. The TMDB list is still requested (heroTrailerYoutube), but
    // not opened.
    (void)heroTrailerYoutube;
    c.youtube = NULL;
    c.youtubeAnswered = 1;
#else
    c.youtubeAnswered = won;
#endif
    d = trailer_source_choose(trailer_source_setting(), trailer_source_tizen(), &c, &u, &which);
    if (d == TRF_WAIT && !won) goto trailer_hero_end;
    if (d == TRF_OPENS && u) {
      // 1 = Apple (its error frees ONE attempt of the next source), 2 = the
      // last in the queue (YouTube or IMDb: its error/deadline is the end).
      // LG's IMDb counted as 1, and its error reopened IMDb itself in a loop.
      int last = which != TRF_APPLE;
      heroTrailerTried = 1;
      heroTrailerSource = last ? 2 : 1;
      heroTrailerWhich = which;
      heroTrailerPreparingUntil = heroTrailerDeadlinePrep(now);
      trailer_open(u, heroArtRect, 0, 0);
      // trailer_open is void for compatibility with the native player; in the
      // browser it may still refuse creation (missing canvas). Treating that as
      // a source error avoids leaving the attempt marked forever.
      if (!trailer_is_open()) {
        heroTrailerPreparingUntil = 0;
        if (last) {
          heroTrailerTried = 1;
          heroTrailerSource = 3;
        } else {
          heroTrailerAppleFailed = 1;
          heroTrailerTried = 0;
          heroTrailerFade = 0.0f;
        }
      }
    } else {
      // No source after the budget, let the art and the carousel carry on.
      printf("[trailer] hero: no source in %u ms (setting %d, apple %s), art stays\n", elapsed,
             trailer_source_setting(),
             heroTrailerAppleFailed ? "failed" : trailer_apple_answered(ci->imdb) ? "no trailer" : "no reply");
      fflush(stdout);
      heroTrailerTried = 1;
      heroTrailerSource = 3;
      heroTrailerFade = 0.0f;
    }
  }
trailer_hero_end:
  { float target = (heroTrailerItem >= 0 && heroTrailerItem == heroCurrent &&
                  trailer_is_open() && !trailer_full() && trailer_image()) ? 1.0f : 0.0f;
    if (trailer_swapping()) heroTrailerFade = 0.0f;   // sound swap: art, not black
    heroTrailerFade = anim_spring(heroTrailerFade, target, dt, NV_SPRING_SCROLL); }
  posterTrailerStep(top, dt, now);
}

static float  titleRowA[MAX_ROW];    // row title brightness (spring) ...
static Uint32 titleRowEm[MAX_ROW];   // ... and when it was last drawn

// Splits "Name - Type" when the last piece is a catalog type. 1 when it did.
static int splitRowKind(const char *title, char *name, size_t nn, char *kindOut, size_t nk) {
  static const char *const KINDS[] = { "Filme", "Filmes", "S\xc3\xa9rie", "S\xc3\xa9ries",
                                       "Movie", "Movies", "Series", "TV Show", "TV Shows", "TV" };
  const char *last = NULL;
  for (const char *p = title ? strstr(title, " - ") : NULL; p; p = strstr(p + 3, " - ")) last = p;
  if (!last || last == title) return 0;
  for (size_t i = 0; i < sizeof KINDS / sizeof *KINDS; i++) {
    if (strcmp(last + 3, KINDS[i])) continue;
    snprintf(name, nn, "%.*s", (int)(last - title), title);
    snprintf(kindOut, nk, "%s", last + 3);
    return 1;
  }
  return 0;
}

// The tall row, over everything there is of Home.
static void tallDraw(Uint32 now) {
  const int r = tallAt();
  const Row *t = &rows[r];
  const int col = tallCol(r);
  const CatItem *c;
  const char *art = coming_art(col), *below = "";
  char name[96], kind[32] = "";
  GfxRect card;
  int k = r + 1;
  while (k < nRows && focus.nColumns[k] < 1) k++;
  if (k < nRows) below = splitRowKind(rows[k].title_text, name, sizeof name, kind, sizeof kind) ? name : rows[k].title_text;
  coming_draw(now, col, below, kind, r, pointerCard, tallY * NV_SCREEN_H);
  if (!tallFocus()) return;
  if (art[0]) live_color_set(art, LIVE_COLOR_HOME);
  heroShade = 1.0f;
  c = cat_item_exact(rowItemIndex(t, col));
  hasItemFocus = c != NULL;
  if (!c) return;
  if (!coming_card(col, &card, &art)) card = (GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  itemFocus.idx_ = rowItemIndex(t, col);
  itemFocus.rect = card;
  itemFocus.art_img = art;
  itemFocus.title_text = c->title_text;
  itemFocus.genre_name = c->genre_name;
  itemFocus.meta = c->meta;
}

void home_draw(Uint32 now) {
  // Something in this frame's update changed the catalog after the rows were built.
  if (rowsRev != cat_revision()) syncRows();
  // THE FOCUSED POSTER'S RIM is the person's setting, and it lives in
  // GFX_CARD's shader (it's not a rectangle drawn on top): so it goes through a
  // module variable, once per frame, and not on every call.
  gfx_border_focus_current = settings_border_focus() ? 1.0f : 0.0f;
  drawBg();
  float pd = detail_progress();
  const int tall = tallAlone() && !homeHolding(now);
  if (tall) tallDraw(now);
  else if (settings_hero_on()) {
    // One row at a time: no pictures of titles that only happened to come first. The one of
    // Tonight comes up with its row.
    static float shown; static Uint32 at;
    int hold = oneRow() && homeHolding(now);
    shown = hold ? 0.0f : !at || now - at > 1000u || settings_animations_reduced() ? 1.0f : anim_ramp(shown, 1.0f, (float)(now - at) / 1000.0f, 420.0f);
    at = now ? now : 1u;
    if (!hold) drawHero(now, pd);
    if (!hold && shown < 1.0f) gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, 0.02f, 0.02f, 0.025f, 1.0f - anim_smooth(shown));
  }
  if (settings_hero_on())
    if (!oneRow()) pointer_target(0, 0, NV_SCREEN_W, shelfTop() - 96, pointerHero, NULL, 0, 0);

  // DETAIL OPENING: the rows GO DOWN and fade; the background art stays.
  //
  // It's the movement the owner described — "only the posters go down and keep
  // the background". The detail page no longer flies from the card: its art
  // comes in full screen gaining opacity, so what the eye follows is the rows
  // leaving. Going down 8% of the screen height is enough to read as leaving
  // without the last row vanishing too early.
  //
  // `pd` comes from the SAME spring the detail page uses to draw
  // (detail_progress), not its own clock: two clocks would get out of sync and
  // Home would leave early or late relative to the incoming art.
  float descent = pd * NV_SCREEN_H * 0.08f;
  if (pd >= 0.996f) return;   // detail settled: nothing of Home shows

  // ROWS VIEWPORT. `.home-modern-rows-viewport` (components.css:6929) is an
  // absolute block with bottom:0, height 52% and overflow-y:auto — i.e. the
  // rows scroll WITHIN the bottom 52% and what rises past it is CLIPPED. The
  // port drew the rows loose over the whole screen, and that's why the row
  // going out the top showed across the hero block instead of vanishing. The
  // hero doesn't scroll: only its content changes with focus.
  if (homeHolding(now)) {
    // Three dots breathing in turn, and the word: the rows are coming.
    float x = settings_content_x(), yy = shelfTop() - scrollY + 10.0f + descent;
    if (settings_style16()) {
      // 1.6: the SHAPE of the rows that are coming, shimmering, not a word.
      left_row(x, yy, NV_CARD_W, NV_CARD_H, 24.0f, 9, 14.0f, 0.9f);
      left_row(x, yy + NV_CARD_H + 110.0f, NV_CARD_W, NV_CARD_H, 24.0f, 9, 14.0f, 0.6f);
    } else {
    TxtLine t = txt_line(TXT_COND_HERO_META, i18n("Loading"), 200, 203, 210, 255);
    txt_draw_alpha(t, x, yy, 0.85f);
    for (int k = 0; k < 3; k++) {
      float phase = (float)((now / 6u + (Uint32)k * 60u) % 300u) / 300.0f;
      float a = 0.25f + 0.75f * (0.5f + 0.5f * sinf(phase * 6.2832f));
      gfx_color((GfxRect){ x + t.w + 14.0f + k * 16.0f, yy + t.h * 0.5f - 4.0f, 8.0f, 8.0f },
              0.5f, 1.0f, 1.0f, 1.0f, a);
    }
    }
    gfx_opacity_group = 1;
    gfx_border_focus_current = 1.0f;
    return;
  }
  gfx_crop(0, shelfTop()-96, NV_SCREEN_W, NV_SCREEN_H - shelfTop()+96);
  float y = shelfTop() - scrollY + descent;
  // The rows are there again when the focus leaves the tall one: nothing comes in card by card.
  if (tall) rowsViewsEm = now ? now : 1u;
  // NO ROWS. It's not startup (there Home shows the package's or the cache's
  // catalog): it's the case where the person turned them all off in Settings.
  // With no text, the hero alone with the rest of the screen empty reads as a
  // freeze — and they'd have no way to guess it was they who erased Home.
  if (nRows < 1) {
    float tx = settings_content_x();
    TxtLine t = txt_line(TXT_COND_ROW_TITLE, "No active rows", 240, 241, 245, 255);
    txt_draw(t, tx, shelfTop());
    txt_block(TXT_COND_CAPTION,
              "Turn rows on in Settings › Home › Edit Home rows.",
              183, 186, 194, tx, shelfTop() + t.h + 14.0f,
              NV_SCREEN_W - tx - NV_HOME_SAFE_RIGHT, 34, 1, 2);
  }
  // CASCADING ENTRANCE. Re-enters when the rows were off screen for a while —
  // BUT NOT on returning from the detail page: there they already rise back via
  // the detail page's own spring (`descida`), and two animations on the same
  // gesture would get out of sync.
  // Nor under a page fade: the whole Home is already coming in with it.
  int reenters = (!rowsViewsEm || now - rowsViewsEm > 1500u) && pd <= 0.001f && !app_snap_active();
  int orderRow = 0;
  rowsViewsEm = now ? now : 1u;
  // THE FOCUS LIGHT: one sweep per new focus, none with the key held.
  float sweepFocus = reveal_sweep(&revSweep,
                                 focusHero ? -1 : focus.row * (CAT_MAX+1) + focus.column, now);
  for (int r = 0; r < nRows && !tall; r++) {
    KindRow kind = rows[r].kind;
    if (oneRow() && focus.nColumns[r] < 1) continue;   // focus jumps over it: no page
    float fade=anim_clamp((y-(shelfTop()-80))/80,0,1);
    fade = fade*fade*(3-2*fade);
    // By position alone, a row coming down on a quick Up crosses the whole ramp
    // in one frame. On its way in it takes at least 100 ms.
    { static float shown[MAX_ROW];
      static Uint32 em[MAX_ROW];
      Uint32 ago = now - em[r];
      if (em[r] && ago < 100u && !settings_animations_reduced() && fade > shown[r] + (float)ago / 100.0f)
        fade = shown[r] + (float)ago / 100.0f;
      shown[r] = fade; em[r] = now ? now : 1u; }
    gfx_opacity_group = fade;
    const float groupRow = gfx_opacity_group;
    { int n = rows[r].n;
      int visible = y < NV_SCREEN_H && y + headRow(r) + heightRow(r) > shelfTop() - 96;
      // A row that just got items (the catalog arrived) or the return after an
      // absence. Only the VISIBLE ones: the ones below will already be settled
      // when focus gets down to them.
      if (n > 0 && visible && (reenters || rowNBefore[r] == 0))
        rowEntersEm[r] = now + (Uint32)(orderRow * NV_ENTERS_ROW_MS);
      else if (!visible)
        rowEntersEm[r] = 0;
      if (visible && n > 0) orderRow++;
      rowNBefore[r] = n;
      // Settled for good: zero so the card asks for free.
      if (rowEntersEm[r] && (Sint32)(now - rowEntersEm[r]) >
          (Sint32)(NV_ENTERS_MS + NV_ENTERS_STEP_MS * NV_ENTERS_MAX_COL + 40))
        rowEntersEm[r] = 0;
      gfx_opacity_group = groupRow * reveal_enters(rowEntersEm[r], 0.0f, now); }
    float lw = widthRow(r);
    float lh = heightRow(r), step = stepRow(r);
    float artH = lh;
    // `y` is the top of the row header; cards start after the title. Separating
    // the two stops the next row's title from being drawn over the previous
    // one's art when the row has tall cards.
    float cardY = y + headRow(r);

    int landscape = editorial(kind) || ((kind != ROW_CONTINUE) && settings_posters_landscape());
    int labelOutside = hasLabel(kind);
    if (y < NV_SCREEN_H + 200 && y + headRow(r) + lh > -200) {
      // `catalogTypeSuffixEnabled`. formatCatalogRowTitle (homeUtils.js:62)
      // does `if (!showTypeSuffix) return base;` — returns the capitalized name
      // and that's it. Here the suffix is removed at DRAW time and not in
      // discovery, otherwise the preference would only apply after the network
      // brought the catalogs again — i.e. only on the next startup.
      const char *rotRow = rows[r].title_text;
      char noSuffix[96];
      if (!settings_suffix_kind() && rotRow) {
        const char *cut = strstr(rotRow, " - ");
        const char *last = NULL;
        while (cut) { last = cut; cut = strstr(cut + 3, " - "); }
        if (last && (!strcmp(last + 3, "Filme") || !strcmp(last + 3, "S\xc3\xa9rie")
                       || !strcmp(last + 3, i18n("Filme")) || !strcmp(last + 3, i18n("S\xc3\xa9rie")))) {
          size_t n = (size_t)(last - rotRow);
          if (n >= sizeof noSuffix) n = sizeof noSuffix - 1;
          memcpy(noSuffix, rotRow, n);
          noSuffix[n] = 0;
          rotRow = noSuffix;
        }
      }
      // "Popular - Movie": the name in white and the type beside it in grey,
      // instead of one string of a single weight with a dash in the middle.
      char rowName[96], rowKind[32];
      rowKind[0] = 0;
      if (settings_style16() && splitRowKind(rotRow, rowName, sizeof rowName,
                                              rowKind, sizeof rowKind))
        rotRow = rowName;
      TxtLine tl = txt_line_cut(TXT_COND_ROW_TITLE, rotRow, 245, 246, 249, 255,
                                    NV_SCREEN_W - settings_content_x() - 180);
      // Titles of the rows the focus is not in step back, on a spring.
      { float want = (settings_style16() && (settings_focus_darkens() || oneRow()) &&
                      (focusHero || focus.row != r)) ? 0.0f : 1.0f;
        if (titleRowEm[r] == 0) titleRowA[r] = want;
        titleRowA[r] = anim_spring(titleRowA[r], want,
                                   titleRowEm[r] ? (float)(now - titleRowEm[r]) / 1000.0f : 0.0f,
                                   NV_SPRING_FOCUS);
        titleRowEm[r] = now; }
      const float rest = oneRow() ? 0.45f : 0.62f;
      const float aTitle = rest + (1.0f - rest) * titleRowA[r];
      txt_draw_alpha(tl, settings_content_x(), y, aTitle);
      if (rowKind[0]) {
        TxtLine tk = txt_line(TXT_COND_ROW_TITLE, rowKind, 139, 142, 150, 255);
        txt_draw_alpha(tk, settings_content_x() + tl.w + 14.0f, y, aTitle);
      }
      if(kind==ROW_SOCIAL) {
        const char *brand=extras_path_brand_name("trakt_wordmark");
        GLuint logo=tex_get(brand);float ap=logo?tex_aspect(brand):2.66f;
        if(ap<=0)ap=2.66f;
        if(logo)gfx_rect((GfxRect){settings_content_x()+tl.w+18,y+(tl.h-30)*.5f,30*ap,30},
                         logo,GFX_BRAND,0,0,0,0,.95f,.93f,.94f,1);
      }
      if(!strncmp(rows[r].catId,"ai_",3)) {
        TxtLine ai=txt_line(TXT_COND_HERO_META,"AI-powered",183,192,219,255);
        txt_draw(ai,settings_content_x()+tl.w+22,y+(tl.h-ai.h)*.5f);
      }
      if (focus.row == r && !focusHero) {
        char pos[32];
        // On the Schedule row the count is of what is to come.
        const int past = rows[r].schedule ? rows[r].agPast : 0;
        if (focus.column < past) snprintf(pos, sizeof pos, "%s", i18n("Watched"));
        else if (focus.column < rows[r].n)
          snprintf(pos, sizeof pos, "%d / %d", focus.column + 1 - past,
                   rows[r].listContinues ? rows[r].total : rows[r].n - past);
        else snprintf(pos, sizeof pos, "See all");
        // DARK PILL BEHIND THE COUNTER. The row below runs over the spotlight
        // art, and grey 186 straight over a light background vanished — the "See
        // all" at the end of the row became a loose "all" on the C9 (22/09,
        // light One Night Only art). The veil only darkens the left, where the
        // title lives; on the right the art arrives almost raw.
        char posTr[32];
        snprintf(posTr, sizeof posTr, "%s", focus.column < rows[r].n ? pos : i18n(pos));
        TxtLine lp = txt_line(TXT_COND_HERO_META, posTr, 238, 240, 245, 255);
        // Not rasterized yet: the count that was there stays one more frame. An
        // empty pill blinked on every step of the row.
        { static char posShown[32];
          if (lp.w > 0) snprintf(posShown, sizeof posShown, "%s", posTr);
          else if (posShown[0]) lp = txt_line(TXT_COND_HERO_META, posShown, 238, 240, 245, 255); }
        float px = NV_SCREEN_W - NV_HOME_SAFE_RIGHT - lp.w, py = y + (tl.h - lp.h)*.5f;
        gfx_color((GfxRect){ px - 16.0f, py - 6.0f, lp.w + 32.0f, lp.h + 12.0f }, 0.5f,
                0.04f, 0.045f, 0.055f, 0.62f);
        txt_draw(lp, px, py);
      }
      if (rows[r].tall) { y += pitchRow(r); continue; }   // its pictures are the whole screen
      if (kind == ROW_CATALOGS) {
        drawShortcuts(r, cardY);
        y += pitchRow(r);
        continue;
      }

      // "SEE ALL" CARD at the end of the row. Drawn before the poster loop so
      // it doesn't inherit its variables; it's not a title and uses no art.
      //
      // MEASURED on the web (.home-seeall-card-inner): a 2 px frame in
      // rgba(255,255,255,0.12) over rgba(255,255,255,0.06), arrow and label
      // stacked and centered. Focused, the frame lights up.
      if (rows[r].seeAll) {
        int c = rows[r].n;
        float f = (*cardFocus(r,c));
        float esc = 1.0f + scaleOf(kind) * f;
        float w = lw * esc, h = artH * esc;
        float cx = settings_content_x() + c * step - scrollX[r] + lw * 0.5f;
        float cy = cardY + artH * 0.5f;
        if (cx > -lw * 1.5f && cx < NV_SCREEN_W + lw) {
          float px = cx - w * 0.5f, py = cy - h * 0.5f;
          // Focus can enlarge the card. On 4:3 it can't rise over the row
          // title; the expansion goes downward, keeping the reference's visual
          // separation.
          if (kind == ROW_HIGHLIGHT_SQUARE && py < cardY) py = cardY;
          float radius = radiusOf(w, h);
          GfxRect r0 = { px, py, w, h };
          targetCard(px, py, w, h, r, c);
          float lum = 0.06f + 0.10f * f;
          gfx_color(r0, radius, 1, 1, 1, lum);
          gfx_rect(r0, 0, GFX_RING, 0, 2.0f / h, 0, radius,
                   1, 1, 1, (0.12f + 0.70f * f));
          { TxtLine ls = txt_line(TXT_TITLE2, "\xe2\x86\x92",
                                    236, 237, 242, 255);
            TxtLine lr = txt_line(TXT_COND_ROW_TITLE, "See all",
                                    190, 194, 203, 255);
            float block = ls.h + 14.0f + lr.h;
            float by = py + (h - block) * 0.5f;
            txt_draw_alpha(ls, px + (w - ls.w) * 0.5f, by, 0.95f);
            txt_draw_ink(TXT_COND_ROW_TITLE, "See all", 0.0f, 194, 255, f,
                         px + (w - lr.w) * 0.5f, by + ls.h + 14.0f, 1.0f); }
        }
      }

      if (rows[r].schedule) drawTrackSchedule(r, y + headRow(r) - AG_TRACK_H, lw, step);
      // One fade-in per row, once ALL its cards are answered: badges never
      // trickle in card by card (available.h).
      const float availAlpha = lineAvailAlpha(r, now);
      rowGlideLook(r, now);
      for (int pass = 1; pass < 2; pass++) {
        int first,end_pos;
        cardWindow(r,rows[r].n,&first,&end_pos);
        for (int c = first; c < end_pos; c++) {
          float f = (*cardFocus(r,c));
          if (pass == 0 && f < 0.01f) continue;
          float esc = 1.0f + scaleOf(kind) * f;
          float w = lw * esc, h = artH * esc;
          // EXPANSION AT REST. `abre` is only nonzero on this row's focused
          // card; the ones AFTER it are pushed by the same amount.
          //
          // The height doesn't enter the math: in the reference it doesn't
          // change, and the card only grows to the right from a still left
          // edge.
          float opens = expOf(r, c);
          float widthIsOpen = artH * esc * NV_EXP_ASPECT;
          // Cascade: delay by the VISIBLE column, not the absolute one — a row
          // scrolled to column 20 comes in from the screen's first card.
          float enters = 1.0f;
          if (rowEntersEm[r]) {
            int c0 = step > 0.0f ? (int)(scrollX[r] / step) : 0;
            int order = c - c0;
            if (order < 0) order = 0;
            if (order > NV_ENTERS_MAX_COL) order = NV_ENTERS_MAX_COL;
            enters = reveal_enters(rowEntersEm[r], order * NV_ENTERS_STEP_MS, now);
          }
          float fresh, slides = rowGlide(r, c, now, &fresh) * step;
          gfx_opacity_group = groupRow * enters * fresh;
          if (rows[r].schedule && c < rows[r].agPast) gfx_opacity_group *= 0.55f + 0.45f * f;   // over: it steps back
          float pushes = 0.0f;
          // The push is measured on the open card WITH its focus scale, not
          // at scale 1: the open card measures artH*escF*16/9 and the push
          // counted artH*16/9 — missing (escF-1)*artH*16/9 ≈ 40 px, and the
          // right neighbour ended up under the open one ("some cards when they
          // open sit on top of the other", 20/09/2026). With the neighbour
          // pushed by the right amount only the normal slack of a focused card
          // is left.
          pushes = pushesExp(r, c, lw, artH);
          if (opens > 0.0f) w = lw * esc + (widthIsOpen - lw * esc) * opens;
          float cx = settings_content_x() + c * step - scrollX[r] + lw * 0.5f
                   + pushes + slides + (w - lw * esc) * 0.5f;
          // No lift: on the web the focused card doesn't move. The only
          // displacement here is the entrance cascade, and only while it lasts.
          float cy = cardY + artH * 0.5f + (1.0f - enters) * NV_ENTERS_DY;
          if (cx < -lw * 1.5f || cx > NV_SCREEN_W + lw) continue;
          float px = cx - w * 0.5f, py = cy - h * 0.5f;
          // Focus can enlarge the card. On 4:3 it can't rise over the row
          // title; the expansion goes downward, keeping the reference's visual
          // separation.
          if (kind == ROW_HIGHLIGHT_SQUARE && py < cardY) py = cardY;

          if (pass == 0) {
            // No shadow. It existed to separate the card from the background,
            // but over colored art it becomes a dark halo around the focused
            // item — and the
            // device doesn't have that: there focus is marked by scale and
            // brightness.
            (void)f;
            continue;
          }
          targetCard(px, py, w, h, r, c);

          const int idxCat = rowItemIndex(&rows[r], c);
          if(kind==ROW_TOP10 && rows[r].stackN) {
            // No backing plate: the stacked posters already form the card.
            int count=rows[r].stackN<6?rows[r].stackN:6;
            for(int k=0;k<count;k++) {
              const CatItem *it=cat_item_exact(idxCat+k);if(!it)continue;
              GfxRect pr={px+20+k*78,py+18,178,h-72};
              const char *pa=art_by_format(it,0);
              GLuint tx=pa?tex_get_larg(pa,178):0;
              if(tx){gfx_tex_aspect_current=tex_aspect(pa);gfx_rect(pr,tx,GFX_CARD,0,0,0,.055f,1,1,1,1);gfx_tex_aspect_current=0;}
              else drawArtMissing(pr,.055f,it,1);
            }
            txt_draw(txt_line(TXT_COND_CAPTION,"TOP 100   ·   Explore the first 10",242,235,248,255),px+24,py+h-42);
            if(focus.row==r)hasItemFocus=0;
            continue;
          }
          if(kind==ROW_SOCIAL && rows[r].ini<0) {
            GfxRect b={px,py,w,h};
            gfx_color(b,.055f,.115f,.09f,.15f,1);
            if(f>.01f)gfx_rect(b,0,GFX_RING,0,.008f,0,.055f,.95f,.93f,.99f,f);
            txt_draw(txt_line_cut(TXT_COND_CALLOUT,"Among friends",240,234,248,255,w-48),px+24,py+24);
            txt_draw(txt_line_cut(TXT_COND_CAPTION,"No activity available right now.",195,183,211,255,w-48),px+24,py+91);
            txt_draw(txt_line_cut(TXT_COND_CAPTION,"Follow people on Trakt to discover more.",195,183,211,255,w-48),px+24,py+126);
            txt_draw(txt_line_cut(TXT_COND_CAPTION,"OK · Check connection",240,231,250,255,w-48),px+24,py+h-50);
            if(focus.row==r)hasItemFocus=0;
            continue;
          }
          const CatItem *cItem = cat_item_exact(idxCat);
          if(kind==ROW_SOCIAL && cItem) {
            if(focus.row==r)hasItemFocus=0;
            // Social activity needs context, not a second hero. No panel and no
            // outline: Home's neutral stage does the background work. The image
            // has a smaller editorial role, the work's thumbnail, while author
            // and action breathe directly on screen.
            const float contentTop=py+24.0f;
            const float contentBase=py+h-24.0f;
            const float artW=134.0f;
            const float artX=px+w-24.0f-artW;
            const char *thumbPath=cItem->poster[0]?cItem->poster:
                                  (cItem->backdrop[0]?cItem->backdrop:NULL);
            if(thumbPath){GLuint thumb=tex_get_larg(thumbPath,artW);
              if(thumb){GfxRect tr={artX,contentTop,artW,contentBase-contentTop};
                gfx_tex_aspect_current=tex_aspect(thumbPath);
                gfx_rect(tr,thumb,GFX_CARD,0,0,0,.055f,0,0,0,1);gfx_tex_aspect_current=0;
              }
            }
            // Larger avatar centered on the same vertical band as the art. The
            // shared axis gives the composition an editorial-card look, instead
            // of a loose avatar at the top and a separate thumbnail below.
            float d=120.0f, ax=px+24.0f, ay=py+(h-d)*.5f;
            GfxRect avatar={ax,ay,d,d};
            GLuint photo=cItem->socialAvatar[0]?tex_get_larg(cItem->socialAvatar,220):0;
            // Focus is a disc behind the image, never a stroke on top. That way
            // both circles share the same center and the rim stays uniform even
            // at the row's top edge.
            float pad=5.0f*f;
            if(f>.01f)gfx_rect(avatar,0,GFX_DISK,0,0,0,0,.96f,.96f,.98f,f);
            GfxRect core={ax+pad,ay+pad,d-pad*2,d-pad*2};
            gfx_rect(core,0,GFX_DISK,0,0,0,0,.15f,.16f,.18f,1);
            if(photo){gfx_tex_aspect_current=tex_aspect(cItem->socialAvatar);
              gfx_rect(core,photo,GFX_AVATAR,0,0,0,0,1,1,1,1);gfx_tex_aspect_current=0;}
            else {char initial[8]="?";const char *name_str=cItem->socialName[0]?cItem->socialName:cItem->country;
              if(name_str[0]){size_t z=1;while(z<4 && (name_str[z]&0xc0)==0x80)z++;memcpy(initial,name_str,z);initial[z]=0;}
              TxtLine l=txt_line(TXT_TITLE2,initial,235,236,240,255);txt_draw(l,ax+(d-l.w)*.5f,ay+(d-l.h)*.5f);}
            float tx=ax+d+24.0f,tw=thumbPath?artX-tx-24.0f:w-192.0f;
            TxtLine name_str=txt_line_cut(TXT_COND_CW_TITLE,cItem->socialName[0]?cItem->socialName:cItem->country,245,245,247,255,tw);
            txt_draw(name_str,tx,contentTop);
            TxtLine action=txt_line_cut(TXT_MINI,cItem->socialAction[0]?i18n(cItem->socialAction):cItem->provName,181,185,196,255,tw);
            txt_draw(action,tx,contentTop+38.0f);
            TxtLine title_text=txt_line_cut(TXT_COND_CW_META,cItem->title_text,228,231,239,255,tw);
            txt_draw(title_text,tx,contentTop+92.0f);
            TxtLine ep=txt_line_cut(TXT_MINI,cItem->season?cItem->direction:i18n("Filme"),181,185,196,255,tw);
            txt_draw(ep,tx,contentTop+130.0f);
            TxtLine source2=txt_line_cut(TXT_MINI,cItem->provName[0]?cItem->provName:"Trakt",155,161,174,255,tw);
            txt_draw(source2,tx,contentBase-14.0f);
            if(f>.1f){TxtLine see=txt_line(TXT_MINI,"View profile",235,237,244,255);txt_draw_alpha(see,tx,contentBase-40.0f,f);}
            continue;
          }
          const char *path_str = NULL;
          // A LANDSCAPE card asks for landscape art. On the web the landscape
          // card's poster comes from `landscapePoster` -> `background` ->
          // `backdrop` -> `poster` (homeScreen.js:3155), not the 2:3 poster —
          // using the portrait here would make the shader crop everyone's head to
          // fit 16:9. Open, the card shows the LANDSCAPE art: that's what it
          // opens for. The swap happens halfway, when the frame already has 16:9
          // width and the portrait would start being cropped badly.
          path_str = (kind == ROW_CONTINUE || kind == ROW_RET)
                      ? art_resume_of_item(cItem)
                      : art_by_identity(idxCat, opens > 0.5f || landscape);

          // `!focusHero` IS THE CONDITION THAT WAS MISSING HERE, and it's the
          // same defect the focus ring had already fixed ten lines above (line
          // 1747).
          //
          // With the spotlight focused, `foco` keeps pointing at row 0, column
          // 0 — it isn't reset, so going down returns the person to where they
          // left. This block runs AFTER the spotlight in the same frame (cards
          // are drawn below it), so it overwrote the itemFocus the spotlight
          // had just filled.
          //
          // Effect reported by the owner: "the hero always selects the first
          // movie, no matter which one shows". It was literal — OK always
          // opened the first card of the first row, because it was the last to
          // write itemFocus before app.c read it.
          if (!focusHero && focus_index(&focus, r, c)) {
            GfxRect here = { px, py, w, h };
            itemFocus.idx_ = idxCat;
            itemFocus.rect   = here;
            itemFocus.art_img   = path_str;
            itemFocus.title_text = cItem ? cItem->title_text : NULL;
            itemFocus.genre_name = cItem ? cItem->genre_name : NULL;
            itemFocus.meta   = cItem ? cItem->meta : NULL;
            hasItemFocus = 1;
          }
          // Requests by the card's REAL width: it's this row that multiplies.
          // With the single 640 ceiling each poster cost 2.4 MB and the cache
          // overflowed at ~40 textures, evicting what was still on screen.
          GLuint t = path_str ? tex_get_larg(path_str, w) : 0;
          // ART ARRIVING: only what was seen waiting fades in (reveal.h).
          float aArt = reveal_art(cardReveal(r,c), t != 0, now);
          // FOCUS RING: 4 px of #FFFFFF, OUTSIDE the art.
          //
          // It was 2 px of #f5f5f5, taken from the WEB app's `box-shadow`.
          // MEASURED on the reference device (TCL, same card, same row): 4
          // solid px of #FFFFFF, x 102->105 with no ramp. Ours measured 2 px
          // with antialias (#A1A1A2 -> #C6C6C7 -> #E3E3E4 -> #F3F3F3) and the
          // ramp already went into the art.
          //
          // At 3 m away, 2 px soft grey versus 4 px solid white is the
          // difference between seeing where you are and hunting for focus on
          // screen. The same value appears on the episode card and detail
          // button in the reference:
          // it's ONE number for the whole app (NV_DETW_RING was already 4 and
          // only used on the detail page).
          float radius = radiusOf(w, h);
          GfxRect lit = { px, py, w, h };
          // THE EDGE OF LIGHT (eyes.h) replaces the frame and the halo, not the shadow.
          int edge = f > 0.01f && eyes_card(lit, radius, f, 0.0f);
          // 1.6 FOCUS GLOW (Settings > Look > Focus glow): a soft
          // shadow under the focused card plus a halo in the accent colour
          // (the live art colour with the dynamic theme). Two GFX_SHADOW quads
          // for ONE card, so the fill cost is a fraction of a screen.
          if (f > 0.01f && settings_focus_glow()) {
            float ar, ag, ab; settings_accent(&ar, &ag, &ab);
            float g = h * 0.14f;
            GfxRect shadow = { px - g * 0.6f, py + g * 0.5f, w + g * 1.2f, h + g * 1.1f };
            gfx_rect(shadow, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, 0, 0, 0, 0.55f * f);
            GfxRect halo = { px - g, py - g, w + g * 2.0f, h + g * 2.0f };
            if (!edge) gfx_rect(halo, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.30f * f);
          }
          if (edge) eyes_card(lit, radius, f, 1.0f);
          if (f > 0.01f && !edge && settings_border_focus()) {
            GfxRect border = { px - NV_RING_FOCUS, py - NV_RING_FOCUS,
                              w + NV_RING_FOCUS * 2, h + NV_RING_FOCUS * 2 };
            float ar, ag, ab; settings_accent(&ar, &ag, &ab);
            // OUTER RADIUS = poster radius + ring thickness, in pixels,
            // normalized by the BORDER's shorter side. Passing the poster's
            // `raio` directly gave an outer corner tighter than the inner one —
            // the "ugly corners" in the owner's photo (21/09/2026); it's the
            // math the collections row already did.
            { float smaller = w < h ? w : h;
              gfx_color(border, (radius * smaller + NV_RING_FOCUS) / (smaller + 2 * NV_RING_FOCUS),
                      ar, ag, ab, f); }
          }
          GfxRect card = { px, py, w, h };
          // 1.6 dimming of unfocused cards, as a TINT inside the card shader
          // (frame-time pass, 1.6.14): the old dark veil was one more
          // card-sized quad per card, ~0.8 screens of extra fill on Home.
          float inkOutside = 1.0f - NV_DARKENS_OUTSIDE * darkenFocus * (1.0f - f);
          // WATCHED TITLES STEP BACK (Nuvio Arc's "Dimmed"): what is left to see
          // stands out in the row. The focus brings the full picture back.
          if (cItem && kind != ROW_CONTINUE && kind != ROW_RET &&
              settings_watched_dim() && cat_item_watched(cItem))
            inkOutside *= 1.0f - 0.45f * (1.0f - f);
          // CARD WITHOUT ART: solid surface, not emptiness. Without this the
          // card was the background color — MEASURED: #242429 over #252629,
          // difference of (1,2,0), contrast 1.0:1. It was literally invisible,
          // and that was the origin of the complaint "not all posters show up":
          // they showed, in the exact tone of the background. The reference
          // draws #2C2C2C in the exact box.
          if (t) {
            // NO OSCILLATING PARALLAX on the focused card.
            //
            // There was a sin/cos of the clock here shifting the focused card's
            // art forever — a tvOS-style "breathing". The reference DOESN'T
            // have it, and the proof is direct: the device's screenrecord only
            // writes a frame when something changes on screen, and after
            // navigation settled it went 1.8 s and 2.4 s WITHOUT EMITTING A
            // SINGLE FRAME, in two different recordings. A truly still screen,
            // not "almost".
            //
            // Besides not existing there, it was the worst kind of animation
            // for this
            // GPU: it forced redrawing the whole row every frame forever, and
            // the dominant cost here is fill rate.
            // The 4:3 variant must fill the whole frame. GFX_CARD has a contain
            // fallback for posters served by landscape catalogs; here the shape
            // was already chosen as editorial, so the cover crop is intentional
            // and limited to this option.
            gfx_card_force_cover_current = kind == ROW_HIGHLIGHT_SQUARE ? 1.0f : 0.0f;
            gfx_tex_aspect_current = tex_aspect(path_str);
            // The skeleton stays underneath only while the art fades in: one
            // card-sized draw for ~220 ms, and then none.
            if (aArt < 0.999f)
              gfx_color(card, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G,
                      NV_COLOR_SKELETON_B, 1.0f);
            // PORTRAIT <-> LANDSCAPE ART CROSSFADES while the card opens or
            // closes (abre 0.25..0.75) instead of flipping at 0.5: the flip
            // was a visible pop in the middle of the motion.
            if (opens > 0.25f && opens < 0.75f && !landscape && kind != ROW_CONTINUE &&
                kind != ROW_RET) {
              const char *pRet = art_by_identity(idxCat, 0);
              const char *pGave = art_by_identity(idxCat, 1);
              GLuint tRet = pRet ? tex_get_larg(pRet, w) : 0;
              GLuint tGave = pGave ? tex_get_larg(pGave, w) : 0;
              if (tRet && tGave && tRet != tGave) {
                float k = anim_smooth((opens - 0.25f) / 0.5f);
                gfx_tex_aspect_current = tex_aspect(pRet);
                gfx_rect(card, tRet, GFX_CARD, f, 0.0f, 0.0f, radius, inkOutside, inkOutside, inkOutside, aArt);
                t = tGave; path_str = pGave;
                gfx_tex_aspect_current = tex_aspect(pGave);
                aArt *= k;
              }
            }
            if (!focusHero && focus_index(&focus, r, c)) gfx_sweep_current = sweepFocus;
            // Trailer in the expanded poster: hole first, art fades over it.
            if ((opens >= 0.98f || (trailerNoExpand(r) && expWaited)) &&
                r == expRow && c == expColumn) {
              posterRect = card; posterRectEm = now;
              posterTex = t; posterTexAsp = tex_aspect(path_str); posterRadius = radius;
              if (posterFade > 0.005f && r == posterRow && c == posterCol) {
                gfx_hole_radius(card, radius);
                aArt *= 1.0f - posterFade;
              }
            }
            // The poster we just left: the video shows through the shrinking
            // card while the art fades back in over it.
            if (posterLeaving && posterFade > 0.005f && r == posterLeavesRow && c == posterLeavesCol) {
              gfx_hole_radius(card, radius);
              aArt *= 1.0f - posterFade;
            }
            gfx_rect(card, t, GFX_CARD, f, 0.0f, 0.0f,
                     radius, inkOutside, inkOutside, inkOutside, aArt);
            gfx_sweep_current = 0.0f;
            gfx_tex_aspect_current = 0.0f;
            gfx_card_force_cover_current = 0.0f;
          } else {
            // CARD WITHOUT ART: a SOLID, visible surface, not emptiness.
            //
            // Here it was #242429 (0.14,0.14,0.16) — MEASURED against the
            // background of the time, #252629: difference of (1,2,0), contrast
            // 1.0:1. The card existed and was literally invisible, and that was
            // the origin of the complaint "not all posters show up". They
            // showed, in the exact tone of the background, and the only sign
            // was the focus ring around an empty rectangle — which reads as
            // BROKEN, not as loading.
            //
            // The reference uses #2C2C2C over #0D0D0D: luminance ~22x the
            // background's, impossible to miss.
            //
            // LOADING IS NOT UNAVAILABLE. Until the cache says the art failed,
            // the card shows the skeleton with the light sweeping and the name;
            // "Art unavailable" is for when it really doesn't come.
            missingNoName = (kind == ROW_CONTINUE || kind == ROW_RET);
            if (path_str && !tex_failed(path_str)) drawLoading(card, radius, cItem);
            else drawArtMissing(card, radius, cItem, 1.0f);
            missingNoName = 0;
          }
          // WATCHED BADGE: white disc with a dark "v", in the poster's top
          // right corner. The reference has it and we had no indicator at all
          // on Home — without it you can't scan a row and see what's been
          // watched, which is the screen's main use.
          //
          // >= 90% is "watched", not 100%: almost nobody watches the credits,
          // and the player itself already rounds to the end when less than a
          // minute is left (player_end). Marking only at 100% would leave out
          // exactly what was just watched.
          //
          // MEASURED on the web (.title-watched-badge, components.css:4744): 34
          // px disc 14 px from the corner, background in the ACCENT COLOR
          // (--secondary-color), 28 px icon in on-secondary. FIXED size, not
          // proportional to the
          // card: it was `w * 0.16`, and on the open card (w ~730) it became a
          // 117 px disc — the "badge" the owner photographed and asked about.
          //
          // The "v" is the check.png icon (art/icones, with the .svg beside
          // it), not
          // two rectangles: gfx_rect doesn't rotate, and the two horizontal
          // strokes read as a dash "—", not a check. It's not visto.png: that's
          // an EYE, the detail page's "mark as watched" button, and on the 34
          // px disc it became an eye over the poster.
          // OR WATCHED ON TRAKT / THE ACCOUNT / MARKED HERE (cat_historico):
          // a movie watched years ago has no progress on this TV, and Roro's
          // The Dark Knight and Shawshank had no check though Trakt lists them
          // (2026-12-08). A series counts once every aired episode is watched
          // (trakt_watched.c). cat_item_watched also looks under the card's
          // TMDB id (TMDB-based rows key cards "tmdb:<n>").
          // Shared with Search, Discover and See all (card_label.c).
          if (cItem && kind != ROW_CONTINUE)
            card_watched_draw(cItem, px, py, w, 1.0f);

          // `cardDepthEnabled` plus the per-section switch: `cardDepthPosters`
          // on catalog rows, `cardDepthContinueWatching` on the first.
          drawDepth(card, radius);
          // 1.6: whatever is not in focus steps back a little (Settings >
          // Look > Dim what is not in focus). The veil follows
          // the card's own focus spring, so it eases instead of flipping.
          // Cards with art are dimmed by the tint above; only the artless
          // ones still need the veil.
          if (!t && darkenFocus > 0.01f && f < 0.99f)
            gfx_color(card, radius, 0, 0, 0, NV_DARKENS_OUTSIDE * darkenFocus * (1.0f - f));

          // --- posterLabelsEnabled ---------------------------------------
          // LANDSCAPE card: the label goes INSIDE the frame, over a gradient
          // covering 54% of the height, with 14 side inset and 12 from the base
          // (.home-poster-landscape-copy). PORTRAIT card: goes BELOW the poster,
          // in a 74-high block with 8 top padding (.home-poster-copy).
          // TONIGHT: why the card is here, under it, and how far it was watched.
          if (rows[r].tonight && cItem) {
            TxtLine tw = txt_line_cut(TXT_COND_CAPTION2, rows[r].tnText[c], 245, 246, 250, 255, w);
            txt_draw_alpha(tw, px, py + h + 14.0f, 0.55f + 0.45f * f);
            if (cItem->progress > 0 && cItem->progress < 90) {
              float ar, ag, ab, fx = px + 12.0f, fw = w - 24.0f, fy = py + h - 20.0f;
              settings_accent(&ar, &ag, &ab);
              gfx_rect(card, 0, GFX_VEIL, 0, 0, 0, radius, 0, 0, 0, 0.55f);
              gfx_color((GfxRect){ fx, fy, fw, 6.0f }, 0.5f, 1, 1, 1, 0.28f);
              gfx_color((GfxRect){ fx, fy, fw * (float)cItem->progress / 100.0f, 6.0f }, 0.5f,
                        ar, ag, ab, inkOutside);
            }
          }
          if (kind != ROW_CONTINUE && kind != ROW_RET && !editorial(kind) && !rows[r].tonight &&
              settings_labels_poster() && cItem) {
            const char *name_str = cItem->title_text[0] ? cItem->title_text : NULL;
            const char *sub  = cItem->genre_name[0] ? cItem->genre_name : NULL;
            if (landscape && name_str) {
              GfxRect veil = { px, py + h * (1.0f - NV_LAND_VEIL), w, h * NV_LAND_VEIL };
              gfx_rect(veil, 0, GFX_VEIL, 0, 0, 0, radius, 0, 0, 0, 0.80f);
              float maxW = w * NV_LAND_COPY_MAXW;
              float bx = px + NV_LAND_COPY_PAD;
              TxtLine tn = txt_line_cut(TXT_COND_CAPTION, name_str, 245, 246, 250, 255, maxW);
              if (sub) {
                TxtLine ts = txt_line_cut(TXT_MINI, sub, 200, 202, 210, 255, maxW);
                txt_draw_alpha(ts, bx, py + h - NV_LAND_COPY_BASE - ts.h, 0.85f);
                txt_draw_alpha(tn, bx,
                                   py + h - NV_LAND_COPY_BASE - ts.h - 4.0f - tn.h, 0.98f);
              } else {
                txt_draw_alpha(tn, bx, py + h - NV_LAND_COPY_BASE - tn.h, 0.98f);
              }
            } else if (labelOutside && name_str) {
              float bx = px + NV_POSTER_COPY_PADX;
              float by = py + h + NV_POSTER_COPY_PADT;
              float maxW = w - NV_POSTER_COPY_PADX * 2.0f;
              // 16/500 e 13/400 rgba(255,255,255,.7) — os corpos de
              // .home-poster-title e .home-poster-subtitle.
              TxtLine tn = txt_line_cut(TXT_COND_CAPTION2, name_str, 245, 246, 250, 255, maxW);
              txt_draw_alpha(tn, bx, by, 0.98f);
              if (sub && !oneRow()) {   // one row: the next row's name is right below
                TxtLine ts = txt_line_cut(TXT_MINI, sub, 255, 255, 255, 255, maxW);
                txt_draw_alpha(ts, bx, by + tn.h + 2.0f, 0.70f);
              }
            }
          }

          if(kind==ROW_TOP10) {
            char rank[8];snprintf(rank,sizeof rank,"%d",c+1);
            TxtLine number=txt_line(TXT_RANK,rank,240,241,245,255);
            TxtLine ink=txt_line(TXT_RANK,rank,16,17,20,255);
            float nx=px-12,ny=py+h-number.h-8;
            for(int dx=-2;dx<=2;dx+=2)for(int dy=-2;dy<=2;dy+=2)
              txt_draw(number,nx+dx,ny+dy);
            txt_draw(ink,nx,ny);
          }

          if (kind == ROW_CONTINUE || kind == ROW_RET)
            resume_draw(cItem, card, radius);

          // 4. SPOTLIGHT: title and metadata INSIDE the art, over a dark veil
          //   at the base — as Apple TV does. The title plays the role of the
          //   logo embedded in the key art, which we don't have (TMDB doesn't
          //   always have a logo; when it does, it goes here in place of the
          //   text).
          // OPEN CARD: veil at the base and the title's LOGO, as on the TCL.
          //
          // The logo and not the name written in the interface font: each
          // production has its own typography, and writing "The Pitt" in Inter
          // erases exactly what makes the title recognizable from afar. With no
          // logo in the catalog the card has only the art — better than a
          // generic name over it.
          // DECISION STRIP on the open card (owner's request, 20/09/2026:
          // "when the card opens, more info"). BOTTOM RIGHT corner, opposite the
          // logo, over the same veil: IMDb badge + rating, year/seasons and age
          // rating. Progress in course becomes a thread at the card's base.
          if (opens > 0.01f && cItem) drawTrackIsOpen(cItem, px, py, w, h, esc, opens);
          if (opens > 0.01f && cItem && cItem->logo[0]) {
            // Width requested by the screen, not the generic 640 ceiling: the
            // logo never exceeds ~65% of the card, and decoding the whole file
            // only to shrink it later was cache and time thrown away.
            const char *urlL = hero_art_logo_session_larg(cItem, w * 0.65f);
            GLuint tl = tex_get_larg(urlL, w * 0.65f);
            if (tl) {
              float pad = 34.0f * esc;
              float ap = tex_aspect(urlL);
              float hL, wL, maxW;
              // The veil already went out in drawTrackIsOpen, the same for the
              // logo and the strip.
              // NO ASPECT GUESS. The 4.0 fallback that was here drew a
              // rectangle wider than the image, and card mode CROPS what's left
              // — "REACHER" came out with both ends cut. Without the file's
              // measure, don't draw.
              if (ap <= 0.0f) { tl = 0; }
              // Width RULES, height follows from it: that way the rectangle
              // always has the image's aspect and cropping never happens.
              //
              // MEASURED on the TCL on the open card: 163 px logo on a 565 card
              // (29% of the width) and 66 high on a 320 card (21%). The height
              // ceiling exists so a square logo doesn't become a block.
              maxW = w * 0.30f;
              wL = maxW; hL = wL / ap;
              if (hL > h * 0.22f) { hL = h * 0.22f; wL = hL * ap; }
              // GFX_BRAND/GFX_TEXT, NOT GFX_CARD. Card mode is for
              // ART: it does cover with 3% over-scan on purpose (the parallax
              // margin) and discards the texture's alpha. On a logo that cuts
              // both ends — "REACHER" came out as "EACHE" — and also paints
              // black where it should be transparent.
              //
              // The right pair already existed in the project, in the spotlight
              // row:
              // tex_brand_dark decides whether the shape comes from the alpha
              // (light logo) or the drawing (dark logo). Reused here instead of
              // reinvented.
              if (tl) { GfxRect rl = { px + pad, py + h - pad - hL, wL, hL };
                GfxMode m = tex_brand_dark(urlL) ? GFX_BRAND : GFX_TEXT;
                gfx_tex_aspect_current = 0.0f;
                gfx_rect(rl, tl, m, 0, 0, 0, 0.0f, 1, 1, 1, opens); }
            }
          }

          if (editorial(kind)) {
            GfxRect veil = { px, py, w, h };
            gfx_rect(veil, 0, GFX_VEIL, 0, 0, 0, radius, 0, 0, 0, 0.88f);


            // Title logo, as on the device: each production has its own
            // typography, and writing the name in the interface font erases
            // that.
            const CatItem *ci = cItem;
            const char *urlCl = ci ? hero_art_logo_session_larg(ci, w * .65f) : NULL;
            GLuint tlogo = urlCl ? tex_get_larg(urlCl, w * .65f) : 0;
            // No data, no text — not the demo list that was here and stamped
            // another title's name and genre on the card.
            const char *name_str   = (ci && ci->title_text[0]) ? ci->title_text : NULL;
            const char *genre_name = (ci && ci->genre_name[0]) ? ci->genre_name
                                : ci ? i18n(!strcmp(ci->kind, "series") ? "TV Show" : "Filme") : NULL;
            TxtLine tg = genre_name
                        ? txt_line_cut(TXT_COND_HERO_META, genre_name, 226, 228, 233, 255, w - 64)
                        : (TxtLine){ 0, 0, 0 };

            float pad = (kind == ROW_HIGHLIGHT || kind == ROW_HIGHLIGHT_SQUARE)
                      ? 28.0f : 22.0f;
            float base = py + h - pad;
            float yMeta = base - tg.h;
            float hTitle;
            if (tlogo) {
              float ap = tex_aspect(urlCl);
              if (ap <= 0.0f) ap = 4.0f;
              hTitle = h * .22f;
              float wTitle = hTitle * ap, maxW = w * .65f;
              if (wTitle > maxW) { wTitle = maxW; hTitle = wTitle / ap; }
              GfxRect rl = { px + pad, yMeta - hTitle - 10.0f, wTitle, hTitle };
              gfx_tex_aspect_current = 0.0f;
              { GfxMode m = tex_brand_dark(urlCl) ? GFX_BRAND : GFX_TEXT;
              gfx_rect(rl, tlogo, m, 0, 0, 0, 0.0f, 1, 1, 1, 1.0f); }
            } else if (name_str) {
              TxtLine tn = txt_line_cut(TXT_COND_CW_TITLE, name_str, 245, 246, 249, 255, w - pad*2);
              hTitle = (float)tn.h;
              txt_draw(tn, px + pad, yMeta - hTitle - 10.0f);
            } else {
              hTitle = 0.0f;
            }
            if (genre_name) txt_draw(tg, px + pad, yMeta);

            // Red age badge, right of the genre line. ONLY WITH A VALUE:
            // the fallback "16" that was here stamped an age rating on every
            // card without a rating, and the red badge looks like an official
            // warning — the same defect as the "14" hardcoded in discovery.c,
            // only on Home.
            if (ci && ci->age_rating[0] && tg.w + BADGE_H + 24.0f < w - pad*2) {
              char clas[8];
              // "A" only before a bare Brazilian age ("14" -> "A14"); US
              // ratings from Trakt/TMDB stay as they are ("PG-13", not "APG-13").
              snprintf(clas, sizeof clas, "%s%s",
                       (ci->age_rating[0] >= '0' && ci->age_rating[0] <= '9') ? "A" : "",
                       ci->age_rating);
              { float bx = px + pad + tg.w + (genre_name ? 14.0f : 0.0f);
                badge_draw(bx, yMeta + (tg.h - BADGE_H) * 0.5f, clas,
                               BADGE_NEUTRAL, 0.95f); }
            }
          }

          // AVAILABILITY: best resolution through the addons, or "No sources",
          // top-left over the art (available.h). Last, so the open card's
          // veil and the depth sheen don't dim it.
          if (cItem) avail_draw(cItem, px, py, w, f,
                                   availAlpha * (1.0f - 0.55f * darkenFocus * (1.0f - f)));
          // NEW EPISODE of a followed series (new_episode.h), bottom centre. The
          // resume rows already say which episode is next; the open card
          // hands the bottom over to its logo and facts.
          if (cItem && kind != ROW_CONTINUE && kind != ROW_RET && !editorial(kind) && !rows[r].tonight)
            new_episode_draw(cItem, px, py, w, h, 1.0f - opens);
        }
      }
    }
    y += pitchRow(r);
  }

  // AVAILABILITY PRELOAD: every row, nearest to the focus first: the focused
  // row outward from the focused card, then the rows above/below it in order
  // of distance (available.h). Only while the focus rests.
  { int sig = focusHero ? -1 : focus.row * 1000 + focus.column;
    if (!see_all_is_open() && (settings_tonight() ? avail_wants_lookups(now, sig) : avail_wants_candidates(now, sig))) {
      int fr = focusHero ? 0 : focus.row, fc = focusHero ? 0 : focus.column;
      // What Tonight waits for is not in any row yet, and is needed with the badges off too.
      if (settings_tonight())
        for (int i = 0; tonight_wanted(i) >= 0; i++) avail_candidate(cat_item_exact(tonight_wanted(i)), i);
      for (int r = 0; r < nRows && settings_availability(); r++) {
        int n = rows[r].n < NV_AVAIL_COLUMNS ? rows[r].n : NV_AVAIL_COLUMNS;
        if (rows[r].kind == ROW_CATALOGS) continue;
        for (int c = 0; c < n; c++) {
          int dr = r > fr ? r - fr : fr - r;
          int dc = r == fr ? (c > fc ? c - fc : fc - c) : c;
          avail_candidate(cat_item_exact(rowItemIndex(&rows[r], c)), dr * 100 + dc);
        }
      }
      avail_step();
    } }

  // AFTER THE LAST ROW: the notice that there's more catalog than would fit.
  //
  // The row limit cuts what is REQUESTED from the network, and that's deliberate
  // (seven rows must cost seven GETs). What CAN'T happen is the person losing a
  // row they had and having no way to know why — that was the report in issue
  // #11: "recommended no longer showing up like before".
  //
  // HERE and not at the top: it's where whoever looks for the missing row ends
  // up. Scrolling is aimed at the focused row, so this line appears exactly when
  // focus reaches the last one, with ~160 px to spare below it.
  //
  // The text says THE WAY and not just the fact. "There are more catalogs"
  // without saying where to change would be informing and not solving.
  { int outside = desc_catalogs_outside() + cutByLimit;
    if (outside > 0 && nRows > 0 && !tall) {
      char notice[160];
      snprintf(notice, sizeof notice,
               outside == 1 ? i18n("Room for %d more row here")
                         : i18n("Room for %d more rows here"), outside);
      TxtLine l = txt_line(TXT_COND_CAPTION, notice, 196, 199, 208, 255);
      txt_draw_alpha(l, settings_content_x(), y, 0.92f);
      { TxtLine c = txt_line(TXT_COND_CAPTION2,
                               "Settings  ·  Home rows  ·  Row limit",
                               150, 152, 160, 255);
        txt_draw_alpha(c, settings_content_x(), y + l.h + 6.0f, 0.92f); }
    } }

  // The tall row on its way in or out, over the rows.
  if (!tall && tallSeen() && tallAt() >= 0) {
    gfx_opacity_group = 1;
    gfx_no_crop();
    tallDraw(now);
  }

  // EXIT QUESTION. Sits on top of everything and disappears by itself in 3 s;
  // the second Back within the window is what closes (see home_event).
  if (quitAskedEm && SDL_GetTicks() - quitAskedEm <= HOME_QUIT_MS) {
    TxtLine t = txt_line(TXT_COND_CAPTION,
                           "Press Back again to exit the app",
                           232, 234, 240, 255);
    GfxRect box = { (NV_SCREEN_W - t.w - 56.0f) * 0.5f, NV_SCREEN_H - 118.0f,
                      t.w + 56.0f, t.h + 28.0f };
    gfx_color(box, 14.0f / box.h, 0.10f, 0.10f, 0.12f, 0.96f);
    txt_draw_alpha(t, box.x + 28.0f, box.y + 14.0f, 0.98f);
  }

  gfx_opacity_group=1;
  // RESTORES THE RIM on exit: the variable is global and the detail page,
  // search and library draw GFX_CARD too. The setting is "on Home", so it can't
  // leak to the other screens — same discipline as gfx_opacity_group just
  // above.
  gfx_border_focus_current = 1.0f;
  gfx_no_crop();
}

// Safety net, not the main trigger. On a TV the app rarely exits through
// here: the remote's Home key kills the process and this path doesn't run.
// That's why the real save is the rest one, in home_update; this one only
// catches the case where the person moved focus and left before the rest
// completed. Nothing to save (#95): the position on Home lives only while the
// app is open.
void home_end(void) { }
void home_register_ret(int idx_, double posSec, double durSec) {
  int new_one = -1;
  if (idx_ >= 0 && durSec > 1.0) {
    double p = posSec / durSec;
    if (p >= 0.01 && p < 0.90) new_one = idx_;
  }
  if (new_one != resumeIndex) { resumeIndex = new_one; resumeRev++; }
  else if (new_one >= 0) resumeRev++; // updates bar/time of the same session
  const CatItem *c = new_one >= 0 ? cat_item_exact(new_one) : NULL;
  snprintf(resumeId, sizeof resumeId, "%s", c ? c->imdb : "");
}
// "Dismiss from Resume" in the poster menu: only the Resume row goes away; the
// title keeps its progress and stays in Continue watching.
void home_dismiss_ret(void) {
  if (resumeIndex < 0 && !resumeId[0]) return;
  resumeIndex = -1; resumeId[0] = 0; resumeRev++;
}
int home_wants_quit(void) { return quit; }

void home_cancel_interaction(void) {
  okSince = 0;
  okPressing = 0;
  okLongFired = 0;
  okConsumeRelease = 0;
  okHold = 0.0f;
  requestOpen = requestPlay = requestMenu = 0;
  playT = playE = 0;
  requestSocial = requestPersonSocial = requestGuide = 0;
  guideId[0] = 0;
}

int home_item_focused(HomeItem *out) {
  if (!hasItemFocus) return 0;
  *out = itemFocus;
  return 1;
}

// 1 with nothing left for Back to undo on Home: the first card, or the spotlight.
int home_at_top(void) { return !oneRow() || focusHero || (focus.row == 0 && focus.column == rowStart(0)); }
int home_n_arts(void) { return nBd; }
// When there's a catalog, the art comes from it (in the right order, matched
// with the title); without a catalog, falls back to scanning the folder.
const char *home_backdrop(int i) {
  const CatItem *c = cat_item_exact(i);
  return c && c->backdrop[0] ? c->backdrop : NULL;
}
// Last landscape art the hero actually drew (Settings blurs it behind itself).
const char *home_art_hero(void) { return artHeroView; }
const char *home_art(int i) { return (nBd && i >= 0 && i < nBd) ? bd[i] : NULL; }

// Consumes the open request: whoever reads, resets. That way OK counts only
// once, even if the frame is slow.
int home_asked_open(void) { int v = requestOpen; requestOpen = 0; return v; }
int home_asked_play(void) { int v = requestPlay; requestPlay = 0; return v; }

// The spotlight title to resume, when the focus is on the spotlight: same test
// as its "Resume" button (contHero / followHero in the hero drawing). -1 = none.
int home_hero_resumed(void) {
  const CatItem *ci;
  if (!focusHero || !settings_hero_on()) return -1;
  ci = cat_item_exact(heroCurrent);
  if (!ci) return -1;
  if ((ci->progress > 0 && ci->remainingMin > 0) || (ci->posSec > 0 && ci->remainingMin <= 0) ||
      (ci->progress == 0 && (trakt_e_a_follow(ci->imdb) || simkl_e_a_follow(ci->imdb))))
    return heroCurrent;
  return -1;
}

// Consome o pedido de abrir o menu lateral: quem le, zera.
int home_asked_menu(void) { int v = requestMenu; requestMenu = 0; return v; }
