// "Salvos" panel — the right-hand layer that the BLUE key opens. See
// saved_panel.h for what it replaced and why.
//
// WHAT IT SHOWS, and the decision is not obvious: the UNION of the three "want
// to watch" sources, not just the local list. The three land on the same mark
// (`CatItem.inList`): the Trakt watchlist (discovery.c), the account's
// library (account_lib.c) and the local list (saved.c). The "Salvos" tab of the
// Library screen already shows that union, and two screens called "Salvos"
// showing different sets would be exactly the defect the sibling app had with
// four "+" buttons.
//
// The local list comes in outside the catalog on purpose. It keeps title,
// poster and meta in its own file (see saved.h), so the panel draws itself on
// the first frame of startup — before discovery answers. Without that the
// remote's fastest shortcut would open empty for ~20 s every time the TV turns
// on, which is precisely when someone presses it.
#include "saved_panel.h"
#include "app.h"
#include "saved.h"
#include "simkl.h"
#include "trakt.h"
#include "recommend.h"
#include "notices.h"
#include "rec_send.h"
#include "catalog.h"
#include "ctxmenu.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "layout.h"
#include "settings.h"
#include "lang.h"
#include "badges.h"
#include "buttons.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// Same footprint as the "Sua atividade" panel that it replaces (profile.c drew
// at x=1120, 776x1032): whoever already had the gesture in muscle memory finds
// the layer in the same place, only with other content.
#define SP_X          1120.0f
#define SP_W           776.0f
#define SP_Y            24.0f
#define SP_H          1032.0f
#define SP_PAD          44.0f
#define SP_INNER    (SP_W - SP_PAD * 2.0f)
// TABS. They only exist when the recommendations service was compiled in
// (recommend_active); without it the panel is exactly what it was, without a
// line more of chrome for a feature that does not exist in that package.
// THE TABS TAKE THE PLACE OF THE BIG TITLE, and not an extra strip. The lit
// pill already says which section the person is in — repeating that in a 40px
// "Salvos" right above would spend 76px of height to say the same thing twice,
// and the list would start lower in every package with the service on.
#define SP_TABS_Y      (SP_Y + 56.0f)
#define SP_TABS_H        52.0f
#define SP_TAB_GAP       14.0f
// 176, and not 200: the section gained 24 px of air of its own above the label
// (see SP_SECTION_H), so the list moves up so the first label is not 90 px from
// the tabs.
#define SP_LIST_Y     176.0f
#define SP_LIST_BASE (SP_Y + SP_H - 24.0f)
#define SP_POSTER_W     92.0f
#define SP_POSTER_H    138.0f
// 12 px between rows (owner, 21/09/2026); the focus pill has 6 px of vertical
// slack, so two neighboring pills would touch without overlapping.
#define SP_STEP       150.0f
#define SP_FOCUS_PADY     6.0f
// SECTION LABEL: 24 px of air above, the text (26), 8 px, a 1 px line at 8 %
// white and 13 px up to the first row. The larger air on top is what separates
// "Continuar" from the previous row without needing any box.
#define SP_SECTION_AR     24.0f
#define SP_SECTION_H      72.0f
// 28, and not 20: the "unread" dot lives in this gap, and with 20 it touched
// the first letter of the title — that is what the owner saw in the enlarged
// photo.
#define SP_TEXT_X    (SP_PAD + SP_POSTER_W + 28.0f)
#define SP_TEXT_W    (SP_INNER - SP_POSTER_W - 28.0f)
// Progress bar of the resume card: the same height as the one the home uses on
// the "Continuar assistindo" cards, so the two read as the same thing.
// A 300 track and the rest of the column for "T3E4 · 43 min restantes", which
// is the data that matters and goes in primary ink beside the track; the "≈35
// min assistidos" is secondary and goes below.
#define SP_BAR_W     300.0f
#define SP_BAR_LABEL_GAP 16.0f
#define SP_BAR_H       6.0f
// Entry and exit with the SAME clock as the side menu (menu.c): the two layers
// appear in the same app and different timings read as a bug, not as style.
#define SP_OPEN_MS    230.0f
#define SP_CLOSE_MS   150.0f
#define SP_VEIL           0.58f
// THE TRAIL. The focused row here is a whole block in the highlight color, and
// not a ring: with the same spring in both directions (95 % in 120 ms) and the
// key held down going at ~10 rows/s, two or three rows above the focused one
// were still half lit — a tail of pills behind the focus. It is the most likely
// explanation for the owner's "leaving a trail" (24/09/2026), together with the
// irregular rhythm of 52 fps; it was not checked on the TV. The one that loses
// focus goes out in ~50 ms (95 %);
// the one that gains it stays on the app's spring. The spring is exp(-k*dt): the
// time is the same at 60 or at 30 frames per second.
#define SP_SPRING_BLUR 60.0f

// Row ceiling of the panel. IT WAS 200, with the local list able to have 300
// and the account 200 more: whatever went past 200 vanished from the panel
// without warning, and since the local list comes first in insertion order, the
// newest is precisely what vanished. Now it fits everything that can exist
// (local list + the whole catalog); the row vector lives on the heap and grows
// only up to what the real list has.
#define SP_MAX (SAVED_MAX + CAT_MAX)

// An already resolved row: drawing does not go back to the catalog or the local
// list per frame.
//
// THE TEXTS ARE COPIED, NOT POINTED TO — and this brought the app down on the
// TV.
//
// The first version kept `const char *titulo` pointing into the CatItem, with a
// comment stating that the memory was stable. It is not: the `itens` vector in
// catalog.c is on the heap and CHANGES BLOCK on every republication
// (cat_set_all/cat_append_batch malloc the new block and free the old
// one). catalog.c itself documents this on the swap line and holds ONE old
// block in `lixo` precisely because someone already read freed memory there —
// but a one-block slack does not save whoever keeps the pointer for several
// cycles.
//
// On the TV the result was a 218 MB core dump a few seconds after startup, when
// the second sync cycle republished the catalog (the log stopped right after
// "[contalib] biblioteca da conta aplicada"). On the Mac, without an account,
// the catalog was never republished and nothing happened — the defect only
// existed with real data.
//
// Copying costs ~800 bytes per row, on the heap and the size of the real list.
// It is the price of not depending on the lifetime of a block that another
// module swaps without warning.
typedef struct {
  char  title_text[160], poster[512], meta[96];
  char  id[24];
  int   series2;
  int   rating;
  int   progress, season, episode2, remainingMin;
  int   section;        // SEC_*
  long long whenS;      // 0 = came from Trakt/account, we do not know when it entered
  // The two captions of the resume bar, built at rebuild and not on every frame:
  // they depend only on the progress, which only changes with the catalog (and
  // then the list is rebuilt). Rasterization was already cached in text.c — the
  // C9 log said "texto 0.0ms em 0 linhas" with the panel open —; this saves the
  // snprintfs and the i18n lookups of every visible row.
  char  txtRemaining[96], txtWatched[96];
} SPLine;

static SPLine *lines;
static int nLines, capLines;

// Room for `n` rows. Grows by doubling up to SP_MAX; 0 when there is no memory,
// and the caller stops adding (the list ends up short, but does not corrupt).
static int ensureLines(int n) {
  SPLine *new_one;
  int cap;
  if (n <= capLines) return 1;
  if (n > SP_MAX) return 0;
  cap = capLines ? capLines * 2 : 64;
  while (cap < n) cap *= 2;
  if (cap > SP_MAX) cap = SP_MAX;
  new_one = (SPLine *)realloc(lines, sizeof *lines * (size_t)cap);
  if (!new_one) return 0;
  lines = new_one;
  capLines = cap;
  return 1;
}
// The list's sections, in screen order. SEC_WATCHED is what is finished but
// still saved: a watched movie, or a last episode with no word from Trakt on
// whether more have aired.
enum { SEC_CONTINUE = 0, SEC_NOT_STARTED, SEC_WATCHED, SEC_N };
static int nSec[SEC_N];      // how many lines each section has

// THE SOCIAL TAB. `foco == SP_FOCUS_TABS` is the top row, where left and right
// switch tabs; from zero down the D-pad is the usual one. A "focus outside the
// list" row instead of a separate mode because the rest of the panel (scroll,
// focus animation, clipping) keeps working with no change at all.
// THE AVISOS TAB is the notices center (notices.h) inside this panel, to open
// whenever wanted and not only on the toast. It ALWAYS exists; Social only with
// the recommendations service.
enum { SP_TAB_SAVED = 0, SP_TAB_SOCIAL = 1, SP_TAB_NOTICES = 2 };
#define SP_FOCUS_TABS (-1)
static int tab;
static RecItem recs[REC_MAX];
static int nRecs;

// THE SOCIAL TAB STOPPED BEING JUST A LIST. It now has four kinds of row with
// DIFFERENT HEIGHTS, and that is why this vector exists instead of a direct
// index into the recommendations list: scroll, focus and drawing have to agree
// on where row `i` starts, and the only way to guarantee that is for the three
// to ask the SAME place.
//
//   SPS_CONSENT_NOT / _SIM  the two answers to the first-entry question
//   SPS_REC                 a received recommendation
//   SPS_SUG                 someone the person may know
//   SPS_ADD           "Adicionar um amigo"
//   SPS_APPEAR            the "do I appear to others?" switch
//
// WITH THE QUESTION ON SCREEN THE LIST HAS ONLY TWO ROWS, the two answers. It
// is not a separate screen with its own loop: the D-pad, scroll, focus
// animation and panel clipping already work for rows, and a second state
// machine for two pills would diverge from the first at the first fix.
//   SPS_FRIEND               a contact already added (photo + name), under the
//                           "Seus amigos" header (owner, 20/09/2026)
enum { SPS_CONSENT_NOT = 0, SPS_CONSENT_YES, SPS_REC, SPS_SUG,
       SPS_ADD, SPS_APPEAR, SPS_FRIEND };
typedef struct { unsigned char kind; short idx; } SPSocial;
#define SP_SOCIAL_MAX (REC_MAX + REC_SUGGESTIONS_MAX + REC_CONTACTS_MAX + 4)
static SPSocial social[SP_SOCIAL_MAX];
static int nSocial;
static RecSuggestion sugs[REC_SUGGESTIONS_MAX];
static int nSugs;
static RecContact ctts[REC_CONTACTS_MAX];
static int nCtts;
// Snapshot of the consent state at the last rebuild. The network thread may
// adopt a "yes" answered on ANOTHER TV in the middle of a cycle (see the
// reconciliation in recommend.c), and without this mark the question would stay
// on screen after already being answered.
static int consentState = -1;

// Heights of the new rows. The recommendation keeps SP_POSTER_H + SPS_GAP, which
// is exactly the SP_STEP from before — the tab did not change pace, it only
// gained neighbors.
// A FRIEND IS MORE COMPACT: it has no poster, badge or button, only identity
// and last activity. Giving it the same 112px as the suggestion made a simple
// row look like a featured card.
#define SPS_GAP         18.0f
#define SPS_H_CONSENT   84.0f
#define SPS_H_SUG      112.0f
#define SPS_H_FRIEND     88.0f
#define SPS_H_ACTION      60.0f
#define SPS_H_APPEAR  88.0f
// Heights of the two text blocks that are NOT rows and therefore do not receive
// focus: the question's statement and the explanation of the empty state. They
// are constants and not measured because scroll needs them BEFORE drawing — and
// both were checked on the capture, which is the only useful judge here.
#define SPS_CONSENT_TOP 400.0f
#define SPS_EMPTY_TOP   320.0f

// THE "APPEAR" SWITCH. The measurements are for THREE METERS, and not copied
// from a phone.
//
// The math: on a 55" TV at 3 m, 80 px still leave the track clearly
// distinguishable, but take away the weight of an enlarged phone control. Since
// the TV focus turns the whole row into a target, the switch can be visually
// compact without reducing the action area.
//
// The knob is 30 px with 5 px of slack on each side: it stays legible and lets
// the capsule breathe without competing with the title.
#define SPS_SW_W        80.0f
#define SPS_SW_H        40.0f
#define SPS_SW_PAD       5.0f
#define SPS_SW_BALL    (SPS_SW_H - SPS_SW_PAD * 2.0f)
#define SPS_SW_GAP      24.0f   // from the end of the text to the track
// EXTRA GAP BEFORE THE SWITCH. The 18 px of SPS_GAP separate rows of the SAME
// kind; here the list of people and actions ends and a setting that stays
// begins. It is 10 px, and not a section header: a label there would repeat the
// row's own title, which is exactly the form-like air we want to avoid.
#define SPS_SEP_APPEAR 10.0f

static int is_open, focus, brandCatN = -1;
static float entry, scrollY;
// Speed of the 2nd-order scroll (anim_spring2): soft start, as on the home.
static float velY;
static float animFocus[SP_MAX];
// POSITION OF THE SWITCH KNOB, 0 = off, 1 = on. It is its OWN state and not a
// direct read of recommend_appear() for a reason that is the whole purpose of
// this row: the slide is the only thing on screen that answers "did the OK
// CHANGE something" instead of "did the OK OPEN something". Without it the
// drawing would jump between two snapshots and go back to being a button.
// -1 = not read yet; the first update settles without sliding from nowhere.
static float animSw = -1.0f;
static char  request[24];
static int   hasRequest;

// HOLDING OK ON A "SALVOS" ROW opens the poster menu (ctxmenu.c, panel mode):
// remove, more information, watched. A short press still opens the title — but
// now on RELEASE, and not on KEYDOWN: only on KEYUP do you know how long the
// finger stayed. It is the same measure as the home and the Agenda
// (NV_HOLD_MS), and the menu opens AT THE THRESHOLD, with the finger still on
// the button, as on the home: waiting for the release would leave the full bar
// on screen with nothing happening.
// 0 = no OK pressed down on a row. Only the Salvos tab arms it; the other tabs
// keep deciding on KEYDOWN, because there is nothing to hold in them.
static Uint32 okSince;
// THE FOCUS FOLLOWS THE REMOVAL. On opening the menu, the panel keeps the title
// and what comes right after it; when the list rebuilds without the title, the
// focus goes to the next one — and not to "the same index", which after a
// removal via Trakt (the local row leaves first, the catalog copy only on the
// 2xx) would point to something else along the way.
static char   menuId[24], menuNext[24];

int spanel_is_open(void)  { return is_open; }
int spanel_visible(void) { return is_open || entry > 0.002f; }

const char *spanel_asked_open(void) {
  if (!hasRequest) return NULL;
  hasRequest = 0;
  return request;
}

static int ehSeries(const char *kind, int nSeasons) {
  return (kind && !strcmp(kind, "series")) || nSeasons > 0;
}

// WHAT THE BUILT LIST SAW: the catalog and local list revisions at the instant
// of the rebuild. Rebuild when one of them goes up, and only then.
//
// IT WAS `cat_n() != brandCatN || catTrocou()` — the count and the id of item
// 0. The snapshot had two opposite defects: it did not see a MARK change (a
// title saved by the account with the panel open did not show up) and, when it
// fired, the rebuild walked the whole catalog. With revisions the per-frame
// question is comparing two integers, and the rebuild only happens when there
// is something different to show (tests/saved_panel.sh counts how many times).
static unsigned brandRevCat, brandRevSaved, brandGenDone;
static int rebuilds, bgsPainted;
int spanel_n_rebuilds(void) { return rebuilds; }
int spanel_n_bgs(void) { return bgsPainted; }
const char *spanel_row(int i, int *section) {
  if (i < 0 || i >= nLines) return NULL;
  if (section) *section = lines[i].section;
  return lines[i].id;
}
static int listOld(void) {
  return brandCatN < 0 || cat_revision_items() != brandRevCat ||
         saved_revision() != brandRevSaved || cat_n() != brandCatN ||
         trakt_done_gen() != brandGenDone;
}

extern int cat_history_state_id(const char *imdb, const char *kind);

// Saved = want to watch: a series Trakt says is watched up to the last aired
// episode has nothing to offer here until the next one airs. The Library's
// Saved tab follows the same rule (library.c). A series not known yet is asked
// in the background and trakt_done_gen() rebuilds the list on the answer.
static int seriesDone(const SPLine *l, const CatItem *c) {
  if (!l->series2) return 0;
  return trakt_series_done(l->id) || (c && trakt_series_done(cat_id_source(c)));
}

// 90% is "finished" everywhere else in the app (cat_item_watched, the title
// page, the player), and a finished episode or movie is not something to resume.
static int sectionOf(const SPLine *l, const CatItem *c) {
  if (l->progress > 0 && l->progress < 90) return SEC_CONTINUE;
  // One episode finished and more already aired: the series goes on.
  if (l->series2 && l->progress >= 90 &&
      trakt_series_progress(l->id, NULL, NULL) == 2) return SEC_CONTINUE;
  if (c ? cat_item_watched(c)
        : cat_history_state_id(l->id, l->series2 ? "series" : "movie") == 1)
    return SEC_WATCHED;
  return SEC_NOT_STARTED;
}

// Builds the visible list. The union (local list + catalog) comes from
// saved_union, and the reordering is done here:
//   1. the LOCAL list, in insertion order (it exists even without a catalog);
//   2. each TITLE that the catalog has marked as inList and has not yet gotten
//      in;
//   3. series with no aired episode left to watch stay out (seriesDone);
//   4. the rest is grouped by section: Continue, Not started, Watched.
// The reordering is a stable insertion: within each section the order of the two
// passes is preserved, otherwise the list would dance on every rebuild.
//
// DEDUPLICATION IS NO LONGER DONE HERE. It was a strcmp of the ids already put
// in (`alreadyHas`), and the catalog keeps the series with progress as "tt123:1:2"
// next to the "tt123" of the local list and the account: Widows Bay showed up
// twice, both at the same episode, because the local row pulled the progress
// from that copy and the copy came in again on its own. saved_union compares by
// title, and it is the same rule that tests/saved.sh enforces.
// The catalog's part goes by the day Trakt says, newest first: any copy of a title can
// be the one that stands for it, so its place in the catalog says nothing.
typedef struct { SavedEntry e; long long ms; int seq; } Dated;
static int newer(const void *a, const void *b) {
  const Dated *x = a, *y = b;
  return x->ms != y->ms ? (x->ms < y->ms ? 1 : -1) : x->seq - y->seq;
}
static void newestFirst(SavedEntry *u, int n) {
  int i, first = 0;
  Dated *d;
  while (first < n && u[first].local >= 0) first++;
  if (n - first < 2 || !(d = malloc(sizeof *d * (size_t)(n - first)))) return;
  for (i = first; i < n; i++) {
    const CatItem *c = cat_item(u[i].cat);
    d[i - first] = (Dated){ u[i], c ? trakt_watchlist_ms(c->imdb) : 0, i };
  }
  qsort(d, (size_t)(n - first), sizeof *d, newer);
  for (i = first; i < n; i++) u[i] = d[i - first].e;
  free(d);
}
static void subtitlesDaBar(SPLine *l);
static void rebuild(void) {
  static SavedEntry *union_;
  static int capUnion;
  int i, n, sec, write_ = 0;
  // The revisions are read BEFORE reading the list: if discovery changes the
  // catalog in the middle of this rebuild, the stored revision stays stale and
  // the next frame rebuilds again, instead of storing the new one and losing the
  // change.
  unsigned revCat = cat_revision_items(), revSaved = saved_revision();
  unsigned genDone = trakt_done_gen();
  int catN = cat_n();
  rebuilds++;
  nLines = 0;
  n = saved_n() + cat_n();
  if (n > SP_MAX) n = SP_MAX;
  if (n > capUnion) {
    SavedEntry *new_one = (SavedEntry *)realloc(union_, sizeof *union_ * (size_t)n);
    if (new_one) { union_ = new_one; capUnion = n; }
  }
  n = saved_union(union_, capUnion);
  newestFirst(union_, n);
  for (i = 0; i < n && nLines < SP_MAX; i++) {
    const SavedItem *s = union_[i].local >= 0 ? saved_item(union_[i].local) : NULL;
    const CatItem *c = union_[i].cat >= 0 ? cat_item(union_[i].cat) : NULL;
    SPLine *l;
    if (!s && !c) continue;
    if (!ensureLines(nLines + 1)) break;
    l = &lines[nLines++];
    memset(l, 0, sizeof *l);
    if (s) {
      snprintf(l->id, sizeof l->id, "%s", s->id);
      snprintf(l->title_text, sizeof l->title_text, "%s", s->title_text);
      snprintf(l->poster, sizeof l->poster, "%s", s->poster);
      snprintf(l->meta, sizeof l->meta, "%s", s->meta);
      l->rating   = s->rating;
      l->whenS = s->whenS;
      l->series2  = ehSeries(s->kind, 0);
    } else {
      snprintf(l->id, sizeof l->id, "%s", c->imdb);
      snprintf(l->title_text, sizeof l->title_text, "%s", c->title_text);
      snprintf(l->poster, sizeof l->poster, "%s", c->poster);
      snprintf(l->meta, sizeof l->meta, "%s", c->meta);
      l->rating   = c->rating;
    }
    // THE PROGRESS ONLY EXISTS IN THE CATALOG. The local list keeps what is its own
    // (title, poster, when it entered); resume position belongs to progress.c
    // and changes without passing through here. Keeping a copy would go stale in
    // minutes.
    if (c) {
      l->progress = c->progress;
      l->season = c->season;
      l->episode2  = c->episode2;
      l->remainingMin = c->remainingMin;
      if (c->rating > 0) l->rating = c->rating;
      if (c->poster[0]) snprintf(l->poster, sizeof l->poster, "%s", c->poster);
      if (c->meta[0])   snprintf(l->meta, sizeof l->meta, "%s", c->meta);
      if (ehSeries(c->kind, c->nSeasons)) l->series2 = 1;
    }
    if (seriesDone(l, c)) { nLines--; continue; }
    l->section = sectionOf(l, c);
  }
  for (i = 0; i < nLines; i++) subtitlesDaBar(&lines[i]);
  // Stable: one pass per section, moving its lines up behind the previous one.
  for (sec = 0; sec < SEC_N; sec++) {
    int first = write_;
    for (i = write_; i < nLines; i++) {
      if (lines[i].section != sec) continue;
      if (i != write_) {
        SPLine t = lines[i];
        memmove(&lines[write_ + 1], &lines[write_],
                sizeof(SPLine) * (size_t)(i - write_));
        lines[write_] = t;
      }
      write_++;
    }
    nSec[sec] = write_ - first;
  }
  brandCatN = catN;
  brandRevCat = revCat;
  brandRevSaved = revSaved;
  brandGenDone = genDone;
  // THE TABS' FOCUS (-1) IS NOT A FOCUS OUT OF RANGE. Without this guard, a
  // rebuild with an empty list would throw the focus back to row 0, which does
  // not exist, and the tabs row would lose its ring under the finger.
  if (menuId[0] && focus >= 0) {
    // With the panel's menu up (or just leaving), the focus goes by IDENTITY: it
    // stays on the title while it exists, and falls to the next one when it
    // leaves. The focus animation is not zeroed — the row that arrives at the
    // place lights up by the spring, without blinking.
    int found = -1, next = -1;
    for (i = 0; i < nLines; i++) {
      if (found < 0 && saved_same_title(lines[i].id, menuId)) found = i;
      if (next < 0 && menuNext[0] && saved_same_title(lines[i].id, menuNext)) next = i;
    }
    if (found >= 0) focus = found;
    else if (next >= 0) focus = next;
  }
  if (focus >= 0 && focus >= nLines) focus = nLines > 0 ? nLines - 1 : 0;
}

// 1 when the package has the recommendations service. With 0 there is no tab,
// no badge and not a line of network: the owner publishes builds without
// NUVIO_REC_URL.
static int hasTabs(void) { return 1; }
// Social only exists with the service; without it the tabs are Salvos and
// Avisos.
static int hasSocial(void) { return recommend_active(); }
static int nextTab(int of, int dir) {
  int a = of + dir;
  if (a == SP_TAB_SOCIAL && !hasSocial()) a += dir;
  if (a < SP_TAB_SAVED) return of;
  if (a > SP_TAB_NOTICES) return of;
  return a;
}

// How many rows the current tab draws. One function for both, otherwise scroll
// and drawing diverge at the first change.
static int nVisible(void) {
  // THE SOCIAL TAB ALWAYS HAS ONE EXTRA ROW: "Adicionar um amigo".
  //
  // Empty, it was a sentence saying there was nothing and nothing more — the
  // D-pad had nowhere to go down to, and that is exactly the state in which the
  // owner got stuck (1 person registered, 0 contacts on the server). Full, the
  // friends screen was only reachable from a poster's menu — that is, to add
  // someone you had to pick a movie first.
  if (tab == SP_TAB_SOCIAL) return nSocial;
  if (tab == SP_TAB_NOTICES) return notices_list_n();
  return nLines;
}

static float listTop(void) { return SP_LIST_Y; }

// 1 while the first-entry question is on screen.
static int consenting(void) {
  return tab == SP_TAB_SOCIAL && nSocial > 0 && social[0].kind == SPS_CONSENT_NOT;
}

static float socialAlt(int i) {
  if (i < 0 || i >= nSocial) return 0.0f;
  switch (social[i].kind) {
    case SPS_REC:       return SP_POSTER_H;
    case SPS_SUG:       return SPS_H_SUG;
    case SPS_FRIEND:     return SPS_H_FRIEND;
    case SPS_ADD: return SPS_H_ACTION;
    case SPS_APPEAR:  return SPS_H_APPEAR;
    default:            return SPS_H_CONSENT;
  }
}

// Space BEFORE row `i`, when there is one. There are two cases, and only one of
// them carries text:
//   SPS_SUG  the header that separates the recommendations from the suggestions.
//            Without it, an unknown name would appear right below a friend's
//            recommendation and read as the sender.
//   SPS_APPEAR  mute gap. See SPS_SEP_APPEAR.
// Whoever draws has to look at the type to know whether to write the label — a
// mute gap with the suggestions header on top would be worse than no gap.
static float socialBefore(int i) {
  if (i < 0 || i >= nSocial) return 0.0f;
  if (social[i].kind == SPS_APPEAR) return SPS_SEP_APPEAR;
  if (social[i].kind != SPS_SUG && social[i].kind != SPS_FRIEND) return 0.0f;
  return (i == 0 || social[i - 1].kind != social[i].kind) ? SP_SECTION_H : 0.0f;
}

// Height of the text block that opens the list and does not receive focus.
static float socialTop(void) {
  if (tab != SP_TAB_SOCIAL) return 0.0f;
  if (consenting()) return SPS_CONSENT_TOP;
  return nRecs == 0 ? SPS_EMPTY_TOP : 0.0f;
}

// Copies the recommendations list into the panel. A COPY, not a pointer: the
// list in recommend.c lives behind a mutex that the network thread rewrites,
// and that is exactly the error that brought this file down before (see the
// long note in SPLinha).
static void rebuildSocial(void) {
  int i;
  nRecs = 0;
  nSugs = 0;
  nCtts = 0;
  nSocial = 0;
  consentState = -1;
  if (!hasTabs()) return;
  consentState = recommend_appear();

  // THE QUESTION COMES BEFORE EVERYTHING, and it is the whole list while it
  // lasts. It is not a poster over a list that can be read underneath: the
  // request was "when they enter the first time, ask", and a question that can
  // be ignored by scrolling the screen was not asked.
  //
  // THE "NO" COMES FIRST. It is the default answer, and the first row is the one
  // that receives focus when the D-pad goes down — whoever presses OK twice
  // without reading ends up on "no", which is the only side where erring costs
  // nobody anything.
  if (consentState == REC_APPEAR_NOT_ASKED) {
    social[nSocial].kind = SPS_CONSENT_NOT; social[nSocial].idx = 0; nSocial++;
    social[nSocial].kind = SPS_CONSENT_YES; social[nSocial].idx = 0; nSocial++;
    return;
  }

  for (i = 0; i < REC_MAX && nRecs < REC_MAX; i++)
    if (recommend_item(i, &recs[nRecs])) nRecs++;
    else break;
  for (i = 0; i < REC_SUGGESTIONS_MAX && nSugs < REC_SUGGESTIONS_MAX; i++)
    if (recommend_suggestion(i, &sugs[nSugs])) nSugs++;
    else break;

  for (i = 0; i < nRecs && nSocial < SP_SOCIAL_MAX; i++) {
    social[nSocial].kind = SPS_REC; social[nSocial].idx = (short)i; nSocial++;
  }
  for (i = 0; i < nSugs && nSocial < SP_SOCIAL_MAX; i++) {
    social[nSocial].kind = SPS_SUG; social[nSocial].idx = (short)i; nSocial++;
  }
  // THE FRIENDS ALREADY ADDED, with photo, before "Adicionar um amigo": the tab
  // said the code and offered to add, but never showed WHO was already in the
  // list.
  nCtts = recommend_contacts(ctts, REC_CONTACTS_MAX);
  for (i = 0; i < nCtts && nSocial < SP_SOCIAL_MAX; i++) {
    social[nSocial].kind = SPS_FRIEND; social[nSocial].idx = (short)i; nSocial++;
  }
  if (nSocial < SP_SOCIAL_MAX) {
    social[nSocial].kind = SPS_ADD; social[nSocial].idx = 0; nSocial++;
  }
  // THE SWITCH CLOSES THE TAB, and does not live in Ajustes. It answers a
  // question that only makes sense looking at this list ("who sees me?"), and
  // whoever wants to change their mind will look for it where the question was
  // asked. The alternative in Ajustes is described in the report; the two can
  // coexist.
  if (nSocial < SP_SOCIAL_MAX) {
    social[nSocial].kind = SPS_APPEAR; social[nSocial].idx = 0; nSocial++;
  }
}

static void swapTab(int new2) {
  if (!hasTabs() || new2 == tab) return;
  if (tab == SP_TAB_NOTICES) notices_mark_read();
  tab = new2;
  focus = SP_FOCUS_TABS;
  scrollY = 0.0f; velY = 0.0f;
  memset(animFocus, 0, sizeof animFocus);
  if (tab == SP_TAB_SOCIAL) {
    // IMMEDIATE QUERY on entering, so as not to show a stale list; and the badge
    // goes away because the person is looking right at it.
    //
    // THE ORDER MATTERS: the copy happens BEFORE marking as seen, so the tab's
    // BADGE zeroes and the rows' DOTS stay. They are different things — the
    // badge answers "is there anything new?" and the dot answers "which one is
    // new?", and erasing both at the same instant would leave the person looking
    // at a list without knowing why they were notified. On the next opening of
    // the panel the copy already reads visto=1 and the dots go away on their own.
    recommend_request_now();
    rebuildSocial();
    // WITH THE QUESTION ON SCREEN NOTHING IS MARKED AS READ. The list is behind it:
    // erasing the badge now would say "you have already seen it" about a list
    // nobody saw, and the notice would not come back.
    if (!consenting()) recommend_mark_views();
  }
}

void spanel_open(void) {
  if (is_open) return;
  is_open = 1;
  focus = 0;
  okSince = 0;
  menuId[0] = menuNext[0] = 0;
  tab = SP_TAB_SAVED;
  scrollY = 0.0f; velY = 0.0f;
  memset(animFocus, 0, sizeof animFocus);
  // THE SWITCH OPENS AT THE STATE, and not by sliding to it. The answer may have
  // been reconciled with the server (answered on ANOTHER TV) with the panel
  // closed; without this the person would open the panel and see the knob move
  // by itself, which reads as "someone just touched this".
  animSw = -1.0f;
  rebuild();
  rebuildSocial();
}

void spanel_close(void) {
  if (is_open && tab == SP_TAB_NOTICES) notices_mark_read();
  is_open = 0;
}

// The label drawn above row `i`, or NULL when the row continues a section. A list
// with nothing started and nothing watched is just "Your list".
static const char *sectionLabel(int i) {
  if (i < 0 || i >= nLines) return NULL;
  if (i > 0 && lines[i].section == lines[i - 1].section) return NULL;
  if (nSec[SEC_NOT_STARTED] == nLines) return "Your list";
  return lines[i].section == SEC_CONTINUE ? "Continue"
       : lines[i].section == SEC_WATCHED  ? "Watched" : "Not started";
}

// Height up to the TOP of row `i`, counting each section's header. It is not
// `i * SP_STEP`: the "Não começados" label pushes everything after it, and
// without counting that push the scroll to the focused row is off by 54px —
// enough for the focused card to end up half hidden behind the header.
static float topOf(int i) {
  float y;
  // THE SOCIAL TAB ADDS UP ROW BY ROW, and does not multiply by a fixed step: its
  // rows have four different heights. It was `i * SP_STEP` while all of them
  // were recommendations; with a 112px suggestion in the middle, the
  // multiplication would be wrong from there on and the scroll would leave the
  // focus half outside the window.
  if (tab == SP_TAB_SOCIAL) {
    int k;
    y = socialTop();
    for (k = 0; k < i && k < nSocial; k++)
      y += socialBefore(k) + socialAlt(k) + SPS_GAP;
    return y + socialBefore(i);
  }
  if (tab == SP_TAB_NOTICES) return notices_list_y(i, focus);
  // Plus one label for each section that starts at or before this row.
  y = (float)i * SP_STEP;
  { int k;
    for (k = 0; k <= i && k < nLines; k++) if (sectionLabel(k)) y += SP_SECTION_H; }
  return y;
}

// A Salvos row in focus, that is, something the long OK can hold.
static int lineHoldable(void) {
  return tab == SP_TAB_SAVED && focus >= 0 && focus < nLines;
}

int spanel_can_options_title(void) { return is_open && lineHoldable(); }

// Opens the poster menu over the focused row. The row becomes a CatItem with
// what the panel knows about it; the menu swaps in the catalog copy when it
// exists (see panel mode in ctxmenu.c).
static void openMenu(void) {
  CatItem c;
  const SPLine *l;
  if (!lineHoldable()) return;
  l = &lines[focus];
  memset(&c, 0, sizeof c);
  snprintf(c.imdb, sizeof c.imdb, "%s", l->id);
  snprintf(c.kind, sizeof c.kind, "%s", l->series2 ? "series" : "movie");
  snprintf(c.title_text, sizeof c.title_text, "%s", l->title_text);
  snprintf(c.poster, sizeof c.poster, "%s", l->poster);
  snprintf(c.meta, sizeof c.meta, "%s", l->meta);
  c.rating = l->rating;
  c.progress = l->progress;
  c.season = l->season;
  c.episode2 = l->episode2;
  c.remainingMin = l->remainingMin;
  snprintf(menuId, sizeof menuId, "%s", l->id);
  // The next one, or the previous when the row is the last: it is where the focus
  // goes if the title leaves the list.
  menuNext[0] = 0;
  if (focus + 1 < nLines) snprintf(menuNext, sizeof menuNext, "%s", lines[focus + 1].id);
  else if (focus > 0) snprintf(menuNext, sizeof menuNext, "%s", lines[focus - 1].id);
  ctx_open_saved(&c);
}

// Back from the title opened here: the panel again, on the row it was opened
// from, or on the one that took its place if it left the list.
static char openedId[64];
static int  openedAt;
void spanel_reopen(void) {
  int i;
  if (!openedId[0]) return;   // opened from the other tabs
  spanel_open();
  if (app_snap_active()) entry = 1.0f;   // it was there: the title page fades out over it
  focus = openedAt < nLines ? openedAt : nLines > 0 ? nLines - 1 : 0;
  for (i = 0; i < nLines; i++) if (!strcmp(lines[i].id, openedId)) { focus = i; break; }
}

// The usual short press: hands over the IMDb and closes, app.c opens the title.
static void openLine(void) {
  if (focus >= 0 && focus < nLines) {
    snprintf(openedId, sizeof openedId, "%s", lines[focus].id);
    openedAt = focus;
    snprintf(request, sizeof request, "%s", lines[focus].id);
    hasRequest = 1;
    is_open = 0;
  }
}

static int keyOk(SDL_Keycode k) {
  return k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE;
}

void spanel_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open) return;
  // THE RELEASE OF OK on a Salvos row: short opens the title, long opens the
  // menu (if spanel_update has not already opened it at the threshold — a
  // slow frame or a test without a frame). A release without the KEYDOWN from
  // here is not a click: it is the OK that closed the poster menu, or the one
  // that opened the panel through another door.
  if (e->type == SDL_KEYUP) {
    if (okSince && keyOk(e->key.keysym.sym)) {
      Uint32 dur = SDL_GetTicks() - okSince;
      okSince = 0;
      if (dur >= NV_HOLD_MS) openMenu();
      else openLine();
    }
    return;
  }
  if (e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  // Any other key in the middle undoes the gesture, as on the home
  // (observeHold).
  if (!keyOk(k)) okSince = 0;
  // The same "back" set that the side menu accepts, plus LEFT: the panel sits
  // against the right edge of the screen, so leaving through it is going left.
  // It is the gesture that profile.c already had in this same position.
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    spanel_close(); return;
  }
  // LEFT ON THE TABS ROW DOES NOT CLOSE IF THERE IS SOMEWHERE TO GO. Outside it,
  // and outside the first tab, it is still "leave through the edge" — the
  // gesture that profile.c already had in this position.
  if (k == SDLK_LEFT) {
    if (hasTabs() && focus == SP_FOCUS_TABS && tab != SP_TAB_SAVED) {
      swapTab(nextTab(tab, -1)); return;
    }
    spanel_close(); return;
  }
  if (k == SDLK_RIGHT) {
    if (hasTabs() && focus == SP_FOCUS_TABS) swapTab(nextTab(tab, 1));
    return;
  }
  if (k == SDLK_DOWN) {
    if (focus == SP_FOCUS_TABS) { if (nVisible() > 0) focus = 0; return; }
    if (focus + 1 < nVisible()) focus++;
    return;
  }
  if (k == SDLK_UP) {
    // FROM THE TOP OF THE LIST IT GOES UP TO THE TABS, and not nowhere. Without
    // this the only way to switch tabs would be to close and reopen the panel.
    if (focus == 0 && hasTabs()) { focus = SP_FOCUS_TABS; return; }
    if (focus > 0) focus--;
    return;
  }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    if (focus == SP_FOCUS_TABS) {
      // OK on the tabs row toggles, for whoever did not discover the arrow.
      { int p = nextTab(tab, 1); swapTab(p == tab ? SP_TAB_SAVED : p); }
      return;
    }
    if (tab == SP_TAB_NOTICES) {
      if (notices_list_ok(focus)) spanel_close();
      return;
    }
    if (tab == SP_TAB_SOCIAL) {
      if (focus < 0 || focus >= nSocial) return;
      switch (social[focus].kind) {
        case SPS_CONSENT_NOT:
        case SPS_CONSENT_YES:
          recommend_answer_appear(social[focus].kind == SPS_CONSENT_YES);
          rebuildSocial();
          // THE LIST STARTS FROM THE TOP after the answer. Keeping the focus on row 1
          // would leave the finger on top of a suggestion the person did not even
          // see appear, and the next OK would add it as a contact.
          focus = 0;
          scrollY = 0.0f; velY = 0.0f;
          memset(animFocus, 0, sizeof animFocus);
          recommend_mark_views();
          return;
        case SPS_SUG:
          // ONE ACTION, as the request asked: OK links. The server recomputes
          // the suggestions before accepting, so an id that is no longer in the
          // list (the person revoked between the screen and the OK) comes back
          // refused.
          if (social[focus].idx >= 0 && social[focus].idx < nSugs)
            recommend_add_suggested(sugs[social[focus].idx].id);
          rebuildSocial();
          if (focus >= nSocial) focus = nSocial > 0 ? nSocial - 1 : 0;
          return;
        case SPS_ADD:
          // THE FRIENDS SCREEN. The panel STAYS OPEN behind: the modal is a layer
          // on top of it and Back returns the focus here, instead of throwing
          // the person back to the home.
          rec_send_open_friends();
          return;
        case SPS_FRIEND:
          // No action for now: the row exists to show who is already in the
          // list. Falling into `default` would open a recommendation's title by
          // the contact's index.
          return;
        case SPS_APPEAR:
          // CHANGING YOUR MIND COSTS ONE OK, in both directions. No confirmation on
          // purpose: turning off is the safe direction, and asking "are you sure?"
          // to leave a list is the pattern that makes people give up leaving.
          recommend_answer_appear(recommend_appear() != REC_APPEAR_YES);
          rebuildSocial();
          return;
        default:
          // THE ACTION THAT MATTERS IS OPENING THE TITLE, and the contract for that
          // already exists: the panel hands over the IMDb and app.c resolves. It
          // knows neither detail.c nor discovery, exactly as before.
          if (social[focus].idx >= 0 && social[focus].idx < nRecs) {
            snprintf(request, sizeof request, "%s", recs[social[focus].idx].imdb);
            hasRequest = 1; openedId[0] = 0;
            is_open = 0;
          }
          return;
      }
    }
    // The decision is left to the release (or to the threshold, in
    // spanel_update). The remote's auto-repeat does not rearm: the clock
    // belongs to the first KEYDOWN.
    if (lineHoldable() && !e->key.repeat && !okSince) {
      okSince = SDL_GetTicks();
      if (!okSince) okSince = 1;
    }
    return;
  }
}

void spanel_update(float dt, Uint32 now) {
  int i;
  float target, top, base;
  (void)now;
  // The "Segure OK" bar of the poster menu, centered on the panel while it owns
  // the D-pad; outside it, at the center of the screen as always.
  ctx_center_hint(is_open && tab == SP_TAB_SAVED ? SP_X + SP_W * 0.5f : -1.0f);
  if (!is_open) okSince = 0;
  if (!is_open && entry < 0.002f) {
    if (entry != 0.0f) entry = 0.0f;
    return;
  }
  // The catalog may have been republished with the panel open (discovery does
  // that several times per cycle), and the account may have marked a title.
  // Without rebuilding, the list would stay the one from the moment of opening.
  // See listOld: the per-frame question is two revisions, and not a snapshot
  // of the catalog.
  //
  // The focus follows its title: an answer from Trakt can take a row out from
  // above it seconds after the opening. (The panel's menu has its own version.)
  if (is_open && listOld()) {
    char held[24] = "";
    if (tab == SP_TAB_SAVED && !menuId[0] && focus > 0 && focus < nLines)
      snprintf(held, sizeof held, "%s", lines[focus].id);
    rebuild();
    for (i = 0; held[0] && i < nLines; i++)
      if (saved_same_title(lines[i].id, held)) { focus = i; break; }
  }
  // THE LONG OK THRESHOLD, with the finger still on the button (see okSince).
  if (is_open && okSince && SDL_GetTicks() - okSince >= NV_HOLD_MS) {
    okSince = 0;
    openMenu();
  }
  // "Mais informações" in the panel's menu: the same contract as the short press.
  { const char *id = ctx_asked_details_imdb();
    if (id && is_open) {
      snprintf(request, sizeof request, "%s", id);
      hasRequest = 1;
      snprintf(openedId, sizeof openedId, "%s", id); openedAt = focus > 0 ? focus : 0;
      is_open = 0;
    } }
  // The menu left and the list already rebuilt what it had to rebuild: the focus
  // goes back to being by index, as always.
  if (menuId[0] && !ctx_is_open() && !listOld()) menuId[0] = menuNext[0] = 0;
  // THE SOCIAL LIST ALSO CHANGES WITH THE PANEL OPEN: the recommend.c thread
  // polls every 60 s, and a recommendation that arrives while the tab is on
  // screen has to show up. The copy is cheap (memcpy of up to 60 records) and
  // only happens with the Social tab visible.
  // THE SOCIAL LIST ALSO CHANGES WITH THE PANEL OPEN, and now for three reasons
  // and not one: a recommendation arrived, a suggestion arrived (or left), or
  // the answer about appearing was reconciled with the server — this last one
  // happens when the person answered YES on another TV and this device's record
  // adopted the answer. Without it the question would stay on screen already
  // answered.
  if (is_open && tab == SP_TAB_SOCIAL &&
      (nRecs != recommend_n() || nSugs != recommend_n_suggestions() ||
       consentState != recommend_appear())) {
    rebuildSocial();
    if (focus >= nVisible()) focus = nVisible() > 0 ? nVisible() - 1 : 0;
  }

  entry = anim_ramp(entry, is_open ? 1.0f : 0.0f, dt,
                       is_open ? SP_OPEN_MS : SP_CLOSE_MS);
  for (i = 0; i < nVisible() && i < SP_MAX; i++) {
    float a = (is_open && i == focus) ? 1.0f : 0.0f;
    animFocus[i] = settings_animations_reduced()
      ? a
      : anim_spring(animFocus[i], a, dt,
                  a > animFocus[i] ? NV_SPRING_FOCUS : SP_SPRING_BLUR);
  }
  // THE SWITCH KNOB, on the same spring as the focus (NV_SPRING_FOCUS, 95% in 120
  // ms): the two things happen on the same OK and different timings would read
  // as a bug.
  //
  // WITH REDUCED ANIMATIONS IT JUMPS, and stays legible — the state is in the
  // POSITION and the fill, never in the movement. The slide only adds the
  // reading of "this CHANGED", which is a gain for whoever can see it and not a
  // condition for understanding the control.
  { float targetSw = (hasTabs() && recommend_appear() == REC_APPEAR_YES)
                   ? 1.0f : 0.0f;
    if (animSw < 0.0f) animSw = targetSw;   // first read: settles without sliding
    animSw = settings_animations_reduced()
           ? targetSw : anim_spring(animSw, targetSw, dt, NV_SPRING_FOCUS); }
  // Scrolls the MINIMUM for the focused row to fit entirely, like the Library
  // grid. Aligning the focused one to the top throws the header out on the first
  // descent and the person loses sight of which panel they are in.
  target = scrollY;
  if (focus == SP_FOCUS_TABS) target = 0.0f;
  else if (nVisible() > 0 && focus >= 0 && focus < nVisible()) {
    float window = SP_LIST_BASE - listTop();
    top = topOf(focus);
    // THE HEIGHT OF THE FOCUSED ROW, and not always SP_POSTER_H: on the Social tab
    // the row can be 84, 112 or 138px, and using the largest would push the
    // scroll 54px beyond what is needed on a 104 switch.
    base = top + (tab == SP_TAB_SOCIAL ? socialAlt(focus) : tab == SP_TAB_NOTICES ? notices_list_height_line(focus, focus) - 10.0f : SP_POSTER_H);
    if (base - target > window) target = base - window;
    if (top - target < 0.0f) target = top;
  }
  if (target < 0.0f) target = 0.0f;
  scrollY = anim_spring2_reduced(&velY, scrollY, target, dt, NV_SPRING2_SCROLL,
                                settings_animations_reduced());
}

// "Salvo há 2 horas". THE WHOLE PHRASE goes through i18n as a FORMAT, not
// assembled from pieces: "há" and "atrás" swap places in the translation and a
// phrase patched together here would come out "2 horas ago" in English.
static void whenText(char *dst, size_t size, long long whenS) {
  long long now = (long long)time(NULL);
  long long d = now - whenS;
  if (whenS <= 0) { dst[0] = 0; return; }
  if (d < 0) d = 0;
  if (d < 90)            snprintf(dst, size, "%s", i18n("Saved just now"));
  else if (d < 5400)     snprintf(dst, size, i18n("Saved %d min ago"), (int)(d / 60));
  else if (d < 172800)   snprintf(dst, size, i18n("Saved %dh ago"),   (int)(d / 3600));
  else                   snprintf(dst, size, i18n("Saved %d days ago"),(int)(d / 86400));
}

// The catalog keeps the position as a percentage and the remainder in minutes.
// With both values present, this is an honest approximation of the part already
// seen: remaining * p / (100 - p). We do not use p=100 (division by zero) nor
// invent minutes when the source only brought the percentage.
static int minutesWatchedApprox(const SPLine *l) {
  int p = l ? l->progress : 0;
  if (p <= 0 || p >= 100 || l->remainingMin <= 0) return 0;
  return (int)(((float)l->remainingMin * (float)p /
                (100.0f - (float)p)) + 0.5f);
}

static void remainingText(char *dst, size_t size, const SPLine *l) {
  // Finished: the episode's name and the state, never "resume" (Roro, on a
  // caught-up show offered as "S18E10 · resume" at 100%).
  if (l->progress >= 90) {
    if (l->season > 0 && l->episode2 > 0)
      snprintf(dst, size, i18n("S%dE%d · %s"), l->season, l->episode2, i18n("Watched"));
    else snprintf(dst, size, "%s", i18n("Watched"));
    return;
  }
  if (l->season > 0 && l->episode2 > 0 && l->remainingMin > 0)
    snprintf(dst, size, i18n("S%dE%d · %d min left"),
             l->season, l->episode2, l->remainingMin);
  else if (l->season > 0 && l->episode2 > 0)
    snprintf(dst, size, i18n("S%dE%d · resume"), l->season, l->episode2);
  else if (l->remainingMin > 0)
    snprintf(dst, size, i18n("%d min left"), l->remainingMin);
  else
    snprintf(dst, size, "%s", i18n("Resume"));
}

static void subtitlesDaBar(SPLine *l) {
  int watchedMin;
  l->txtRemaining[0] = l->txtWatched[0] = 0;
  if (l->progress <= 0) return;
  remainingText(l->txtRemaining, sizeof l->txtRemaining, l);
  if (l->progress >= 90) return;   // "Watched" beside the full bar says it all
  watchedMin = minutesWatchedApprox(l);
  if (watchedMin > 0) {
    char mins[80];
    snprintf(mins, sizeof mins, i18n("%d min watched"), watchedMin);
    snprintf(l->txtWatched, sizeof l->txtWatched, "≈%s", mins);
  } else {
    snprintf(l->txtWatched, sizeof l->txtWatched, i18n("%d%% watched"), l->progress);
  }
}


// The focus arrives as a spring, but the surface does not need to obey a
// straight line. The smoothstep lets the first pixels settle into the dark
// background and holds the last glow of the accent — a more "material" entrance
// without creating overshoot or a longer animation.
static float focusVisual(float f) {
  f = anim_clamp(f, 0.0f, 1.0f);
  return f * f * (3.0f - 2.0f * f);
}

// A single recipe for the side: neutral at rest; on focus, solid accent fill,
// ink by contrast and a short halo to stand out without an excessive aureole.
static void surfaceItem(GfxRect r, float radius, float f, float a) {
  float cr, cg, cb, v = focusVisual(f);
  settings_accent(&cr, &cg, &cb);
  gfx_color(r, radius, .062f, .066f, .079f, .92f * a);
  if (v > .001f) {
    // Cards are much taller than buttons; reducing the light keeps the halo from
    // invading the row above and the one below during scroll.
    button_light(r, v * .5f, a);
    gfx_color(r, radius, cr, cg, cb, v * a);
  }
}

// Both colors are already in the text cache. What changes per frame is only the
// opacity, never the rasterization key: the title and the meta make the same
// crossing as the surface, without the light/dark snap in the middle of the
// spring.
static void txt_focus_transition(TxtLine rest, TxtLine focus,
                               float x, float y, float f, float a) {
  if (f < 0.999f)
    txt_draw_alpha(rest, x, y, a * (1.0f - f));
  if (f > 0.001f)
    txt_draw_alpha(focus, x, y, a * f);
}

// The badges need to follow the main text. The background uses the same table
// as BADGE_NEUTRAL/BADGE_ABOUT_HIGHLIGHT in badges.c, but interpolated in a single
// capsule so there is no second overlapping pill during the crossfade.
static float badge_focus_transition(float x, float y, const char *text,
                                  float f, float a) {
  TxtLine rest, focus;
  GfxRect p;
  // The inner badge is a neutral, opaque piece; it does not repeat the card's
  // accent nor depend on transparency to separate metadata from the background.
  rest = txt_line(TXT_CAPTION2, text, 235, 235, 235, 255);
  focus = txt_line(TXT_CAPTION2, text, 226, 226, 226, 255);
  p.x = x; p.y = y; p.w = (float)rest.w + BADGE_PADX * 2.0f; p.h = BADGE_H;
  gfx_color(p, 0.5f, .095f, .102f, .116f, a);
  txt_focus_transition(rest, focus, x + BADGE_PADX,
                     y + (BADGE_H - (float)rest.h) * 0.5f, f, a);
  return p.w;
}

static void badge_imdb_focus_transition(float x, float y, int rating,
                                      float f, float a, int inkFocus) {
  char text[8];
  TxtLine rest, focus, brand;
  GfxRect p;
  if (rating <= 0) return;
  snprintf(text, sizeof text, settings_lang_english() ? "%d.%d" : "%d,%d",
           rating / 10, rating % 10);
  rest = txt_line(TXT_CAPTION2, text, 235, 235, 235, 255);
  focus = txt_line(TXT_CAPTION2, text, inkFocus, inkFocus, inkFocus, 255);
  p.x = x; p.y = y; p.w = BADGE_IMDB_W; p.h = BADGE_H;
  // The yellow mark does not change state; only the rating follows the row's
  // text. That way there is no second semi-transparent yellow over the first.
  gfx_color(p, 5.0f / BADGE_H, 0.961f, 0.773f, 0.094f, a);
  brand = txt_line(TXT_MINI, "IMDb", 10, 10, 10, 255);
  txt_draw_alpha(brand, p.x + (p.w - (float)brand.w) * 0.5f,
                     p.y + (p.h - (float)brand.h) * 0.5f, a);
  txt_focus_transition(rest, focus,
                     x + BADGE_IMDB_W + BADGE_IMDB_GAP,
                     y + (BADGE_H - (float)rest.h) * 0.5f, f, a);
}

// SECTION LABEL ("Continuar", "Nao comecados", "Seus amigos"): CAPTION2 at
// 165 with SP_SECTION_AR of air above and a 1 px line at 8 % white below, from
// edge to edge of the column. The line is what separates the section from the
// previous list without a box or color — the label stuck to the first row
// (owner's photo, 21/09/2026) read as part of the title. `y` is the top of the
// SP_SECTION_H block that the next row will occupy.
static void drawSection(float x, float y, const char *label2, float a) {
  TxtLine t = txt_line(TXT_CAPTION2, label2, 165, 168, 178, 255);
  float ty = y + SP_SECTION_AR;
  txt_draw_alpha(t, x, ty, a * 0.95f);
  gfx_color((GfxRect){ x, ty + (float)t.h + 8.0f, SP_INNER, 1.0f }, 0.0f,
          1.0f, 1.0f, 1.0f, 0.08f * a);
}

// `dx` is the entrance animation's offset. It MUST get all the way here: the
// rows are drawn in absolute coordinates, and without adding the same `dx` as
// the panel they would stay still at the final place while the frame is still
// sliding — the content would appear before the box that contains it.
static void drawLine(int i, float dx, float y, float a) {
  const SPLine *l = &lines[i];
  float f = animFocus[i];
  float px = SP_X + dx + SP_PAD, tx = SP_X + dx + SP_TEXT_X;
  char buf[192];
  GfxRect poster = { px, y, SP_POSTER_W, SP_POSTER_H };
  float v = focusVisual(f);
  int inkFocus = settings_ink_focus();
  int inkFocus2 = settings_ink_focus2();

  if (f > 0.01f) {
    GfxRect r = { px - 12.0f, y - SP_FOCUS_PADY, SP_INNER + 24.0f,
                  SP_POSTER_H + SP_FOCUS_PADY * 2.0f };
    surfaceItem(r, 14.0f / r.h, f, a);
  } else {
    GfxRect r = { px - 12.0f, y - SP_FOCUS_PADY, SP_INNER + 24.0f,
                  SP_POSTER_H + SP_FOCUS_PADY * 2.0f };
    surfaceItem(r, 14.0f / r.h, 0.0f, a);
  }

  // BY THE DRAW WIDTH (92), and not tex_get: this one decoded each poster at
  // 640 wide (~2.4 MB) to draw it at 92: 121 scrolled saved items ask for ~290 MB
  // from a 300 cache (the C9 log of 24/09, with the panel open, showed
  // gpu-cache=221 269MB), and each frame sampled textures seven times larger
  // than the destination. tex_cache.h: "Prefira esta a tex_get em qualquer arte
  // de lista". The Library already did it this way (96).
  { GLuint tex = l->poster[0] ? tex_get_larg(l->poster, SP_POSTER_W) : 0;
    if (tex) {
      gfx_tex_aspect_current = tex_aspect(l->poster);
      gfx_rect(poster, tex, GFX_CARD, 0.0f, 0.0f, 0.0f, 0.08f, 0, 0, 0, a);
      gfx_tex_aspect_current = 0.0f;
    } else {
      // VISIBLE skeleton (#2C2C2C), the same as the home and the library: a
      // rectangle in the background color reads as a broken card, not as loading.
      gfx_color(poster, 0.08f, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G,
              NV_COLOR_SKELETON_B, a);
    } }

  // THE INK CROSSFADES between two fixed textures from the cache. Before, it
  // swapped in a step in the middle of the spring: over the white accent that was
  // exactly the "flash" in the capture — the card was already light, but the text
  // still looked like at-rest for one frame. The two keys are stable; only the
  // alpha varies.
  {
    // Do not add channels at 255: the cache accepts bytes and the overflow turns
    // white into red when the accent asks for light ink.
    { TxtLine rest = txt_line_cut(TXT_CALLOUT, l->title_text,
                                         245, 245, 245, 255, SP_TEXT_W);
      TxtLine focus = txt_line_cut(TXT_CALLOUT, l->title_text,
                                      inkFocus, inkFocus, inkFocus, 255, SP_TEXT_W);
      txt_focus_transition(rest, focus, tx, y + 4.0f, v, a); }
    // META: type, year and rating are badges from the same table. The loose star
    // that existed here did not say where the rating came from and even
    // duplicated the IMDb when the mark was drawn beside it.
    { float bx = tx, by = y + 42.0f;
      float w;
      w = badge_focus_transition(bx, by, i18n(l->series2 ? "TV Show" : "Filme"), v, a);
      bx += w + BADGE_GAP;
      if (l->meta[0]) {
        w = badge_focus_transition(bx, by, l->meta, v, a);
        bx += w + BADGE_GAP;
      }
      if (l->rating > 0 && bx + badge_imdb_width(l->rating) <= tx + SP_TEXT_W)
        badge_imdb_focus_transition(bx, by, l->rating, v, a, inkFocus); } }

  if (l->progress > 0) {
    float p = anim_clamp(l->progress / 100.0f, 0.0f, 1.0f);
    GfxRect rail = { tx, y + 90.0f, SP_BAR_W, SP_BAR_H };
    GfxRect full  = { tx, y + 90.0f, SP_BAR_W * p, SP_BAR_H };
    float pr, pg, pb;
    settings_accent(&pr, &pg, &pb);
    // Dark gray TRACK (white at 14 % over the panel) and FILL IN THE HIGHLIGHT
    // COLOR (owner, 21/09/2026) — it was white at rest and the bar did not say it
    // was the same thing as the home cards' bar. Over the focused row (surface in
    // the highlight color) the track is the ink at 22 % and the fill is the full
    // ink: highlight on highlight vanished.
    // THE SAME ink as the row's text (settings_accent_ink), and not a step of
    // its own: with the step at 0.52 the bar came out dark over the blue while
    // the text beside it came out white — two criteria for the same surface.
    { float ti = settings_accent_ink(NULL, NULL, NULL);
      // Two small layers, both over the same bar: the reading of the progression
      // never disappears while the row changes surface.
      gfx_color(rail, 0.5f, 1.0f, 1.0f, 1.0f, 0.14f * (1.0f - v) * a);
      gfx_color(rail, 0.5f, ti, ti, ti, 0.22f * v * a);
      if (full.w > SP_BAR_H) {
        gfx_color(full, 0.5f, pr, pg, pb, (1.0f - v) * a);
        gfx_color(full, 0.5f, ti, ti, ti, v * a);
      } }
    // The time already watched comes from the same real position/remaining of the
    // catalog. When there is enough duration to derive minutes, the "≈" prefix
    // makes the rounding clear; without that, it falls back to a percentage
    // instead of fabricating time. The label sits beside the bar, in a fixed
    // reserved width: that way the track width does not change every frame nor
    // rasterize a new line.
    // HIERARCHY (owner, 21/09/2026): what is LEFT is the data — "T3E4 · 43 min
    // restantes" in primary ink beside the track; the "≈35 min assistidos" is
    // context and goes below, in secondary. Before, both had the same color and
    // the remainder stayed in the background.
      { int c2Rest = 168;
        float labelX = tx + SP_BAR_W + SP_BAR_LABEL_GAP;
      { TxtLine rest = txt_line_cut(TXT_CAPTION, l->txtRemaining, 235, 235, 235, 255,
                                           SP_TEXT_W - SP_BAR_W - SP_BAR_LABEL_GAP);
        TxtLine focus = txt_line_cut(TXT_CAPTION, l->txtRemaining, inkFocus, inkFocus,
                                        inkFocus, 255,
                                        SP_TEXT_W - SP_BAR_W - SP_BAR_LABEL_GAP);
        txt_focus_transition(rest, focus, labelX,
                           y + 90.0f + (SP_BAR_H - (float)rest.h) * 0.5f, v, a); }
      if (l->txtWatched[0]) {
        TxtLine rest = txt_line(TXT_CAPTION2, l->txtWatched, c2Rest, c2Rest + 4,
                                     c2Rest + 14, 255);
        TxtLine focus = txt_line(TXT_CAPTION2, l->txtWatched, inkFocus2,
                                  inkFocus2, inkFocus2, 255);
        txt_focus_transition(rest, focus, tx, y + 108.0f, v, a * 0.95f); } }
  } else {
    whenText(buf, sizeof buf, l->whenS);
    if (buf[0]) {
      TxtLine rest = txt_line_cut(TXT_CAPTION, buf, 168, 172, 183, 255, SP_TEXT_W);
      TxtLine focus = txt_line_cut(TXT_CAPTION, buf, inkFocus2,
                                      inkFocus2, inkFocus2, 255, SP_TEXT_W);
      txt_focus_transition(rest, focus, tx, y + 92.0f, v, a * 0.9f);
    }
  }
}

// A Social tab row: poster, title, the FACE and name of whoever sent it,
// movie-or-series, the IMDb rating, the phrase — and, when not yet read, the
// accent bar on the left edge.
//
// The poster is the SAME tex_cache as the rest of the app; the recommendation
// keeps the poster URL, the avatar's and the rating in its own file
// (recommend.h), so the row draws itself without depending on the catalog. THAT
// IS THE POINT: the recommended title is usually NOT in the recipient's catalog
// — if the rating were looked up there, it would show up precisely on the rows
// where it matters least.
//
// THE FOUR BANDS, inside the poster's 138px:
//   +0    title                        (TXT_CALLOUT, 28)
//   +38   30 disc + "Nome · há 2 h"
//   +76   badges: [Filme] [IMDb 8,3]   (REC_BADGE_H = 30)
//   +108  the phrase between quotes    (TXT_CAPTION, 22)
#define SPR_AVATAR   30.0f
#define SPR_AV_GAP   12.0f
#define SPR_Y_NAME   38.0f
#define SPR_Y_BADGES  76.0f
#define SPR_Y_PHRASE 108.0f
// "Not yet read" bar on the row's left edge.
#define SPR_BAR_W   6.0f
// THE SUGGESTION ROW. 56 is the same disc as the opening card (RC_AVATAR) and
// the smallest in which the INITIAL can still be read at 3 m — a Nuvio account
// suggestion almost never has a photo, so the initial is the common case and
// not the exception.
#define SPS_SUG_AV   56.0f
#define SPS_SUG_GAP  18.0f
#define SPS_SUG_PADX 14.0f
#define SPS_FRIEND_AV 48.0f
#define SPS_FRIEND_GAP 16.0f

// `linha` is the position in the tab's list (where the focus animation comes
// from) and `idx` the position in the recommendations list. The two coincide
// today — the recommendations come first — and are separate parameters so they
// keep coinciding by construction and not by luck on the day something comes in
// before.
static void drawRecLine(int line, int idx, float dx, float y, float a) {
  const RecItem *r = &recs[idx];
  float f = (line >= 0 && line < SP_MAX) ? animFocus[line] : 0.0f;
  float px = SP_X + dx + SP_PAD, tx = SP_X + dx + SP_TEXT_X;
  char buf[320], when[64];
  GfxRect poster = { px, y, SP_POSTER_W, SP_POSTER_H };

  { GfxRect card = { px - 12.0f, y - SP_FOCUS_PADY, SP_INNER + 24.0f,
                     SP_POSTER_H + SP_FOCUS_PADY * 2.0f };
    surfaceItem(card, 14.0f / card.h, f, a); }

  if (!r->watched) {
    // THE "UNREAD" MARK IS A BAR, and no longer a 10px dot.
    //
    // The dot lived in the gap between the poster and the text, had the area of
    // a grain of rice at three meters and vanished completely when the row gained
    // the light focus pill (blue 0.42/0.72/0.98 over white 0.96). The bar takes
    // the poster's WHOLE height at the layer's edge, where nothing else draws, and
    // that is why it stays visible with and without focus.
    //
    // IN THE DEVICE'S ACCENT COLOR, and not the hardwired blue from before: the
    // owner picks the accent in Ajustes and every state mark in the app already
    // obeys it.
    //
    // AND THAT IS WHY IT STAYS OUTSIDE THE FOCUS PILL, at px-24 against the px-12
    // where the pill begins. The DEFAULT accent is WHITE: painted inside the light
    // pill, the bar would vanish precisely on the row where the finger is.
    // CHECKED in both captures — OCEANO theme (blue) and default theme (white).
    //
    // THE RADIUS IS 3px EXPRESSED IN HEIGHTS, and not 0.5: the SDF in gfx.c
    // normalizes by the rectangle's HEIGHT (uAspect = w/h), so 0.5 on a 6x138
    // rectangle asks for a 69px radius and what comes out is a pointed 50px
    // lens — which is exactly what the first capture showed.
    float ar, ag, ab;
    GfxRect bar = { px - 24.0f, y, SPR_BAR_W, SP_POSTER_H };
    settings_accent(&ar, &ag, &ab);
    { float ti = anim_mix(ar, settings_accent_ink(NULL, NULL, NULL),
                              focusVisual(f));
      ar = ag = ab = ti; }
    gfx_color(bar, SPR_BAR_W * 0.5f / SP_POSTER_H, ar, ag, ab, a);
  }

  { GLuint tex = r->poster[0] ? tex_get_larg(r->poster, SP_POSTER_W) : 0;
    if (tex) {
      gfx_tex_aspect_current = tex_aspect(r->poster);
      gfx_rect(poster, tex, GFX_CARD, 0.0f, 0.0f, 0.0f, 0.08f, 0, 0, 0, a);
      gfx_tex_aspect_current = 0.0f;
    } else {
      gfx_color(poster, 0.08f, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G,
              NV_COLOR_SKELETON_B, a);
    } }

  { TxtLine rest = txt_line_cut(TXT_CALLOUT, r->title_text,
                                        245, 245, 245, 255, SP_TEXT_W);
    TxtLine focus = txt_line_cut(TXT_CALLOUT, r->title_text,
                                     settings_ink_focus(),
                                     settings_ink_focus(),
                                     settings_ink_focus(), 255, SP_TEXT_W);
    txt_focus_transition(rest, focus, tx, y + 2.0f, focusVisual(f), a); }

  // "Gustavo · há 2 h" — the PARTS go through i18n and the join does not, for the
  // same reason as metaTexto: the table key is a whole string, and the assembled
  // phrase would never exist as a key.
  rec_when_text(when, sizeof when, r->created);
  if (when[0]) snprintf(buf, sizeof buf, "%s · %s", r->ofName, when);
  else           snprintf(buf, sizeof buf, "%s", r->ofName);
  // The TWO lower lines invert together with the title: with the light pill,
  // light gray on light is illegible — that is what the capture showed before
  // this existed.
  { int esc = f > 0.5f;
    int c2 = esc ? settings_ink_focus2() : 168;
    int c3 = esc ? settings_ink_focus2() : 214;
    // THE PHOTO DISC BEFORE THE NAME. With four recommendations on screen, the face
    // is what tells one row from another before any reading — it was the owner's
    // request, and it is the only item in the row that does not depend on
    // reading.
    { GfxRect av = { tx, y + SPR_Y_NAME, SPR_AVATAR, SPR_AVATAR };
      rec_avatar(av, r->ofAvatar, r->ofName, r->of, a); }
    { float nx = tx + SPR_AVATAR + SPR_AV_GAP;
      TxtLine t = txt_line_cut(TXT_CAPTION2, buf, c2, c2 + 4, c2 + 14, 255,
                                   SP_TEXT_W - (SPR_AVATAR + SPR_AV_GAP));
      txt_draw_alpha(t, nx, y + SPR_Y_NAME + (SPR_AVATAR - t.h) * 0.5f,
                         a * 0.95f); }
    // MOVIE OR SERIES, AND THE RATING. `tipo` has always existed in RecItem and was
    // never drawn: the row did not say whether the friend was sending a
    // two-hour movie or eight seasons.
    { float sx = tx;
      sx += rec_badge_kind(sx, y + SPR_Y_BADGES, r->kind, esc, a) + REC_BADGE_GAP;
      rec_badge_imdb(sx, y + SPR_Y_BADGES, r->rating, esc, a); }
    { const char *phrase = rec_phrase(r);
      if (phrase[0]) {
        snprintf(buf, sizeof buf, "\xe2\x80\x9c%s\xe2\x80\x9d", phrase);
        { TxtLine t = txt_line_cut(TXT_CAPTION, buf, c3, c3 + 4, c3 + 14, 255,
                                       SP_TEXT_W);
          txt_draw_alpha(t, tx, y + SPR_Y_PHRASE, a * 0.95f); }
      } } }
}

// THE TABS ROW. No color animation on purpose: the color is part of the key of
// text.c's line cache, and a color per frame creates a TTF rasterization and a
// GL texture per frame — with the budget exceeded, the line is simply NOT DRAWN
// (see the long note in ctxmenu.c). The focus shows in the ring, which is
// geometry and costs no text.
// Width of the tabs strip, so the header count stops before it.
static float tabsWidth(void) {
  const char *rot[3]; int i; float w = 0.0f;
  int newRec = recommend_n_new(), newAv = notices_n_new();
  rot[SP_TAB_SAVED] = "Saved"; rot[SP_TAB_SOCIAL] = "Social"; rot[SP_TAB_NOTICES] = "Alerts";
  for (i = 0; i < 3; i++) {
    int active = (i == tab);
    int fresh_ones = i == SP_TAB_SOCIAL ? newRec : i == SP_TAB_NOTICES ? newAv : 0;
    TxtLine t;
    if (i == SP_TAB_SOCIAL && !hasSocial()) continue;
    t = txt_line(TXT_CALLOUT, i18n(rot[i]), 176, 176, 176, 255);
    w += t.w + (active ? 20.0f : 0.0f) + ((!active && fresh_ones > 0) ? 34.0f : 0.0f) + SP_TAB_GAP;
  }
  return w;
}

static void drawTabs(float dx, float a) {
  const char *rot[3];
  float x = SP_X + dx + SP_PAD;
  int i, newRec = recommend_n_new(), newAv = notices_n_new();
  rot[SP_TAB_SAVED] = "Saved";
  rot[SP_TAB_SOCIAL] = "Social";
  rot[SP_TAB_NOTICES] = "Alerts";
  for (i = 0; i < 3; i++) {
    int active = (i == tab);
    int focused = active && focus == SP_FOCUS_TABS;
    int color = focused ? settings_ink_focus() : active ? 245 : 176;
    int fresh_ones = i == SP_TAB_SOCIAL ? newRec : i == SP_TAB_NOTICES ? newAv : 0;
    TxtLine t;
    if (i == SP_TAB_SOCIAL && !hasSocial()) continue;
    t = txt_line(TXT_CALLOUT, i18n(rot[i]), color, color, color, 255);
    // The badge only appears on the tab that is NOT open. It answers "is there
    // anything new there?"; with the Social tab on screen, the list itself
    // answers that, and the number would be repeated two centimeters from the
    // header count.
    // THE BADGE IS SMALL AND LIVES INSIDE THE PILL (owner, 20/09/2026: "o numero
    // ta feio, menos amador"): 24 px, TXT_MINI numeral, 10 px after the label,
    // and the pill grows for it — before it was 32 px stuck to the edge, and the
    // header count came right behind with no slack.
    float badge = (!active && fresh_ones > 0) ? 34.0f : 0.0f;
    float margin = active ? 20.0f : 0.0f;
    GfxRect p = { x, SP_TABS_Y, t.w + margin + badge, SP_TABS_H };
    // The active tab stays as a label and short indicator when the list has focus;
    // it only becomes an accent pill when the D-pad is really on the tabs strip.
    if (focused) surfaceItem(p, NV_RADIUS_PILL, 1.0f, a);
    else if (active) {
      float ar, ag, ab;
      settings_accent(&ar, &ag, &ab);
      gfx_color((GfxRect){x + 6.0f, SP_TABS_Y + SP_TABS_H - 3.0f,
                         t.w + 8.0f, 3.0f}, 0.5f, ar, ag, ab, a);
    }
    txt_draw_alpha(t, x + (active ? 10.0f : 0.0f),
                       SP_TABS_Y + (SP_TABS_H - t.h) * 0.5f, a);
    if (badge > 0.0f) {
      char n[16];
      GfxRect b;
      TxtLine tn;
      float br, bg, bb;
      snprintf(n, sizeof n, "%d", fresh_ones > 99 ? 99 : fresh_ones);
      settings_accent(&br, &bg, &bb);
      { int ink = settings_ink_focus();
        tn = txt_line(TXT_MINI, n, ink, ink, ink, 255); }
      b.w = 24.0f; b.h = 24.0f;
      b.x = x + t.w + 10.0f;
      b.y = SP_TABS_Y + (SP_TABS_H - b.h) * 0.5f;
      gfx_rect(b, 0, GFX_DISK, 0, 0, 0, 0, br, bg, bb, a);
      txt_draw_alpha(tn, b.x + (b.w - tn.w) * 0.5f,
                         b.y + (b.h - tn.h) * 0.5f, a);
    }
    x += p.w + SP_TAB_GAP;
  }
}

// THE EMPTY STATE SAYS WHY IT IS EMPTY, and not only that it is.
//
// The previous version said "quando um amigo mandar um filme, ele aparece aqui",
// which is true and helps with nothing: the owner had ZERO contacts and the
// screen gave no hint that a step was missing — the Trakt link only reaches
// whoever ALREADY uses the service, and on 15/09/2026 that was zero people. Here
// the screen says the reason, shows the code they need to dictate and offers the
// door.
// Returns the y right below the text, so the button row is born stuck to it
// instead of floating at the end of the panel.
static void drawSocialEmpty(float dx, float y0, float a) {
  float x = SP_X + dx + SP_PAD;
  float y = y0 + 8.0f;
  const char *cod = recommend_my_code();
  { TxtLine t = txt_line(TXT_CALLOUT, "No recommendations yet",
                           240, 242, 248, 255);
    txt_draw_alpha(t, x, y, a * 0.96f); y += t.h + 14.0f; }
  // AS A BLOCK: the panel column is 688px and the sentence has two clauses; on
  // a single line, the capture came out cut in the middle.
  y += txt_block(TXT_CAPTION,
      "When someone on your list recommends a movie or show to you, it turns up here.",
      190, 194, 204, x, y, SP_INNER, 30.0f, a * 0.9f, 3) + 22.0f;
  if (cod[0]) {
    // THE CODE HERE TOO, and not only on the friends screen: this is the panel the
    // owner opens with one key, and dictating six characters over the phone is the
    // action that resolves an empty list without depending on anyone having
    // agreed to appear.
    TxtLine r = txt_line(TXT_CAPTION2, "Your code", 160, 164, 175, 255);
    TxtLine c = txt_line(TXT_TITLE2, cod, 246, 248, 255, 255);
    txt_draw_alpha(r, x, y, a * 0.88f);
    y += r.h + 6.0f;
    txt_draw_alpha(c, x, y, a);
    y += c.h + 20.0f;
  }
  { TxtLine t = txt_line_cut(TXT_CAPTION,
        "Ask your friend for their code and add them below.",
        168, 172, 182, 255, SP_INNER);
    txt_draw_alpha(t, x, y, a * 0.85f); }
}

// THE FIRST-ENTRY QUESTION, in full.
//
// THE FOUR SENTENCES ARE THE WHOLE FUNCTION, and their order was chosen: what
// OTHERS get to see comes first, what they do NOT see comes right after, the
// price of refusing (none) comes third and reversibility closes. Whoever reads
// only the first already knows the essential; whoever reads to the end finds no
// caveat that contradicts the beginning. There is no sentence here that the
// code does not fulfill: the server only keeps name, photo and contacts, and the
// suggestion query filters by `descobrivel = 1` in BOTH branches precisely so
// that this list is true.
static void drawConsent(float dx, float y0, float a) {
  float x = SP_X + dx + SP_PAD;
  float y = y0 + 8.0f;
  // TXT_CALLOUT AND NOT TXT_TITLE2. With the big title the question came out of
  // the capture as "Aparecer para outras pessoa" — a 688px column does not fit a
  // 29-character sentence at that size, and a statement cut in half is worse
  // than a smaller statement.
  { TxtLine t = txt_line(TXT_CALLOUT, "Appear to other people?",
                           246, 247, 252, 255);
    txt_draw_alpha(t, x, y, a); y += t.h + 18.0f; }
  y += txt_block(TXT_CAPTION,
      "If you accept, people you already follow on Trakt and your friends' friends will see your name and your photo in a list of suggestions, and can add you as a contact.",
      214, 218, 228, x, y, SP_INNER, 30.0f, a * 0.95f, 4) + 18.0f;
  y += txt_block(TXT_CAPTION,
      "They do not see what you watch, what you saved or what you recommended. None of that leaves this TV.",
      214, 218, 228, x, y, SP_INNER, 30.0f, a * 0.95f, 3) + 18.0f;
  y += txt_block(TXT_CAPTION,
      "If you decline, you keep receiving and sending recommendations just the same. You simply do not show up on anyone's list.",
      190, 194, 204, x, y, SP_INNER, 30.0f, a * 0.9f, 3) + 18.0f;
  txt_block(TXT_CAPTION,
      "You can change this answer whenever you want, at the end of this tab.",
      160, 164, 175, x, y, SP_INNER, 30.0f, a * 0.85f, 2);
}

// A compact button row: a pill that inverts on focus, with an optional
// subtitle. The height is smaller than a card's because this is a list action,
// not content to consume the screen.
// Compact list action. The neutral box stays visible at rest and receives the
// same tonal focus as the cards: no thin outline and no glow, which at 1080p
// turned into a luminous ring around a small action. `sub` is kept because the
// signature serves the two old callers.
static void drawButtonLine(int i, float dx, float y, float alt, float a,
                              const char *title_text, const char *sub,
                              const char *icon, int primary) {
  float f = (i >= 0 && i < SP_MAX) ? animFocus[i] : 0.0f;
  float v = focusVisual(f), ink = settings_accent_ink(NULL, NULL, NULL);
  int inkFocus = settings_ink_focus();
  float h = primary ? BUTTON_H_PRIMARY : BUTTON_H_SECONDARY;
  float w = button_width(title_text, icon, primary);
  GfxRect r = { SP_X + dx + SP_PAD, y + (alt - h) * 0.5f, w, h };
  float group2, x0;
  TxtLine rest, focus;
  (void)sub;
  if (r.w > SP_INNER) r.w = SP_INNER;
  surfaceItem(r, 0.5f, f, a);
  rest = txt_line(TXT_DET_BUTTON, title_text, 220, 220, 224, 255);
  focus = txt_line(TXT_DET_BUTTON, title_text, inkFocus, inkFocus, inkFocus, 255);
  group2 = (float)rest.w + ((icon && icon[0]) ? BUTTON_ICON + BUTTON_ICON_GAP : 0.0f);
  x0 = r.x + (r.w - group2) * 0.5f;
  if (icon && icon[0]) {
    float ic = anim_mix(220.0f / 255.0f, ink, v);
    GfxRect go = { x0, r.y + (r.h - BUTTON_ICON) * 0.5f,
                   BUTTON_ICON, BUTTON_ICON };
    gfx_icon(go, icon, ic, ic, ic, a);
    x0 += BUTTON_ICON + BUTTON_ICON_GAP;
  }
  txt_focus_transition(rest, focus, x0,
                     r.y + (r.h - (float)rest.h) * 0.5f, v, a);
}

// THE "APPEAR TO OTHER PEOPLE" SWITCH, and why it stopped being yet another
// drawButtonLine.
//
// THE DEFECT: it was the SAME pill, of the SAME size, with the SAME inverted
// focus as "Adicionar um amigo" and the two consent answers. But "Adicionar um
// amigo" is an ACTION — OK opens a keyboard and something happens — and this
// here is a STATE that stays, the privacy switch of the whole tab. Two kinds of
// thing with the same silhouette means that, from the couch, you cannot tell
// whether OK will DO or will CHANGE. In a privacy control that is the worst
// possible place to be ambiguous.
//
// WHAT WAS REJECTED, and why:
//
// 1. THE AJUSTES CONVENTION — label on the left and the value as text on the
//    right ("Ligado"/"Desligado", V_ON in settings.c:135). Rejected for three
//    reasons, and the first is the one that decides: there the value on the
//    right is a COLUMN — EVERY row on the screen has one, and it is the column
//    that makes a word read as a value. Here it would be a lone word on the
//    right margin of a list of posters and faces, with no other on the same
//    vertical; it would read as a piece of the subtitle. Second: in Ajustes OK
//    ENTERS EDITING and it is LEFT/RIGHT that switch the value (the `emEdition`
//    block in settings.c:2051). Here OK flips right away. Dressing up as Ajustes
//    with another gesture is a worse defect than the one being fixed. Third:
//    "Ligado" does not say what is on.
// 2. TRACK ALWAYS IN A STATE COLOR, as on a phone. The off track stays neutral
//    gray and the on one uses the accent; the white knob and the position keep
//    the reading even when the focus alters the row's luminance.
// 3. LEFT = turn off, RIGHT = turn on. Rejected: LEFT already means "leave the
//    panel" in this layer (see spanel_event), a gesture inherited from
//    profile.c. A switch where one side flips and the other closes the whole
//    screen is worse than a switch without sides.
// 4. A WORD BESIDE THE KNOB ("Sim"/"Nao"). Rejected: if the control says the
//    state, the word is the second thing saying the same — and two things
//    saying the same is what gives a form look to a row.
//
// HOW THE STATE IS READ: the POSITION of the knob (48 px of travel, ~35' of arc
// at 3 m) and the difference between the neutral track and the accent track.
// The knob stays white so that the focus does not change the meaning of the
// color.
//
// WHICH SIDE IS SAFE, without a sermon. The default — and the answer the
// product defends — is NOT appearing, and that is the side of the EMPTY track.
// Turning on lights something up; off, nothing is lit. The asymmetry is in the
// physics of the switch, and not in a warning, an alert or a danger color: the
// owner already refused moralizing copy in this app and a switch that scolds is
// the same thing drawn.
static void drawAppear(int i, float dx, float y, float alt, float a) {
  GfxRect r = { SP_X + dx + SP_PAD, y, SP_INNER, alt };
  GfxRect rail, ball;
  float f = (i >= 0 && i < SP_MAX) ? animFocus[i] : 0.0f;
  float ar, ag, ab, ti = settings_accent_ink(&ar, &ag, &ab);
  int esc = f >= 0.5f;
  int c1 = esc ? settings_ink_focus() : 240;
  int c2 = esc ? settings_ink_focus2() : 168;
  // Safety clamp: animSw is born at -1 and only settles on the first update. A
  // frame drawn before it (the panel opens and draws in the same frame) would
  // shift the knob outside the capsule.
  float is_on = animSw < 0.0f ? 0.0f : anim_clamp(animSw, 0.0f, 1.0f);
  float largText = SP_INNER - 64.0f - SPS_SW_W - SPS_SW_GAP;
  const char *sub = recommend_appear() == REC_APPEAR_YES
      // THE SUBTITLE STOPPED REPEATING THE STATE. It said "Sim, voce aparece
      // nas sugestoes de quem te conhece" / "Nao, voce nao aparece na lista de
      // ninguem", which was the only thing on the row saying on or off —
      // now the switch says that. What is left for the subtitle is what the
      // switch CANNOT say: on, WHO starts to find you; and off, what you do NOT
      // lose by refusing (nothing) — which is the same promise the first-entry
      // question already makes, in the same words, and the real doubt of whoever
      // has a finger on top of it.
      //
      // BOTH ARE 36 CHARACTERS, and that was measured and not estimated: the text
      // column is 520 px (688 - 32 - 32 - 80 of track - 24 of gap) and the
      // 22 px TXT_CAPTION spends ~10.8 px per character here. "Voce continua
      // recebendo e enviando recomendacoes" asked for ~511 px and came out of
      // the FIRST capture as "Voce continua recebendo e enviando…", with the word
      // that matters cut off. "Trocando" says both directions in one word and
      // keeps the noun.
      ? "People who know you find you in suggestions"
      : "You keep exchanging recommendations";

  surfaceItem(r, 14.0f / alt, f, a);

  { TxtLine t = txt_line_cut(TXT_CALLOUT, "Appear to other people",
                                 c1, c1, c1, 255, largText);
    TxtLine s = txt_line_cut(TXT_CAPTION, sub, c2, c2 + 4, c2 + 14, 255,
                                 largText);
    float h = t.h + 8.0f + s.h;
    txt_draw_alpha(t, r.x + 32.0f, y + (alt - h) * 0.5f, a);
    txt_draw_alpha(s, r.x + 32.0f, y + (alt - h) * 0.5f + t.h + 8.0f,
                       a * 0.95f); }

  // THE TRACK. Radius 0.5 in an 80x40 box: the 0.5*w/h cap is 1.0, so the
  // 0.5 passes through whole and the ends come out as 20 px semicircles. A
  // true capsule, not "almost".
  //
  // THE 32 px INSET IS THE SAME AS THE TEXT'S. Without it the capsule touched
  // the pill's edge — it showed up in the first capture and looked like the
  // line was clipped.
  rail.x = r.x + SP_INNER - 32.0f - SPS_SW_W;
  rail.y = y + (alt - SPS_SW_H) * 0.5f;
  rail.w = SPS_SW_W;
  rail.h = SPS_SW_H;
  //
  // OFF, THE TRACK IS A RING, not a flat low-alpha capsule. The first version
  // painted ink at 16% and I MEASURED the result in the capture: the capsule
  // came out at 76 over a line of 45, i.e. 1.56:1 — and when focused, 209
  // over 245, 1.41:1. In both cases the capsule practically didn't exist, and
  // without it the light knob on the left floats without saying there is a
  // path.
  //
  // THE RING IS EXACT, and it is not GFX_RING: that mode comes out diamond-
  // shaped (squircle) at small diameters. Two CONCENTRIC filled shapes give an
  // exact ring, 4 px thick, with the center preserved even after compaction.
  // The settled rule is simple: gray track when off, accent when on. During
  // the animation the blend avoids a luminance jump.
  // THE SWITCH (owner, 21/09/2026): track in the HIGHLIGHT COLOR when on, gray
  // when off, light knob. The rule that makes this hold in every combination
  // is "the knob contrasts with the track and the track with the line":
  //   line at rest      off: white track at 30%, white knob
  //                     on:  highlight track, knob in the highlight's INK
  //                                (white on pink, dark on white)
  //   line focused      off: ink track at 25%, ink knob
  //   (surface=highlight) on:  full ink track, knob in the highlight color
  // Without this, highlight on highlight vanished on the focused line and a
  // white knob vanished on a white track in the default theme.
  { float tr, tg, tb, ta;
    if (esc) { tr = tg = tb = ti; ta = anim_mix(0.25f, 1.0f, is_on); }
    else { tr = anim_mix(0.30f, ar, is_on); tg = anim_mix(0.30f, ag, is_on);
           tb = anim_mix(0.30f, ab, is_on); ta = 1.0f; }
    gfx_color(rail, 0.5f, tr, tg, tb, ta * a); }

  // THE KNOB. Square with radius 0.5 = EXACT circle via the SDF (with asp = 1 the
  // function becomes length(p) - 0.5). It is not GFX_RING: that comes out
  // diamond-shaped at small diameters, and here there isn't even a ring — they
  // are two filled discs, which is the output gfx.h already recommends.
  ball.w = SPS_SW_BALL;
  ball.h = SPS_SW_BALL;
  ball.x = rail.x + SPS_SW_PAD +
           (SPS_SW_W - SPS_SW_PAD * 2.0f - SPS_SW_BALL) * is_on;
  ball.y = rail.y + SPS_SW_PAD;
  // The knob is always white; the short shadow keeps it readable over the light
  // line when focus is active.
  { GfxRect shadow = { ball.x - 2.0f, ball.y - 2.0f,
                       ball.w + 4.0f, ball.h + 4.0f };
    float br, bg, bb;
    // In a STEP at the middle of the travel (a real switch flips, it doesn't
    // fade): interpolated, the knob would pass through the track's color and vanish.
    if (esc) { if (is_on > 0.5f) { br = ar; bg = ag; bb = ab; } else br = bg = bb = ti; }
    else     { if (is_on > 0.5f) br = bg = bb = ti; else br = bg = bb = 0.96f; }
    gfx_color(shadow, 0.5f, 0.0f, 0.0f, 0.0f, 0.18f * a);
    gfx_color(ball, 0.5f, br, bg, bb, a); }
}

// A suggestion: the face, the name, HOW it arrived, and the pill that says what
// OK does.
//
// THE ORIGIN LINE IS NOT DECORATION — it is what separates "someone you might
// know" from "a stranger the app decided to show". Without "Segue no Trakt" or
// "Amigo de Gustavo", the honest answer to "who is this person?" would be "I
// don't know", and the viewer's would be to refuse.
static void drawSugLine(int i, int idx, float dx, float y, float a) {
  const RecSuggestion *s = &sugs[idx];
  float f = (i >= 0 && i < SP_MAX) ? animFocus[i] : 0.0f;
  float px = SP_X + dx + SP_PAD;
  char origin[128];
  int esc = f > 0.5f;

  { GfxRect p = { px - 12.0f, y - SP_FOCUS_PADY, SP_INNER + 24.0f,
                  SPS_H_SUG + SP_FOCUS_PADY * 2.0f };
    surfaceItem(p, 14.0f / p.h, f, a); }
  { GfxRect av = { px, y + (SPS_H_SUG - SPS_SUG_AV) * 0.5f,
                   SPS_SUG_AV, SPS_SUG_AV };
    rec_avatar(av, s->avatar, s->name_str, s->id, a); }
  rec_suggestion_origin(origin, sizeof origin, s);
  { float tx = px + SPS_SUG_AV + SPS_SUG_GAP;
    // THE ACTION PILL IS MEASURED BEFORE THE NAME, and the name is cut to fit
    // beside it: without that, "Carolina Menezes" ran underneath "Adicionar"
    // and both were illegible in the capture.
    int ink = esc ? settings_ink_focus() : 222;
    TxtLine action = txt_line(TXT_CAPTION2, "Add", ink, ink, ink, 255);
    float pw = action.w + SPS_SUG_PADX * 2.0f;
    float larg = SP_INNER - (SPS_SUG_AV + SPS_SUG_GAP) - pw - 20.0f;
    int c1 = esc ? settings_ink_focus() : 245;
    int c2 = esc ? settings_ink_focus2() : 168;
    { TxtLine t = txt_line_cut(TXT_CALLOUT, s->name_str, c1, c1, c1, 255,
                                   larg);
      txt_draw_alpha(t, tx, y + 26.0f, a); }
    { TxtLine t = txt_line_cut(TXT_CAPTION2, origin, c2, c2 + 4, c2 + 14,
                                   255, larg);
      txt_draw_alpha(t, tx, y + 62.0f, a * 0.95f); }
    // The action is an opaque quiet button, without an outline; it stays legible
    // over the neutral line and also over the solid accent when the card gets
    // focus.
    { GfxRect p = { px + SP_INNER - pw, y + (SPS_H_SUG - 36.0f) * 0.5f,
                    pw, 36.0f };
      gfx_color(p, 0.5f, .095f, .102f, .116f, a);
      txt_draw_alpha(action, p.x + SPS_SUG_PADX,
                         p.y + (36.0f - action.h) * 0.5f, a); } }
}

// Row for an ALREADY ADDED FRIEND: photo (or initial), name and where they
// came from (Trakt or code). Same box and same focus as the suggestion, without
// the button — there is no action here other than acknowledging who is on the
// list.
static void drawFriendLine(int i, int idx, float dx, float y, float a) {
  const RecContact *c = &ctts[idx];
  float f = (i >= 0 && i < SP_MAX) ? animFocus[i] : 0.0f;
  float v = focusVisual(f);
  float px = SP_X + dx + SP_PAD;
  { GfxRect p = { px - 12.0f, y - SP_FOCUS_PADY, SP_INNER + 24.0f,
                  SPS_H_FRIEND + SP_FOCUS_PADY * 2.0f };
    surfaceItem(p, 14.0f / p.h, f, a); }
  { GfxRect av = { px, y + (SPS_H_FRIEND - SPS_FRIEND_AV) * 0.5f,
                   SPS_FRIEND_AV, SPS_FRIEND_AV };
    rec_avatar(av, c->avatar, c->name_str, c->id, a); }
  { float tx = px + SPS_FRIEND_AV + SPS_FRIEND_GAP;
    float larg = SP_INNER - (SPS_FRIEND_AV + SPS_FRIEND_GAP) - 20.0f;
    int tf = settings_ink_focus(), tf2 = settings_ink_focus2();
    const char *origin = !strcmp(c->origin, "trakt") ? "Trakt friend" : "Added by code";
    char line2[220];
    // WHAT THEY WATCHED LAST (owner, 20/09/2026): the "Amigos
    // assistindo" row on the home already carries the latest activity of each
    // followed Trakt user (socialSlug/socialAction/titulo); the Trakt contact has
    // id "trakt:<slug>". With no activity, the origin stays.
    snprintf(line2, sizeof line2, "%s", i18n(origin));
    if (!strncmp(c->id, "trakt:", 6)) {
      int r, k;
      for (r = 0; r < cat_n_rows(); r++) {
        const CatRow *f = cat_row(r);
        if (!f || strcmp(f->key2, "social_activity")) continue;
        for (k = 0; k < f->n; k++) {
          const CatItem *it = cat_item(f->ini + k);
          if (!it || strcmp(it->socialSlug, c->id + 6)) continue;
          if (it->season > 0 && it->episode2 > 0) {
            char te[24];
            snprintf(te, sizeof te, i18n("S%dE%d"), it->season, it->episode2);
            snprintf(line2, sizeof line2, "%s  \xc2\xb7  %s  %s", i18n(it->socialAction),
                     it->title_text, te);
          }
          else
            snprintf(line2, sizeof line2, "%s  \xc2\xb7  %s", i18n(it->socialAction), it->title_text);
          r = cat_n_rows(); break;
        }
      }
    }
    // THE TWO INKS CROSSFADE, as in the Salvos rows. The earlier switch on
    // `f > 0,5` gave a pop in the middle of the spring — especially visible
    // when the focus white had to turn almost black.
    { TxtLine rest = txt_line_cut(TXT_BODY, c->name_str, 245, 245, 245, 255, larg);
      TxtLine focus = txt_line_cut(TXT_BODY, c->name_str, tf, tf, tf, 255, larg);
      TxtLine subRest = txt_line_cut(TXT_CAPTION2, line2,
                                            168, 172, 182, 255, larg);
      TxtLine subFocus = txt_line_cut(TXT_CAPTION2, line2,
                                         tf2, tf2, tf2, 255, larg);
      float block = (float)rest.h + 6.0f + (float)subRest.h;
      float ty = y + (SPS_H_FRIEND - block) * 0.5f;
      txt_focus_transition(rest, focus, tx, ty, v, a);
      txt_focus_transition(subRest, subFocus, tx, ty + rest.h + 6.0f,
                         v, a * 0.95f); } }
}

static void drawEmpty(float dx, float a) {
  float cx = SP_X + dx + SP_W * 0.5f;
  // SIMKL DESTINATION WITHOUT A LINK (issue #110): a silent empty list would be
  // read as "the Plan to Watch is empty". What is missing is the link, and that
  // is what is shown.
  const char *noSimkl = simkl_notice_no_link(settings_saved_no_simkl());
  TxtLine t1 = txt_line(TXT_CALLOUT, noSimkl ? noSimkl : "Nothing saved yet",
                          240, 242, 248, 255);
  TxtLine t2 = txt_line_cut(TXT_CAPTION,
      noSimkl ? "+ saves to your Simkl Plan to Watch, and Simkl is not linked on this TV yet."
               : "Press + on a movie or series and it shows up here.",
      168, 172, 182, 255, SP_INNER);
  gfx_icon((GfxRect){ cx - 30.0f, listTop() + 140.0f, 60.0f, 60.0f },
            "mais", 0.55f, 0.57f, 0.62f, a);
  txt_draw_alpha(t1, cx - t1.w * 0.5f, listTop() + 232.0f, a * 0.96f);
  txt_draw_alpha(t2, cx - t2.w * 0.5f, listTop() + 278.0f, a * 0.85f);
}

// 1 = the veil is already in the background (the still copy was painted with it).
static int veilNoBg;

// The veil uses the RAW ramp and the panel the smoothed one, for the same
// reason as the side menu: the reference's measure for the darkening is a
// straight line, and a block this size stopping dead at the end of the travel
// reads as a cut.
static void veilWhole(void) {
  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, SP_VEIL * entry);
}

// THE STILL BACKGROUND. With the whole panel on screen (the entrance has
// finished), what is behind it — the home darkened by the veil — doesn't change
// from one frame to the next: there is no focus there, the highlight's trailer
// closes with the panel open and the highlight's art swap only happens in the
// home's draw. So it is painted ONCE into the snapshot FBO (gfx_snap), with the
// veil on top, and from then on the frame is the copy (a full-screen texture,
// no SDF) and the panel.
//
// THE REASON, MEASURED on the owner's C9 (24/09/2026): home alone at 60 fps;
// with the panel open 52-54 fps, `clr` of 21-30 ms in the worst frames (the
// glClear waiting for the GPU to finish the previous one) and fill=4.80x. The
// whole home, plus a full-screen veil, plus the panel, were redrawn every
// frame to show a still image at 42 % brightness — and gfx.c already recorded
// that two full-screen layers drop the Mali-G71 to ~40 fps.
//
// `canStop` is the caller's (app.c: only on the home, with no menu, detail or
// other layer in between). `rev` is what invalidates the copy — app.c passes
// cat_revision, which goes up when the rows below change. Without an FBO, or
// with the panel entering or leaving, `fundo` is drawn directly, as it always was.
// THE COPY IS REDONE THREE TIMES IN THE FIRST SECONDS (0.4 s, 1.5 s and 4 s
// after the first) and then it stays. Home art that was still loading when the
// panel opened — a poster, the highlight's background right after
// startup — would be frozen as a skeleton; three extra paints cost
// three frames at the previous pace, and only at opening.
static const Uint32 SP_BG_REDOES_MS[] = { 400, 1500, 4000 };
static int stillReady;      // the copy in the snapshot is this panel's background
// The screen with the panel on it, for the photograph a title page fades in from
// (app_snap_screen). Called while the photograph is being drawn.
void spanel_snapshot(void (*bg)(void *), void *ctx, Uint32 now) {
  if (stillReady) { gfx_snap_draw(); veilNoBg = 1; }
  else { bg(ctx); veilNoBg = 0; }
  spanel_draw(now);
  stillReady = 0;   // the photograph takes the texture over
}
void spanel_bg(int canStop, unsigned rev, void (*bg)(void *), void *ctx) {
  #define ready stillReady
  static int redone;
  static unsigned revReady;
  static Uint32 since;
  int stopped = canStop && is_open && entry >= 0.999f && gfx_snap_ok();
  if (!stopped) { ready = 0; redone = 0; }
  else if (rev != revReady) ready = 0;
  else if (ready && redone < (int)(sizeof SP_BG_REDOES_MS / sizeof *SP_BG_REDOES_MS) &&
           SDL_GetTicks() - since >= SP_BG_REDOES_MS[redone]) {
    ready = 0;
    redone++;
  }
  veilNoBg = stopped;
  if (stopped && ready) { gfx_snap_draw(); return; }
  if (stopped) {
    gfx_snap_begin();
    gfx_no_crop();
    glClearColor(NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
  }
  if (bg) bg(ctx);
  if (stopped) {
    veilWhole();
    gfx_no_crop();
    gfx_snap_finish();
    gfx_snap_draw();
    if (!redone) since = SDL_GetTicks();
    ready = 1;
    revReady = rev;
    bgsPainted++;
  }
  #undef ready
}

void spanel_draw(Uint32 now) {
  float a = anim_smooth(entry), x, y;
  int i;
  char buf[160];
  (void)now;
  if (entry < 0.002f) return;

  // Enters sliding from the RIGHT EDGE. `x` is the offset: at a=0 the panel
  // is entirely off screen.
  x = (1.0f - a) * (NV_SCREEN_W - SP_X);
  // With the still background the veil is already in the copy (spanel_bg).
  //
  // THE VEIL STAYS WHOLE, and not just around the panel. I tried strips around
  // it (the panel is 94 % opaque, the veil under it is almost all waste): the
  // edge of every gfx_color is smoothed over ~0.6 % of the rectangle's HEIGHT,
  // and on a full-screen strip that is ~6 px of half-veil glued to the panel's
  // outline — a light thread in the pixel-by-pixel comparison. With the still
  // background the veil no longer costs anything per frame; what remains are
  // the entrance, the exit and the panel over other screens.
  if (!veilNoBg) veilWhole();
  // Dark, neutral floating panel; the veil separates the layer from the content
  // without a decorative colored light competing with posters and badges.
  { GfxRect p = { SP_X + x, SP_Y, SP_W, SP_H };
    gfx_color(p, 28.0f / SP_W, 0.055f, 0.058f, 0.068f, 0.94f * a);
  }

  // Everything from here down is clipped to the panel: without the clip, the
  // scrolled list draws over the header and under the bottom edge.
  gfx_crop(SP_X + x, SP_Y, SP_W, SP_H);

  // Header: the summary line on top and the big name below, as in the
  // reference. The PARTS go through i18n; the join does not (see metaTexto).
  // recommend_n() AND NOT nRecs: with the consent question on screen the local
  // list is empty on purpose, and writing "0 recomendações" next to a tab
  // with the badge at 2 would be the panel contradicting itself within two
  // centimeters.
  if (tab == SP_TAB_SOCIAL) {
    int n = recommend_n();
    snprintf(buf, sizeof buf, "%d %s", n,
             i18n(n == 1 ? "recommendation" : "recommendations"));
  }
  else if (tab == SP_TAB_NOTICES) {
    int n = notices_list_n(), nv = notices_n_new();
    if (nv > 0) snprintf(buf, sizeof buf, i18n("%d notices · %d new"), n, nv);
    else snprintf(buf, sizeof buf, "%d %s", n, i18n(n == 1 ? "aviso" : "avisos"));
  }
  else {
    snprintf(buf, sizeof buf, "%d %s   ·   %d %s", nLines,
             i18n(nLines == 1 ? "title" : "titles"),
             nSec[SEC_CONTINUE], i18n("to resume"));
  }
  // WITH TABS the count goes to the RIGHT of the tab row itself, and not on a
  // loose line above them: alone up there it read as an orphan title,
  // which was the first thing that jumped out in the enlarged photo.
  { // Never over the tabs: what doesn't fit between the strip and the edge comes out
    // with an ellipsis, instead of the count sticking to the badge (photo of 20/09).
    float leftover = SP_W - 2.0f * SP_PAD - (hasTabs() ? tabsWidth() + 24.0f : 0.0f);
    TxtLine t = txt_line(TXT_CAPTION2, buf, 160, 164, 175, 255);
    // With three tabs there is no room for the count on the same line: it
    // DISAPPEARS instead of coming out cut off ("124 titles · 2 to…" says
    // nothing). The information stays in the list itself.
    if (hasTabs()) {
      if (t.w <= leftover)
        txt_draw_alpha(t, SP_X + x + SP_W - SP_PAD - t.w,
                           SP_TABS_Y + (SP_TABS_H - t.h) * 0.5f, a * 0.95f);
    }
    else
      txt_draw_alpha(t, SP_X + x + SP_PAD, SP_Y + 38.0f, a * 0.95f); }
  if (hasTabs()) drawTabs(x, a);
  else {
    TxtLine t = txt_line(TXT_TITLE2, "Saved", 246, 247, 252, 255);
    txt_draw_alpha(t, SP_X + x + SP_PAD, SP_Y + 74.0f, a);
  }

  if (tab == SP_TAB_NOTICES) {
    gfx_crop(SP_X + x, listTop(), SP_W, SP_LIST_BASE - listTop());
    notices_list_draw(SP_X + x + SP_PAD, listTop() - scrollY, SP_INNER, a, focus);
    gfx_no_crop();
    return;
  }

  if (tab == SP_TAB_SOCIAL) {
    gfx_crop(SP_X + x, listTop(), SP_W, SP_LIST_BASE - listTop());
    y = listTop() - scrollY;
    // THE TEXT BLOCK SCROLLS WITH THE LIST, and is not pinned at the top: it explains
    // the list that comes right below, and fixed text with rows passing
    // underneath it would read as two stacked screens.
    if (consenting())    drawConsent(x, y, a);
    else if (nRecs == 0)  drawSocialEmpty(x, y, a);
    y += socialTop();
    for (i = 0; i < nSocial; i++) {
      float alt = socialAlt(i);
      float cab = socialBefore(i);
      if (cab > 0.0f) {
        // Only the suggestions section has a label; the switch's gap is silent.
        if ((social[i].kind == SPS_SUG || social[i].kind == SPS_FRIEND) &&
            y + cab >= listTop() && y <= SP_LIST_BASE) {
          drawSection(SP_X + x + SP_PAD, y + cab - SP_SECTION_H,
                       social[i].kind == SPS_SUG ? "People you may know"
                                                 : "Your friends", a);
        }
        y += cab;
      }
      // Outside the window it costs no text nor texture — same reason as the
      // Salvos list just below.
      if (y + alt >= listTop() && y <= SP_LIST_BASE) {
        switch (social[i].kind) {
          case SPS_REC: drawRecLine(i, social[i].idx, x, y, a); break;
          case SPS_SUG: drawSugLine(i, social[i].idx, x, y, a); break;
          case SPS_FRIEND: drawFriendLine(i, social[i].idx, x, y, a); break;
          case SPS_ADD:
            // The "Adicionar um amigo" row closes the list, and it is not a loose
            // button in the footer: it scrolls with the rest and gets focus like
            // any other.
            drawButtonLine(i, x, y, alt, a, "Add a friend", NULL, "mais", 0);
            break;
          case SPS_APPEAR:
            // It is NOT drawButtonLine, and the difference is the whole point of this
            // row. See the long note in drawAppear.
            drawAppear(i, x, y, alt, a);
            break;
          case SPS_CONSENT_YES:
            drawButtonLine(i, x, y, alt, a, "Yes, you can show me", NULL, NULL, 1);
            break;
          default:
            drawButtonLine(i, x, y, alt, a, "No, I do not want to appear", NULL, NULL, 0);
            break;
        }
      }
      y += alt + SPS_GAP;
    }
    gfx_no_crop();
    return;
  }

  if (nLines == 0) { drawEmpty(x, a); gfx_no_crop(); return; }

  // The list scrolls inside its own window, with a second clip: the header
  // stays outside it and so is never covered by a card coming up.
  gfx_crop(SP_X + x, listTop(), SP_W, SP_LIST_BASE - listTop());
  y = listTop() - scrollY;

  for (i = 0; i < nLines; i++) {
    const char *label = sectionLabel(i);
    if (label) {
      drawSection(SP_X + x + SP_PAD, y, label, a);
      y += SP_SECTION_H;
    }
    // Outside the window it costs no text nor texture: in a list of 200 titles
    // rasterizing the 195 invisible ones would blow the text.c per-frame line
    // budget and the visible ones would come out BLANK (see the note in ctxmenu.c).
    if (y + SP_POSTER_H >= listTop() && y <= SP_LIST_BASE)
      drawLine(i, x, y, a);
    y += SP_STEP;
  }

  gfx_no_crop();
}
